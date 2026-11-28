#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

constexpr unsigned Width = 256;
constexpr unsigned Height = 192;
using Pixel = std::array<float, 4>;
constexpr Pixel Color{0.5f, 1.0f, 2.0f, 0.375f};
constexpr Pixel PackedColor{0.5f, 1.0f, 2.0f, 1.0f};

void check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void checkHr(HRESULT hr, const char* message)
{
    if (FAILED(hr)) {
        std::cerr << message << " HRESULT 0x" << std::hex << static_cast<unsigned>(hr) << '\n';
        throw std::runtime_error(message);
    }
}

ComPtr<ID3DBlob> compileFile(const fs::path& file, const char* profile)
{
    ComPtr<ID3DBlob> shader, errors;
    const HRESULT result = D3DCompileFromFile(file.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                               "main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                               &shader, &errors);
    if (errors)
        std::cerr << static_cast<const char*>(errors->GetBufferPointer());
    checkHr(result, "compile mod shader");
    return shader;
}

ComPtr<ID3DBlob> compileFixture()
{
    constexpr char source[] = R"(
        Texture2D<float4> InputColor : register(t2);
        struct Output { float4 color : SV_Target0; float mask : SV_Target1; };
        Output main(float4 position : SV_Position) {
            Output result;
            result.color = InputColor.Load(int3(int2(position.xy), 0));
            result.mask = 0.25;
            return result;
        }
    )";
    ComPtr<ID3DBlob> shader;
    checkHr(D3DCompile(source, sizeof(source) - 1, "FixtureTAA", nullptr, nullptr, "main", "ps_5_0",
                       D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, nullptr), "compile fixture");
    return shader;
}

ComPtr<ID3DBlob> compileWorldTransfer()
{
    constexpr char source[] = R"(
        Texture2D<float3> ResolvedScene : register(t0);
        float4 main(float4 position : SV_Position) : SV_Target0 {
            float3 color = ResolvedScene.Load(int3(int2(position.xy), 0)) * 0.4;
            if (position.x < 64) color = 0.10;
            if (position.x >= 128) color = position.x < 192 ? 0.50 : 0.85;
            return float4(color, 0.375);
        }
    )";
    ComPtr<ID3DBlob> shader;
    checkHr(D3DCompile(source, sizeof(source) - 1, "FixtureWorldTransfer", nullptr, nullptr, "main", "ps_5_0",
                       D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, nullptr), "compile world transfer fixture");
    return shader;
}

std::uint64_t fixtureHash(ID3DBlob* shader)
{
    // XXMI's FNV-1 mode is used only for the synthetic test shader.
    std::uint64_t hash = 0;
    const auto* bytes = static_cast<const std::uint8_t*>(shader->GetBufferPointer());
    for (std::size_t i = 0; i < shader->GetBufferSize(); ++i)
        hash = (hash * 0x100000001b3ull) ^ bytes[i];
    return hash;
}

float decodeSmallFloat(unsigned bits, unsigned fractionBits)
{
    const unsigned fractionMask = (1u << fractionBits) - 1u;
    const int exponent = static_cast<int>((bits >> fractionBits) & 31);
    check(exponent < 31, "encountered invalid floating-point color");
    const float mantissa = std::ldexp(static_cast<float>(bits & fractionMask), -static_cast<int>(fractionBits));
    return exponent == 0 ? std::ldexp(mantissa, -14) : std::ldexp(1.0f + mantissa, exponent - 15);
}

struct Fixture {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;

    ComPtr<IDXGISwapChain> swapChain;
    HWND window = nullptr;

    explicit Fixture(bool useXXMI, bool withSwapChain)
    {
        auto create = &D3D11CreateDevice;
        HMODULE module = nullptr;
        if (useXXMI) {
            const auto wrapper = fs::absolute("d3d11.dll");
            module = LoadLibraryExW(wrapper.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            check(module != nullptr, "load released XXMI DLL");
            create = reinterpret_cast<decltype(create)>(GetProcAddress(module, "D3D11CreateDevice"));
            check(create != nullptr, "find XXMI D3D11CreateDevice");
        }
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (withSwapChain) {
            const auto createWithSwapChain = reinterpret_cast<decltype(&D3D11CreateDeviceAndSwapChain)>(
                GetProcAddress(module, "D3D11CreateDeviceAndSwapChain"));
            check(createWithSwapChain != nullptr, "find XXMI swap-chain entry point");
            window = CreateWindowExW(0, L"STATIC", L"ZZMI fixture", WS_OVERLAPPEDWINDOW,
                                     0, 0, Width, Height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            check(window != nullptr, "create fixture window");
            DXGI_SWAP_CHAIN_DESC desc{};
            desc.BufferDesc.Width = Width;
            desc.BufferDesc.Height = Height;
            desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 1;
            desc.OutputWindow = window;
            desc.Windowed = TRUE;
            checkHr(createWithSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1,
                   D3D11_SDK_VERSION, &desc, &swapChain, &device, nullptr, &context), "create fixture swap chain");
        } else {
            checkHr(create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                           &device, nullptr, &context), "create WARP D3D11 device");
        }
    }

    ~Fixture()
    {
        swapChain.Reset();
        if (window)
            DestroyWindow(window);
    }

    ComPtr<ID3D11Texture2D> texture(DXGI_FORMAT format, UINT flags, const void* data = nullptr, UINT pitch = 0,
                                   UINT width = Width, UINT height = Height)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = flags;
        D3D11_SUBRESOURCE_DATA initial{data, pitch, 0};
        ComPtr<ID3D11Texture2D> result;
        checkHr(device->CreateTexture2D(&desc, data ? &initial : nullptr, &result), "create fixture texture");
        return result;
    }

    ComPtr<ID3D11ShaderResourceView> srv(ID3D11Texture2D* texture, DXGI_FORMAT format)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format = format;
        desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        desc.Texture2D.MipLevels = 1;
        ComPtr<ID3D11ShaderResourceView> result;
        checkHr(device->CreateShaderResourceView(texture, &desc, &result), "create fixture SRV");
        return result;
    }

    ComPtr<ID3D11RenderTargetView> rtv(ID3D11Texture2D* texture, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN)
    {
        D3D11_RENDER_TARGET_VIEW_DESC desc{};
        desc.Format = format;
        desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11RenderTargetView> result;
        checkHr(device->CreateRenderTargetView(texture, format == DXGI_FORMAT_UNKNOWN ? nullptr : &desc, &result),
                "create fixture RTV");
        return result;
    }

    std::vector<Pixel> readColor(ID3D11Texture2D* texture)
    {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        checkHr(device->CreateTexture2D(&desc, nullptr, &staging), "create staging texture");
        context->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE mapping{};
        checkHr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapping), "read rendered pixels");
        std::vector<Pixel> result(desc.Width * desc.Height);
        for (unsigned row = 0; row < desc.Height; ++row) {
            const auto* source = static_cast<const std::uint8_t*>(mapping.pData) + row * mapping.RowPitch;
            for (unsigned x = 0; x < desc.Width; ++x) {
                auto& pixel = result[row * desc.Width + x];
                if (desc.Format == DXGI_FORMAT_R11G11B10_FLOAT) {
                    const unsigned packed = reinterpret_cast<const std::uint32_t*>(source)[x];
                    pixel = {
                        decodeSmallFloat(packed, 6),
                        decodeSmallFloat(packed >> 11, 6),
                        decodeSmallFloat(packed >> 22, 5),
                        1.0f
                    };
                } else if (desc.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS) {
                    for (unsigned c = 0; c < 4; ++c)
                        pixel[c] = source[4 * x + c] / 255.0f;
                } else {
                    const auto* halfs = reinterpret_cast<const std::uint16_t*>(source) + x * 4;
                    for (unsigned c = 0; c < 4; ++c) {
                        const unsigned bits = halfs[c];
                        pixel[c] = (bits & 0x8000u ? -1.0f : 1.0f) * decodeSmallFloat(bits, 10);
                    }
                }
            }
        }
        context->Unmap(staging.Get(), 0);
        return result;
    }
};

void checkTraceThumbnail(Fixture& fixture)
{
    ComPtr<ID3D11ShaderResourceView> view;
    fixture.context->PSGetShaderResources(99, 1, &view);
    check(view != nullptr, "trace fixture has no thumbnail");

    ComPtr<ID3D11Resource> source;
    view->GetResource(&source);
    ComPtr<ID3D11Texture2D> thumbnail;
    checkHr(source.As(&thumbnail), "query trace texture");
    D3D11_TEXTURE2D_DESC desc{};
    thumbnail->GetDesc(&desc);
    check(desc.Width == 256 && desc.Height == 144 && desc.Format == DXGI_FORMAT_R32_FLOAT,
          "unexpected trace texture descriptor");

    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    checkHr(fixture.device->CreateTexture2D(&desc, nullptr, &staging), "create trace staging texture");
    fixture.context->CopyResource(staging.Get(), thumbnail.Get());
    D3D11_MAPPED_SUBRESOURCE mapping{};
    checkHr(fixture.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapping), "read trace texture");
    const auto* firstRow = static_cast<const float*>(mapping.pData);
    const auto* lowerRow = reinterpret_cast<const float*>(
        static_cast<const std::uint8_t*>(mapping.pData) + 83 * mapping.RowPitch);
    const bool depthMatches = firstRow[20] == 0.24f && firstRow[85] == 0.75f && lowerRow[20] == 0.0f;
    fixture.context->Unmap(staging.Get(), 0);
    check(depthMatches, "trace thumbnail did not preserve scene and clear depth");
}

struct DepthPixel {
    float depth;
    std::uint32_t stencil = 0;
};

std::vector<DepthPixel> testDepth()
{
    std::vector<DepthPixel> pixels(Width * Height);
    for (unsigned y = 0; y < Height; ++y) {
        for (unsigned x = 0; x < Width; ++x) {
            float depth = 0;
            if (y < 48) {
                depth = x < 84 ? 0.24f : x < 168 ? 0.75f : 0.30f + 0.0003f * x;
                if (x == 46)
                    depth = 0.41f;
            } else if (y < 96) {
                // Piecewise-linear cylinder from the DX12 fixture.
                const float across = (static_cast<float>(x) - 128.0f) / 39.0f;
                if (std::abs(across) < 1.0f) {
                    const float facet = across / 0.24f;
                    const float low = std::floor(facet) * 0.24f;
                    const float high = low + 0.24f;
                    const float a = std::sqrt(std::max(0.0f, 1.0f - low * low));
                    const float b = std::sqrt(std::max(0.0f, 1.0f - high * high));
                    depth = 0.235f + 0.024f * (a + (b - a) * (facet - std::floor(facet)));
                }
            } else {
                // Ray/sphere intersection, with the same perspective convention
                // as the DX12 analytic sphere fixture.
                const float rayX = (static_cast<float>(x) + 0.5f - Width * 0.5f) * 1.16f / Height;
                const float rayY = (static_cast<float>(y) + 0.5f - Height * 0.5f) * 1.16f / Height;
                const float rayScale = std::sqrt(rayX * rayX + rayY * rayY + 1.0f);
                const float projection = (2.0f + rayY * 0.58f) / rayScale;
                const float discriminant = projection * projection - (4.0f + 0.58f * 0.58f - 0.45f * 0.45f);
                if (discriminant >= 0.0f)
                    depth = 0.5f * rayScale / (projection - std::sqrt(discriminant));
            }
            pixels[y * Width + x].depth = depth;
        }
    }
    return pixels;
}

ComPtr<ID3D11ShaderResourceView> params(Fixture& fixture, const Pixel& value)
{
    std::array<Pixel, 250> data{};
    data[249] = value;
    D3D11_TEXTURE1D_DESC desc{};
    desc.Width = static_cast<UINT>(data.size());
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial{data.data(), 0, 0};
    ComPtr<ID3D11Texture1D> texture;
    checkHr(fixture.device->CreateTexture1D(&desc, &initial, &texture), "create IniParams texture");
    ComPtr<ID3D11ShaderResourceView> result;
    checkHr(fixture.device->CreateShaderResourceView(texture.Get(), nullptr, &result), "bind IniParams");
    return result;
}

void checkForm(const std::vector<Pixel>& image, const Pixel& sourceColor)
{
    const auto shade = [&](unsigned x, unsigned y) { return image[y * Width + x][1]; };
    for (unsigned x : {44, 45, 46, 47, 48, 82, 83, 84, 85, 86})
        check(shade(x, 24) == 1.0f, "flat layers or a thin line developed an outline");
    for (unsigned x = 180; x < 241; ++x)
        check(std::abs(shade(x, 24) - shade(180, 24)) < 0.003f, "tilted plane developed a gradient");
    check(shade(106, 73) > 1.03f && shade(150, 73) < 0.98f, "cylinder lacks directional volume");
    for (unsigned x = 104; x < 151; ++x)
        check(std::abs(shade(x, 73) - shade(x + 1, 73)) < 0.055f, "cylinder gradient is faceted");
    check(shade(111, 140) > shade(145, 140) + 0.07f, "sphere lacks horizontal direction");
    check(shade(128, 165) > shade(128, 126) + 0.07f, "sphere light has incorrect screen-Y direction");
    check(shade(20, 100) == 1.0f, "background was modified");
    const float blueTolerance = sourceColor[3] == PackedColor[3] ? 0.032f : 0.0f;
    for (const auto& pixel : image) {
        check(pixel[3] == sourceColor[3], "scene alpha changed");
        check(pixel[0] == pixel[1] * 0.5f && std::abs(pixel[2] - pixel[1] * 2.0f) <= blueTolerance,
              "HDR modulation changed channel ratios");
    }
}

void checkCloseupSmoothing(Fixture& fixture, ID3D11VertexShader* vs, ID3D11PixelShader* ps)
{
    constexpr unsigned width = 416, height = 1080;
    constexpr auto colorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    constexpr auto SRV = D3D11_BIND_SHADER_RESOURCE;
    constexpr auto RTV = D3D11_BIND_RENDER_TARGET;
    const auto depth = fixture.texture(DXGI_FORMAT_R32_FLOAT, SRV, nullptr, 0, width, height);
    const auto color = fixture.texture(colorFormat, SRV | RTV, nullptr, 0, width, height);
    const auto output = fixture.texture(colorFormat, RTV, nullptr, 0, width, height);
    const auto depthView = fixture.srv(depth.Get(), DXGI_FORMAT_R32_FLOAT);
    const auto colorView = fixture.srv(color.Get(), colorFormat);
    const auto colorTarget = fixture.rtv(color.Get());
    const auto outputTarget = fixture.rtv(output.Get());
    const auto settings = params(fixture, {1, 1, 1, 0});

    auto* ctx = fixture.context.Get();
    ctx->ClearRenderTargetView(colorTarget.Get(), Color.data());
    ID3D11ShaderResourceView* inputs[] = {depthView.Get(), nullptr, colorView.Get()};
    ctx->PSSetShaderResources(0, 3, inputs);
    auto* settingsView = settings.Get();
    ctx->PSSetShaderResources(120, 1, &settingsView);
    auto* target = outputTarget.Get();
    ctx->OMSetRenderTargets(1, &target, nullptr);
    ctx->VSSetShader(vs, nullptr, 0);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D11_VIEWPORT viewport{0, 0, width, height, 0, 1};
    ctx->RSSetViewports(1, &viewport);

    // A coarse cylinder with 29-pixel-wide faces on a close-up, 1080p frame.
    // Render the analytic surface as a reference for the gradient across the faceted one.
    std::vector<float> depthData(width * height);
    const auto cylinder = [](float u) {
        return 0.30f + 0.038f * std::sqrt(std::max(0.0f, 1.0f - u * u));
    };
    const auto render = [&](bool faceted) {
        for (unsigned x = 0; x < width; ++x) {
            const float across = (static_cast<float>(x) - 208) / 145;
            float curved = 0.46f;
            if (std::abs(across) < 1.0f) {
                const float segment = std::floor(across * 5) * 0.2f;
                const float a = cylinder(segment);
                curved = faceted ? a + (cylinder(segment + 0.2f) - a) * (across - segment) * 5
                                 : cylinder(across);
            }
            const float flat = x == 46 ? 0.61f : x < 84 ? 0.28f : 0.47f;
            const float crease = 0.4f - 0.0025f * std::min(120.0f, std::abs(static_cast<float>(x) - 208));
            for (unsigned y = 0; y < height; ++y)
                depthData[y * width + x] = y < 360 ? flat : y < 720 ? curved : crease;
        }
        ctx->UpdateSubresource(depth.Get(), 0, nullptr, depthData.data(), width * sizeof(float), 0);
        ctx->Draw(3, 0);
        return fixture.readColor(output.Get());
    };

    const auto reference = render(false);
    const auto facets = render(true);
    const auto shade = [&](unsigned x, unsigned y) { return facets[y * width + x][1]; };
    float squaredError = 0, maxStep = 0;
    for (unsigned x = 110; x < 310; ++x) {
        const float error = shade(x, 540) - reference[540 * width + x][1];
        squaredError += error * error;
        maxStep = std::max(maxStep, std::abs(shade(x + 1, 540) - shade(x, 540)));
    }
    const float rmse = std::sqrt(squaredError / 200);
    std::cout << "Close-up cylinder gradient RMSE " << rmse << ", largest pixel step " << maxStep << ".\n";
    check(rmse < 0.005f && maxStep < 0.006f, "close-up cylinder still shows large faceting steps");
    check(shade(110, 540) - shade(310, 540) > 0.26f, "smoothing erased the directional gradient");
    for (unsigned x : {44, 45, 46, 47, 48, 81, 82, 83, 84, 85, 86, 87})
        check(shade(x, 200) == 1.0f, "wide smoothing outlined a flat depth break or thin foreground detail");
    check(shade(62, 540) == 1.0f && shade(354, 540) == 1.0f, "wide smoothing bled into the background");
    check(shade(207, 900) - shade(209, 900) > 0.30f, "wide smoothing blurred a sharp crease");
}

void checkMenu(Fixture& fixture, ID3D11Texture2D* output)
{
    std::vector<Pixel> frame;
    const auto draw = [&] {
        fixture.context->Draw(3, 0);
        frame = fixture.readColor(output);
    };
    const auto at = [&](unsigned x, unsigned y, unsigned left = 24, unsigned top = 136) {
        return frame[((top + y) * Height / 640) * Width + (left + x) * Width / 512];
    };
    const auto accent = [&](unsigned x, unsigned y, unsigned left = 24, unsigned top = 136) {
        const Pixel p = at(x, y, left, top);
        return p[1] > 0.62f && p[1] - p[0] > 0.25f && p[2] < 0.9f;
    };

    draw();
    check(at(19, 19) == Color, "pointer input reopened the closed menu");
    draw();
    check(at(150, 180)[1] < 0.4f && accent(275, 105), "shortcut did not open the effect list");
    check(at(19, 19)[3] == Color[3], "menu draw changed scene alpha");
    draw();
    check(accent(135, 181) && !accent(235, 181), "Form Shading settings did not expand");
    draw();
    draw();
    check(accent(275, 181), "intensity could not be adjusted");
    draw();
    draw();
    check(!accent(275, 105) && at(150, 265)[1] < 0.4f, "form toggle did not turn off");
    draw();
    draw();
    check(accent(275, 105) && !accent(234, 181), "reenabling expanded an effect");
    draw();
    draw();
    check(accent(275, 181), "reenabling discarded intensity");
    draw();
    draw();
    check(accent(135, 181) && !accent(235, 181), "individual reset did not restore intensity");
    draw();
    draw();
    check(accent(275, 309), "Exposure enable did not work");
    draw();
    draw();
    check(accent(135, 351) && !accent(235, 351) && accent(135, 181), "two groups could not stay open");
    draw();
    draw();
    check(accent(319, 446) && at(150, 464)[1] < 0.4f, "scrollbar did not scroll within the panel");
    draw();
    draw();
    check(!accent(151, 65), "global bypass did not switch off");
    draw();
    draw();
    check(accent(151, 65) && accent(275, 105) && !accent(275, 139), "reset all did not restore defaults");
    draw();
    draw();
    draw();
    check(at(10, 60) == Color && accent(275, 105, 78, 162), "drag did not move the title and effects");
    for (unsigned step = 0; step < 8; ++step)
        draw();
    check(at(19, 19, 78, 162) == Color, "shortcut did not close the entire menu");
    checkHr(fixture.swapChain->Present(0, 0), "present and save menu settings");
    std::cout << "XXMI WARP menu passed shortcut, toggles, multiple groups, sliders, reset, scroll, and drag.\n";
}

void checkWorldColor(Fixture& fixture, ID3D11VertexShader* vs, ID3D11PixelShader* hud, bool srgb, bool persisted)
{
    const auto code = compileWorldTransfer();
    ComPtr<ID3D11PixelShader> transfer;
    checkHr(fixture.device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &transfer),
            "create world transfer PS");
    const auto output = fixture.texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D11_BIND_RENDER_TARGET);
    const auto target = fixture.rtv(output.Get(),
        srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto depth = fixture.texture(DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
    ComPtr<ID3D11DepthStencilView> depthView;
    checkHr(fixture.device->CreateDepthStencilView(depth.Get(), nullptr, &depthView), "create transfer depth");
    const auto scene = fixture.texture(DXGI_FORMAT_R11G11B10_FLOAT,
        D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    const auto sceneView = fixture.srv(scene.Get(), DXGI_FORMAT_R11G11B10_FLOAT);
    const auto sceneTarget = fixture.rtv(scene.Get());
    const std::uint16_t indices[] = {0, 1, 2, 2, 2, 2};
    D3D11_BUFFER_DESC indexDesc{};
    indexDesc.ByteWidth = sizeof(indices);
    indexDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA indexData{indices, 0, 0};
    ComPtr<ID3D11Buffer> ib;
    checkHr(fixture.device->CreateBuffer(&indexDesc, &indexData, &ib), "create transfer index buffer");

    auto* context = fixture.context.Get();
    context->ClearRenderTargetView(sceneTarget.Get(), PackedColor.data());
    context->ClearRenderTargetView(target.Get(), Pixel{0, 0, 0, 1}.data());
    auto* rtv = target.Get();
    auto* srv = sceneView.Get();
    context->OMSetRenderTargets(1, &rtv, depthView.Get());
    context->PSSetShaderResources(0, 1, &srv);
    context->PSSetShaderResources(2, 1, &srv);
    context->PSSetShaderResources(119, 1, &srv);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader(vs, nullptr, 0);
    const D3D11_VIEWPORT viewport{8, 8, Width - 16, Height - 16, 0, 1};
    const auto drawWorld = [&] {
        context->ClearDepthStencilView(depthView.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        context->PSSetShader(transfer.Get(), nullptr, 0);
        context->RSSetViewports(1, &viewport);
        context->DrawIndexed(6, 0, 0);

        ComPtr<ID3D11ShaderResourceView> slot;
        ComPtr<ID3D11RenderTargetView> restoredTarget;
        ComPtr<ID3D11DepthStencilView> restoredDepth;
        D3D11_VIEWPORT restoredViewport{};
        UINT count = 1;
        context->PSGetShaderResources(119, 1, &slot);
        context->OMGetRenderTargets(1, &restoredTarget, &restoredDepth);
        context->RSGetViewports(&count, &restoredViewport);
        check(slot.Get() == srv && restoredTarget.Get() == rtv && restoredDepth.Get() == depthView.Get() &&
              count == 1 && restoredViewport.TopLeftX == 8 && restoredViewport.Width == Width - 16,
              "world grade did not restore native bindings");
        return fixture.readColor(output.Get());
    };
    const auto drawHud = [&] {
        context->ClearDepthStencilView(depthView.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        context->PSSetShader(hud, nullptr, 0);
        const D3D11_VIEWPORT hudViewport{8, 8, 16, 16, 0, 1};
        context->RSSetViewports(1, &hudViewport);
        context->Draw(3, 0);
    };
    const auto close = [](float a, float b) { return std::abs(a - b) <= 1.1f / 255; };
    const unsigned shadow = 40 * Width + 32;
    const unsigned chroma = 40 * Width + 100;
    const unsigned middle = 40 * Width + 160;
    const unsigned highlight = 40 * Width + 210;
    const auto neutral = drawWorld();
    check(neutral[chroma][2] > neutral[chroma][1] && neutral[chroma][1] > neutral[chroma][0] &&
          close(neutral[chroma][3], 0.375f), "native color fixture is incorrect");

    if (persisted) {
        const float reference = 1.055f * std::pow(0.20f, 1.0f / 2.4f) - 0.055f;
        check(close(neutral[shadow][0], reference), "persistent exposure value or toggle was not restored");
        std::cout << "XXMI restored persisted effect enable and EV.\n";
        return;
    }

    drawHud();
    const auto grayscale = drawWorld();
    const auto& base = neutral[chroma];
    const float luma = base[0] * 0.2126f + base[1] * 0.7152f + base[2] * 0.0722f;
    for (unsigned c = 0; c < 3; ++c)
        check(close(grayscale[chroma][c], luma), "zero saturation failed to produce display-space luminance");
    check(grayscale[highlight] == neutral[highlight] && grayscale[chroma][3] == base[3],
          "saturation changed a gray or alpha");
    check(drawWorld() == neutral, "world grade ran twice in one frame");

    drawHud();
    const auto contrast = drawWorld();
    for (unsigned p : {shadow, middle, highlight}) {
        const float x = neutral[p][0];
        const float expected = x * x / (x * x + (1 - x) * (1 - x));
        check(close(contrast[p][0], expected), "contrast curve or sRGB conversion is incorrect");
    }
    check(contrast[shadow][0] < neutral[shadow][0] && contrast[highlight][0] > neutral[highlight][0] &&
          contrast[0] == neutral[0] && contrast[chroma][3] == base[3],
          "contrast changed alpha or pixels outside the native viewport");
    drawHud();
    const auto composited = fixture.readColor(output.Get());
    check(composited[16 * Width + 16][1] == 1 && composited[16 * Width + 16][2] == 1 &&
          composited[chroma] == contrast[chroma], "HUD was color graded or world grade did not persist behind it");
    const auto combined = drawWorld();
    for (unsigned c = 0; c < 3; ++c) {
        const float expected = 0.25f + 0.5f * std::clamp(2 * base[c] - luma, 0.0f, 1.0f);
        check(close(combined[chroma][c], expected), "saturation and contrast did not combine");
    }
    drawHud();
    check(drawWorld() == neutral, "Shading View was color graded");
    drawHud();
    check(drawWorld() == neutral, "global disable left grading active");
    drawHud();
    check(drawWorld() == neutral, "disabled effects used their retained values");
    drawHud();
    check(drawWorld()[shadow][0] > neutral[shadow][0] + 0.04f, "positive EV did not lift the scene");
    drawHud();
    check(drawWorld()[middle][0] > neutral[middle][0] + 0.09f, "gamma did not lift midtones");
    drawHud();
    const auto vibrant = drawWorld();
    check(vibrant[chroma][2] - vibrant[chroma][0] > base[2] - base[0] &&
          vibrant[middle] == neutral[middle], "vibrance failed to boost chroma or preserve gray");
    drawHud();
    const auto balance = drawWorld();
    check(balance[middle][0] > neutral[middle][0] && balance[middle][1] > neutral[middle][1] &&
          balance[middle][2] < neutral[middle][2], "warmth and tint did not adjust channel balance");
    drawHud();
    const auto ranges = drawWorld();
    check(ranges[shadow][0] > neutral[shadow][0] && ranges[highlight][0] < neutral[highlight][0],
          "highlights and shadows did not adjust opposite luma ranges");
    drawHud();
    const auto curves = drawWorld();
    for (unsigned p : {shadow, middle, highlight}) {
        const float level = std::clamp((neutral[p][0] - 0.15f) / 0.75f, 0.0f, 1.0f);
        const float gain = std::exp2(0.8f);
        check(close(curves[p][0], gain * level / (1 + (gain - 1) * level)),
              "levels and midtone transfer did not respond");
    }
    drawHud();
    const auto sharpened = drawWorld();
    const unsigned edge = 40 * Width + 63;
    check(sharpened[edge][0] < neutral[edge][0] && sharpened[middle] == neutral[middle] &&
          sharpened[40 * Width + 8] == neutral[40 * Width + 8] && sharpened[edge][3] == neutral[edge][3],
          "CAS did not sharpen the edge or preserve flat areas, viewport boundary and alpha");
    std::cout << "XXMI WARP color passed all effects, bypass, HUD, alpha and Shading View ("
              << (srgb ? "sRGB" : "UNORM") << ").\n";
}

int main(int argc, char** argv) try
{
    const auto taa = compileFixture();
    const std::string mode = argc > 2 ? argv[2] : "native";
    if (mode == "hash" || mode == "color-hash") {
        const auto shader = mode == "color-hash" ? compileWorldTransfer() : taa;
        std::cout << std::hex << std::setw(16) << std::setfill('0') << fixtureHash(shader.Get()) << '\n';
        return 0;
    }
    const bool native = mode == "native" || mode == "smoothing";
    Fixture fixture(!native, mode == "menu");
    const auto vsCode = compileFile(fs::path(argv[1]) / "FullscreenVS.hlsl", "vs_5_0");
    const auto psCode = native
        ? compileFile(fs::path(argv[1]) / "FormShading.hlsl", "ps_5_0") : taa;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    checkHr(fixture.device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs),
            "create fullscreen VS");
    checkHr(fixture.device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps),
            "create PS");
    if (mode == "smoothing") {
        checkCloseupSmoothing(fixture, vs.Get(), ps.Get());
        return 0;
    }
    if (mode == "color-unorm" || mode == "color-srgb" || mode == "color-persisted") {
        checkWorldColor(fixture, vs.Get(), ps.Get(), mode != "color-unorm", mode == "color-persisted");
        return 0;
    }

    const auto depthData = testDepth();
    constexpr auto SRV = D3D11_BIND_SHADER_RESOURCE;
    constexpr auto RTV = D3D11_BIND_RENDER_TARGET;
    const auto depth = fixture.texture(DXGI_FORMAT_R32G8X24_TYPELESS, SRV | D3D11_BIND_DEPTH_STENCIL,
                                       depthData.data(), Width * sizeof(DepthPixel));
    const auto motion = fixture.texture(DXGI_FORMAT_R10G10B10A2_UNORM, SRV);
    const bool usePackedColor = mode != "native" && mode != "legacy-color" && mode != "menu";
    const auto colorFormat = usePackedColor ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
    const auto& sourceColor = usePackedColor ? PackedColor : Color;
    const auto color = fixture.texture(colorFormat, SRV | RTV);
    const auto history = fixture.texture(colorFormat, SRV);
    const auto maskInput = fixture.texture(DXGI_FORMAT_R8_UNORM, SRV);
    const auto output = fixture.texture(colorFormat, RTV);
    const auto maskOutput = fixture.texture(DXGI_FORMAT_R8_UNORM, RTV);
    const auto depthView = fixture.srv(depth.Get(), DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS);
    const auto motionView = fixture.srv(motion.Get(), DXGI_FORMAT_R10G10B10A2_UNORM);
    const auto colorView = fixture.srv(color.Get(), colorFormat);
    const auto historyView = fixture.srv(history.Get(), colorFormat);
    const auto maskView = fixture.srv(maskInput.Get(), DXGI_FORMAT_R8_UNORM);
    const auto colorRT = fixture.rtv(color.Get());
    const auto outRT = fixture.rtv(output.Get());
    const auto maskRT = fixture.rtv(maskOutput.Get());

    auto* context = fixture.context.Get();
    context->ClearRenderTargetView(colorRT.Get(), sourceColor.data());
    ID3D11ShaderResourceView* inputs[] = {
        depthView.Get(), motionView.Get(), colorView.Get(), historyView.Get(), maskView.Get()
    };
    ID3D11RenderTargetView* outputs[] = {outRT.Get(), maskRT.Get()};
    context->PSSetShaderResources(0, 5, inputs);
    if (mode == "trace") {
        auto* sentinel = colorView.Get();
        context->PSSetShaderResources(98, 1, &sentinel);
    }
    context->OMSetRenderTargets(mode == "native" ? 1 : 2, outputs, nullptr);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->PSSetShader(ps.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_VIEWPORT viewport{0, 0, Width, Height, 0, 1};
    context->RSSetViewports(1, &viewport);

    const auto drawNative = [&](const Pixel& settings) {
        const auto parameters = params(fixture, settings);
        auto* view = parameters.Get();
        context->PSSetShaderResources(120, 1, &view);
        context->Draw(3, 0);
        return fixture.readColor(output.Get());
    };

    if (mode == "menu") {
        checkMenu(fixture, output.Get());
        return 0;
    }

    if (mode == "native") {
        const auto shaded = drawNative({1, 1, 1, 0});
        checkForm(shaded, sourceColor);
        const auto preview = drawNative({1, 1, 1, 1});
        const auto neutral = drawNative({0, 1, 1, 0});
        const auto grazing = drawNative({1, 0, 1, 0});
        for (std::size_t i = 0; i < shaded.size(); ++i) {
            check(neutral[i] == Color, "zero strength altered input");
            const float expected = depthData[i].depth > 0.0001f
                ? std::clamp((shaded[i][1] - 0.22f) / 1.04f, 0.0f, 1.0f) : 0.0f;
            check(std::abs(preview[i][0] - expected) < 0.0013f, "Shading View diverged from gameplay");
            check(preview[i][0] == preview[i][1] && preview[i][1] == preview[i][2] &&
                  preview[i][3] == Color[3], "Shading View changed alpha or is not grayscale");
        }
        check(grazing[140 * Width + 128][1] > grazing[140 * Width + 153][1] + 0.005f,
              "grazing alone does not darken the sphere edge");
        std::cout << "WARP passed flat layers, thin silhouettes, tilted plane, cylinder, sphere, HDR, alpha and Shading View.\n";
    } else {
        if (mode == "missing-depth") {
            ID3D11ShaderResourceView* absentDepth = nullptr;
            context->PSSetShaderResources(0, 1, &absentDepth);
        }
        context->Draw(3, 0);
        const auto rendered = fixture.readColor(output.Get());
        if (mode == "xxmi")
            checkForm(rendered, sourceColor);
        else if (mode == "preview") {
            check(rendered[140 * Width + 111][0] > rendered[140 * Width + 145][0] + 0.06f,
                  "XXMI Shading View did not light sphere");
            check(rendered[100 * Width + 20] == Pixel{0, 0, 0, sourceColor[3]}, "XXMI Shading View background");
            for (const auto& pixel : rendered)
                check(pixel[0] == pixel[1] && std::abs(pixel[1] - pixel[2]) <= 0.016f &&
                      pixel[3] == sourceColor[3], "XXMI Shading View RGBA");
        } else {
            for (const auto& pixel : rendered)
                check(pixel == sourceColor, "unrecognized or disabled draw modified color");
        }
        if (mode == "trace") {
            checkTraceThumbnail(fixture);
            ComPtr<ID3D11ShaderResourceView> sentinel;
            context->PSGetShaderResources(98, 1, &sentinel);
            check(sentinel.Get() == colorView.Get(), "trace did not restore its scratch slot");
        }
        ComPtr<ID3D11ShaderResourceView> restored;
        context->PSGetShaderResources(2, 1, &restored);
        check(restored.Get() == colorView.Get(), "TAA input SRV was not restored");
        std::array<ID3D11RenderTargetView*, 2> restoredTargets{};
        context->OMGetRenderTargets(2, restoredTargets.data(), nullptr);
        check(restoredTargets[0] == outRT.Get() && restoredTargets[1] == maskRT.Get(), "native MRTs were not restored");
        for (auto* target : restoredTargets)
            target->Release();
        for (const auto& pixel : fixture.readColor(color.Get()))
            check(pixel == sourceColor, "original scene color was modified");
        context->Draw(3, 0);
        for (const auto& pixel : fixture.readColor(output.Get()))
            check(pixel == sourceColor, "applied more than once in one frame");
        std::cout << "XXMI WARP integration passed (" << mode << ").\n";
    }
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}

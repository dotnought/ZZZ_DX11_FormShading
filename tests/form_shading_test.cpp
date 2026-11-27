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

    explicit Fixture(bool useXXMI)
    {
        auto create = &D3D11CreateDevice;
        if (useXXMI) {
            const auto wrapper = fs::absolute("d3d11.dll");
            const HMODULE module = LoadLibraryExW(wrapper.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            check(module != nullptr, "load released XXMI DLL");
            create = reinterpret_cast<decltype(create)>(GetProcAddress(module, "D3D11CreateDevice"));
            check(create != nullptr, "find XXMI D3D11CreateDevice");
        }
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        checkHr(create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                       &device, nullptr, &context), "create WARP D3D11 device");
    }

    ComPtr<ID3D11Texture2D> texture(DXGI_FORMAT format, UINT flags, const void* data = nullptr, UINT pitch = 0)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = Width;
        desc.Height = Height;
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

    ComPtr<ID3D11RenderTargetView> rtv(ID3D11Texture2D* texture)
    {
        ComPtr<ID3D11RenderTargetView> result;
        checkHr(device->CreateRenderTargetView(texture, nullptr, &result), "create fixture RTV");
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
        std::vector<Pixel> result(Width * Height);
        for (unsigned row = 0; row < Height; ++row) {
            const auto* source = static_cast<const std::uint8_t*>(mapping.pData) + row * mapping.RowPitch;
            for (unsigned x = 0; x < Width; ++x) {
                auto& pixel = result[row * Width + x];
                if (desc.Format == DXGI_FORMAT_R11G11B10_FLOAT) {
                    const unsigned packed = reinterpret_cast<const std::uint32_t*>(source)[x];
                    pixel = {
                        decodeSmallFloat(packed, 6),
                        decodeSmallFloat(packed >> 11, 6),
                        decodeSmallFloat(packed >> 22, 5),
                        1.0f
                    };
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

template<class Draw>
void checkBackgroundContrast(Fixture& fixture, const Draw& draw)
{
    constexpr unsigned left = 93;
    constexpr unsigned right = 163;
    constexpr unsigned middle = Height / 2;
    constexpr unsigned darkPixel = middle * Width + left;
    constexpr unsigned litPixel = middle * Width + right;
    const auto planeDepth = [&](float center) {
        std::vector<DepthPixel> data(Width * Height);
        for (unsigned y = middle - 20; y <= middle + 20; ++y) {
            for (int offset = -20; offset <= 20; ++offset) {
                const int diagonal = static_cast<int>(y) - static_cast<int>(middle) - offset;
                data[y * Width + left + offset].depth = center * (1.0f + 0.020f * diagonal);
                data[y * Width + right + offset].depth = center * (1.0f - 0.007f * diagonal);
            }
        }
        return data;
    };
    const auto bindDepth = [&](float center) {
        const auto data = planeDepth(center);
        const auto surface = fixture.texture(DXGI_FORMAT_R32G8X24_TYPELESS,
            D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, data.data(), Width * sizeof(DepthPixel));
        const auto view = fixture.srv(surface.Get(), DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS);
        auto* binding = view.Get();
        fixture.context->PSSetShaderResources(0, 1, &binding);
    };

    bindDepth(0.0085f);
    const auto nearDefault = draw({1, 1, 1, 0});
    const auto nearStrong = draw({2, 1, 1, 0});
    for (unsigned pixel : {darkPixel, litPixel}) {
        const float expected = std::max(0.0f, 2.0f * nearDefault[pixel][1] - 1.0f);
        check(std::abs(nearStrong[pixel][1] - expected) < 0.002f,
              "background contrast changed the near surface at full intensity");
    }
    check(nearStrong[darkPixel][1] < 0.22f && nearStrong[litPixel][1] > 1.24f,
          "the contrast fixture does not exercise the strong shading range");

    bindDepth(0.0035f);
    const auto farDefault = draw({1, 1, 1, 0});
    const auto farStrong = draw({2, 1, 1, 0});
    const auto preview = draw({2, 1, 1, 1});
    check(farStrong[darkPixel][1] > 0.46f && farStrong[darkPixel][1] < 0.62f,
          "strong shading crushed a background plane");
    check(farStrong[litPixel][1] > 1.12f && farStrong[litPixel][1] < 1.25f &&
          farStrong[litPixel][1] < nearStrong[litPixel][1],
          "strong shading clipped a background highlight");
    for (unsigned pixel : {darkPixel, litPixel}) {
        check(std::abs(farDefault[pixel][1] - nearDefault[pixel][1]) < 0.002f,
              "background rolloff changed default intensity");
        const float expected = (farStrong[pixel][1] - 0.22f) / 1.04f;
        check(std::abs(preview[pixel][1] - expected) < 0.0013f,
              "background rolloff differs between gameplay and Shading View");
    }
    check(preview[0][1] == 0.0f, "background rolloff changed the sky clear value");

    bindDepth(0.00615f);
    const auto transition = draw({2, 1, 1, 0});
    check(nearStrong[darkPixel][1] < transition[darkPixel][1] &&
          transition[darkPixel][1] < farStrong[darkPixel][1],
          "background rolloff did not fade with depth");
    std::cout << "WARP passed background shadow and highlight rolloff, near contrast, depth fade and preview.\n";
}

void checkMenu(Fixture& fixture, ID3D11Texture2D* output)
{
    std::vector<Pixel> frame;
    const auto draw = [&] {
        fixture.context->Draw(3, 0);
        frame = fixture.readColor(output);
    };
    const auto at = [&](unsigned x, unsigned y) {
        return frame[((136 + y) * Height / 540) * Width + (24 + x) * Width / 512];
    };
    const auto accent = [&](unsigned x, unsigned y) {
        const Pixel p = at(x, y);
        return p[1] > 0.62f && p[1] - p[0] > 0.25f && p[2] < 0.9f;
    };

    draw();
    check(accent(19, 19) && at(150, 180) == Color, "collapsed launcher was not drawn");
    draw();
    draw();
    check(at(150, 180)[1] < 0.4f, "clicking the launcher did not open the menu");
    check(accent(280, 69) && !accent(280, 109), "switch defaults are incorrect");
    draw();
    check(accent(280, 69), "a held click toggled another control");
    draw();
    draw();
    check(!accent(280, 69), "form shading switch did not turn off");
    draw();
    draw();
    check(accent(280, 69) && accent(280, 109), "Shading View did not enable both switches");
    draw();
    draw();
    check(!accent(220, 166), "intensity slider did not reach zero");
    draw();
    check(accent(220, 166) && !accent(300, 166), "intensity slider did not follow the pointer");
    draw();
    check(accent(309, 166), "intensity slider did not clamp at the end");
    draw();
    draw();
    check(!accent(120, 214), "directional slider did not respond");
    draw();
    draw();
    check(accent(220, 262), "grazing slider did not respond");
    draw();
    draw();
    for (unsigned y : {166u, 214u, 262u})
        check(accent(140, y) && !accent(220, y), "reset did not restore slider defaults");
    draw();
    draw();
    check(at(150, 180) == Color && accent(19, 19), "close did not return to the launcher");
    check(at(19, 19)[3] == Color[3], "menu draw changed scene alpha");
    std::cout << "XXMI WARP menu passed clicks, live drags, clamping, reset and close.\n";
}

int main(int argc, char** argv) try
{
    const auto taa = compileFixture();
    const std::string mode = argc > 2 ? argv[2] : "native";
    if (mode == "hash") {
        std::cout << std::hex << std::setw(16) << std::setfill('0') << fixtureHash(taa.Get()) << '\n';
        return 0;
    }
    Fixture fixture(mode != "native");
    const auto vsCode = compileFile(fs::path(argv[1]) / "FullscreenVS.hlsl", "vs_5_0");
    const auto psCode = mode == "native"
        ? compileFile(fs::path(argv[1]) / "FormShading.hlsl", "ps_5_0") : taa;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    checkHr(fixture.device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs),
            "create fullscreen VS");
    checkHr(fixture.device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps),
            "create PS");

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
        checkBackgroundContrast(fixture, drawNative);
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

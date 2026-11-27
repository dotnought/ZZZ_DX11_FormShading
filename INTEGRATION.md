# Rendering integration

## DX12 reference

The in-game review of `eb13de4` found that the silhouette artifacts were almost gone and the form shading was subtle. The later second-depth-difference experiment `78fa371` produced unintended dark strips. Revert `06433e8` restored the exact `eb13de4` tree. The final reference `3bf812a` changed the grazing coefficient from 0.09 to 0.125. That change was verified with D3D12 WARP and offline checks. The thread contains no separate gameplay confirmation of the coefficient change. [DX12 reference shader](https://github.com/dotnought/ZZZ_DX12_AO/blob/3bf812a050b343539d499d8d2b2699760724cb8c/shaders/character_ao.hlsl)

The port preserves the shared local slopes, eight depth-connected diagonal rings, perspective normal reconstruction, directional subtraction for head-on flats, and squared grazing factor. The live DX11 TAA depth stores the scene bottom-up, matching the DX12 reference. The original key direction and slope tie break apply in both paths. The thin-feature guard and the connectivity checks across each intervening pixel preserve the original silhouette handling. Contact AO had a separate visibility factor, so its disk gathers, weights and multiplication were removed. Shading View shows the form factor with the reference display mapping and a black clear-depth background.

## Background contrast

At high settings, the depth-only lighting can drive a plane facing away
from the key below the Shading View black point, or push a plane facing the
key to its white point. The captured staircase scene reproduces the dark
wall in a depth replay. A soft knee compresses the two tails of the shading
factor, with a smooth weight based on reversed device depth and effective
intensity. Close surfaces and default settings retain the original factor.
The same compressed factor feeds gameplay and Shading View.

## Evidence and placement

The uploaded DX11 frame from November 27, 2026 identifies draw 1534 as the
world TAA resolve. It draws one fullscreen triangle with PS
`7eabecd5696f8d79` and VS `c85e3fc3d2f75d34`. Its bindings are:

| Slot | Role | DXGI view format |
| --- | --- | --- |
| `ps-t0` | Full scene depth, including the character | `R32_FLOAT_X8X24_TYPELESS` |
| `ps-t1` | Motion data | `R10G10B10A2_UNORM` |
| `ps-t2` | Current scene RGB | `R11G11B10_FLOAT` |
| `ps-t3` | History RGB | `R11G11B10_FLOAT` |
| `ps-t4` | History mask | `R8_UNORM` |
| `o0` | Resolved RGB | `R11G11B10_FLOAT` |
| `o1` | Resolved mask | `R8_UNORM` |

The captured inputs and outputs are 3432×1440 at a 3440×1440 display
resolution. Earlier depth thumbnails from the same `ps-t0` resource show
the character, NPCs, stairs, and sky clear value. Draw 1535 samples the TAA
output into the presentation target, then UI draws start at 1536. Its
separate depth attachment is cleared to zero, which rules it out as the
scene-depth source. The initial preview's hash `0d52bbfbfc1ffcd6` was absent
from the frame, and its old RGBA16 format checks would also reject the new
draw. [Older Sharper TAA implementation and discussion](https://gamebanana.com/mods/638927) · [Late transfer discussion](https://gamebanana.com/mods/579753)

The mod attaches to the exact TAA hash, checks the DXGI view formats and compatible render dimensions, and runs once per frame. It uses XXMI's `copy_desc` to size a private packed-HDR texture and one full-scene draw to write scaled RGB. The captured format has no alpha channel. The game consumes that texture for its TAA draw. The mod restores its original current-frame SRV immediately afterward. Rendering adds no depth conversion or full-resource copies. The private HDR target costs one scene-sized texture and one color load per output pixel. This avoids changing a source resource the game may reuse, and lets the stock TAA accumulate the shaded current input naturally. Shading View uses the same path and remains subject to subsequent game processing. [XXMI v1.3.3 command-list source](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/v1.3.3/DirectX11/CommandList.cpp) · [D3D11 resource binding behavior](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-omsetrendertargets)

XXMI saves and restores the overridden shader stages, blend, rasterizer, depth-stencil, topology, viewports and output bindings for a `CustomShader`. The mod restores the shared IniParams row and the sole redirected PS input explicitly. It reads the existing depth SRV and does not bind a copy of the game's depth target. The official ZZMI configuration loads INI mods recursively. [ZZMI configuration](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/d3dx.ini) · [3DMigoto resource copying](https://github.com/bo3b/3Dmigoto/wiki/Resource-Copying) · [3DMigoto custom shaders](https://github.com/bo3b/3Dmigoto/wiki/Injecting-custom-shaders)

The mod submits the original TAA draw with a temporary shaded input while the game owns its history, mask and transfer. Performing the pass at scene resolution also keeps it independent of the display width and UI render targets. The Windows fixture reproduces the live packed-HDR formats and exercises one draw, grayscale preview, disabled mode, missing depth, the old color format, and an unmatched shader.

## Optional diagnostics

The opt-in trace in `diagnostic/` records the native draw sequence,
fullscreen and compute views, and small samples of matching depth inputs.
It can be loaded with F10 and run with the configured ZZMI F8 Frame Analysis key.
The diagnostic folder is packaged separately. [ZZMI frame-analysis options](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/d3dx.ini#L200)

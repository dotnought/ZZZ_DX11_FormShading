# Rendering integration

## DX12 reference

The in-game review of `eb13de4` found that the silhouette artifacts were almost gone and the form shading was subtle. The later second-depth-difference experiment `78fa371` produced unintended dark strips. Revert `06433e8` restored the exact `eb13de4` tree. The final reference `3bf812a` changed the grazing coefficient from 0.09 to 0.125. That change was verified with D3D12 WARP and offline checks. The thread contains no separate gameplay confirmation of the coefficient change. [DX12 reference shader](https://github.com/dotnought/ZZZ_DX12_AO/blob/3bf812a050b343539d499d8d2b2699760724cb8c/shaders/character_ao.hlsl)

The port preserves the shared local slopes, eight depth-connected diagonal rings, perspective normal reconstruction, directional subtraction for head-on flats, and squared grazing factor. The DX11 key has the opposite screen-Y sign because D3D11 texture rows increase downward. The thin-feature guard and the connectivity checks across each intervening pixel preserve the original silhouette handling. Contact AO had a separate visibility factor, so its disk gathers, weights and multiplication were removed. Shading View shows the form factor with the reference display mapping and a black clear-depth background.

## Evidence and placement

Sharper TAA 0.4.0 contains the game's original TAA pixel shader disassembly and documents its current-frame inputs. Its ZZMI override uses hash `0d52bbfbfc1ffcd6` with scene depth on `ps-t0`, motion on `ps-t1`, current HDR color on `ps-t2`, history HDR color on `ps-t3`, and a history mask on `ps-t4`. The original takes integer-coordinate depth samples and outputs color and mask to two targets. The package documents that this pass is inactive in SMAA and No AA. Current ZZMI's TTLib game hooks independently describe the reversed-depth convention and separate world/UI boundaries. The published TAA shader and current library source do not verify that this hash and resource contract still match the user's game build. [Sharper TAA](https://gamebanana.com/mods/638927) · [ZZMI game hooks](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/Core/ZZMI/Libraries/TTLib/GameHooks.ini) · [ZZMI depth capture and composition](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/Core/ZZMI/Libraries/TTLib/TTLib.ini)

The mod attaches to the exact TAA hash, checks the DXGI view formats and compatible render dimensions, and runs once per frame. It uses XXMI's `copy_desc` to size a private HDR texture and one full-scene draw to write scaled RGB and the original alpha. The game consumes that texture for its TAA draw. The mod restores its original current-frame SRV immediately afterward. Rendering adds no depth conversion or full-resource copies. The private HDR target costs one scene-sized texture and one color load per output pixel. This avoids changing a source resource the game may reuse, and lets the stock TAA accumulate the shaded current input naturally. Shading View uses the same path and remains subject to subsequent game processing. [XXMI v1.3.3 command-list source](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/v1.3.3/DirectX11/CommandList.cpp) · [D3D11 resource binding behavior](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-omsetrendertargets)

XXMI saves and restores the overridden shader stages, blend, rasterizer, depth-stencil, topology, viewports and output bindings for a `CustomShader`. The mod restores the shared IniParams row and the sole redirected PS input explicitly. It reads the existing depth SRV and does not bind a copy of the game's depth target. The official ZZMI configuration loads INI mods recursively. [ZZMI configuration](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/d3dx.ini) · [3DMigoto resource copying](https://github.com/bo3b/3Dmigoto/wiki/Resource-Copying) · [3DMigoto custom shaders](https://github.com/bo3b/3Dmigoto/wiki/Injecting-custom-shaders)

A post-TAA blend would need a verified consumer after the history output to avoid applying the same factor to accumulated history. The later TTLib transfer is useful evidence for UI separation, but its available post-processing slots do not establish a matching live character-depth source. The TAA input gives a documented depth/color pair without depending on TTLib reaching an ordinary draw or a character mod's command list.

## Updated DX11 render path

The first gameplay preview produced no visible effect on the user's game build.
A report on the original sharpening mod independently identified the old TAA
hash as obsolete. The report names possible shaders but does not establish
their depth, scene-color or history bindings. Runtime validation still needs
a current DX11 frame. [Sharper TAA comments](https://gamebanana.com/mods/638927)

The opt-in frame trace in `diagnostic/` records the native draw sequence,
fullscreen and compute views, and small samples of matching depth inputs.
It also tests the depth attachment of the published late-world CAS candidate
when the shader hash and resource sizes match. This gives a second path to
locate a pre-HUD world pass if current AA processing is different. The trace
uses the configured ZZMI F8 Frame Analysis key and can be loaded with F10.
The diagnostic folder's README contains the single-frame procedure. [CAS update discussion](https://gamebanana.com/mods/579753) · [ZZMI frame-analysis options](https://github.com/leotorrez/ZZMI-Package/blob/0f761241b20279849267eb179c7c2a05cff521c4/ZZMI/d3dx.ini#L200)

# ZZZ DX11 Form Shading

A native DirectX 11, INI and HLSL mod for Zenless Zone Zero. It reconstructs surface orientation from scene depth and adds soft directional and grazing-angle shading across visible geometry. Shading View displays the same shading factor in grayscale. The shader has no contact ambient occlusion pass.

## Install

Extract the ZIP so that `FormShading.ini` is in `ZZMI/Mods/ZZZ_FormShading/`. Launch the game in DX11 with **Temporal Anti-Aliasing (TAA)** selected. This preview targets XXMI 1.3.3 and ZZMI 1.5.2. Use the game's stock TAA for the first comparison. The Sharper TAA INI replacement can submit the TAA draw from its own command list and has an unverified ordering interaction.

## In-game menu

Press **Ctrl+Alt+Comma** to open or close the panel. Show the game's cursor
(hold **Left Alt** with the default controls) to use the controls or move
the panel by its title bar. You can also open it from the **Form Shading**
launcher when the cursor is visible.

| Control | Effect |
| --- | --- |
| Form shading | Turns the effect on or off. Turning it off also exits Shading View. |
| Shading View | Shows the same form factor in grayscale. |
| Intensity | Scales the overall effect. |
| Directional light | Controls the strength of the directional gradient. |
| Grazing angle | Controls darkening as surfaces turn away from the camera. |
| Reset sliders | Restores all three strengths to 1.00. |

Click or drag a slider to set it between 0.00 and 2.00. ZZMI saves your
settings and panel position. Give the game's TAA history a moment to settle when switching
modes. Press F10 after replacing an older copy. To uninstall, remove the mod
folder.

## Verification

The Windows workflow compiles both shipped shaders as Shader Model 5.0 and renders them on D3D11 WARP. It exercises the same install INI against the released XXMI DLL, using a synthetic draw with the TAA resource bindings and packed HDR format observed in the live DX11 capture. Test-only substitutions select the fixture shader hash and configuration. The menu fixture drives click and drag through the shipped command lists and checks the rendered switches and sliders. Packaging follows the tests in the same workflow.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The game-side milestone is a same-session comparison in an ordinary scene at 3440×1440 with DX11 TAA. Compare disabled, enabled and Shading View after the camera settles. Check character curves, hair against the background, how the shading follows camera motion, and whether the HUD and installed character mods behave normally. The WARP fixture cannot establish those game-specific results. [Integration notes](INTEGRATION.md)

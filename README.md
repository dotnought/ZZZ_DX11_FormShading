# ZZZ DX11 Form Shading

A native DirectX 11 graphics mod for Zenless Zone Zero. Form Shading runs before the game's TAA resolve. The color effects and CAS run on the resolved world before the HUD.

## Install

Extract the ZIP so that `FormShading.ini` is in `ZZMI/Mods/ZZZ_FormShading/`. Launch the game in DX11 with **Temporal Anti-Aliasing (TAA)** selected. This preview targets XXMI 1.3.3 and ZZMI 1.5.2. Use the game's stock TAA for the first comparison. The Sharper TAA INI replacement can submit the TAA draw from its own command list and has an unverified ordering interaction.

## In-game menu

Press **Ctrl+Alt+Comma** to open or close the panel. Drag the title bar to
move it. Use the switch on the right of each effect to enable it, and click
the effect's name to expand its settings. Drag the scrollbar on the right
when the list extends past the panel.

Disabling an effect collapses it and retains its settings. **Enable effects**
bypasses the suite while retaining settings. **Reset** restores the current
effect's controls. **Reset all** restores the initial switches and slider
values. ZZMI saves the enabled states, settings, and panel position.

| Effect | Controls |
| --- | --- |
| Form Shading | Intensity, Directional light, Grazing angle, Shading View |
| Exposure | −3 to +3 EV on the rendered SDR scene |
| Contrast | 0.00 to 2.00, neutral at 1.00 |
| Saturation | 0.00 to 2.00, neutral at 1.00 |
| Vibrance | −1.00 to +1.00, weighted toward muted colors |
| Gamma | 0.50 to 2.00, neutral at 1.00 |
| Temperature and Tint | Warm/cool and green/magenta balance |
| Highlights and Shadows | Independent light and dark tonal adjustments |
| Tone Curves | Black point, white point, and midtones |
| CAS Sharpening | 0.00 to 1.00 |

Shading View shows the form factor in grayscale and temporarily bypasses
grading and CAS. Press F10 after replacing an older copy.

## Verification

The Windows workflow compiles the shaders as Shader Model 5.0 and renders
them on D3D11 WARP. It exercises the shipped INI against the released
XXMI DLL, with synthetic draws for the packed-HDR TAA resolve and the
subsequent indexed world transfer. The color fixture checks the output
with UNORM and sRGB views, including a HUD draw that follows the graded
world. The menu fixture drives click and drag through the shipped
command lists and checks toggles, nested controls, resets and scrolling.
The settings fixture loads a saved effect toggle and EV value through XXMI. Packaging
follows the tests in the same workflow.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The game-side milestone is a same-session comparison in an ordinary scene at 3440×1440 with DX11 TAA. Compare disabled, enabled and Shading View after the camera settles. Check character curves, hair against the background, how the shading follows camera motion, and whether the HUD and installed character mods behave normally. The WARP fixture cannot establish those game-specific results. [Integration notes](INTEGRATION.md)

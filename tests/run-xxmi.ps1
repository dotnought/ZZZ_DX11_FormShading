param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Runtime
)
$ErrorActionPreference = 'Stop'
$modSource = Resolve-Path "$PSScriptRoot/../mod/ZZZ_FormShading"
$traceSource = Resolve-Path "$PSScriptRoot/../diagnostic/ZZZ_FormShading_Trace"
$exePath = Resolve-Path $Exe
$runtimePath = Resolve-Path $Runtime
$exeName = Split-Path $exePath -Leaf

Push-Location $runtimePath
try {
    Copy-Item $exePath .
    New-Item -ItemType Directory -Path Mods -Force | Out-Null
    Copy-Item $modSource Mods/ -Recurse -Force
    $iniPath = 'Mods/ZZZ_FormShading/FormShading.ini'
    @'
[Loader]
target = form_shading_test.exe

[Include]
include_recursive = Mods

[Logging]
log_level = info
unbuffered = 1

[System]
allow_check_interface = 1
config_initialization_delay = -1

[Rendering]
shader_hash = 3dmigoto

[Hunting]
hunting = 0
'@ | Set-Content 'd3dx.ini' -Encoding ascii
    $fixtureHash = & "./$exeName" 'Mods/ZZZ_FormShading' hash
    if ($LASTEXITCODE -or $fixtureHash -cnotmatch '^[0-9a-f]{16}$') { throw "Failed to hash test shader." }
    $source = Get-Content $iniPath -Raw
    $testIni = $source.Replace('7eabecd5696f8d79', $fixtureHash)
    if ($testIni -ceq $source) { throw "Expected TAA hook is missing." }

    foreach ($mode in 'xxmi', 'preview', 'disabled', 'missing-depth', 'legacy-color', 'unrecognized') {
        $ini = switch ($mode) {
            'preview' { $testIni.Replace('$shading_view = 0', '$shading_view = 1') }
            'disabled' { $testIni.Replace('$enabled = 1', '$enabled = 0') }
            'unrecognized' { $source }
            default { $testIni }
        }
        Set-Content $iniPath -Value $ini -Encoding ascii
        & "./$exeName" 'Mods/ZZZ_FormShading' $mode
        if ($LASTEXITCODE) {
            if (Test-Path 'd3d11_log.txt') { Get-Content 'd3d11_log.txt' -Tail 220 }
            throw "XXMI integration failed in $mode mode."
        }
    }

    $colorHash = & "./$exeName" 'Mods/ZZZ_FormShading' color-hash
    if ($LASTEXITCODE -or $colorHash -cnotmatch '^[0-9a-f]{16}$') { throw "Failed to hash world transfer fixture." }
    $colorIni = $source.Replace('1da80a4543267137', $colorHash).Replace('$enabled = 1', '$enabled = 0')
    if ($colorIni -ceq $source) { throw "Expected world transfer hook is missing." }
    $colorIni += @"

[Constants]
global `$color_fixture_step = 0

[ShaderOverrideColorFixtureSettings]
hash = $fixtureHash
post run = CommandListColorFixtureSettings
"@
    $colorIni += @'

[CommandListColorFixtureSettings]
$color_fixture_step = $color_fixture_step + 1
$color_applied = 0
if $color_fixture_step == 1
    $saturation = 0
elif $color_fixture_step == 2
    $saturation = 1
    $contrast = 2
elif $color_fixture_step == 3
    $saturation = 2
    $contrast = 0.5
else
    $shading_view = 1
endif
'@
    Set-Content $iniPath -Value $colorIni -Encoding ascii
    foreach ($mode in 'color-unorm', 'color-srgb') {
        & "./$exeName" 'Mods/ZZZ_FormShading' $mode
        if ($LASTEXITCODE) {
            Get-Content 'd3d11_log.txt' -Tail 220
            throw "XXMI color fixture failed in $mode mode."
        }
    }

    # Drive the same hit tests and renderer as the live menu with deterministic pointer input.
    $menuIni = $source.Replace('o0 = set_viewport no_view_cache bb', 'o0 = set_viewport ref ResourceTestTarget')
    $menuIni += @"

[Constants]
global `$menu_fixture_step = 0

[ResourceTestTarget]

[ShaderOverrideMenuFixture]
hash = $fixtureHash
post run = CommandListMenuFixture
"@
    $menuIni += @'

[CommandListMenuFixture]
ResourceTestTarget = ref o0
$menu_scale_x = 1 / 512
$menu_scale_y = 1 / 640
'@
    $steps = @(
        @(-1, -1, 0), @(60, 20, 1), @(-1, -1, 0, 1),
        @(150, 68, 1), @(150, 68, 0),
        @(150, 108, 1), @(150, 108, 0),
        @(18, 166, 1), @(260, 166, 1), @(340, 166, 1), @(340, 166, 0),
        @(93, 214, 1), @(93, 214, 0),
        @(243, 262, 1), @(243, 262, 0),
        @(18, 347, 1), @(270, 347, 1), @(270, 347, 0),
        @(300, 395, 1), @(300, 395, 0),
        @(70, 437, 1), @(70, 437, 0),
        @(60, 20, 0, 1), @(-1, -1, 0, 1), @(-1, -1, 0),
        @(120, 24, 1), @(174, 50, 1), @(174, 50, 0),
        @(174, 50, 1), @(430, 439, 1), @(430, 439, 0), @(302, 106, 1)
    )
    $menuIni += "`n"
    for ($index = 0; $index -lt $steps.Count; $index++) {
        $testX, $testY, $testDown, $toggleMenu = $steps[$index]
        $menuIni += ('{0} $menu_fixture_step == {1}' -f $(if ($index -eq 0) { 'if' } else { 'elif' }), $index) + "`n"
        $menuIni += ('    $pointer_x = {0}' -f ($testX + 24)) + "`n"
        $menuIni += ('    $pointer_y = {0}' -f ($testY + 136)) + "`n"
        $menuIni += ('    $mouse_down = {0}' -f $testDown) + "`n"
        if ($toggleMenu) { $menuIni += "    run = CommandListToggleMenu`n" }
    }
    $menuIni += @'
endif
run = CommandListMenuFrame
$mouse_was_down = $mouse_down
$menu_fixture_step = $menu_fixture_step + 1
'@
    Set-Content $iniPath -Value $menuIni -Encoding ascii
    & "./$exeName" 'Mods/ZZZ_FormShading' menu
    $menuLog = Get-Content 'd3d11_log.txt' -Raw
    if ($LASTEXITCODE -or $menuLog -match 'Unrecognised entry|Error compiling custom shader|Failed to load custom texture|WARNING: UNABLE TO PARSE KEY BINDING' -or
        $menuLog -notmatch '(?im)^\s+key=VK_LBUTTON\s*$' -or $menuLog -match '(?im)^\s+key=(VK_MENU|alt)\s*$' -or
        $menuLog -notmatch '(?im)^\s+key=ctrl alt VK_OEM_COMMA\s*$') {
        Get-Content 'd3d11_log.txt' -Tail 330
        throw 'XXMI menu fixture failed.'
    }
    Set-Content $iniPath -Value $source -Encoding ascii

    Copy-Item $traceSource Mods/ -Recurse -Force
    $traceIni = 'Mods/ZZZ_FormShading_Trace/FormShadingTrace.ini'
    $fixtureTrace = (Get-Content $traceIni -Raw).Replace('if frame_analysis', 'if 1')
    $fixtureTrace = $fixtureTrace.Replace('>= 640', '>= 256').Replace('>= 360', '>= 192')
    $fixtureTrace = $fixtureTrace.Replace('bind_flags = render_target', 'bind_flags = render_target shader_resource')
    $fixtureTrace += @"

[ShaderOverrideTraceFixture]
hash = $fixtureHash
post ps-t99 = ref ResourceDepthThumbnail
"@
    Set-Content $traceIni -Value $fixtureTrace -Encoding ascii
    & "./$exeName" 'Mods/ZZZ_FormShading' trace
    if ($LASTEXITCODE) {
        Get-Content 'd3d11_log.txt' -Tail 350
        throw 'XXMI trace fixture failed.'
    }
    $traceLog = Get-Content 'd3d11_log.txt' -Raw
    if ($traceLog -notmatch 'hunting=1' -or $traceLog -match 'Unrecognised entry|Error compiling custom shader') {
        throw 'XXMI did not load the diagnostic configuration cleanly.'
    }
} finally {
    Pop-Location
}

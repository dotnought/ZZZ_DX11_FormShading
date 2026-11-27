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

    # The DLL must parse both values in each key section before it can toggle.
    $bindingLog = Get-Content 'd3d11_log.txt' -Raw
    foreach ($shortcut in @(
        @{ Section = 'FormShading'; Variable = 'enabled'; Key = 'F7' },
        @{ Section = 'ShadingView'; Variable = 'shading_view'; Key = 'F8' }
    )) {
        $section = [regex]::Escape("[Key\ZZZFormShading\$($shortcut.Section)]")
        $binding = [regex]::Match($bindingLog, "(?im)^$section\r?\n(?:(?!^\[)[^\r\n]*\r?\n)*").Value
        $variable = [regex]::Escape('\zzzformshading\' + $shortcut.Variable)
        if ($binding -notmatch "(?i)Cycle 1:[^\r\n]*$variable=0\b" -or
            $binding -notmatch "(?i)Cycle 2:[^\r\n]*$variable=1\b" -or
            $binding -notmatch "(?im)^\s+key=ctrl alt $($shortcut.Key)\s*$") {
            throw "XXMI did not register both values for $($shortcut.Section)."
        }
    }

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

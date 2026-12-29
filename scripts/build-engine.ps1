<#
.SYNOPSIS
Builds this fork's game, with its AI bridge, and the story graph converter on Windows x64 (MSVC, Ninja).

.DESCRIPTION
The Windows counterpart of scripts/build-engine.sh, plus the converter the AI server and TTS run:
  Jivat\build\jivat\Gothic2Notr.exe            the game; Tempest.dll, dxcompiler.dll, dxil.dll beside it
  Jivat\build\jivat\content-convert.exe        the base and video converter the launcher runs first
  Jivat\build\jivat\engine-platform-link.exe   the platform's complete link check
  Jivat\build\jivat\engine-island.exe          the standalone island (also in ALL)
  Jivat\ai_bridge\storygraph\build\storygraph.exe    the offline story graph converter
  Jivat\ai_bridge\storygraph\build\storygraph-ou.exe the packaged server's native OU reader

Needs Visual Studio 2022 or its Build Tools with "Desktop development with C++" (MSVC x64, Windows SDK and
"C++ CMake tools", which bring CMake and Ninja), the Vulkan SDK (VULKAN_SDK, glslangValidator) and Git. The
first configure fetches IXWebSocket v12.0.1 (git, ai_bridge/CMakeLists.txt) and the DirectX shader compiler
(zip, SHA-256 pinned in lib/Tempest/Engine/CMakeLists.txt) from GitHub. Everything else is in the repository.
The game also needs vulkan-1.dll at run time, which graphics drivers and the Vulkan SDK install.

  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-engine.ps1
  ... -BuildType Release        (RelWithDebInfo by default; Debug is not supported by the engine's MSVC flags)
  ... -Jobs 4                   fewer parallel compilers on a PC with little memory
  ... -Dlss                     with NVIDIA DLSS: downloads its proprietary SDK. Before you give such a build to other
                                people, read Jivat\lib\Tempest\Engine\cmake\Dlss.cmake
  ... -CheckOnly                only report missing prerequisites (exit 2 when something is missing)
#>
[CmdletBinding()]
param(
    [ValidateSet('RelWithDebInfo', 'Release')] [string]$BuildType = 'RelWithDebInfo',
    [int]$Jobs = 0,
    [switch]$Dlss,
    [switch]$CheckOnly,
    [string]$BenchmarkOutput
)

. (Join-Path $PSScriptRoot 'windows\common.ps1')

$missing = @(Get-BuildPrerequisites)
if ($missing.Count -gt 0) {
    foreach ($item in $missing) {
        Write-Host "missing: $($item.Name)"
        Write-Host "  winget $(Join-Arguments $item.Winget)"
        Write-Host "  or $($item.Page)"
    }
    exit 2
}
if ($CheckOnly) {
    Write-Host 'all build prerequisites found'
    exit 0
}

. (Join-Path $PSScriptRoot 'windows\ryzen-storage.ps1')
$runnerRoot = Get-RunnerRoot
$scratch = if ($runnerRoot) { Open-RunnerTemp $runnerRoot }
$lease = $null
try {
    Import-VsEnvironment (Find-VisualStudio)
    $vulkan = Find-VulkanSdk
    $env:VULKAN_SDK = $vulkan  # Tempest reads its include and lib folders from here
    $env:PATH = "$(Join-Path $vulkan 'Bin');$(Split-Path -Parent (Find-Git));$env:PATH"
    foreach ($tool in 'cl.exe', 'cmake.exe', 'ninja.exe', 'glslangValidator.exe', 'git.exe') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            throw "$tool is not on PATH after loading Visual Studio, the Vulkan SDK and Git"
        }
    }

    function Invoke-Step([string[]]$Arguments) {
        Write-Host "> cmake $(Join-Arguments $Arguments)"
        $code = Invoke-Console (Get-Command cmake.exe).Source $Arguments
        if ($code -ne 0) { throw "cmake failed with exit code $code" }
    }

    $parallel = if ($Jobs -gt 0) { @('--parallel', "$Jobs") } else { @() }
    # Ninja keeps compiling the other objects after an error (-k 0), so one failed build reports every
    # broken file; the build still exits nonzero and Invoke-Step throws.
    $keepGoing = @('--', '-k', '0')
    $engine = Join-Path $Root 'Jivat'
    $graph = Join-Path $engine 'ai_bridge\storygraph'
    $build = Join-Path $engine 'build'
    $graphBuild = Join-Path $graph 'build'
    $options = @(Get-RunnerOptions $BuildType -Benchmark:([bool]$BenchmarkOutput) -Tools)
    $options += "-DTEMPEST_BUILD_DLSS=$(if ($Dlss) { 'ON' } else { 'OFF' })"
    $flags = @()
    if ($BenchmarkOutput -and !$runnerRoot) { throw 'Ryzen: set RYZEN_WIN_ROOT for managed benchmarks' }
    if ($runnerRoot) {
        $lease = Open-RunnerSlot $runnerRoot $engine $options
        $build = Get-RunnerBuildDirectory $lease.Slot $engine $options
        $graphBuild = Join-Path $build 'storygraph'
        $flags = @(Get-RunnerCompilerFlags $lease.Slot)
    }
    $targets = @('Gothic2Notr', 'content-convert')
    if (!$BenchmarkOutput) { $targets += @('engine-platform-link', 'engine-island') }
    Invoke-Step (@('-S', $engine, '-B', $build, '-G', 'Ninja') + $options + $flags)
    try { Invoke-Step (@('--build', $build, '--target') + $targets + $parallel + $keepGoing) }
    finally { if ($lease) { Assert-RunnerDeps $build } }
    if ($BenchmarkOutput) {
        foreach ($target in $targets) { Copy-RunnerTarget $build $target $BenchmarkOutput }
        return
    }

    Invoke-Step (@('-S', $graph, '-B', $graphBuild, '-G', 'Ninja', "-DCMAKE_BUILD_TYPE=$BuildType") + $flags)
    try { Invoke-Step (@('--build', $graphBuild, '--target', 'storygraph', 'storygraph-ou') + $parallel + $keepGoing) }
    finally { if ($lease) { Assert-RunnerDeps $graphBuild } }
    if ($lease) {
        # Keep setup and packaging paths stable without exposing a mutable slot.
        $dest = Join-Path $engine 'build'
        $runtime = Join-Path $dest 'jivat'
        foreach ($target in $targets) { Copy-RunnerTarget $build $target $runtime }
        Copy-Item -LiteralPath "$build\jivat\native-catalog-version.txt" -Destination $runtime -Force
        # The packer must see the notices from this build after the pool slot is released.
        foreach ($dep in 'ixwebsocket', 'directxshadercompiler') {
            $source = "$build\_deps\$dep-src"
            $override = Select-String -LiteralPath "$build\CMakeCache.txt" -Pattern "^FETCHCONTENT_SOURCE_DIR_${dep}:[^=]+=(.+)$"
            if ($override) { $source = (Get-Item -LiteralPath $override.Matches[0].Groups[1].Value).FullName }
            Get-ChildItem -LiteralPath $source -Recurse -File |
                Where-Object { $_.Name -match $LicenseName } | ForEach-Object {
                    $path = Join-Path "$dest\_deps\$dep-src" $_.FullName.Substring($source.Length + 1)
                    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $path))
                    Copy-Item -LiteralPath $_.FullName -Destination $path -Force
                }
        }
        Copy-Item "$build\island" $dest -Recurse -Force
        $build = $dest
        $dest = Join-Path $graph 'build'
        [void][IO.Directory]::CreateDirectory($dest)
        foreach ($exe in 'storygraph.exe','storygraph-ou.exe') {
            Copy-Item -LiteralPath "$graphBuild\$exe" -Destination $dest -Force
        }
        $graphBuild = $dest
    }
} finally {
    Close-RunnerSlot $lease
    Close-RunnerTemp $scratch
}

# The runtime output folder already holds the game, the requested converter,
# Tempest.dll and the shader compiler DLLs Tempest copies.
$out = Join-Path $build 'jivat'
$expected = @('Gothic2Notr.exe', 'content-convert.exe', 'gothic2-import.exe', 'content-validate.py',
    'engine-platform-link.exe', 'engine-island.exe',
    'Tempest.dll', 'dxcompiler.dll', 'dxil.dll' |
    ForEach-Object { Join-Path $out $_ })
$expected += @('storygraph.exe', 'storygraph-ou.exe' | ForEach-Object { Join-Path $graphBuild $_ })
$absent = @($expected | Where-Object { -not (Test-Path -LiteralPath $_) })
if ($absent.Count -gt 0) { throw "the build finished without: $($absent -join ', ')" }

# This fork, not a stock Jivat: the AI bridge reads its server address from GOTHIC_AI_URL.
$game = Join-Path $out 'Gothic2Notr.exe'
if (-not [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($game)).Contains('GOTHIC_AI_URL')) {
    throw "$game has no AI bridge (GOTHIC_AI_URL not found)"
}
if (-not (Test-Path -LiteralPath (Join-Path $env:SystemRoot 'System32\vulkan-1.dll'))) {
    Write-Warning 'vulkan-1.dll is missing: update the graphics driver or install the Vulkan Runtime; the game cannot start without it'
}
Write-Host "built ($BuildType):"
$expected | ForEach-Object { Write-Host "  $_" }

param([Parameter(Mandatory=$true)][string]$Renderer)
$ErrorActionPreference = 'Stop'
$source = (Resolve-Path -LiteralPath $Renderer).Path
. "$source\scripts\windows\common.ps1"
$build = Join-Path $PSScriptRoot 'build'
$include = (Join-Path $PSScriptRoot 'Forest.cmake').Replace('\', '/')
$storage = Join-Path $PSScriptRoot 'ryzen-storage.ps1'
if (!(Test-Path -LiteralPath $storage)) { $storage = Join-Path $PSScriptRoot '..\..\..\windows\ryzen-storage.ps1' }
. $storage
$runnerRoot = Get-RunnerRoot
$lease = $null
$scratch = if ($runnerRoot) { Open-RunnerTemp $runnerRoot }
try {
    Import-VsEnvironment (Find-VisualStudio)
    $env:VULKAN_SDK = Find-VulkanSdk
    $env:PATH = "$env:VULKAN_SDK\Bin;$(Split-Path -Parent (Find-Git));$env:PATH"
    $options = @('-DCMAKE_BUILD_TYPE=RelWithDebInfo', "-DCMAKE_PROJECT_Jivat_INCLUDE=$include")
    if ($runnerRoot) {
        $lease = Open-RunnerSlot $runnerRoot "$source\Jivat" $options
        $build = Get-RunnerBuildDirectory $lease.Slot "$source\Jivat" $options
        $options += Get-RunnerCompilerFlags $lease.Slot
    }
    & cmake -S "$source\Jivat" -B $build -G Ninja @options
    if ($LASTEXITCODE -ne 0) {throw 'Forest configure failed'}
    & cmake --build $build --target Forest --parallel 6
    $code = $LASTEXITCODE
    if ($lease) { Assert-RunnerDeps $build }
    if ($code -ne 0) {throw 'Forest build failed'}
    Copy-Item -LiteralPath "$build\jivat\Forest.exe" -Destination $PSScriptRoot
    Copy-Item -Path "$build\jivat\*.dll" -Destination $PSScriptRoot
    if (!(Test-Path "$PSScriptRoot\textures")) {
        Copy-Item "$build\island\textures" $PSScriptRoot -Recurse
    }
    Get-FileHash "$PSScriptRoot\Forest.exe" | Format-List Hash
} finally {
    Close-RunnerSlot $lease
    Close-RunnerTemp $scratch
}

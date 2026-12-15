param([Parameter(Mandatory=$true)][string]$Renderer)
$ErrorActionPreference = 'Stop'
$source = (Resolve-Path -LiteralPath $Renderer).Path
. "$source\scripts\windows\common.ps1"
Import-VsEnvironment (Find-VisualStudio)
$env:VULKAN_SDK = Find-VulkanSdk
$env:PATH = "$env:VULKAN_SDK\Bin;$(Split-Path -Parent (Find-Git));$env:PATH"
$build = Join-Path $PSScriptRoot 'build'
$include = (Join-Path $PSScriptRoot 'Forest.cmake').Replace('\', '/')
& cmake -S "$source\OpenGothic" -B $build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PROJECT_OpenGothic_INCLUDE=$include"
if ($LASTEXITCODE -ne 0) {throw 'Forest configure failed'}
& cmake --build $build --target Forest --parallel 6
if ($LASTEXITCODE -ne 0) {throw 'Forest build failed'}
Copy-Item -LiteralPath "$build\opengothic\Forest.exe" -Destination $PSScriptRoot
Copy-Item -Path "$build\opengothic\*.dll" -Destination $PSScriptRoot
if (!(Test-Path "$PSScriptRoot\textures")) {
    Copy-Item "$build\island\textures" $PSScriptRoot -Recurse
}
Get-FileHash "$PSScriptRoot\Forest.exe" | Format-List Hash

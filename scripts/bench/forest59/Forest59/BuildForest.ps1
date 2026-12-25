param([Parameter(Mandatory=$true)][string]$Engine)
$ErrorActionPreference = 'Stop'
$bin = Join-Path $Engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$ubt = Join-Path $Engine 'Engine\Build\BatchFiles\Build.bat'
$project = Join-Path $PSScriptRoot 'Forest59.uproject'
$report = Join-Path $PSScriptRoot 'Saved\Assembly.json'
$ini = Join-Path $PSScriptRoot 'Config\DefaultEngine.ini'
if (!(Test-Path -LiteralPath $bin)) {throw "UE 5.9 editor not installed at $Engine"}
$version = Get-Content -Raw "$Engine\Engine\Build\Build.version" | ConvertFrom-Json
if ($version.MajorVersion -ne 5 -or $version.MinorVersion -ne 9) {throw 'UE 5.9 required'}
if (Test-Path -LiteralPath $report) {throw 'This project has already been imported'}
if (!(Get-ChildItem "$Engine\Engine\Plugins" -Recurse -File -Filter NaniteAssemblyEditorUtils.uplugin)) {
    throw 'Nanite Assembly Editor Utilities plugin is missing'
}
$sourceDir = Join-Path $PSScriptRoot 'SourceData'
$files = Get-Content -LiteralPath "$sourceDir\sha256.json" -Raw | ConvertFrom-Json
if (@($files.PSObject.Properties).Count -ne 26) {throw 'Incorrect input count'}
foreach ($item in $files.PSObject.Properties) {
    if ((Get-FileHash -LiteralPath (Join-Path $sourceDir $item.Name)).Hash -ne $item.Value) {
        throw "Input hash mismatch for $($item.Name)"
    }
}
if ((Get-FileHash "$PSScriptRoot\Content\Bench\forest.json").Hash -ne $files.'forest.json') {
    throw 'Runtime manifest does not match the source'
}

if (!(Select-String -LiteralPath $ini -Pattern '^r\.Nanite\.Foliage=True$')) {throw 'Nanite foliage is disabled'}
Write-Output "Forest59: UE 5.9.$($version.PatchVersion) CL $($version.Changelist)"
& $ubt Forest59Editor Win64 Development "-Project=$project" -NoUBA -NoXGE -MaxParallelActions=4 -WaitMutex
if ($LASTEXITCODE -ne 0) {throw 'Forest59Editor build failed'}
& $bin $project -run=pythonscript "-script=$PSScriptRoot\BuildForest.py" -Unattended -AllowCommandletRendering -RenderOffscreen -NoSound -NoSplash -dx12 -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0 -or !(Test-Path $report)) {throw 'Nanite assembly import failed'}
$assembly = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json
if ($assembly.templates -ne 15 -or $assembly.submitted_parts -ne 7175 -or
    !(Test-Path "$PSScriptRoot\Content\Forest\Spruce.uasset")) {throw 'Missing or incomplete spruce assembly'}
Get-Content -Raw -LiteralPath $report
$wind = Join-Path $PSScriptRoot 'Saved\WindAssembly.json'
& $bin $project -run=pythonscript "-script=$PSScriptRoot\BuildWind.py" -Unattended -AllowCommandletRendering -RenderOffscreen -NoSound -NoSplash -dx12 -stdout -FullStdOutLogOutput
if ($LASTEXITCODE -ne 0 -or !(Test-Path $wind)) {throw 'Import of the swaying spruce failed'}

& $ubt Forest59 Win64 Development "-Project=$project" -WaitMutex -NoUBA -NoXGE -MaxParallelActions=4
if ($LASTEXITCODE -ne 0) {throw 'Forest59 build failed'}
& "$Engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 -clientconfig=Development -nocompileeditor -skipbuild -cook -map=/Engine/Maps/Entry -stage -pak -unattended -utf8output
if ($LASTEXITCODE -ne 0) {throw 'Forest59 packaging failed'}

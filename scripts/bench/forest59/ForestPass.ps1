param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-z0-9]+$')][string]$Tag,
    [Parameter(Mandatory=$true)][ValidateSet('editor','game','native')][string]$App,
    [Parameter(Mandatory=$true)][ValidateSet('empty','forest')][string]$Scene,
    [string]$Engine,
    [switch]$Timing
)
# Run only inside the shared bench lock. Keep the original captures in Saved/Probe.
$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot 'Forest59'
if ($PSScriptRoot -match '\s') {throw 'Use a benchmark directory without spaces'}
$passes = Join-Path $PSScriptRoot 'passes'
$root = Join-Path $passes "$Tag-$App-$Scene"
if (Test-Path -LiteralPath $root) {throw "Use a fresh pass name: $root"}
if (Get-Process -Name Forest,ForestGPU,Forest59,UnrealEditor,UnrealEditor-Cmd,Gothic2Notr,engine-island,ShaderCompileWorker -EA SilentlyContinue) {throw 'Stand in use'}
$free = @(& nvidia-smi --query-gpu=memory.free --format=csv,noheader,nounits)
if ($LASTEXITCODE -ne 0 -or $free.Count -ne 1) {throw 'One NVIDIA GPU is required'}
if ([int]$free[0] -lt 7200) {throw 'Insufficient free VRAM'}
$files = Get-Content -Raw -LiteralPath "$PSScriptRoot\inputs.json" | ConvertFrom-Json
foreach ($item in $files.PSObject.Properties) {
    if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $item.Name)).Hash -ne $item.Value) {
        throw "Benchmark input changed: $($item.Name)"
    }
}
$manifest = Get-Content -Raw -LiteralPath "$project\Content\Bench\forest.json" | ConvertFrom-Json
$hash = $manifest.instance_sha256
$count = if ($Scene -eq 'empty') {0} else {1024}
$mode = if ($Timing) {'run'} else {'check'}
if ($App -eq 'native') {
    $wd = "$PSScriptRoot\Native"
    $binary = "$wd\Forest.exe"
    $opts = @($Scene,$mode,"$Tag-$App-$Scene")
    $output = "$wd\$Tag-$App-$Scene"
    if (Test-Path -LiteralPath $output) {throw 'Native pass exists'}
} else {
    if (!(Test-Path "$project\Saved\Assembly.json")) {throw 'Missing assembly receipt'}
    $assembly = Get-Content -Raw -LiteralPath "$project\Saved\Assembly.json" | ConvertFrom-Json
    if ($assembly.source -ne $hash) {throw 'Assembly input mismatch'}
    $opts = @('-ForestProbe','-RenderOffscreen','-ForceRes','-ResX=2560','-ResY=1440',
              '-unattended','-NoVSync','-NoSound','-NoSplash','-NoP4','-NoLiveCoding',
              '-NoCrashDialog','-dx12','-stdout','-FullStdOutLogOutput',"-abslog=$root\unreal.log")
    if ($Scene -eq 'empty') {$opts += '-ForestEmpty'}
    if ($Timing) {$opts += '-ForestTiming'}
    if ($App -eq 'editor') {
        if ($Timing) {throw 'Timing requires a standalone executable'}
        $wd = $project
        if (!$Engine) {throw 'Specify -Engine for editor validation'}
        $binary = Join-Path $Engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
        $opts = @("$project\Forest59.uproject",'-game','-CoreLimit=8') + $opts
    } else {
        $wd = "$project\Saved\StagedBuilds\Windows\Forest59\Binaries\Win64"
        $binary = "$wd\Forest59.exe"
    }
}
if (!(Test-Path $binary)) {throw "Missing $binary"}
if (!(Test-Path $passes)) {New-Item -Type Directory -Path $passes | Out-Null}
New-Item -Type Directory -Path $root | Out-Null
(Get-Date -Format zzz) | Set-Content "$root\utc-offset.txt" -Encoding Ascii
$query = '--query-gpu=timestamp,clocks.current.graphics,utilization.gpu,memory.used,temperature.gpu,power.draw'
$records = @(& nvidia-smi $query --format=csv,noheader,nounits)
$run = Start-Process -FilePath $binary -WorkingDirectory $wd -ArgumentList $opts -PassThru -NoNewWindow -RedirectStandardOutput "$root\stdout.log" -RedirectStandardError "$root\stderr.log"
$handle = $run.Handle
do {
    $records += (& nvidia-smi $query --format=csv,noheader,nounits)
} while (!$run.WaitForExit(650))
$run.WaitForExit()
$records | Set-Content "$root\clocks.csv" -Encoding Ascii
"$root exit $($run.ExitCode)"
$log = if ($App -eq 'native') {"$root\stdout.log"} else {"$root\unreal.log"}
if (!(Test-Path $log)) {throw 'No runtime log'}
Select-String -LiteralPath $log -Pattern 'Forest input |Forest: count=|Forest complete|GPU history|assembly parts|Nanite proxy confirmed|Fatal error|LogWindows: Error:|Error: .*shader' | Select-Object -First 15 | ForEach-Object {$_.Line.Substring(0,[math]::Min(246,$_.Line.Length))}
if ($run.ExitCode -ne 0) {throw 'Nonzero runtime exit'}
if ($App -ne 'native') {
    if (!(Select-String -LiteralPath $log -SimpleMatch -Pattern "Forest input $hash trees=$count ")) {throw 'Scene input mismatch'}
    if ($count) {
        if (@(Select-String -LiteralPath $log -SimpleMatch -Pattern 'Nanite proxy confirmed:').Count -ne 6) {throw 'Nanite proxy missing'}
        if ($App -eq 'editor' -and !(Select-String -LiteralPath $log -SimpleMatch -Pattern 'Verified 15 assembly parts and 7175 nodes with Voxelize')) {throw 'Nanite assembly missing'}
    }
    $line = Select-String -LiteralPath $log -Pattern 'Forest complete (.*)$' | Select-Object -Last 1
    if (!$line) {throw 'No receipt'}
    $output = [IO.Path]::GetFullPath($line.Matches[0].Groups[1].Value.Trim())
    if (!$output.StartsWith("$project\Saved\") -or (Split-Path -Leaf $output) -notmatch "^$Scene-$mode-[a-fA-F0-9]{32}$") {throw "Unexpected path $output"}
} elseif (!(Select-String -LiteralPath $log -Pattern "Forest: count=$count fov=67.5 wind=0 ssao=0 shafts=0 source=$hash") -or !(Select-String -LiteralPath $log -SimpleMatch -Pattern 'Forest complete')) {throw 'Invalid native receipt'}
if ($App -eq 'native') {
    if ($count -and !(Select-String -LiteralPath "$root\stderr.log" -SimpleMatch -Pattern '[shoots] slot=0 placements=7175')) {
        throw 'Shoot geometry missing'
    }
    foreach ($setting in @('motion blur = off','reflections = sky','vsm = 1','gi = 0, aa = 0, bloom = 0')) {
        if (!(Select-String -LiteralPath "$root\stderr.log" -SimpleMatch -Pattern $setting)) {throw "Missing $setting"}
    }
}
$expected = if ($Timing) {1021} else {151}
if (@(Get-Content -LiteralPath "$output\cadence.csv").Count -ne ($expected + 1)) {throw 'Incomplete run'}
$frames = @(Get-ChildItem -LiteralPath $output -Filter '*.png')
if (($Timing -and $frames.Count) -or (!$Timing -and $frames.Count -ne 8)) {throw 'Unexpected capture count'}
Copy-Item -LiteralPath "$output\cadence.csv" -Destination $root
if ($Timing -and $App -ne 'native') {Copy-Item -LiteralPath "$output\gpu.csv" -Destination $root}
foreach ($frame in $frames) {Copy-Item -LiteralPath $frame.FullName -Destination $root}
"$expected samples and $($frames.Count) captures verified"

# Run in a fresh interactive Windows PowerShell process per tag. See the 4K report.
param(
    [Parameter(Mandatory)][ValidatePattern('^[abv](taa|dlaa|taau|dlss|half|perf)$')][string]$Tag,
    [Parameter(Mandatory)][string]$ExePath,
    [Parameter(Mandatory)][string]$GothicDir,
    [Parameter(Mandatory)][string]$BaseDir,
    [Parameter(Mandatory)][string]$ContentDir,
    [Parameter(Mandatory)][string]$OutputRoot
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $OutputRoot).Path
$out = Join-Path $root $Tag
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$mode = $Tag.Substring(1)
$env:OPENGOTHIC_TAA = '1'
$env:OPENGOTHIC_UPSCALE = @{
    taa='off'; dlaa='dlaa'; taau='taau'; dlss='dlss'; half='taau'; perf='dlss-performance'
}[$mode]
$env:OPENGOTHIC_RENDER_SCALE = @{taa='1'; taau='0.6667'; half='0.5'}[$mode]
$env:OPENGOTHIC_DYNAMIC_SCALE = '0'
$env:OPENGOTHIC_DLSS_PRESET = 'K'
$env:OPENGOTHIC_MOTION_BLUR = 'on'
$env:OPENGOTHIC_RT = '1'
$env:OPENGOTHIC_VSM = '0'
$env:OPENGOTHIC_GI = '1'
$env:OPENGOTHIC_REFLECTIONS = 'rt'
$env:OPENGOTHIC_ASYNC_COMPUTE = '0'
$env:ALSOFT_DRIVERS = 'null'
$route = Join-Path $PSScriptRoot '..\bench\upscale-4k.bench'
if ($Tag.StartsWith('v')) {
    $env:OPENGOTHIC_BENCH_FFMPEG = (Get-Command ffmpeg.exe).Source
    $env:OPENGOTHIC_BENCH_ENCODER = '-c:v libx264 -preset veryfast -crf 10 -threads 5 -g 30'
} else {
    # Keep camera, warm-up, action and stop times identical to the recording.
    $lines = Get-Content -LiteralPath $route
    $route = Join-Path $root "$Tag.bench"
    $lines -replace '^cheat god$', "cheat god`r`ncadence normal" -replace '^rec (.+)$', 'perf sample aa/$1' -replace '^stop$', 'perf stop' |
        Set-Content -LiteralPath $route -Encoding Ascii
}
& "$PSScriptRoot\run_perf_1440p.ps1" -ExePath $ExePath -GothicDir $GothicDir -BaseDir $BaseDir `
    -ContentDir $ContentDir -BenchPath $route -OutDir $out -Width 3840 -Height 2160

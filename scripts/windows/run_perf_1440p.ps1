<#
.SYNOPSIS
Runs an Jivat TestBench scenario at native 2560x1440 on Windows 11 without engine edits.

.DESCRIPTION
Windows PowerShell 5.1+ compatible launcher for Phase 0 1440p GPU pass and VRAM telemetry:
  1. Creates an isolated <OutDir>\run working directory with a clean Gothic.ini:
     [ENGINE] zMaxFps=0, [INTERNAL] vidResIndex=0, [SOUND] muted.
  2. Sets ALSOFT_DRIVERS=null, JIVAT_BASE, explicit non-empty JIVAT_CONTENT,
     JIVAT_BENCH_OUT, JIVAT_FRAME_PROFILE, JIVAT_GPU_PASSES=1,
     JIVAT_LOADPROBE=1, JIVAT_CLUSTER_LOD, and JIVAT_FAR_TILES.
  3. Starts nvidia-smi polling at -PollMs (default 250 ms, `-lms 250`) into <OutDir>\nvidia-smi.csv.
  4. Launches Gothic2Notr.exe, finds its visible window by PID, applies Win32
     WS_VISIBLE | WS_POPUP (0x90000000) and SetWindowPos(0, 0, Width, Height) so
     the Vulkan swapchain recreates at 2560x1440 even on a 1080p physical monitor,
     and verifies GetClientRect == Width x Height.
  5. Monitors PeakWorkingSet64 / PrivateMemorySize64, copies run\log.txt to
     <OutDir>\log.txt, checks [bench] drawable 2560x1440 and [bench] done, detects
     OOM / crash status, and writes <OutDir>\run_meta.json.

Example:
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\run_perf_1440p.ps1 `
    -ExePath .\Jivat\build\jivat\Gothic2Notr.exe `
    -GothicDir D:\Games\GothicII `
    -BaseDir D:\work\base-x1 `
    -ContentDir D:\work\empty-content `
    -BenchPath .\scripts\bench\perf-market.bench `
    -OutDir .\.bench-out\market-lod1
#>
[CmdletBinding()]
param(
    [string]$ExePath,
    [Parameter(Mandatory = $true)] [string]$GothicDir,
    [string]$BaseDir,
    [Parameter(Mandatory = $true)] [string]$ContentDir,
    [Parameter(Mandatory = $true)] [string]$BenchPath,
    [Parameter(Mandatory = $true)] [string]$OutDir,
    [ValidateSet('0', '1')] [string]$ClusterLod = '1',
    [ValidateSet('0', '1')] [string]$FarTiles = '1',
    [int]$Width = 2560,
    [int]$Height = 1440,
    [int]$PollMs = 250,
    [int]$TimeoutSec = 600,
    [string]$World = 'NEWWORLD.ZEN',
    [int[]]$AllowedPostBenchExitCodes = @()
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

function Format-Argument([string]$Value) {
    if ($Value -ne '' -and $Value -notmatch '[\s"]') { return $Value }
    $escaped = $Value -replace '(\\*)"', '$1$1\"'
    $escaped = $escaped -replace '(\\+)$', '$1$1'
    return '"' + $escaped + '"'
}

function Join-Arguments([string[]]$Arguments) {
    if ($null -eq $Arguments -or $Arguments.Count -eq 0) { return '' }
    return (@($Arguments | ForEach-Object { Format-Argument $_ }) -join ' ')
}

function Write-Utf8NoBom([string]$Path, [string]$Text) {
    $enc = New-Object System.Text.UTF8Encoding $false
    [System.IO.File]::WriteAllText($Path, $Text, $enc)
}

function Parse-OptionalDouble([string]$Text) {
    if ([string]::IsNullOrWhiteSpace($Text)) { return $null }
    $trimmed = $Text.Trim()
    if ($trimmed -eq '[N/A]' -or $trimmed -eq '[Not Supported]' -or $trimmed -eq 'N/A') {
        return $null
    }
    $val = 0.0
    $style = [System.Globalization.NumberStyles]::Float
    $culture = [System.Globalization.CultureInfo]::InvariantCulture
    if ([double]::TryParse($trimmed, $style, $culture, [ref]$val)) {
        if (-not [double]::IsNaN($val) -and -not [double]::IsInfinity($val)) {
            return $val
        }
    }
    return $null
}

function Find-NvidiaSmi {
    $cmd = Get-Command 'nvidia-smi.exe' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $cmd2 = Get-Command 'nvidia-smi' -ErrorAction SilentlyContinue
    if ($cmd2) { return $cmd2.Source }
    $candidates = @(
        (Join-Path $env:SystemRoot 'System32\nvidia-smi.exe'),
        (Join-Path $env:ProgramFiles 'NVIDIA Corporation\NVSMI\nvidia-smi.exe')
    )
    foreach ($cand in $candidates) {
        if ($cand -and (Test-Path -LiteralPath $cand -PathType Leaf)) {
            return $cand
        }
    }
    return $null
}

# Validate paths and non-empty JIVAT_CONTENT contract
if ([string]::IsNullOrWhiteSpace($ContentDir)) {
    throw 'ContentDir must be a non-empty directory path (pass an explicit empty directory for stock runs so user content is never implicitly loaded).'
}
if ($ExePath -and -not (Test-Path -LiteralPath $ExePath -PathType Leaf)) {
    throw "ExePath not found: $ExePath"
}
if (-not (Test-Path -LiteralPath $GothicDir -PathType Container)) {
    throw "GothicDir not found: $GothicDir"
}
if (-not (Test-Path -LiteralPath $ContentDir -PathType Container)) {
    throw "ContentDir not found: $ContentDir (create an explicit empty dir for stock runs or pass a populated content dir)"
}
if (-not (Test-Path -LiteralPath $BenchPath -PathType Leaf)) {
    throw "BenchPath not found: $BenchPath"
}
if ($Width -le 0 -or $Height -le 0) {
    throw "Width and Height must be positive integers (got ${Width}x${Height})"
}
if ($PollMs -lt 50) {
    throw "PollMs must be >= 50 (got $PollMs)"
}
if ($TimeoutSec -le 0) {
    throw "TimeoutSec must be > 0 (got $TimeoutSec)"
}

$gothicResolved = (Resolve-Path -LiteralPath $GothicDir).Path
. (Join-Path $PSScriptRoot 'ryzen-storage.ps1')
$runnerRoot = if ($env:RYZEN_WIN_ROOT) { $env:RYZEN_WIN_ROOT } else { 'D:\gothic-ai' }
$runnerRoot = [IO.Path]::GetFullPath($runnerRoot).TrimEnd('\')
$runnerOutput = [IO.Path]::GetFullPath($OutDir).StartsWith("$runnerRoot\", [StringComparison]::OrdinalIgnoreCase)
$scratch = if ($runnerOutput) { Open-RunnerTemp $runnerRoot }
$runtime = $null
try {
if (!$ExePath) {
    if (!$runnerOutput) { throw 'Pass -ExePath outside the Ryzen runner root' }
    $runtime = Join-Path $runnerRoot ("bench-" + [guid]::NewGuid().ToString('N'))
    & "$PSScriptRoot\..\build-engine.ps1" -BenchmarkOutput $runtime -Jobs 12
    $ExePath = Join-Path $runtime 'Gothic2Notr.exe'
}
$exeResolved = (Resolve-Path -LiteralPath $ExePath).Path
if (!$PSBoundParameters.ContainsKey('BaseDir')) {
    $BaseDir = Resolve-RunnerBase $runnerRoot $exeResolved $gothicResolved
    Assert-RunnerSpace $runnerRoot
}
if (!(Test-Path -LiteralPath $BaseDir -PathType Container)) { throw "BaseDir not found: $BaseDir" }
$baseResolved = (Resolve-Path -LiteralPath $BaseDir).Path
$contentResolved = (Resolve-Path -LiteralPath $ContentDir).Path
$benchResolved = (Resolve-Path -LiteralPath $BenchPath).Path

$newRun = !(Test-Path -LiteralPath $OutDir)
if ($newRun) {
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
}
$outResolved = (Resolve-Path -LiteralPath $OutDir).Path
$runDir = Join-Path $outResolved 'run'
if (-not (Test-Path -LiteralPath $runDir)) {
    New-Item -ItemType Directory -Path $runDir -Force | Out-Null
}

# Remove stale artifacts from any prior run in the same OutDir
foreach ($stale in @(
    (Join-Path $outResolved 'log.txt'),
    (Join-Path $outResolved 'bench.log'),
    (Join-Path $outResolved 'heartbeat.json'),
    (Join-Path $outResolved 'nvidia-smi.csv'),
    (Join-Path $outResolved 'nvidia-smi.err.txt'),
    (Join-Path $outResolved 'run_meta.json'),
    (Join-Path $outResolved 'frameprofile.csv'),
    (Join-Path $outResolved 'frameprofile.csv.gpu.csv'),
    (Join-Path $outResolved 'frameprofile.csv.texture.csv'),
    (Join-Path $outResolved 'frameprofile.csv.cadence.csv'),
    (Join-Path $outResolved 'streaming.csv'),
    (Join-Path $outResolved 'perf.csv'),
    (Join-Path $outResolved 'events.jsonl'),
    (Join-Path $outResolved 'perf_report.md'),
    (Join-Path $outResolved 'perf_report.json'),
    (Join-Path $runDir 'log.txt')
)) {
    if (Test-Path -LiteralPath $stale) {
        Remove-Item -LiteralPath $stale -Force
    }
}

# Write isolated clean Gothic.ini
$iniPath = Join-Path $runDir 'Gothic.ini'
$iniLines = @(
    '[ENGINE]',
    'zMaxFps=0',
    '[INTERNAL]',
    'vidResIndex=0',
    '[SOUND]',
    'soundVolume=0',
    'musicVolume=0',
    'musicEnabled=0',
    'worldSounds=0'
)
Write-Utf8NoBom $iniPath (($iniLines -join "`r`n") + "`r`n")

# Load Win32 P/Invoke helper once per PowerShell session
if (-not ([System.Management.Automation.PSTypeName]'GothicBenchWin32').Type) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class GothicBenchWin32
{
    public const int GWL_STYLE = -16;
    public const uint WS_POPUP = 0x80000000u;
    public const uint WS_VISIBLE = 0x10000000u;
    public const uint SWP_NOACTIVATE = 0x0010u;
    public const uint SWP_FRAMECHANGED = 0x0020u;

    [StructLayout(LayoutKind.Sequential)]
    public struct RECT
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    [DllImport("user32.dll")]
    private static extern bool IsWindowVisible(IntPtr hWnd);

    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW", SetLastError = true)]
    private static extern IntPtr GetWindowLongPtr64(IntPtr hWnd, int nIndex);

    [DllImport("user32.dll", EntryPoint = "SetWindowLongPtrW", SetLastError = true)]
    private static extern IntPtr SetWindowLongPtr64(IntPtr hWnd, int nIndex, IntPtr dwNewLong);

    [DllImport("user32.dll", EntryPoint = "GetWindowLongW", SetLastError = true)]
    private static extern int GetWindowLong32(IntPtr hWnd, int nIndex);

    [DllImport("user32.dll", EntryPoint = "SetWindowLongW", SetLastError = true)]
    private static extern int SetWindowLong32(IntPtr hWnd, int nIndex, int dwNewLong);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);

    [DllImport("user32.dll", SetLastError = true)]
    public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);

    public static IntPtr FindVisibleWindowByPid(int pid)
    {
        IntPtr found = IntPtr.Zero;
        uint targetPid = (uint)pid;
        EnumWindows(delegate(IntPtr hWnd, IntPtr lParam)
        {
            uint winPid = 0;
            GetWindowThreadProcessId(hWnd, out winPid);
            if (winPid == targetPid && IsWindowVisible(hWnd))
            {
                RECT rc;
                if (GetClientRect(hWnd, out rc) && (rc.Right - rc.Left) > 0 && (rc.Bottom - rc.Top) > 0)
                {
                    found = hWnd;
                    return false;
                }
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static bool ApplyPopupSize(IntPtr hWnd, int width, int height, out int clientW, out int clientH)
    {
        clientW = 0;
        clientH = 0;
        if (hWnd == IntPtr.Zero)
        {
            return false;
        }
        uint targetStyle = WS_VISIBLE | WS_POPUP;
        if (IntPtr.Size == 8)
        {
            SetWindowLongPtr64(hWnd, GWL_STYLE, new IntPtr(unchecked((long)targetStyle)));
        }
        else
        {
            SetWindowLong32(hWnd, GWL_STYLE, unchecked((int)targetStyle));
        }
        SetWindowPos(hWnd, IntPtr.Zero, 0, 0, width, height, SWP_FRAMECHANGED | SWP_NOACTIVATE);
        RECT rc;
        if (!GetClientRect(hWnd, out rc))
        {
            return false;
        }
        clientW = rc.Right - rc.Left;
        clientH = rc.Bottom - rc.Top;
        return (clientW == width && clientH == height);
    }

    public static bool CheckClientSize(IntPtr hWnd, int width, int height, out int clientW, out int clientH)
    {
        clientW = 0;
        clientH = 0;
        if (hWnd == IntPtr.Zero)
        {
            return false;
        }
        RECT rc;
        if (!GetClientRect(hWnd, out rc))
        {
            return false;
        }
        clientW = rc.Right - rc.Left;
        clientH = rc.Bottom - rc.Top;
        return (clientW == width && clientH == height);
    }
}
'@
}

$frameProfilePath = Join-Path $outResolved 'frameprofile.csv'
$smiCsvPath = Join-Path $outResolved 'nvidia-smi.csv'
$smiErrPath = Join-Path $outResolved 'nvidia-smi.err.txt'
$nvidiaSmiExe = Find-NvidiaSmi

$smiProc = $null
$gameProc = $null
$startedUtc = [DateTime]::UtcNow
$timedOut = $false
$peakWorkingSet = [int64]0
$peakPrivateBytes = [int64]0
$resizeApplied = $false
$clientVerified = $false
$lastClientW = 0
$lastClientH = 0

# PowerShell 5.1 can virtualize both SetWindowPos and GetClientRect. Use physical
# pixels for this thread only (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2).
$previousDpiContext = [GothicBenchWin32]::SetThreadDpiAwarenessContext([IntPtr](-4))
if ($previousDpiContext -eq [IntPtr]::Zero) {
    throw 'Unable to select physical pixels for benchmark window sizing'
}
try {
    if ($nvidiaSmiExe) {
        $smiArgs = @(
            '--query-gpu=timestamp,memory.used,memory.free,temperature.gpu,clocks.current.sm,utilization.gpu',
            '--format=csv,nounits',
            '-lms', "$PollMs"
        )
        $smiProc = Start-Process -FilePath $nvidiaSmiExe `
            -ArgumentList $smiArgs `
            -NoNewWindow `
            -RedirectStandardOutput $smiCsvPath `
            -RedirectStandardError $smiErrPath `
            -PassThru
    } else {
        Write-Warning 'nvidia-smi not found on PATH; VRAM external polling skipped.'
    }

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $exeResolved
    $psi.WorkingDirectory = $runDir
    $psi.Arguments = Join-Arguments @('-g', $gothicResolved, '-window', '-devmode', '-nomenu', '-w', $World, '-nointro')
    $psi.UseShellExecute = $false

    $psi.EnvironmentVariables.Remove('JIVAT_BENCH_KEEP')
    $psi.EnvironmentVariables.Remove('JIVAT_BENCH_REALTIME')
    $psi.EnvironmentVariables['ALSOFT_DRIVERS'] = 'null'
    $psi.EnvironmentVariables['TEMPEST_BACKGROUND'] = '0'
    $psi.EnvironmentVariables['JIVAT_BENCH_VISIBLE'] = '1'
    $psi.EnvironmentVariables['JIVAT_BENCH'] = $benchResolved
    $psi.EnvironmentVariables['JIVAT_BENCH_OUT'] = $outResolved
    $psi.EnvironmentVariables['JIVAT_FRAME_PROFILE'] = $frameProfilePath
    $psi.EnvironmentVariables['JIVAT_GPU_PASSES'] = '1'
    $psi.EnvironmentVariables['JIVAT_LOADPROBE'] = '1'
    $psi.EnvironmentVariables['JIVAT_BASE'] = $baseResolved
    $psi.EnvironmentVariables['JIVAT_CONTENT'] = $contentResolved
    $psi.EnvironmentVariables['JIVAT_CLUSTER_LOD'] = $ClusterLod
    $psi.EnvironmentVariables['JIVAT_FAR_TILES'] = $FarTiles

    $gameProc = [System.Diagnostics.Process]::Start($psi)
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSec)

    while (-not $gameProc.HasExited) {
        if ([DateTime]::UtcNow -ge $deadline) {
            $timedOut = $true
            try { $gameProc.Kill() } catch {}
            break
        }

        try {
            $gameProc.Refresh()
            if ($gameProc.PeakWorkingSet64 -gt $peakWorkingSet) {
                $peakWorkingSet = $gameProc.PeakWorkingSet64
            }
            if ($gameProc.PrivateMemorySize64 -gt $peakPrivateBytes) {
                $peakPrivateBytes = $gameProc.PrivateMemorySize64
            }
        } catch {}

        $hwnd = [GothicBenchWin32]::FindVisibleWindowByPid($gameProc.Id)
        if ($hwnd -eq [IntPtr]::Zero) {
            try {
                if ($gameProc.MainWindowHandle -ne [IntPtr]::Zero) {
                    $hwnd = $gameProc.MainWindowHandle
                }
            } catch {}
        }

        if ($hwnd -ne [IntPtr]::Zero) {
            $cw = 0
            $ch = 0
            $sizeOk = [GothicBenchWin32]::CheckClientSize($hwnd, $Width, $Height, [ref]$cw, [ref]$ch)
            if (-not $resizeApplied -or -not $sizeOk) {
                $appliedOk = [GothicBenchWin32]::ApplyPopupSize($hwnd, $Width, $Height, [ref]$cw, [ref]$ch)
                $resizeApplied = $true
                if ($appliedOk) {
                    $clientVerified = $true
                }
            } else {
                $clientVerified = $true
            }
            $lastClientW = $cw
            $lastClientH = $ch
        }

        Start-Sleep -Milliseconds $PollMs
    }

    if ($null -ne $gameProc) {
        $gameProc.WaitForExit()
        try {
            $gameProc.Refresh()
            if ($gameProc.PeakWorkingSet64 -gt $peakWorkingSet) {
                $peakWorkingSet = $gameProc.PeakWorkingSet64
            }
            if ($gameProc.PrivateMemorySize64 -gt $peakPrivateBytes) {
                $peakPrivateBytes = $gameProc.PrivateMemorySize64
            }
        } catch {}
    }
} finally {
    [void][GothicBenchWin32]::SetThreadDpiAwarenessContext($previousDpiContext)
    if ($null -ne $smiProc) {
        try {
            if (-not $smiProc.HasExited) {
                $smiProc.Kill()
                $smiProc.WaitForExit(3000) | Out-Null
            }
        } catch {}
        $smiProc.Dispose()
    }
}

$finishedUtc = [DateTime]::UtcNow
$durationSec = [Math]::Round(($finishedUtc - $startedUtc).TotalSeconds, 3)
$exitCode = if ($null -ne $gameProc) { $gameProc.ExitCode } else { -1 }

# Copy run\log.txt to OutDir\log.txt
$runLogPath = Join-Path $runDir 'log.txt'
$outLogPath = Join-Path $outResolved 'log.txt'
if (Test-Path -LiteralPath $runLogPath -PathType Leaf) {
    Copy-Item -LiteralPath $runLogPath -Destination $outLogPath -Force
}

# Inspect log.txt and bench.log
$drawableHistory = New-Object System.Collections.Generic.List[string]
$benchDone = $false
$oomDetected = $false
$oomReasons = New-Object System.Collections.Generic.List[string]
$oomRegex = 'VK_ERROR_OUT_OF_DEVICE_MEMORY|VK_ERROR_OUT_OF_HOST_MEMORY|OutOfDeviceMemory|OutOfHostMemory|\bout of (?:device |video |gpu )?memory\b|std::bad_alloc'

$benchLogPath = Join-Path $outResolved 'bench.log'
foreach ($logFile in @($outLogPath, $benchLogPath)) {
    if (Test-Path -LiteralPath $logFile -PathType Leaf) {
        $lines = Get-Content -LiteralPath $logFile -ErrorAction SilentlyContinue
        if ($null -ne $lines) {
            foreach ($line in $lines) {
                if ($line -match '\[bench\]\s+drawable\s+(\d+x\d+)') {
                    $drawableHistory.Add($Matches[1])
                }
                if ($line -match '\[bench\]\s+done\b' -or $line.Trim() -eq 'done') {
                    $benchDone = $true
                }
                if ($line -match $oomRegex) {
                    $oomDetected = $true
                    $oomReasons.Add("$(Split-Path -Leaf $logFile): $($line.Trim())")
                }
            }
        }
    }
}

$expectedDrawable = "${Width}x${Height}"
$finalDrawable = if ($drawableHistory.Count -gt 0) { $drawableHistory[$drawableHistory.Count - 1] } else { $null }
$drawableVerified = ($finalDrawable -eq $expectedDrawable)

$frameProfileReady = (Test-Path -LiteralPath $frameProfilePath -PathType Leaf) -and ((Get-Item -LiteralPath $frameProfilePath).Length -gt 0)
$gpuProfilePath = Join-Path $outResolved 'frameprofile.csv.gpu.csv'
$gpuProfileReady = (Test-Path -LiteralPath $gpuProfilePath -PathType Leaf) -and ((Get-Item -LiteralPath $gpuProfilePath).Length -gt 0)
$postBenchExitAllowed = (
    ($exitCode -ne 0) -and
    ($null -ne $AllowedPostBenchExitCodes) -and
    ($AllowedPostBenchExitCodes -contains $exitCode) -and
    $benchDone -and
    $drawableVerified -and
    (-not $oomDetected) -and
    (-not $timedOut) -and
    $frameProfileReady -and
    $gpuProfileReady
)

# Summarize nvidia-smi.csv if present
$smiSamples = 0
$smiPeakUsed = $null
$smiSumUsed = 0.0
$smiValidUsed = 0

if (Test-Path -LiteralPath $smiCsvPath -PathType Leaf) {
    $csvRows = Import-Csv -LiteralPath $smiCsvPath -ErrorAction SilentlyContinue
    if ($csvRows) {
        foreach ($row in $csvRows) {
            $smiSamples++
            $usedProp = $row.PSObject.Properties | Where-Object { $_.Name -like 'memory.used*' } | Select-Object -First 1
            if ($null -ne $usedProp) {
                $val = Parse-OptionalDouble ([string]$usedProp.Value)
                if ($null -ne $val) {
                    $smiValidUsed++
                    $smiSumUsed += $val
                    if ($null -eq $smiPeakUsed -or $val -gt $smiPeakUsed) {
                        $smiPeakUsed = $val
                    }
                }
            }
        }
    }
}
$smiMeanUsed = if ($smiValidUsed -gt 0) { [Math]::Round($smiSumUsed / $smiValidUsed, 2) } else { $null }

$meta = [ordered]@{
    schema_version = 1
    exe_path = $exeResolved
    gothic_dir = $gothicResolved
    base_dir = $baseResolved
    content_dir = $contentResolved
    bench_path = $benchResolved
    out_dir = $outResolved
    world = $World
    width = $Width
    height = $Height
    cluster_lod = $ClusterLod
    far_tiles = $FarTiles
    poll_ms = $PollMs
    timeout_sec = $TimeoutSec
    started_utc = $startedUtc.ToString('o')
    finished_utc = $finishedUtc.ToString('o')
    duration_s = $durationSec
    exit_code = $exitCode
    post_bench_exit_allowed = [bool]$postBenchExitAllowed
    timed_out = $timedOut
    bench_done = $benchDone
    resize_applied = $resizeApplied
    win32_client_verified = $clientVerified
    last_win32_client = "${lastClientW}x${lastClientH}"
    drawable_verified = $drawableVerified
    final_drawable = $finalDrawable
    drawable_history = [string[]]$drawableHistory.ToArray()
    oom_detected = $oomDetected
    oom_reasons = [string[]]$oomReasons.ToArray()
    peak_working_set_bytes = $peakWorkingSet
    peak_private_bytes = $peakPrivateBytes
    nvidia_smi_samples = $smiSamples
    nvidia_smi_peak_used_mib = $smiPeakUsed
    nvidia_smi_mean_used_mib = $smiMeanUsed
}

$metaPath = Join-Path $outResolved 'run_meta.json'
if ($runnerOutput -and $newRun) {
    $meta['ryzen_archive_id'] = [guid]::NewGuid().ToString('N')
}
Write-Utf8NoBom $metaPath (($meta | ConvertTo-Json -Depth 6) + "`n")

Write-Host "run_perf_1440p: exit=$exitCode duration=${durationSec}s drawable=$finalDrawable done=$benchDone oom=$oomDetected post_bench_exit_allowed=$postBenchExitAllowed smi_peak_mib=$smiPeakUsed out=$outResolved"

if ($timedOut) {
    throw "Gothic2Notr.exe timed out after ${TimeoutSec}s (artifacts preserved in $outResolved)"
}
if ($oomDetected) {
    [Console]::Error.WriteLine("OOM detected during run (exit=$exitCode, peak_vram_mib=$smiPeakUsed). Artifacts preserved in $outResolved")
    if ($exitCode -ne 0) { exit $exitCode }
    exit 1
}
if (-not $drawableVerified) {
    throw "[bench] drawable $expectedDrawable not found as final drawable in log.txt (found: $finalDrawable)"
}
if (($exitCode -ne 0 -and -not $postBenchExitAllowed) -or -not $benchDone) {
    throw "Run did not complete cleanly (exit_code=$exitCode, bench_done=$benchDone, post_bench_exit_allowed=$postBenchExitAllowed). Inspect $outLogPath"
}

exit 0
} finally {
    Close-RunnerTemp $scratch
    if ($runtime -and (Test-Path -LiteralPath $runtime)) {
        Remove-Item -LiteralPath $runtime -Recurse -Force
    }
}

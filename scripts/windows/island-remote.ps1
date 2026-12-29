<#
.SYNOPSIS
Remote Windows build and acceptance runner for scripts/island.sh (called via scripts/ryzen_win.py).
ASCII-only for Windows PowerShell 5.1 compatibility.
Exit codes: 0 = ok, 1 = build/contract/program failure, 76 = stand/infrastructure failure.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)] [ValidateSet('build', 'run', 'stop-trace')] [string]$Action,
    [Parameter(Mandatory = $true)] [string]$StateDir,
    [Parameter(Mandatory = $true)] [string]$RunDir,
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9_.-]*$')] [string]$Target,
    [switch]$Benchmark,
    [int]$Jobs = 12,
    [int]$TimeoutSec = 600
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'ryzen-storage.ps1')

function Find-Ffmpeg {
    $cmd = Get-Command ffmpeg.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $patterns = @(
        (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages\Gyan.FFmpeg*\*\bin\ffmpeg.exe'),
        'D:\Games\GothicAI-Tools\ffmpeg*\bin\ffmpeg.exe',
        'C:\ffmpeg\bin\ffmpeg.exe',
        'D:\ffmpeg\bin\ffmpeg.exe',
        'C:\ProgramData\chocolatey\bin\ffmpeg.exe'
    )
    foreach ($pattern in $patterns) {
        $match = @(Get-ChildItem -Path $pattern -File -ErrorAction SilentlyContinue | Sort-Object FullName -Descending) | Select-Object -First 1
        if ($match) { return $match.FullName }
    }
    return $null
}

function Get-VulkanImplicitManifests {
    $list = @()
    foreach ($regPath in 'HKLM:\SOFTWARE\Khronos\Vulkan\ImplicitLayers', 'HKLM:\SOFTWARE\Khronos\Vulkan\ExplicitLayers') {
        if (Test-Path -LiteralPath $regPath) {
            $item = Get-Item -LiteralPath $regPath -ErrorAction SilentlyContinue
            if ($item) {
                foreach ($name in $item.GetValueNames()) {
                    if ($name -and $name.EndsWith('.json', [System.StringComparison]::OrdinalIgnoreCase)) {
                        $list += $name
                    }
                }
            }
        }
    }
    return @($list | Sort-Object -Unique)
}

function Get-DosDeviceMap {
    $typeDef = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class GothicDosDevices {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern uint QueryDosDeviceW(string lpDeviceName, StringBuilder lpTargetPath, uint ucchMax);

    public static Dictionary<string, string> Map() {
        var result = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var buf = new StringBuilder(1024);
        for (char c = 'A'; c <= 'Z'; c++) {
            string drive = c + ":";
            buf.Clear();
            uint n = QueryDosDeviceW(drive, buf, (uint)buf.Capacity);
            if (n > 0) {
                string target = buf.ToString();
                int nul = target.IndexOf('\0');
                if (nul >= 0) target = target.Substring(0, nul);
                if (target.Length > 0 && !result.ContainsKey(target)) {
                    result[target] = drive;
                }
            }
        }
        return result;
    }
}
'@
    if (-not ('GothicDosDevices' -as [type])) {
        Add-Type -TypeDefinition $typeDef -Language CSharp
    }
    $raw = [GothicDosDevices]::Map()
    $out = [ordered]@{}
    foreach ($k in ($raw.Keys | Sort-Object)) {
        $out[$k] = $raw[$k]
    }
    return $out
}

# logman can leave the session running, and its log then lacks the buffers still in memory.
# ControlTrace returns after the final flush, with a status and the loss counters.
function Stop-EtwSession([string]$Name) {
    $controlCode = @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

public static class GothicEtwControl {
    private const uint EVENT_TRACE_CONTROL_STOP = 1;
    private const int NameBytes = 2048;

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_TRACE_PROPERTIES {
        public uint WnodeBufferSize;
        public uint ProviderId;
        public ulong HistoricalContext;
        public long TimeStamp;
        public Guid Guid;
        public uint ClientContext;
        public uint Flags;
        public uint BufferSize;
        public uint MinimumBuffers;
        public uint MaximumBuffers;
        public uint MaximumFileSize;
        public uint LogFileMode;
        public uint FlushTimer;
        public uint EnableFlags;
        public int AgeLimit;
        public uint NumberOfBuffers;
        public uint FreeBuffers;
        public uint EventsLost;
        public uint BuffersWritten;
        public uint LogBuffersLost;
        public uint RealTimeBuffersLost;
        public IntPtr LoggerThreadId;
        public uint LogFileNameOffset;
        public uint LoggerNameOffset;
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)]
    private static extern uint ControlTraceW(ulong traceHandle, string instanceName, IntPtr properties, uint controlCode);

    // Returns the lost events and the lost buffers of the whole session.
    public static uint[] Stop(string name) {
        int header = Marshal.SizeOf(typeof(EVENT_TRACE_PROPERTIES));
        int size = header + 2 * NameBytes;
        IntPtr buffer = Marshal.AllocHGlobal(size);
        try {
            Marshal.Copy(new byte[size], 0, buffer, size);
            var properties = new EVENT_TRACE_PROPERTIES {
                WnodeBufferSize = (uint)size,
                LogFileNameOffset = (uint)header,
                LoggerNameOffset = (uint)(header + NameBytes)
            };
            Marshal.StructureToPtr(properties, buffer, false);
            uint status = ControlTraceW(0, name, buffer, EVENT_TRACE_CONTROL_STOP);
            if (status != 0) throw new Win32Exception((int)status);
            properties = (EVENT_TRACE_PROPERTIES)Marshal.PtrToStructure(buffer, typeof(EVENT_TRACE_PROPERTIES));
            return new uint[] { properties.EventsLost, properties.LogBuffersLost };
        } finally {
            Marshal.FreeHGlobal(buffer);
        }
    }
}
'@
    if (-not ('GothicEtwControl' -as [type])) {
        Add-Type -TypeDefinition $controlCode -Language CSharp
    }
    $lost = [GothicEtwControl]::Stop($Name)
    return [ordered]@{ events = $lost[0]; buffers = $lost[1] }
}

# A cancelled or timed out queue job is killed before its finally block, and the
# machine-wide session keeps writing. The session name holds the runner's PID.
function Stop-AbandonedEtwSessions {
    foreach ($line in @(& logman.exe query -ets)) {
        if ($line -notmatch '^(gothic_island_(\d+))\s') { continue }
        $name = $Matches[1]
        $owner = Get-Process -Id ([int]$Matches[2]) -ErrorAction SilentlyContinue
        if ($owner -and $owner.ProcessName -eq 'powershell' -and $owner.Id -ne $PID) { continue }
        try { Stop-EtwSession $name | Out-Null } catch {
            # 4201: another runner has stopped the session since the query.
            if ($_.Exception.GetBaseException().NativeErrorCode -ne 4201) { throw }
            continue
        }
        [Console]::Error.WriteLine("island: stopped the abandoned ETW session $name")
    }
}

# The trace covers the whole machine, so its raw log must not wait for a slow work
# drive that a copy or a build keeps busy. Every run deletes its own log.
function Get-EtwLogPath([string]$Run) {
    return Join-Path $env:SystemRoot "Temp\gothic_island_$Run.etl"
}

function Parse-EtwTrace([string]$EtlPath, [uint32]$RootPid) {
    $etwCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public sealed class GothicEtwResult {
    public uint[] Pids;
    public int ProcEvents;
    public int FileEvents;
    public List<string> Lines = new List<string>();
}

public static class GothicEtwReader {
    private static readonly Guid KernelProcessGuid = new Guid("22fb2cd6-0e7b-422b-a0c7-2fad1fd0e716");
    private static readonly Guid KernelFileGuid    = new Guid("edd08927-9cc4-4e65-b970-c2560fb5c289");

    private const uint PROCESS_TRACE_MODE_EVENT_RECORD = 0x10000000;
    private const uint ERROR_SUCCESS = 0;

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_DESCRIPTOR {
        public ushort Id;
        public byte Version;
        public byte Channel;
        public byte Level;
        public byte Opcode;
        public ushort Task;
        public ulong Keyword;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_HEADER {
        public ushort Size;
        public ushort HeaderType;
        public ushort Flags;
        public ushort EventProperty;
        public uint ThreadId;
        public uint ProcessId;
        public long TimeStamp;
        public Guid ProviderId;
        public EVENT_DESCRIPTOR EventDescriptor;
        public ulong ProcessorTime;
        public Guid ActivityId;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ETW_BUFFER_CONTEXT {
        public byte ProcessorNumber;
        public byte Alignment;
        public ushort LoggerId;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_RECORD {
        public EVENT_HEADER EventHeader;
        public ETW_BUFFER_CONTEXT BufferContext;
        public ushort ExtendedDataCount;
        public ushort UserDataLength;
        public IntPtr ExtendedData;
        public IntPtr UserData;
        public IntPtr UserContext;
    }

    private delegate void EventRecordCallback(ref EVENT_RECORD record);

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_TRACE_HEADER {
        public ushort Size;
        public ushort FieldTypeFlags;
        public uint Version;
        public uint ThreadId;
        public uint ProcessId;
        public long TimeStamp;
        public Guid Guid;
        public uint KernelTime;
        public uint UserTime;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct EVENT_TRACE {
        public EVENT_TRACE_HEADER Header;
        public uint InstanceId;
        public uint ParentInstanceId;
        public Guid ParentGuid;
        public IntPtr MofData;
        public uint MofLength;
        public uint BufferContext;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct TIME_ZONE_INFORMATION {
        public int Bias;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 32)]
        public ushort[] StandardName;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
        public ushort[] StandardDate;
        public int StandardBias;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 32)]
        public ushort[] DaylightName;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
        public ushort[] DaylightDate;
        public int DaylightBias;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct TRACE_LOGFILE_HEADER {
        public uint BufferSize;
        public uint Version;
        public uint ProviderVersion;
        public uint NumberOfProcessors;
        public long EndTime;
        public uint TimerResolution;
        public uint MaximumFileSize;
        public uint LogFileMode;
        public uint BuffersWritten;
        public uint StartBuffers;
        public uint PointerSize;
        public uint EventsLost;
        public uint CpuSpeedInMHz;
        public IntPtr LoggerName;
        public IntPtr LogFileName;
        public TIME_ZONE_INFORMATION TimeZone;
        public long BootTime;
        public long PerfFreq;
        public long StartTime;
        public uint ReservedFlags;
        public uint BuffersLost;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct EVENT_TRACE_LOGFILE {
        [MarshalAs(UnmanagedType.LPWStr)] public string LogFileName;
        [MarshalAs(UnmanagedType.LPWStr)] public string LoggerName;
        public long CurrentTime;
        public uint BuffersRead;
        public uint ProcessTraceMode;
        public EVENT_TRACE CurrentEvent;
        public TRACE_LOGFILE_HEADER LogfileHeader;
        public IntPtr BufferCallback;
        public uint BufferSize;
        public uint Filled;
        public uint EventsLost;
        public EventRecordCallback EventRecordCallback;
        public uint IsKernelTrace;
        public IntPtr Context;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct PROPERTY_DATA_DESCRIPTOR {
        public ulong PropertyName;
        public uint ArrayIndex;
        public uint Reserved;
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern ulong OpenTraceW(ref EVENT_TRACE_LOGFILE logFile);

    [DllImport("advapi32.dll")]
    private static extern uint ProcessTrace(ulong[] handleArray, uint handleCount, IntPtr startTime, IntPtr endTime);

    [DllImport("advapi32.dll")]
    private static extern uint CloseTrace(ulong traceHandle);

    [DllImport("tdh.dll")]
    private static extern uint TdhGetPropertySize(ref EVENT_RECORD pEvent, uint tdhContextCount, IntPtr pTdhContext, uint propertyDataCount, ref PROPERTY_DATA_DESCRIPTOR pPropertyData, out uint pPropertySize);

    [DllImport("tdh.dll")]
    private static extern uint TdhGetProperty(ref EVENT_RECORD pEvent, uint tdhContextCount, IntPtr pTdhContext, uint propertyDataCount, ref PROPERTY_DATA_DESCRIPTOR pPropertyData, uint bufferSize, byte[] pBuffer);

    private static byte[] GetPropBytes(ref EVENT_RECORD rec, string name) {
        IntPtr namePtr = Marshal.StringToHGlobalUni(name);
        try {
            var desc = new PROPERTY_DATA_DESCRIPTOR { PropertyName = (ulong)namePtr.ToInt64(), ArrayIndex = 0xFFFFFFFF, Reserved = 0 };
            uint size;
            if (TdhGetPropertySize(ref rec, 0, IntPtr.Zero, 1, ref desc, out size) != ERROR_SUCCESS || size == 0 || size > 65536) return null;
            byte[] buf = new byte[size];
            if (TdhGetProperty(ref rec, 0, IntPtr.Zero, 1, ref desc, size, buf) != ERROR_SUCCESS) return null;
            return buf;
        } finally {
            Marshal.FreeHGlobal(namePtr);
        }
    }

    private static string GetUnicodeProp(ref EVENT_RECORD rec, string name) {
        byte[] buf = GetPropBytes(ref rec, name);
        if (buf == null) return null;
        string s = Encoding.Unicode.GetString(buf);
        int nul = s.IndexOf('\0');
        return nul >= 0 ? s.Substring(0, nul) : s;
    }

    private static uint GetUInt32Prop(ref EVENT_RECORD rec, string name, uint fallback) {
        byte[] buf = GetPropBytes(ref rec, name);
        if (buf == null || buf.Length < 4) return fallback;
        return BitConverter.ToUInt32(buf, 0);
    }

    private static ulong GetPtrProp(ref EVENT_RECORD rec, string name) {
        byte[] buf = GetPropBytes(ref rec, name);
        if (buf == null) return 0;
        if (buf.Length >= 8) return BitConverter.ToUInt64(buf, 0);
        if (buf.Length >= 4) return BitConverter.ToUInt32(buf, 0);
        return 0;
    }

    private static string JsonEscape(string s) {
        var sb = new StringBuilder(s.Length + 8);
        foreach (char c in s) {
            if (c == '\\') sb.Append("\\\\");
            else if (c == '"') sb.Append("\\\"");
            else if (c == '\r') sb.Append("\\r");
            else if (c == '\n') sb.Append("\\n");
            else if (c == '\t') sb.Append("\\t");
            else if (c < 0x20) sb.AppendFormat("\\u{0:x4}", (int)c);
            else sb.Append(c);
        }
        return sb.ToString();
    }

    public static GothicEtwResult Read(string etlPath, uint rootPid) {
        var pids = new HashSet<uint> { rootPid };
        var fileObjects = new Dictionary<ulong, string>();
        var res = new GothicEtwResult();

        EventRecordCallback pass1 = (ref EVENT_RECORD rec) => {
            if (rec.EventHeader.ProviderId != KernelProcessGuid) return;
            if (rec.EventHeader.EventDescriptor.Id == 1) {
                uint cpid = GetUInt32Prop(ref rec, "ProcessID", 0);
                uint ppid = GetUInt32Prop(ref rec, "ParentProcessID", 0);
                if (pids.Contains(ppid) || cpid == rootPid) pids.Add(cpid);
            }
        };
        var lf1 = new EVENT_TRACE_LOGFILE {
            LogFileName = etlPath,
            ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD,
            EventRecordCallback = pass1
        };
        ulong h1 = OpenTraceW(ref lf1);
        if (h1 == ulong.MaxValue) throw new Exception("OpenTraceW pass1 failed: " + Marshal.GetLastWin32Error());
        try { ProcessTrace(new ulong[] { h1 }, 1, IntPtr.Zero, IntPtr.Zero); } finally { CloseTrace(h1); }

        EventRecordCallback pass2 = (ref EVENT_RECORD rec) => {
            Guid prov = rec.EventHeader.ProviderId;
            ushort id = rec.EventHeader.EventDescriptor.Id;
            if (prov == KernelProcessGuid) {
                if (id == 1) {
                    uint cpid = GetUInt32Prop(ref rec, "ProcessID", 0);
                    uint ppid = GetUInt32Prop(ref rec, "ParentProcessID", 0);
                    if (pids.Contains(cpid)) {
                        string img = GetUnicodeProp(ref rec, "ImageName") ?? "";
                        res.ProcEvents++;
                        res.Lines.Add("{\"kind\":\"process_start\",\"pid\":" + cpid + ",\"ppid\":" + ppid + ",\"image\":\"" + JsonEscape(img) + "\"}");
                    }
                } else if (id == 2) {
                    uint epid = GetUInt32Prop(ref rec, "ProcessID", 0);
                    if (pids.Contains(epid)) {
                        int code = (int)GetUInt32Prop(ref rec, "ExitCode", 0);
                        res.ProcEvents++;
                        res.Lines.Add("{\"kind\":\"process_exit\",\"pid\":" + epid + ",\"exit_code\":" + code + "}");
                    }
                }
            } else if (prov == KernelFileGuid) {
                uint pid = rec.EventHeader.ProcessId;
                if (!pids.Contains(pid)) return;
                if (id != 10 && id != 11 && id != 12 && id != 20 && id != 26 && id != 27 && id != 30) return;
                string raw = GetUnicodeProp(ref rec, "FileName") ?? GetUnicodeProp(ref rec, "OpenPath") ?? GetUnicodeProp(ref rec, "FilePath");
                if (string.IsNullOrEmpty(raw)) return;
                ulong fo = GetPtrProp(ref rec, "FileObject");
                string full = raw;
                if (id == 12 || id == 10 || id == 30) {
                    if (fo != 0) fileObjects[fo] = raw;
                } else if (id == 20 && fo != 0 && fileObjects.ContainsKey(fo)) {
                    string dir = fileObjects[fo].TrimEnd('\\');
                    full = (raw != "*") ? (dir + "\\" + raw) : dir;
                }
                res.FileEvents++;
                res.Lines.Add("{\"kind\":\"file\",\"id\":" + id + ",\"pid\":" + pid + ",\"path\":\"" + JsonEscape(full) + "\"}");
            }
        };
        var lf2 = new EVENT_TRACE_LOGFILE {
            LogFileName = etlPath,
            ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD,
            EventRecordCallback = pass2
        };
        ulong h2 = OpenTraceW(ref lf2);
        if (h2 == ulong.MaxValue) throw new Exception("OpenTraceW pass2 failed: " + Marshal.GetLastWin32Error());
        try { ProcessTrace(new ulong[] { h2 }, 1, IntPtr.Zero, IntPtr.Zero); } finally { CloseTrace(h2); }

        var arr = new List<uint>(pids);
        arr.Sort();
        res.Pids = arr.ToArray();
        return res;
    }
}
'@
    if (-not ('GothicEtwReader' -as [type])) {
        Add-Type -TypeDefinition $etwCode -Language CSharp
    }
    return [GothicEtwReader]::Read($EtlPath, $RootPid)
}

function Invoke-StepToLog([string]$File, [string[]]$Arguments, [string]$LogFile) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $File
    $psi.Arguments = Join-Arguments $Arguments
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    $proc = [System.Diagnostics.Process]::Start($psi)
    $stderrTask = $proc.StandardError.ReadToEndAsync()
    $stdout = $proc.StandardOutput.ReadToEnd()
    $proc.WaitForExit()
    $combined = $stdout + $stderrTask.Result
    [System.IO.File]::WriteAllText($LogFile, $combined, [System.Text.Encoding]::UTF8)
    return $proc.ExitCode
}

if ($Action -eq 'stop-trace') {
    # The cancelled job may take a few seconds to die. Its session holds the log open.
    $etl = Get-EtwLogPath (Split-Path -Leaf $RunDir)
    foreach ($attempt in 1..30) {
        try {
            Stop-AbandonedEtwSessions
            if (Test-Path -LiteralPath $etl) { Remove-Item -LiteralPath $etl -Force }
            exit 0
        } catch { $problem = $_ }
        Start-Sleep -Seconds 1
    }
    [Console]::Error.WriteLine($problem)
    exit 76
}

try {
    $scratch = Open-RunnerTemp (Split-Path -Parent (Split-Path -Parent $StateDir))
} catch { [Console]::Error.WriteLine($_); exit 76 }
try {
if ($Action -eq 'build') {
    $vcvars = Find-VisualStudio
    if (-not $vcvars) { Write-Error 'island: Visual Studio x64 C++ tools missing'; exit 76 }
    $vulkan = Find-VulkanSdk
    if (-not $vulkan) { Write-Error 'island: Vulkan SDK missing'; exit 76 }
    $git = Find-Git
    if (-not $git) { Write-Error 'island: Git missing'; exit 76 }

    Import-VsEnvironment $vcvars
    $env:VULKAN_SDK = $vulkan
    $env:PATH = "$(Join-Path $vulkan 'Bin');$(Split-Path -Parent $git);$env:PATH"

    foreach ($tool in 'cl.exe', 'cmake.exe', 'ninja.exe', 'glslangValidator.exe', 'git.exe') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            Write-Error "island: missing build tool: $tool"
            exit 76
        }
    }

    $source = Join-Path $StateDir 'source\Jivat'
    $cmakeExe = (Get-Command cmake.exe).Source
    $options = @(Get-RunnerOptions RelWithDebInfo -Benchmark:$Benchmark -Tools:([bool]$Target))
    try {
        $build = Get-RunnerBuildDirectory $StateDir $source $options
        $cfgArgs = @('-S', $source, '-B', $build, '-G', 'Ninja') + $options + (Get-RunnerCompilerFlags $StateDir)
    } catch { [Console]::Error.WriteLine($_); exit 76 }

    $cfgLog = Join-Path $StateDir 'configure.log'
    $cfgCode = Invoke-StepToLog $cmakeExe $cfgArgs $cfgLog
    if ($cfgCode -ne 0) {
        Get-Content -LiteralPath $cfgLog -Tail 80 -ErrorAction SilentlyContinue | Write-Output
        exit 76
    }

    $buildLog = Join-Path $StateDir 'build.log'
    $targets = @('engine-island', 'gothic-island-program-test')
    if ($Target) { $targets = @($Target) }
    if ($Target -eq 'Gothic2Notr') { $targets += 'content-convert' }
    $buildArgs = @('--build', $build, '--target') + $targets + @('--parallel', "$Jobs")
    $buildCode = Invoke-StepToLog $cmakeExe $buildArgs $buildLog
    if ($buildCode -ne 0) {
        Get-Content -LiteralPath $buildLog -Tail 80 -ErrorAction SilentlyContinue | Write-Output
    }
    # Also after a failure: stale objects are a likely reason for a link error.
    try { Assert-RunnerDeps $build } catch { [Console]::Error.WriteLine($_); exit 76 }
    if ($buildCode -ne 0) { exit 1 }
    & (Get-RunnerCompilerCache $StateDir) --show-stats
    if ($Target) {
        if ($Target -notlike 'check-*') {
            foreach ($exe in $targets) { Copy-RunnerTarget $build $exe $RunDir }
            if ($Target -eq 'engine-island') { Copy-Item "$build\island" $RunDir -Recurse }
            Write-Host "Ryzen: runtime $RunDir"
        }
        exit 0
    }

    $testExe = Join-Path $build 'jivat\gothic-island-program-test.exe'
    if (-not (Test-Path -LiteralPath $testExe)) {
        Write-Error "island: missing test binary: $testExe"
        exit 1
    }
    $testCode = Invoke-Console $testExe @()
    if ($testCode -ne 0) { exit 1 }
    exit 0
}

# Action == run
# NGX probes files outside the isolated roots and can block in telemetry shutdown in Session 0.
# Prefer the configured build over a possibly stale DLL. Staged binaries may lack a CMake cache.
$cache = Join-Path $StateDir 'build\CMakeCache.txt'
$dlss = Test-Path -LiteralPath (Join-Path $StateDir 'build\jivat\nvngx_dlss.dll') -PathType Leaf
if (Test-Path -LiteralPath $cache -PathType Leaf) {
    $option = Select-String -LiteralPath $cache -Pattern '^TEMPEST_BUILD_DLSS:[^=]+=' | Select-Object -First 1
    if ($option) {
        $dlss = $option.Line -notmatch '=(OFF|NO|FALSE|N|0|IGNORE|NOTFOUND|.*-NOTFOUND|)$'
    }
}
if ($dlss) {
    [Console]::Error.WriteLine('island: isolation requires -DTEMPEST_BUILD_DLSS=OFF. Check DLSS in the game on the Windows desktop.')
    exit 76
}

$ffmpeg = Find-Ffmpeg
if (-not $ffmpeg) { Write-Error 'island: ffmpeg.exe missing'; exit 76 }
if (-not (Get-Command logman.exe -ErrorAction SilentlyContinue)) { Write-Error 'island: logman.exe missing'; exit 76 }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { Write-Error 'island: ETW kernel file tracing requires an elevated administrator SSH session'; exit 76 }

$binaryDir = Join-Path $StateDir 'build\jivat'
$islandExe = Join-Path $binaryDir 'engine-island.exe'
$islandDataSrc = Join-Path $StateDir 'build\island'
$routeSrc = Join-Path $StateDir 'source\Jivat\island\scripts\route.txt'
foreach ($req in $islandExe, $islandDataSrc, $routeSrc) {
    if (-not (Test-Path -LiteralPath $req)) { Write-Error "island: missing build output: $req"; exit 76 }
}

$homeDir = Join-Path $RunDir 'home'
$outputDir = Join-Path $RunDir 'output'
$framesDir = Join-Path $RunDir 'frames'
$dataDir = Join-Path $RunDir 'data'
$routeFile = Join-Path $RunDir 'route.txt'

foreach ($d in $RunDir, $homeDir, (Join-Path $homeDir 'AppData\Roaming'), (Join-Path $homeDir 'AppData\Local'),
               (Join-Path $homeDir 'Temp'), (Join-Path $homeDir 'cache\nv'), $outputDir, $framesDir) {
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}
Copy-Item -LiteralPath $islandDataSrc -Destination $dataDir -Recurse -Force
Copy-Item -LiteralPath $routeSrc -Destination $routeFile -Force

$sessName = "gothic_island_$PID"
$etlPath = Get-EtwLogPath (Split-Path -Leaf $RunDir)
$programLog = Join-Path $outputDir 'program.log'
$eventsPath = Join-Path $outputDir 'events.jsonl'
$censusPath = Join-Path $outputDir 'census.json'
$traceGzPath = Join-Path $outputDir 'etw-trace.jsonl.gz'
$reportPath = Join-Path $outputDir 'report.json'

$rc = -1
$rootPid = 0
$etwStarted = $false

try {
    try { Stop-AbandonedEtwSessions } catch {
        [Console]::Error.WriteLine("island: cannot stop an abandoned ETW session: $_")
        exit 76
    }
    # The queue runs one display job at a time, so any other log is a leftover.
    Remove-Item -Path (Get-EtwLogPath '*') -Force -ErrorAction SilentlyContinue

    # Microsoft-Windows-Kernel-File: 0x1C90 = FILENAME(0x10)|CREATE(0x80)|DELETE_PATH(0x400)|RENAME(0x800)|CREATE_NEW(0x1000)
    # Excludes FILEIO(0x20)/READ(0x100)/WRITE(0x200)/OP_END(0x40) so only path operations (including failed opens) are logged.
    # The session records the whole machine and drops events once every buffer waits for the drive,
    # so allow 512 MiB in large buffers.
    $lm1Code = Invoke-Console 'logman.exe' @('start', $sessName, '-p', 'Microsoft-Windows-Kernel-File', '0x1C90', '4', '-bs', '1024', '-nb', '64', '512', '-o', $etlPath, '-ets')
    if ($lm1Code -ne 0) { Write-Error "island: logman start failed with exit $lm1Code"; exit 76 }
    $etwStarted = $true
    $lm2Code = Invoke-Console 'logman.exe' @('update', $sessName, '-p', 'Microsoft-Windows-Kernel-Process', '0x10', '4', '-ets')
    if ($lm2Code -ne 0) { Write-Error "island: logman update Kernel-Process failed with exit $lm2Code"; exit 76 }
    Start-Sleep -Milliseconds 150

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $islandExe
    $psi.WorkingDirectory = $RunDir
    $psi.Arguments = Join-Arguments @(
        '--data', $dataDir,
        '--script', $routeFile,
        '--events', $eventsPath,
        '--capture', $framesDir,
        '--capture-every', '2',
        '--size', '1280x720'
    )
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [System.Text.Encoding]::UTF8

    # Clean environment: strip all Gothic/user/toolchain variables, keep only minimal Win32/Vulkan variables.
    $sysRoot = $env:SystemRoot
    $sysDrive = $env:SystemDrive
    $psi.EnvironmentVariables.Clear()
    $psi.EnvironmentVariables['SystemRoot'] = $sysRoot
    $psi.EnvironmentVariables['WINDIR'] = $sysRoot
    $psi.EnvironmentVariables['SystemDrive'] = $sysDrive
    $psi.EnvironmentVariables['COMSPEC'] = Join-Path $sysRoot 'System32\cmd.exe'
    $psi.EnvironmentVariables['PATH'] = "$binaryDir;$sysRoot\System32;$sysRoot"
    $psi.EnvironmentVariables['PATHEXT'] = '.COM;.EXE;.BAT;.CMD'
    if ($env:NUMBER_OF_PROCESSORS) { $psi.EnvironmentVariables['NUMBER_OF_PROCESSORS'] = $env:NUMBER_OF_PROCESSORS }
    if ($env:PROCESSOR_ARCHITECTURE) { $psi.EnvironmentVariables['PROCESSOR_ARCHITECTURE'] = $env:PROCESSOR_ARCHITECTURE }
    $psi.EnvironmentVariables['USERPROFILE'] = $homeDir
    $psi.EnvironmentVariables['HOME'] = $homeDir
    $psi.EnvironmentVariables['HOMEDRIVE'] = $homeDir.Substring(0, 2)
    $psi.EnvironmentVariables['HOMEPATH'] = $homeDir.Substring(2)
    $psi.EnvironmentVariables['APPDATA'] = Join-Path $homeDir 'AppData\Roaming'
    $psi.EnvironmentVariables['LOCALAPPDATA'] = Join-Path $homeDir 'AppData\Local'
    $psi.EnvironmentVariables['TEMP'] = Join-Path $homeDir 'Temp'
    $psi.EnvironmentVariables['TMP'] = Join-Path $homeDir 'Temp'
    $psi.EnvironmentVariables['__GL_SHADER_DISK_CACHE_PATH'] = Join-Path $homeDir 'cache\nv'
    $psi.EnvironmentVariables['NV_CACHE_DIR'] = Join-Path $homeDir 'cache\nv'
    # Disable third-party machine-wide implicit Vulkan layers (Steam Overlay, Rockstar Social Club, etc.).
    $psi.EnvironmentVariables['VK_LOADER_LAYERS_DISABLE'] = '~implicit~'
    $psi.EnvironmentVariables['DISABLE_VK_LAYER_VALVE_steam_overlay_1'] = '1'
    $psi.EnvironmentVariables['DISABLE_VK_LAYER_VALVE_steam_fossilize_1'] = '1'
    $psi.EnvironmentVariables['ALSOFT_DRIVERS'] = 'null'
    $psi.EnvironmentVariables['JIVAT_CENSUS'] = $censusPath

    $proc = [System.Diagnostics.Process]::Start($psi)
    $rootPid = $proc.Id
    $stderrTask = $proc.StandardError.ReadToEndAsync()
    $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
    $exited = $proc.WaitForExit($TimeoutSec * 1000)
    if (-not $exited) {
        try { $proc.Kill() } catch {}
        $proc.WaitForExit(5000) | Out-Null
        $rc = 124
    } else {
        $proc.WaitForExit()
        $rc = $proc.ExitCode
    }
    $combined = ''
    try { $combined = $stdoutTask.GetAwaiter().GetResult() + $stderrTask.GetAwaiter().GetResult() } catch {}
    [System.IO.File]::WriteAllText($programLog, $combined, [System.Text.Encoding]::UTF8)

    # Flush kernel ETW buffers before stopping the trace session.
    Start-Sleep -Milliseconds 300
    try { $etwLost = Stop-EtwSession $sessName } catch {
        [Console]::Error.WriteLine("island: cannot stop the ETW session: $_")
        exit 76
    }
    $etwStarted = $false

    # Parse binary ETL natively via OpenTraceW/ProcessTrace/TDH (takes <1 s instead of XML Get-WinEvent).
    $etwParsed = Parse-EtwTrace $etlPath ([uint32]$rootPid)
    $deviceMap = Get-DosDeviceMap

    $fs = [System.IO.File]::Create($traceGzPath)
    $gz = New-Object System.IO.Compression.GZipStream($fs, [System.IO.Compression.CompressionMode]::Compress)
    $sw = New-Object System.IO.StreamWriter($gz, (New-Object System.Text.UTF8Encoding($false)))
    try {
        $header = [ordered]@{
            kind = 'meta'
            format = 'win-etw-v1'
            root_pid = $rootPid
            pids = @($etwParsed.Pids)
            device_map = $deviceMap
            proc_events = $etwParsed.ProcEvents
            file_events = $etwParsed.FileEvents
            lost = $etwLost
        }
        $sw.WriteLine(($header | ConvertTo-Json -Compress -Depth 4))
        foreach ($line in $etwParsed.Lines) {
            $sw.WriteLine($line)
        }
    } finally {
        $sw.Dispose()
        $gz.Dispose()
        $fs.Dispose()
    }
} finally {
    if ($etwStarted) {
        try { Stop-EtwSession $sessName | Out-Null } catch {
            [Console]::Error.WriteLine("island: cannot stop the ETW session: $_")
        }
    }
    if (Test-Path -LiteralPath $etlPath) {
        Remove-Item -LiteralPath $etlPath -Force -ErrorAction SilentlyContinue
    }
}

$report = [ordered]@{
    platform = 'windows'
    trace_format = 'win-etw-v1'
    run_root = $RunDir
    binary_dir = $binaryDir
    uid = 0
    root_pid = $rootPid
    program_exit = $rc
    device_map = (Get-DosDeviceMap)
    vulkan_implicit_manifests = @(Get-VulkanImplicitManifests)
}
[System.IO.File]::WriteAllText($reportPath, ($report | ConvertTo-Json -Depth 4) + "`n", (New-Object System.Text.UTF8Encoding($false)))

foreach ($name in 'beach', 'rocks', 'hill') {
    $shot = Join-Path $RunDir "$name.png"
    if (Test-Path -LiteralPath $shot) {
        Move-Item -LiteralPath $shot -Destination (Join-Path $outputDir "$name.png") -Force
    }
}

if ($rc -ne 0) { exit 1 }

$clipPath = Join-Path $outputDir 'clip.mp4'
$framePattern = Join-Path $framesDir 'frame-%05d.png'
$ffCode = Invoke-Console $ffmpeg @(
    '-hide_banner', '-loglevel', 'error', '-y',
    '-framerate', '15', '-i', $framePattern,
    '-c:v', 'libx264', '-preset', 'fast', '-crf', '20', '-pix_fmt', 'yuv420p', '-r', '30',
    $clipPath
)
if ($ffCode -ne 0) { exit 76 }
exit 0
} finally { Close-RunnerTemp $scratch }

# Windows PowerShell 5.1. Only the two runner-owned slots may recycle a build.
function Assert-RunnerSpace([string]$Path) {
    $drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot([IO.Path]::GetFullPath($Path)))
    $system = [IO.DriveInfo]::new($env:SystemDrive)
    foreach ($disk in @($drive, $system)) {
        $reserve = if ($disk.Name -eq $drive.Name) { 20GB } else { 4GB }
        if ($disk.AvailableFreeSpace -lt $reserve) {
            throw "Ryzen: $($disk.Name) has $($disk.AvailableFreeSpace) bytes free, require $reserve"
        }
    }
}

function Assert-RunnerPath([string]$Path, [string]$Root) {
    $dir = [IO.DirectoryInfo]::new($Path)
    while ($dir) {
        if ($dir.Exists -and (($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                (Test-Path -LiteralPath (Join-Path $dir.FullName '.keep')))) {
            throw "Ryzen: protected directory $dir"
        }
        if ($dir.FullName -eq $Root) { return }
        $dir = $dir.Parent
    }
    throw "Ryzen: $Path outside runner root $Root"
}

function Get-RunnerFiles([IO.DirectoryInfo]$Directory, [datetime]$Before = [datetime]::MaxValue) {
    if ($Directory.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Ryzen: refusing reparse point $Directory"
    }
    foreach ($item in $Directory.EnumerateFileSystemInfos()) {
        if ($item.Name -eq '.keep' -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                $item.LastWriteTimeUtc -ge $Before) {
            throw "Ryzen: protected entry $($item.FullName)"
        }
        if ($item -is [IO.DirectoryInfo]) {
            Get-RunnerFiles $item $Before
        } else {
            $item
        }
    }
}

# Scratch is private to one synchronous job. Only a closed lease can be
# collected. Old worktrees, user TEMP, published binaries and logs are outside it.
function Remove-ExpiredRunnerTemp {
    [CmdletBinding(SupportsShouldProcess)]
    param([string]$RunnerRoot)
    $scratch = Join-Path $RunnerRoot 'scratch'
    if (!(Test-Path -LiteralPath $scratch -PathType Container)) { return }
    Assert-RunnerPath $scratch $RunnerRoot
    $before = [datetime]::UtcNow.AddDays(-2)
    $processes = $null
    foreach ($dir in ([IO.DirectoryInfo]::new($scratch)).EnumerateDirectories('job-*')) {
        if ($dir.Name -cnotmatch '^job-[a-f0-9]{32}$' -or $dir.LastWriteTimeUtc -ge $before) { continue }
        try {
            Assert-RunnerPath $dir.FullName $RunnerRoot
            $marker = Join-Path $dir.FullName '.runner-temp'
            if (![IO.File]::Exists($marker) -or
                ([IO.File]::GetAttributes($marker) -band [IO.FileAttributes]::ReparsePoint)) { continue }
            $handle = [IO.File]::Open($marker, 'Open', 'Read', 'None')
            try {
                $reader = [IO.StreamReader]::new($handle)
                if ($reader.ReadToEnd() -cne "closed-v1:$($dir.Name)") { continue }
                # A compiler server can retain its parent's TEMP between builds.
                $closed = [IO.File]::GetLastWriteTimeUtc($marker)
                if ($closed -ge $before) { continue }
                if ([Environment]::OSVersion.Platform -eq 'Win32NT') {
                    if ($null -eq $processes) {
                        $processes = @(Get-CimInstance Win32_Process -ErrorAction Stop)
                    }
                    $pattern = [regex]::Escape($dir.FullName)
                    if ($processes | Where-Object {
                            $_.ExecutablePath -match $pattern -or $_.CommandLine -match $pattern -or
                            ($_.Name -eq 'sccache.exe' -and $_.CreationDate.ToUniversalTime() -le $closed)
                        }) { continue }
                }
                $bytes = 0L
                foreach ($file in (Get-RunnerFiles $dir $before)) {
                    if ($file.FullName -eq $marker) { continue }
                    [IO.File]::Open($file.FullName, 'Open', 'Read', 'None').Dispose()
                    $bytes += $file.Length
                }
            } finally { $handle.Dispose() }
            if ($PSCmdlet.ShouldProcess($dir.FullName, "Remove closed runner scratch ($bytes bytes)")) {
                Remove-Item -LiteralPath $dir.FullName -Recurse -Force -ErrorAction Stop
                [Console]::Error.WriteLine("Ryzen: removed $dir ($bytes bytes)")
            }
        } catch {
            [Console]::Error.WriteLine("Ryzen: keeping $dir ($_)")
        }
    }
}

function Open-RunnerTemp([string]$RunnerRoot) {
    Remove-ExpiredRunnerTemp $RunnerRoot
    Assert-RunnerSpace $RunnerRoot
    $name = 'job-' + [guid]::NewGuid().ToString('N')
    $path = Join-Path (Join-Path $RunnerRoot 'scratch') $name
    Assert-RunnerPath $path $RunnerRoot
    [void][IO.Directory]::CreateDirectory($path)
    $handle = [IO.File]::Open((Join-Path $path '.runner-temp'), 'CreateNew', 'Write', 'None')
    $lease = @{ Handle = $handle; Name = $name; Temp = $env:TEMP; Tmp = $env:TMP; TmpDir = $env:TMPDIR }
    $env:TEMP = $env:TMP = $env:TMPDIR = $path
    return $lease
}

function Close-RunnerTemp($Lease) {
    if (!$Lease) { return }
    $env:TEMP = $Lease.Temp
    $env:TMP = $Lease.Tmp
    $env:TMPDIR = $Lease.TmpDir
    try {
        $bytes = [Text.Encoding]::ASCII.GetBytes("closed-v1:$($Lease.Name)")
        $Lease.Handle.Write($bytes, 0, $bytes.Length)
    } finally { $Lease.Handle.Dispose() }
}

function Get-RunnerHashes([string]$Directory) {
    $files = @{}
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        foreach ($file in (Get-RunnerFiles ([IO.DirectoryInfo]::new($Directory)))) {
            $name = $file.FullName.Substring($Directory.Length + 1).Replace('\', '/')
            $stream = $file.OpenRead()
            try { $hash = $sha.ComputeHash($stream) } finally { $stream.Dispose() }
            $files[$name] = [BitConverter]::ToString($hash).Replace('-', '').ToLowerInvariant()
        }
    } finally { $sha.Dispose() }
    return $files
}

# The cache's current pointer names one base, so a build with another importer format would import the
# installation again although its own base is still there. Returns that base's fingerprint, or nothing.
function Find-RunnerBase([string]$Cache, [string]$Converter, [string]$GothicDir) {
    if (!(Test-Path -LiteralPath $Cache -PathType Container)) { return }
    $formats = & $Converter formats
    if ($LASTEXITCODE -ne 0) { return }
    $formats = $formats | ConvertFrom-Json
    $installed = @(Get-ChildItem -LiteralPath (Join-Path $GothicDir 'Data') -File | Where-Object { $_.Extension -eq '.vdf' })
    $ready = Get-ChildItem -LiteralPath $Cache -Directory |
        Where-Object { $_.Name -match '^[a-f0-9]{64}$' } | Sort-Object LastWriteTime -Descending
    foreach ($entry in $ready) {
        $file = Join-Path $entry.FullName 'base.json'
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) { continue }
        $base = [IO.File]::ReadAllText($file) | ConvertFrom-Json
        if ($base.format_sha256 -ne $formats.base -or !$base.native_script_base -or
            $base.native_script_base.catalog_version -ne $formats.catalog_version) { continue }
        # A fingerprint selects without looking at the installation, so any change to it since the import
        # leaves the choice to the converter.
        $made = (Get-Item -LiteralPath $file).LastWriteTimeUtc
        $same = @($base.archives).Count -eq $installed.Count
        $sources = @($base.archives | ForEach-Object { @{ Path = "Data/$($_.name)"; Size = $_.size } }) +
                   @($base.loose_files | ForEach-Object { @{ Path = $_.path; Size = $_.size } })
        foreach ($source in $sources) {
            if (!$same) { break }
            $current = [IO.FileInfo]::new((Join-Path $GothicDir $source.Path))
            $same = $current.Exists -and $current.Length -eq $source.Size -and $current.LastWriteTimeUtc -lt $made
        }
        if ($same) { return $entry.Name }
    }
}

function Resolve-RunnerBase([string]$RunnerRoot, [string]$ExePath, [string]$GothicDir) {
    Assert-RunnerSpace $RunnerRoot
    $converter = Join-Path (Split-Path -Parent $ExePath) 'content-convert.exe'
    if (!(Test-Path -LiteralPath $converter -PathType Leaf)) { throw "Missing converter: $converter" }
    # Keep the runner's shared cache separate from the player's current pointers.
    # BaseStore owns fingerprint selection, .use leases and eviction.
    $env:OPENGOTHIC_BASE_CACHE = Join-Path $RunnerRoot 'base-cache'
    foreach ($key in 'OPENGOTHIC_BASE','OPENGOTHIC_BASE_FINGERPRINT','OPENGOTHIC_VIDEOS_FINGERPRINT','OPENGOTHIC_BASE_STORE') {
        Remove-Item "Env:$key" -ErrorAction SilentlyContinue
    }
    $selected = $null
    $fingerprint = Find-RunnerBase $env:OPENGOTHIC_BASE_CACHE $converter $GothicDir
    if ($fingerprint) {
        $env:OPENGOTHIC_BASE_FINGERPRINT = $fingerprint
        try { $selected = & $converter resolve $GothicDir } finally { Remove-Item Env:OPENGOTHIC_BASE_FINGERPRINT }
        if ($LASTEXITCODE -ne 0) { $selected = $null }
    }
    if (!$selected) { $selected = & $converter resolve $GothicDir }
    if ($LASTEXITCODE -ne 0 -or !$selected) { throw "Ryzen: base resolution failed ($LASTEXITCODE)" }
    $selected = [IO.Path]::GetFullPath($selected.Trim())
    if ((Split-Path -Parent $selected) -ne $env:OPENGOTHIC_BASE_CACHE -or
        (Split-Path -Leaf $selected) -notmatch '^[a-f0-9]{64}$' -or
        !(Test-Path -LiteralPath (Join-Path $selected 'base.json') -PathType Leaf)) {
        throw "Ryzen: invalid converter result $selected"
    }
    return $selected
}

function Initialize-RunnerSlot([string]$Slot) {
    $pool = Split-Path -Parent $Slot
    if ((Split-Path -Leaf $pool) -ne 'island-pool' -or (Split-Path -Leaf $Slot) -notmatch '^slot-[12]$') {
        throw "Ryzen: invalid slot $Slot"
    }
    Assert-RunnerPath $Slot (Split-Path -Parent $pool)
    $marker = Join-Path $Slot '.island-slot'
    if (!(Test-Path -LiteralPath $Slot)) {
        [void][IO.Directory]::CreateDirectory($Slot)
        [IO.File]::WriteAllText($marker, 'v1')
    }
    if (!(Test-Path -LiteralPath $marker -PathType Leaf) -or [IO.File]::ReadAllText($marker) -ne 'v1') {
        throw "Ryzen: unmanaged slot $Slot"
    }
}

function Initialize-IslandSlot([string]$Slot) {
    # The remote phase can outlive a disconnected controller.
    $guard = [IO.File]::Open("$Slot.active", 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        Initialize-RunnerSlot $Slot
        Remove-ExpiredRunnerTemp (Split-Path -Parent (Split-Path -Parent $Slot))
        Assert-RunnerSpace $Slot
        $source = Join-Path $Slot 'source'
        [void][IO.Directory]::CreateDirectory($source)
        # Re-read actual bytes after a branch change or interrupted tar upload.
        Get-RunnerHashes $source | ConvertTo-Json -Compress
    } finally { $guard.Dispose() }
}

function Get-RunnerCompilerCache([string]$Slot) {
    $pool = Split-Path -Parent $Slot
    # Windows closes the SSH session's processes when the owning build exits.
    # A concurrent slot must own both its server and its local disk store.
    switch (Split-Path -Leaf $Slot) {
        'slot-1' { $env:SCCACHE_SERVER_PORT = '4228' }
        'slot-2' { $env:SCCACHE_SERVER_PORT = '4229' }
        default { throw "Ryzen: unknown compiler cache slot $Slot" }
    }
    $env:SCCACHE_DIR = Join-Path $Slot 'sccache'
    $env:SCCACHE_CACHE_SIZE = '10G'
    $env:SCCACHE_BASEDIRS = "$pool\slot-1;$pool\slot-2"
    # Ninja reads headers from /showIncludes lines with the prefix CMake recorded.
    # cl.exe chooses their language from its console, and the server has none.
    $env:VSLANG = '1033'
    # A direct hit replays the include paths of the slot that filled the cache.
    $env:SCCACHE_DIRECT = 'false'
    $package = 'sccache-v0.22.0-x86_64-pc-windows-msvc'
    $exe = Join-Path $pool "$package\sccache.exe"
    if (!(Test-Path -LiteralPath $exe -PathType Leaf)) {
        $tmp = Join-Path $pool ([guid]::NewGuid().ToString('N'))
        [void][IO.Directory]::CreateDirectory($tmp)
        try {
            $zip = Join-Path $tmp 'cache.zip'
            Invoke-WebRequest "https://github.com/mozilla/sccache/releases/download/v0.22.0/$package.zip" -UseBasicParsing -OutFile $zip
            if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne '4a66f4175d9492f1b8912113713a4656521f90b9b3cd0189e2ce0f5ccd16ce7d') {
                throw 'Ryzen: sccache archive checksum mismatch'
            }
            Expand-Archive -LiteralPath $zip -DestinationPath $tmp
            try { [IO.Directory]::Move((Join-Path $tmp $package), (Join-Path $pool $package)) }
            catch [IO.IOException] { if (!(Test-Path -LiteralPath $exe)) { throw } }
        } finally { Remove-Item -Force -Recurse -LiteralPath $tmp }
    }
    if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne 'de23e22416b3c0eac52a99b4c67a9bf06fb06a0396127e0752bb8953aeac4d7d') {
        throw 'Ryzen: sccache executable checksum mismatch'
    }
    return $exe
}

# Local Windows jobs cooperate with both the SSH controller and its surviving phases.
function Get-RunnerRoot {
    if ($env:RYZEN_WIN_ROOT) { return [IO.Path]::GetFullPath($env:RYZEN_WIN_ROOT).TrimEnd('\') }
    if (Test-Path -LiteralPath 'D:\gothic-ai' -PathType Container) { return 'D:\gothic-ai' }
}

function Get-RunnerOptions([string]$BuildType, [switch]$Benchmark) {
    "-DCMAKE_BUILD_TYPE=$BuildType"
    if ($Benchmark) { '-DOPENGOTHIC_ENABLE_FRAME_PROFILE=ON', '-DOPENGOTHIC_ENABLE_APP_CADENCE=ON' }
}

function Get-RunnerConfig([string]$Slot) {
    $stamp = Join-Path $Slot 'build\.runner-config'
    if ([IO.File]::Exists($stamp)) {
        if ([IO.File]::GetAttributes($stamp) -band [IO.FileAttributes]::ReparsePoint) {
            throw "Ryzen: protected configuration $stamp"
        }
        return [IO.File]::ReadAllText($stamp)
    }
    # An unfinished, rejected or older tree has an unknown configuration.
    return ''
}

function Get-RunnerConfigKey([string]$Source, [string[]]$Options) {
    # Change the version when existing trees cannot be trusted. deps-v1 trees
    # record headers. Earlier ones recorded none and have to be rebuilt once.
    return (@('deps-v1', [IO.Path]::GetFullPath($Source)) + $Options) -join '|'
}

function Get-RunnerSlotOrder([string]$RunnerRoot, [string]$Source, [string[]]$Options) {
    # Read-only hint. A concurrent build may change the stamp before we lock.
    $rank = @()
    foreach ($index in 1, 2) {
        $slot = Join-Path $RunnerRoot "island-pool\slot-$index"
        $build = Join-Path $slot 'build'
        $tree = if ($Source) { $Source } else { Join-Path $slot 'source\OpenGothic' }
        try {
            Assert-RunnerPath $build $RunnerRoot
            $marker = Join-Path $slot '.island-slot'
            # Initialize-RunnerSlot refuses such a directory: offer it last.
            if ([IO.Directory]::Exists($slot) -and
                (![IO.File]::Exists($marker) -or [IO.File]::ReadAllText($marker) -ne 'v1')) { $rank += 3 }
            elseif (![IO.Directory]::Exists($build)) { $rank += 1 }
            elseif ((Get-RunnerConfig $slot) -ceq (Get-RunnerConfigKey $tree $Options)) { $rank += 0 }
            else { $rank += 2 }
        } catch { $rank += 3 }
    }
    if ($rank[1] -lt $rank[0]) { 2, 1 } else { 1, 2 }
}

function Open-RunnerSlot([string]$RunnerRoot, [string]$Source, [string[]]$Options) {
    $pool = Join-Path $RunnerRoot 'island-pool'
    Assert-RunnerPath $pool $RunnerRoot
    [void][IO.Directory]::CreateDirectory($pool)
    foreach ($index in (Get-RunnerSlotOrder $RunnerRoot $Source $Options)) {
        $slot = Join-Path $pool "slot-$index"
        $lock = $null
        try {
            $lock = [IO.File]::Open("$slot.lock", 'OpenOrCreate', 'ReadWrite', 'None')
            $active = [IO.File]::Open("$slot.active", 'OpenOrCreate', 'ReadWrite', 'None')
        } catch [IO.IOException] {
            if ($lock) { $lock.Dispose() }
            continue
        }
        try {
            Initialize-RunnerSlot $slot
            return @{ Slot = $slot; Lock = $lock; Active = $active }
        } catch {
            $active.Dispose()
            $lock.Dispose()
            throw
        }
    }
    throw 'Ryzen: both build slots are busy (75)'
}

function Close-RunnerSlot($Lease) {
    if ($Lease) {
        $Lease.Active.Dispose()
        $Lease.Lock.Dispose()
    }
}

function Get-RunnerBuildDirectory([string]$Slot, [string]$Source, [string[]]$Options) {
    # Only called under the exclusive slot guard. CMake caches absolute paths and
    # options omitted on later invocations, including injected benchmark projects.
    Initialize-RunnerSlot $Slot
    $build = Join-Path $Slot 'build'
    $stamp = Join-Path $build '.runner-config'
    $key = Get-RunnerConfigKey $Source $Options
    if (Test-Path -LiteralPath $build) {
        $bytes = 0L
        foreach ($file in (Get-RunnerFiles ([IO.DirectoryInfo]::new($build)))) { $bytes += $file.Length }
        if ($bytes -gt 16GB -or (Get-RunnerConfig $Slot) -cne $key) {
            [Console]::Error.WriteLine("Ryzen: recycling $build ($bytes bytes)")
            Remove-Item -Force -Recurse -LiteralPath $build
        }
    }
    Assert-RunnerSpace $Slot
    [void][IO.Directory]::CreateDirectory($build)
    [IO.File]::WriteAllText($stamp, $key)
    return $build
}

function Get-RunnerCompilerFlags([string]$Slot) {
    $launcher = (Get-RunnerCompilerCache $Slot).Replace('\', '/')
    # Executables can inherit vulkan-1.lib without Tempest's private link directory.
    $env:LIB = "$(Join-Path $env:VULKAN_SDK 'Lib');$env:LIB"
    # Embedded debug info (/Z7) and no Jolt PCH or /Zi keep MSVC cacheable.
    @('-DCMAKE_POLICY_DEFAULT_CMP0141=NEW', '-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded',
      '-DGENERATE_DEBUG_SYMBOLS=OFF', '-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON',
      "-DCMAKE_C_COMPILER_LAUNCHER=$launcher", "-DCMAKE_CXX_COMPILER_LAUNCHER=$launcher")
    $deps = 'D:\Games\GothicAI\OpenGothic\build\_deps'
    foreach ($dep in 'ixwebsocket', 'directxshadercompiler') {
        $path = "$deps\$dep-src"
        if (Test-Path -LiteralPath $path) {
            "-DFETCHCONTENT_SOURCE_DIR_$($dep.ToUpperInvariant())=$($path.Replace('\', '/'))"
        }
    }
}

function Test-CompilerIncludes([string]$Command, [string]$Build) {
    # Repeat one compile without the cache and without output. Match the paths, not
    # the message text, and skip the system directories that Ninja skips.
    if ($Command -notmatch '^\S+sccache\.exe"? +(?:"([^"]+)"|(\S+)) +(.+)$') { throw "Ryzen: unexpected compile command: $Command" }
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = "$($Matches[1])$($Matches[2])"
    $info.Arguments = "$($Matches[3]) /Zs"
    $info.WorkingDirectory = $Build
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $process = [System.Diagnostics.Process]::Start($info)
    $output = $process.StandardOutput.ReadToEnd()
    $process.WaitForExit()
    if ($process.ExitCode) {
        # The source was broken after its object was built. The build reports that.
        [Console]::Error.WriteLine("Ryzen: includes not checked, compiler exit $($process.ExitCode): $Command")
        return $false
    }
    return [bool]@($output -split "`r?`n" | Where-Object {
        $_ -match '^[^\\]*: +[A-Za-z]:[\\/]' -and $_ -notmatch 'program files|microsoft visual studio'
    })
}

function Assert-RunnerDeps([string]$Build) {
    # Without recorded headers Ninja keeps stale objects after a header-only change.
    # They can still link, so a green build proves nothing. Filter the listing in
    # cmd: a full engine tree prints every header of every object.
    $slot = [regex]::Match($Build, '[\\/]island-pool[\\/]slot-([12])([\\/]|$)').Groups[1].Value
    $foreign = "slot-$(if ($slot -eq '1') { 2 } else { 1 })"
    $lines = @(& cmd.exe /d /s /c "`"(ninja -C `"$Build`" -t deps || echo #failed) | findstr /c:#deps /c:#failed /c:$foreign/ /c:$foreign\`"")
    $bad = @()
    if ($lines -match '^#failed') { $bad += 'ninja -t deps failed' }
    if ($slot) { $bad += @($lines | Where-Object { $_ -match '^\s' } | Select-Object -First 5 | ForEach-Object { "header from the other slot: $($_.Trim())" }) }
    $objects = 0
    $empty = @()
    foreach ($line in $lines) {
        if ($line -notmatch '^(\S.*\.obj): #deps (\d+), .*\(VALID\)$') { continue }
        $objects++
        if ($Matches[2] -eq '0') { $empty += $Matches[1] }
    }
    # Some sources include nothing on Windows, or only the system headers Ninja
    # leaves out. Ask the compiler, and stop early when the whole tree is bad.
    for ($first = 0; $first -lt $empty.Count -and $bad.Count -lt 5; $first += 40) {
        $batch = @($empty | Select-Object -Skip $first -First 40)
        $commands = @(& ninja.exe -C $Build -t commands -s $batch)
        if ($commands.Count -ne $batch.Count) { throw "Ryzen: ninja listed $($commands.Count) commands for $($batch.Count) objects" }
        for ($i = 0; $i -lt $batch.Count -and $bad.Count -lt 5; $i++) {
            if (Test-CompilerIncludes $commands[$i] $Build) { $bad += "no headers recorded: $($batch[$i])" }
        }
    }
    if ($bad.Count) {
        # The next build in this slot starts from an empty tree.
        [IO.File]::Delete((Join-Path $Build '.runner-config'))
        throw "Ryzen: unusable Ninja dependencies in $Build`n$($bad -join "`n")"
    }
    [Console]::Error.WriteLine("Ryzen: headers recorded for $objects objects")
}

function Copy-RunnerTarget([string]$Build, [string]$Target, [string]$Destination) {
    $bin = Join-Path $Build 'opengothic'
    [void][IO.Directory]::CreateDirectory($Destination)
    Copy-Item -LiteralPath "$bin\$Target.exe" -Destination $Destination -Force
    Copy-Item -Path "$bin\*.dll" -Destination $Destination -Force
    if ($Target -eq 'Gothic2Notr') {
        Copy-Item -LiteralPath "$bin\content-convert.exe" -Destination $Destination -Force
    }
}

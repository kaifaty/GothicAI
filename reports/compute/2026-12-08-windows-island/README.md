# Independent island and cleaning worktree on the Windows (`ryzen-win`)

Date of study: 2026-12-08.
Objective: To start receiving the platform (`scripts/island.sh`) and cleaning worktree (`scripts/ryzen.sh clean`, `du`) on Ryzen, when the machine is loaded into Windows (`ryzen-win`), with automatic fallback when Linux-host `ryzen` idle.

## 1. Reference and acceptance criteria

On Linux (`scripts/island.sh`, `scripts/island-remote.sh`, `scripts/island_check.py`):
- Build `engine-island` and `gothic-island-program-test`, run a capsule contract without a window (assembly or contract error → `1` code, CMake or environment configuration error → code `76`).
- Run `engine-island` on the `Jivat/island/scripts/route.txt` (60 s `--capture-every 2`, `1280x720`) in a pure environment (`env -i`, empty `HOME`) under the tracing of all file calls (including unsuccessful openings and child processes).
- Output artifacts: `report.json`, `events.jsonl`, `census.json`, `program.log`, `beach.png`, `rocks.png`, `hill.png`, `clip.mp4` (H.264, 30 fps from 15 fps PNG), flat-track.
-  `scripts/island_check.py` thresholds: duration of 30–60 s ≥3 of the boundary junctions of the 64 m chunks along both X and Z, `Far→Near` and `Near→Far` after launch, post-launch texture jump and landing, ground contact outside the jump, step `position` ≤117 ms, 3 image, `clip.mp4`, 0 paths outside the allowed roots.
- Exit codes: `0` – passed, `1` – failure of assembly / contract / acceptance, `75` – occupied by worktree, `76` – infrastructure.
- `scripts/ryzen.sh clean` deletes the current worktree and `perf-stand` folder checkout.

## 2.  Windows Approaches and Traps

Compared the two options:
1. **WSL2 (`Ubuntu-24.04`  `ryzen-win`) - rejected:**
   - In the installed WSL2 there is no hardware NVIDIA Vulkan ICD ( `lvp_icd` Lavapipe), no `cmake`, `strace`, `ffmpeg`, `glslangValidator` (would need installation via a `sudo apt`).
   - WSL2 does not test the Windows layer of the engine and does not cover cleaning of native Windows folders in worktree  `D:\gothic-ai`.
2. **Native Windows (`ryzen-win`, MSVC + RTX 3080 Vulkan + built-in ETW) :**
   - **Tracing files:** built-in Windows nuclear ETW (`logman`) with the name session (not conflicting with `NT Kernel Logger`) and `Microsoft-Windows-Kernel-File` (`0x1CB0`: `FILENAME | FILEIO | CREATE | DELETE_PATH | RENAME_SETLINK_PATH | CREATE_NEW_FILE`, noise-free `READ`/`WRITE`) + `Microsoft-Windows-Kernel-Process` (`0x10`:  PID tree and exit code).
   - **Tested by experiment on `ryzen-win`:** catches `CreateFileW`, `GetFileAttributesW`, `GetFileAttributesExW` (MSVC `std::filesystem::exists`/`status`), `FindFirstFileW` (`DirEnum`), `LoadLibraryW`, **including unsuccessful attempts to open non-existent files/folders and child processes**, immediately with authorized nuclear pathways (`\Device\HarddiskVolumeN\...`), without installing third-party drivers or `Procmon`.
   - **Pitfalls:**
     - `Jivat/cmake/Island.cmake`  `gothic-island-program-test` scored under `if(UNIX)`, although there are no POSIX dependencies in the test;  MSVC is also required `utf8.manifest`.
     -  macOS `Path("D:\\run\\beach.png").name` returns the entire string with reverse slashes – in `island_check.py` you need to extract basename cross-platform.
     -  `ryzen-win` does not have `rsync`: a complete unpacking of `tar` over an existing tree would drop mtime and  Ninja forced to reassemble everything from scratch → you need an incremental sync over SHA-256 with a manifest.
     - The pure environment on Windows cannot be reduced to an empty vocabulary (`env -i` will break Win32/Vulkan): only the minimum system variables (`SystemRoot`, `WINDIR`, `SystemDrive`, `COMSPEC`, `PATH=%SystemRoot%\System32;%SystemRoot%`) and redirect `USERPROFILE`/`LOCALAPPDATA`/`APPDATA`/`TEMP`/`TMP`/`__GL_SHADER_DISK_CACHE_PATH`/`NV_CACHE_DIR` run-in.
     - The real white list of Windows (`C:\Windows`, NVIDIA/Vulkan driver directories) is updated by the first real ETW track `engine-island.exe`.

## 3.  `ryzen-win` Inventory and Gaps

 SSH tested on `ryzen-win` (Windows 11, RTX 3080,  621.47 driver, `andry` session has Administrator rights and `SeSystemProfilePrivilege`):
- **There is:** Visual Studio 18 Community + VS 2022/2019 Build Tools (`cl.exe`, `ninja.exe`), `cmake.exe`, `VulkanSDK 1.4.357.0` (`D:\Games\GothicAI-Tools\VulkanSDK\1.4.357.0`, `glslangValidator.exe`), local cache `_deps` (`D:\Games\GothicAI\Jivat\build\_deps`), `ffmpeg.exe` (WinGet `Gyan.FFmpeg`), `python3.12.exe` + `uv.exe` (`C:\Users\andry\.local\bin\`), `tar.exe`, `gzip.exe`, free disk `D:` (~555 GB).
- **The gaps that we close:**
  1. `Jivat/cmake/Island.cmake`: switch on `gothic-island-program-test`  MSVC.
  2.  worktree unified storage on `ryzen-win`: `D:\gothic-ai\e2e\<worktree>\` + lock `D:\gothic-ai\e2e\<worktree>.lock`.
  3. Scripts `scripts/ryzen_win.py` and `scripts/windows/island-remote.ps1`, automatic foulback `ryzen` → `ryzen-win` in `scripts/island.sh` and `scripts/ryzen.sh` (`clean`, `du`).
  4.  `win-etw-v1` support in `scripts/island_check.py` and unit tests.

## 4. Acceptance procedure

1. Full live run of `scripts/island.sh <empty-dir>` on `ryzen-win`: `passed: true`, 0 of the forbidden paths, valid `clip.mp4` and three shots taken `gothic-island-program-test.exe`.
2. Negative `ryzen-win` Test: Attempting a program to read a path outside the allowed roots (e.g., `D:\Games\Gothic II\system\Gothic.ini`, even if the file does not exist) yields `passed: false`, non-empty `forbidden_paths`, and an output code `1`.
3. Lock Check: Competitive Launch Returns Code `75`.
4.  `scripts/ryzen.sh du` and `scripts/ryzen.sh clean` live `ryzen-win` check: removes `D:\gothic-ai\e2e\<worktree>` (and `perf-stand` if available).
5. Unit tests (`scripts/tests/test_island_check.py`, `scripts/tests/test_ryzen_win.py`) and `scripts/debt.py check --base origin/main`.

## 5. Results of live verification

 2026-12-08 tested on `ryzen-win` (Windows 11, RTX 3080, MSVC + Ninja, Vulkan SDK 1.4.357.0) with automatic backing when switched off Linux `ryzen`:

1. **Complete run of `scripts/island.sh` (`passed: true`, code `0`):**
   - Cool build + MSVC link-map check (27  `platform;island`) + `gothic-island-program-test.exe` (835): `225,5 с`; incremental reassembly + contract: `8,9 с`.
   - Take 60 from the (`route.txt`) route under ETW (`0x1C90` + `Kernel-Process`) with native C# `OpenTraceW`/`ProcessTrace`/`TdhGetProperty`: `430,6 с`, complete `total_seconds = 448 с` cycle (identical to Linux standard `448 с`; analysis `.etl` speed up 24 mine `Get-WinEvent`/XML up to ~1 s).
   - Metrics: 900 frames `1280×720`, median frame `463 мс`, p95 `476 мс`, `crossings = 4`, `Far→Near = 14`, `Near→Far = 5`, `jumps = landings = 1`, `texture_loads = 9`, 3 (`beach`, `rocks`, `hill`), `clip.mp4` (`1280×720`, 30 fps, 60 s, 1800 frames).
   - ETW-track (`win-etw-v1`): `1080` unique paths, (including all 41 GLB and 25 DDS), `forbidden_paths = []`.
   - Important observation: in elevated-sessions Windows Khronos `vulkan-1.dll` ignore `VK_IMPLICIT_LAYER_PATH` always reads `.json` manifests from the `HKLM:\SOFTWARE\Khronos\Vulkan\{ImplicitLayers,ExplicitLayers}` (registry without downloading them `.dll`). `island-remote.ps1` lists out a list of these systems `.json` in `report.json`eh `island_check.py` they only allow them to be accurate `.json` bottom `C:/Program Files*`, `C:/ProgramData` or `C:/Windows` (any `.dll`, `D:\` or `C:\Users\*` rejected).
2. **Negative ETW (live interception `ryzen-win`):**
   - Real `Parse-EtwTrace` caught the process tree (`ROOT_PID=10980 → CHILD_PID=19720`), the successful discovery of `D:\Games\Gothic II\system\Gothic.ini` and the unsuccessful attempt to discover a non-existent process tree `C:\Users\andry\nonexistent_gothic_leak.vdf`.
   - `scripts/island_check.py` rejected the run with the code `1` and exact paths in `forbidden_paths`.
3. **Competitive castle:**  `scripts/island.sh` parallel launch during active run returned code `75` (`worktree gothic is busy on ryzen-win`).
4. **Review and cleaning (`scripts/ryzen.sh du` / `clean`):**
   - Until cleaning: `Ryzen (ryzen-win): disk D: free 509.9GiB; e2e worktrees: gothic=3487.4MiB`.
   - `scripts/ryzen.sh clean` switched to `ryzen-win` and removed `D:\gothic-ai\e2e\gothic`  `D:\gothic-ai\perf-stand\gothic-2161f4410d58`; repeated `du` showed `disk D: free 513GiB; e2e worktrees: none`.

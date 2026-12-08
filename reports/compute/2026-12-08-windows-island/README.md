# Самостоятельный остров и уборка worktree на Windows (`ryzen-win`)

Дата исследования: 2026-12-08.
Цель: запускать приёмку платформы (`scripts/island.sh`) и уборку worktree (`scripts/ryzen.sh clean`, `du`) на Ryzen, когда машина загружена в Windows (`ryzen-win`), с автоматическим фолбэком, когда Linux-хост `ryzen` недоступен.

## 1. Эталон и критерии приёмки

На Linux (`scripts/island.sh`, `scripts/island-remote.sh`, `scripts/island_check.py`):
- Сборка `engine-island` и `gothic-island-program-test`, запуск контракта капсулы без окна (ошибка сборки или контракта → код `1`, ошибка конфигурации CMake или среды → код `76`).
- Запуск `engine-island` на дорожке `OpenGothic/island/scripts/route.txt` (60 с, `--capture-every 2`, `1280x720`) в чистом окружении (`env -i`, пустой `HOME`) под трассировкой всех файловых обращений (включая неуспешные открытия и дочерние процессы).
- Выходные артефакты: `report.json`, `events.jsonl`, `census.json`, `program.log`, `beach.png`, `rocks.png`, `hill.png`, `clip.mp4` (H.264, 30 fps из 15 fps PNG), сжатая трасса.
- Пороги `scripts/island_check.py`: длительность 30–60 с, ≥3 переходов границ чанков 64 м по обеим осям X и Z, `Far→Near` и `Near→Far` после старта, публикация текстуры после старта, прыжок и приземление, контакт с землёй вне прыжка, шаг `position` ≤117 мс, 3 снимка, `clip.mp4`, 0 путей вне разрешённых корней.
- Коды выхода: `0` — пройдено, `1` — провал сборки/контракта/приёмки, `75` — занят worktree, `76` — инфраструктура.
- `scripts/ryzen.sh clean` под замком удаляет папку worktree и `perf-stand` текущего checkout.

## 2. Подходы на Windows и ловушки

Сравнили два варианта:
1. **WSL2 (`Ubuntu-24.04` на `ryzen-win`) — отклонён:**
   - В установленном WSL2 нет аппаратного NVIDIA Vulkan ICD (только программный `lvp_icd` Lavapipe), нет `cmake`, `strace`, `ffmpeg`, `glslangValidator` (потребовалась бы установка через `sudo apt`).
   - WSL2 не тестирует Windows-слой движка и не покрывает очистку нативных Windows-папок worktree в `D:\gothic-ai`.
2. **Нативный Windows (`ryzen-win`, MSVC + RTX 3080 Vulkan + встроенный ETW) — выбран:**
   - **Трассировка файлов:** встроенный в Windows ядерный ETW (`logman`) с именованной сессией (не конфликтует с `NT Kernel Logger`) и провайдерами `Microsoft-Windows-Kernel-File` (`0x1CB0`: `FILENAME | FILEIO | CREATE | DELETE_PATH | RENAME_SETLINK_PATH | CREATE_NEW_FILE`, без шума `READ`/`WRITE`) + `Microsoft-Windows-Kernel-Process` (`0x10`: дерево PID и код выхода).
   - **Проверено экспериментом на `ryzen-win`:** ловит `CreateFileW`, `GetFileAttributesW`, `GetFileAttributesExW` (MSVC `std::filesystem::exists`/`status`), `FindFirstFileW` (`DirEnum`), `LoadLibraryW`, **включая неуспешные попытки открыть несуществующие файлы/папки и дочерние процессы**, сразу с разрешёнными ядерными путями (`\Device\HarddiskVolumeN\...`), без установки сторонних драйверов или `Procmon`.
   - **Ловушки:**
     - `OpenGothic/cmake/Island.cmake` держал `gothic-island-program-test` под `if(UNIX)`, хотя в тесте нет POSIX-зависимостей; на MSVC также нужен `utf8.manifest`.
     - На macOS `Path("D:\\run\\beach.png").name` возвращает всю строку с обратными слешами — в `island_check.py` нужно извлекать basename кроссплатформенно.
     - На `ryzen-win` нет `rsync`: полная распаковка `tar` поверх существующего дерева сбрасывала бы mtime и вынуждала Ninja пересобирать всё с нуля → нужен инкрементальный sync по SHA-256 с манифестом.
     - Чистое окружение на Windows нельзя свести к пустому словарю (`env -i` сломает Win32/Vulkan): оставляем только минимальные системные переменные (`SystemRoot`, `WINDIR`, `SystemDrive`, `COMSPEC`, `PATH=%SystemRoot%\System32;%SystemRoot%`) и перенаправляем `USERPROFILE`/`LOCALAPPDATA`/`APPDATA`/`TEMP`/`TMP`/`__GL_SHADER_DISK_CACHE_PATH`/`NV_CACHE_DIR` внутрь папки прогона.
     - Реальный белый список системных корней Windows (`C:\Windows`, каталоги драйвера NVIDIA/Vulkan) уточняется по первому реальному ETW-трейсу `engine-island.exe`.

## 3. Инвентаризация `ryzen-win` и пробелы

Проверено по SSH на `ryzen-win` (Windows 11, RTX 3080, драйвер 621.47, сессия `andry` имеет права Administrator и `SeSystemProfilePrivilege`):
- **Есть:** Visual Studio 18 Community + VS 2022/2019 Build Tools (`cl.exe`, `ninja.exe`), `cmake.exe`, `VulkanSDK 1.4.357.0` (`D:\Games\GothicAI-Tools\VulkanSDK\1.4.357.0`, `glslangValidator.exe`), локальный кэш `_deps` (`D:\Games\GothicAI\OpenGothic\build\_deps`), `ffmpeg.exe` (WinGet `Gyan.FFmpeg`), `python3.12.exe` + `uv.exe` (`C:\Users\andry\.local\bin\`), `tar.exe`, `gzip.exe`, свободный диск `D:` (~555 ГБ).
- **Пробелы, которые закрываем:**
  1. `OpenGothic/cmake/Island.cmake`: включить `gothic-island-program-test` для MSVC.
  2. Единое хранилище worktree на `ryzen-win`: `D:\gothic-ai\e2e\<worktree>\` + замок `D:\gothic-ai\e2e\<worktree>.lock`.
  3. Скрипты `scripts/ryzen_win.py` и `scripts/windows/island-remote.ps1`, автоматический фолбэк `ryzen` → `ryzen-win` в `scripts/island.sh` и `scripts/ryzen.sh` (`clean`, `du`).
  4. Поддержка формата `win-etw-v1` в `scripts/island_check.py` и юнит-тесты.

## 4. Способ приёмки

1. Полный живой прогон `scripts/island.sh <empty-dir>` на `ryzen-win`: `passed: true`, 0 запрещённых путей, валидный `clip.mp4` и три снимка, пройденный `gothic-island-program-test.exe`.
2. Негативная проверка на `ryzen-win`: попытка программы прочитать путь вне разрешённых корней (например `D:\Games\Gothic II\system\Gothic.ini`, даже если файл не существует) даёт `passed: false`, непустой `forbidden_paths` и код выхода `1`.
3. Проверка замка: конкурентный запуск возвращает код `75`.
4. Живая проверка `scripts/ryzen.sh du` и `scripts/ryzen.sh clean` на `ryzen-win`: удаляет `D:\gothic-ai\e2e\<worktree>` (и `perf-stand`, если есть).
5. Юнит-тесты (`scripts/tests/test_island_check.py`, `scripts/tests/test_ryzen_win.py`) и `scripts/debt.py check --base origin/main`.

## 5. Результаты живой проверки

Проверено 2026-12-08 на `ryzen-win` (Windows 11, RTX 3080, MSVC + Ninja, Vulkan SDK 1.4.357.0) с автоматическим фолбэком при выключенном Linux `ryzen`:

1. **Полный прогон `scripts/island.sh` (`passed: true`, код `0`):**
   - Холодная сборка + MSVC link-map check (27 объектов `platform;island`) + `gothic-island-program-test.exe` (835 проверок): `225,5 с`; инкрементальная пересборка + контракт: `8,9 с`.
   - Съёмка 60 с маршрута (`route.txt`) под ETW (`0x1C90` + `Kernel-Process`) с нативным C# `OpenTraceW`/`ProcessTrace`/`TdhGetProperty`: `430,6 с`, полный цикл `total_seconds = 448 с` (идентично Linux-эталону `448 с`; разбор `.etl` ускорен с 24 мин через `Get-WinEvent`/XML до ~1 с).
   - Метрики: 900 кадров `1280×720`, медиана кадра `463 мс`, p95 `476 мс`, `crossings = 4`, `Far→Near = 14`, `Near→Far = 5`, `jumps = landings = 1`, `texture_loads = 9`, 3 снимка (`beach`, `rocks`, `hill`), `clip.mp4` (`1280×720`, 30 fps, 60 с, 1800 кадров).
   - ETW-трасса (`win-etw-v1`): `1080` уникальных путей (включая все 41 GLB и 25 DDS), `forbidden_paths = []`.
   - Важное наблюдение: в elevated-сессии Windows Khronos `vulkan-1.dll` игнорирует `VK_IMPLICIT_LAYER_PATH` и всегда читает `.json`-манифесты из системного реестра `HKLM:\SOFTWARE\Khronos\Vulkan\{ImplicitLayers,ExplicitLayers}` (без загрузки их `.dll`). `island-remote.ps1` записывает список этих системных `.json` в `report.json`, а `island_check.py` допускает их только как точные `.json` под `C:/Program Files*`, `C:/ProgramData` или `C:/Windows` (любые `.dll`, `D:\` или `C:\Users\*` отклоняются).
2. **Негативная проверка ETW (живой перехват на `ryzen-win`):**
   - Реальный `Parse-EtwTrace` поймал дерево процессов (`ROOT_PID=10980 → CHILD_PID=19720`), успешное открытие `D:\Games\Gothic II\system\Gothic.ini` и неуспешную попытку открыть несуществующий `C:\Users\andry\nonexistent_gothic_leak.vdf`.
   - `scripts/island_check.py` отклонил прогон с кодом `1` и точными путями в `forbidden_paths`.
3. **Конкурентный замок:** параллельный запуск `scripts/island.sh` во время активного прогона вернул код `75` (`worktree gothic is busy on ryzen-win`).
4. **Обзор и уборка (`scripts/ryzen.sh du` / `clean`):**
   - До уборки: `Ryzen (ryzen-win): disk D: free 509.9GiB; e2e worktrees: gothic=3487.4MiB`.
   - `scripts/ryzen.sh clean` автоматически переключился на `ryzen-win` и удалил `D:\gothic-ai\e2e\gothic` и `D:\gothic-ai\perf-stand\gothic-2161f4410d58`; повторный `du` показал `disk D: free 513GiB; e2e worktrees: none`.

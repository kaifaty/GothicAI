# Дистрибуция модов (`.gmod`, SHA-256, HTTPS-установка, экспорт, каталог) и пересборка лаунчера

Дата: 2026-11-30
Область: `launcher/core`, `launcher/app`, `scripts/gothic_mod.py`

## 1. Цель и эталон с числами

После появления менеджера модов в лаунчере (`ModsPanel.svelte`), Mod-UI v1.2 и встроенного In-Game Mod Hub (`PR #1901`, `F11` / `Alt+M`) не хватает замкнутого цикла распространения модов между автором и игроком:
- автор может упаковать один мод командой `gothic-mod pack`, но нет проверки `.gmod` перед публикацией, нет массовой сборки релиза (`catalog.json` + `.gmod`) и нет экспорта мода из лаунчера;
- игрок может поставить локальный `.gmod`, но не может вставить HTTPS-ссылку на релиз (например, GitHub Releases) с проверкой SHA-256;
- нужно подтвердить чистую пересборку бандла лаунчера (`svelte-check`, `vite build`, `scripts/build-launcher.sh --no-install` с проверкой `codesign` и entitlement микрофона).

**Эталонные числа и лимиты:**
- Формат архива: детерминированный ZIP (`.gmod`), фиксированное время записей `(2026, 1, 1, 0, 0, 0)`, сортировка путей, права `0o644 << 16`, корневая папка `<mod_id>/` с `mod.json`. Повторная упаковка той же папки даёт побайтно одинаковый `sha256`.
- Безопасность установки: только `https://` для удалённых ссылок (запрет `http://`, `file://`, `ftp://`), потоковая загрузка чанками `64 КиБ`, жёсткий лимит загрузки `256 МиБ` (`MAX_ARCHIVE_DOWNLOAD_BYTES`), таймаут `30 с`, лимит распакованного размера `512 МиБ` (`MAX_ARCHIVE_UNCOMPRESSED_BYTES`), запрет zip-slip (`..`, абсолютные пути, `\`), запрет симлинков, запрет исходников и оригинальных форматов Gothic (`FORBIDDEN_PACK_EXTS`).
- Проверка целостности: опциональный `expected_sha256` (строго 64 hex-символа) сверяется **до** распаковки в `mods_dir`.
- Каталог релиза (`catalog.json`, `schema_version = 1`): список модов с `id`, `version`, `sdk_api`, `title`, `description`, `dependencies`, `load_after`, `conflicts`, `file`, `url`, `sha256`, `size_bytes`.

## 2. Как это решают другие и их ловушки

| Система | Подход | Ловушка | Наше решение |
|---|---|---|---|
| **Factorio Mod Portal / Thunderstore** | ZIP-архив с `info.json` + JSON-каталог с SHA-1/SHA-256 | Недетерминированные ZIP-архивы (mtime) ломают повторяемость хэшей при пересборке | Детерминированный ZIP (`DETERMINISTIC_ZIP_TIME`, сортировка, `0o644`) в обоих местах (`gothic_mod.py` и `launcher/core/mods.py`) |
| **Загрузка модов по URL в лаунчерах** | `urlopen(url).read()` целиком в память | OOM / забитый диск на битом или враждебном сервере, SSRF через `file://` | Строгий запрет не-HTTPS схем, проверка `Content-Length` + потоковая запись чанками `64 КиБ` во временный файл с жёстким лимитом `256 МиБ` и гарантированной очисткой в `finally` |
| **Сборка настольного лаунчера** | Правка Svelte без прогона Tauri-сборки | Регрессия TypeScript/Vite или потеря `com.apple.security.device.audio-input` при подписи | Проверяем `bun run check`, `bun run build` и `scripts/build-launcher.sh --no-install` (проверяет `codesign --verify --strict` и entitlement микрофона) |

## 3. Возможности и пробелы текущего кода

- **Уже есть:** `install_archive`, `remove_mod`, `inspect_mods`, `toggle_mod` в `launcher/core/src/gothic_launcher/mods.py`; RPC `mods.list|toggle|install|remove|ensure_dir` в `control.py`; CLI `gothic-launcher mods ...`; `ModsPanel.svelte` с локальной установкой `.gmod`; `scripts/gothic_mod.py pack`.
- **Пробелы, которые закрываем:**
  1. `launcher/core/src/gothic_launcher/mods.py`: `verify_archive`, `expected_sha256` в `install_archive`, `install_from_url` (HTTPS + лимит + SHA-256), `export_mod` (детерминированный `.gmod` с `sha256`).
  2. `launcher/core/src/gothic_launcher/control.py` и `cli.py`: RPC `mods.install_url` и `mods.export`; CLI `gothic-launcher mods install <path|https-url> [--sha256 <hex>]` и `gothic-launcher mods export <mod_id> <out.gmod>`.
  3. `scripts/gothic_mod.py`: команды `verify <archive.gmod> [--sha256 <hex>]` и `pack-catalog <mods_dir> <out_dir> [--base-url <url>]`.
  4. `launcher/app/src/`: кнопка «Установить по URL…» (HTTPS + опциональный SHA-256), кнопка «Экспорт .gmod» на карточке каждого мода через нативный диалог `save()` и подсказка про `F11 / Alt+M` в игре.

## 4. Критерии приёмки

1. **Python-тесты (`launcher/core/tests/test_mods.py`, `scripts/tests/test_gothic_mod.py`):**
   - `verify_archive` и `install_archive(..., expected_sha256=...)` (успех и отказ при несовпадении SHA-256).
   - `install_from_url` (HTTPS + SHA-256, отказ для `http://`/`file://`, несовпадение SHA-256, превышение лимита байт с удалением временного файла).
   - `export_mod` (побайтная детерминированность и совпадение с `gothic_mod.py pack`, round-trip экспорт → проверка → установка).
   - `Control` RPC (`mods.install_url`, `mods.export`) и CLI (`gothic-launcher mods install --sha256`, `export`, `gothic-mod verify`, `pack-catalog`).
2. **Сборка лаунчера:**
   - `bun run check` (`svelte-check`) — 0 ошибок и предупреждений.
   - `bun run build` (`vite build`) — успешно.
   - `scripts/build-launcher.sh --no-install` — собран и подписан `Gothic AI.app` с проверенным entitlement микрофона (рабочий `/Applications/Gothic AI.app` не перезаписывается).
3. **Проверки репозитория:** `python3 scripts/check.py run`, `engine_layers.py`, `debt.py` и зелёный `CI/tests`.

# Каталог-стор модов через GitHub (`catalog.json`, GitHub Releases + вкладка «Каталог» в лаунчере)

Дата: 2026-11-30
Область: `launcher/core`, `launcher/app`, `scripts/gothic_mod.py`, `.github/workflows/mods-catalog.yml`, `mods/community-catalog.json`

## 1. Цель и эталон с числами

После добавления установки `.gmod` по HTTPS URL и `gothic-mod pack-catalog` (`PR #1904`) игрок всё ещё должен сам искать ссылки и вручную ставить зависимости. Нужен полноценный **каталог-стор модов прямо в лаунчере**, полностью работающий на инфраструктуре GitHub без собственного бэкенда и баз данных.

**Архитектура стора на GitHub:**
- **Официальные моды** (`mods/examples/*`, без тестового `faulty_listener`) автоматически пакуются workflow `.github/workflows/mods-catalog.yml` в детерминированные `.gmod` и публикуются в скользящий GitHub Release `mods-catalog` вместе с итоговым `catalog.json`.
- **Сторонние моды сообщества** добавляются авторами через обычный Pull Request в `mods/community-catalog.json` (ссылка на `.gmod` из их собственного GitHub Release + `sha256` + метаданные). CI валидирует каждый PR (`gothic-mod validate-catalog`), а при слиянии в `main` workflow объединяет официальные и сторонние записи в общий `catalog.json`.
- **Альтернативные каталоги:** игрок может указать в `mods.catalog_url` любой HTTPS-адрес `catalog.json` или короткий алиас `github:<owner>/<repo>` (`github:<owner>/<repo>@<tag>`).

**Эталонные числа и лимиты:**
- URL каталога по умолчанию: `https://github.com/kaifaty/GothicAI/releases/download/mods-catalog/catalog.json` (`github:kaifaty/GothicAI`).
- Максимальный размер `catalog.json`: `2 МиБ` (`MAX_CATALOG_BYTES`), таймаут чтения каталога `15 с`.
- Безопасность каждой записи каталога: строгий `https://` URL, обязательный `sha256` (64 hex-символа), валидный `id` (`[a-z][a-z0-9_]*`), `schema_version == 1`.
- Автоустановка зависимостей: топологический порядок установки отсутствующих зависимостей из каталога с обнаружением циклов и отсутствующих пакетов; каждый архив ставится через `install_from_url(..., expected_sha256=entry.sha256)` с атомарной заменой.

## 2. Как это решают другие и их ловушки

| Система | Подход | Ловушка | Наше решение |
|---|---|---|---|
| **Obsidian Community Plugins / Homebrew Taps** | JSON-реестр в GitHub-репозитории + бинарники в GitHub Releases | Нет проверки хэша при скачивании релиза (подмена ассета тега) | Обязательный `sha256` в каждой записи `catalog.json`, сверяемый перед распаковкой |
| **Собственный портал модов** | Отдельный сервер, БД, S3, модерация аккаунтов | Стоимость, поддержка, точка отказа | 100% GitHub Releases + Actions + PR-модерация `mods/community-catalog.json` |
| **PR-workflow с `contents: write`** | Запуск публикации на событиях PR | Риск утечки `GITHUB_TOKEN` из форков | На `pull_request` — только read-only `validate`; публикация релиза (`contents: write`) — только на `push` в `main` / `workflow_dispatch` и только при `github.repository == 'kaifaty/GothicAI'` |

## 3. Что добавляем

1. `mods/community-catalog.json` — реестр сторонних модов (`schema_version = 1`).
2. `scripts/gothic_mod.py` — `--exclude` и `--merge-catalog` в `pack-catalog` + команда `validate-catalog <path>`.
3. `.github/workflows/mods-catalog.yml` — проверка PR + автоматическая публикация GitHub Release `mods-catalog`.
4. `launcher/core/src/gothic_launcher/catalog.py` + `settings.py` (`mods.catalog_url`) + `control.py` (`mods.catalog`, `mods.install_catalog`) + `cli.py` (`mods catalog`, `mods install-catalog`).
5. `launcher/app/src/components/ModsPanel.svelte` — переключатель **Установленные / Каталог (GitHub)** с поиском, статусами (`Установлен` / `Обновление`), установкой с зависимостями в 1 клик и настройкой источника каталога.

## 4. Критерии приёмки

1. **Python-тесты (`launcher/core/tests/test_catalog.py`, `scripts/tests/test_gothic_mod.py`):**
   - `resolve_catalog_url` (default, `github:owner/repo`, `github:owner/repo@tag`, HTTPS, отказ для `http://`/`file://`).
   - `fetch_catalog` (парсинг, статусы `not_installed`/`installed`/`update_available`, отказ на не-HTTPS, битом SHA-256 и превышении `2 МиБ`).
   - `install_from_catalog` (топологическая установка цепочки зависимостей с проверкой SHA-256, отказ на цикле и отсутствующей зависимости).
   - RPC `mods.catalog` / `mods.install_catalog`, CLI `gothic-launcher mods catalog` / `install-catalog`, `gothic-mod pack-catalog --exclude --merge-catalog` и `validate-catalog`.
2. **Сборка лаунчера:** `bun run check`, `bun run build`, `scripts/build-launcher.sh --no-install` — 0 ошибок.
3. **Проверки репозитория:** `python3 scripts/check.py run`, `engine_layers.py`, `debt.py` и зелёный `CI/tests`.

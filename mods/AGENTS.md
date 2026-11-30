# mods/ — Модкит на Luau и каталог модов

Полное руководство — [`docs/modding.md`](../docs/modding.md), справочник API и типы — [`sdk/v1/api-v1.md`](../sdk/v1/api-v1.md) и [`sdk/v1/gothic_sdk.d.luau`](../sdk/v1/gothic_sdk.d.luau), самодостаточная памятка для внешних агентов (EN) — [`sdk/v1/llms.txt`](../sdk/v1/llms.txt), пошаговый скилл — [`.claude/skills/modding/SKILL.md`](../.claude/skills/modding/SKILL.md). Общие правила репозитория — корневой [`AGENTS.md`](../AGENTS.md).

- **Пространства имён и валидация:** каждый мод создаёт сущности (`items`, `recipes`, `quests`, `dialogs`, `factions`, панели, HUD, настройки, хоткеи, события) строго под своим префиксом `<mod_id>:*`. Правки чужих сущностей делаются только через `patches/*.json` (Data Stage Pass 2), а не копированием JSON.
- **Проверка после любой правки мода или каталога:**
  - `python3 scripts/gothic_mod.py validate mods/examples` (или целевой папки модов);
  - `python3 scripts/gothic_mod.py check mods/examples` (дополнительно прогоняет `gothic-mod-runner` при наличии сборки);
  - для правок [`mods/community-catalog.json`](community-catalog.json) обязательно `python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json`;
  - для правок `scripts/gothic_mod.py` или `launcher/` — `python3 scripts/check.py run`.
- **Грабли Luau-песочницы и движка (частые ошибки):**
  - В синхронных read-only хуках (`damage.calculate`, `spell.cast`, `item.tooltip`) бюджет `0.25 мс`; вызов `world.transaction` или `state.set` внутри них запрещён, вызывает откат и прибавляет fault к карантину (5 сбоев подряд отключают мод). Побочные эффекты переносите в события `modkit:combat_hit` / `modkit:spell_cast`.
  - В игровом UI (панели, HUD, названия, тосты, диалоги) **не используйте** Unicode длинное тире `—` (`U+2014`) и редкие символы: битовый шрифт Gothic (CP1251) рисует их как битые глифы (`в"`). Пишите обычный ASCII `-`.
  - `tx:set_state` и `state.set` принимают только скаляры (`number | boolean | string`). Таблицы не сериализуются напрямую — раскладывайте поля по ключам. Ключи `cfg:*` и `hotkey:*` зарезервированы под `ui.register_setting` и `ui.register_hotkey`.
  - При `mod reload` движок закрывает `lua_State`, очищает реестры панелей/настроек/хоткеев и заново исполняет `scripts/main.luau`, поэтому все `ui.register_*`, `hooks.register` и `events.on` должны регистрироваться на верхнем уровне `main.luau` идемпотентно.
  - Любые изменения игрового UI модов принимаются не по тексту кода, а по PNG-скриншотам через `python3 scripts/check_modkit_ui.py --host local --no-build` (или через целевой `.bench`).
- **Что не попадает в git и `.gmod`:**
  - В `.gmod` и git запрещены оригинальные ресурсы Gothic (`.vdf`, `.zen`, `.dat`, `.bik`, `.mrm`, `.mdm`, `.man`, `.mdh`, `.mms`, `.tex`, `.sgt`, `.dls`), а также `.sav` и `.blend` (блокирует `gothic-mod pack/verify` и CI).
  - Не включайте `mods/examples/faulty_listener` в продовый каталог — это тестовый мод для проверки карантина сбоев (workflow `mods-catalog.yml` исключает его флагом `--exclude faulty_listener`).

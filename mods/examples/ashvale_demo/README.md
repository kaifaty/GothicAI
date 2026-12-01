# Долина Эшвейл (`ashvale_demo`)

Полноценный автономный вертикальный срез 3D Action-RPG, построенный на базе `engine-platform` + `engine-rpg` + `assets/engine-core` + **Modkit SDK v2.0** + **WorldPack** — **без единого файла Gothic II**.

## Что внутри

- **Долина 100×100 м** (`ASHVALE.ZEN`, собирается процедурно в `content/worlds/ASHVALE/` скриптом `scripts/build_ashvale_world.py` + `gothic-mod build-world`): южный тракт, площадь, кузница Брана, трактир «Пепельный очаг», сторожевая башня, северная опушка и стоянка лазутчиков + `navmesh.bin`.
- **4 ИИ-жителя** (Бран, Мира, Вард, Кейл) с `WorldPack` (`ai/world.json`, `places.json`, `characters.json`, `lore.json`, `communities.json`) и **2 противника** (Пепельный волк, Лазутчик с перевала).
- **Action-RPG боёвка и знак**: `combat.formula` (`<= 0.25 мс`), `level.up`, знак «Искра Углей» (`ashvale_demo:igni_spark`, `spell.cast`), крафт Клинка Углей на наковальне (`BSANVIL`), расходуемый эликсир бодрости (`item.use`).
- **Квест «Пепельный тракт» с двумя исходами**: силовой (`combat_victory` через Варда) или мирное перемирие (`peaceful_accord` через Кейла), оба публикуют `mod_fact` в память ИИ-NPC.
- **UI**: минималистичный HUD (`ashvale_demo:hud`) и Кодекс долины (`F7` / Mod Hub `F11`).

## Сборка долины и запуск

```bash
# 1. Собрать полную рабочую копию игры с 3D-долиной 100x100 м (вне git):
python3 scripts/build_ashvale_world.py --stage-game .bench-out/ashvale_demo

# 2. Запустить движок напрямую без Gothic II:
OPENGOTHIC_ENGINE_CORE=assets/engine-core \
  ./OpenGothic/build/opengothic/Gothic2Notr -window --game .bench-out/ashvale_demo

# 3. Запустить ИИ-сервер с WorldPack Эшвейла:
uv run --project server gothic-ai --world-pack .bench-out/ashvale_demo/ai --llm off

# 4. Или собрать .gmod-пакет и установить через лаунчер (или из каталога GitHub):
python3 scripts/gothic_mod.py pack .bench-out/ashvale_demo .bench-out/ashvale_demo-1.0.0.gmod
```

# Голова и грум Ксардаса (`NONE_100_XARDAS`) на пайплайне ICT-FaceKit

## Цель и критерии приёмки

- Перенести `NONE_100_XARDAS` на универсальный 100% MIT пайплайн **Tripo 3.5 (`v3.5-20261108`, `full` + `bald`) → ICT-FaceKit (51 ARKit blendshape) → Blender 5.3 Hair Curves → GRM2 + динамические 4-зонные морщины**, сохранив узнаваемый образ пожилого некроманта из Gothic 2:
  - худощавое возрастное лицо с орлиным носом и глубокими морщинами (`--wrinkle-age 1.35`);
  - бледные ледяные глаза некроманта с рефракцией роговицы и тенью век (`--eye-style pale`);
  - короткая зачёсанная назад слоново-серебристая седина с залысинами и ровной кромкой затылка (без хвоста, `kind=0`, `guides=0`, 0 стоимости GPU-физики, 0 пересечений ушей);
  - седая заострённая V-бородка, усы-подкова без центра верхней губы, кант по челюсти и густые брови (`--beard-style goatee`, `SkinAttached`).
- Проверить в башне Ксардаса (точечные факелы) и на полуденном солнце Хориниса (`NW_CITY_MERCHANT_TRADE_04`) в нейтрали и на мимике (`S_ANGRY`, `S_FRIGHTENED`).

## Итог (v4, принят 2026-12-05)

- Сборка: `xardas-head-1` подключена в рабочий набор `working-42` вместе с `PC_HERO` (`~/.local/share/gothic-ai/content/`).
- Фит ICT-FaceKit: `BALD->FULL` верх лица `0.50 мм`, медианная ошибка NRICP по лицу `0.28 мм`.
- Грум `head.groom`: `86 137` прядей (`38 000` статичных прядей скальпа/затылка + `3 309` пушковых + `30 838` прядей бороды/бровей + `13 990` щетины по челюсти, `20.4 МБ`, `0` отброшенных под срезом шеи).

![Башня Ксардаса и затылок](xardas-v4-tower.jpg)

![Солнце Хориниса и мимика с морщинами 1.35x](xardas-v4-sun-expr.jpg)

## Артефакты вне git

- Рабочие исходники (Tripo 3.5 `full/model.glb` 151 МБ, `bald/model.glb` 140 МБ, `raw.npz`, 4K bake, `hair_curves_groom.blend`): `~/.local/share/gothic-ai/mpfb/work/xardas-ict/`
- Staging-часть: `~/.local/share/gothic-ai/content-staging/xardas-head-1/`
- Активный игровой контент: `~/.local/share/gothic-ai/content/` (`enabled.json` → `working-42`, `characters/xardas/`, `materials/head_xardas/`)
- Контрольные кадры проверок v1–v4: `.bench-out/xardas-verify-v{1,2,3,4}/`

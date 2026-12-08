# Голова и грум Диего (`PC_THIEFOW`, `PC_THIEF_NW`, `PC_THIEF_DI`) на пайплайне ICT-FaceKit

## Цель и критерии приёмки

- Перенести все три игровых инстанса Диего (`PC_THIEFOW`, `PC_THIEF_NW`, `PC_THIEF_DI`) на 100% MIT-пайплайн **Tripo 3.5 (`v3.5-20261108`, `full` + `bald`) → ICT-FaceKit (51 ARKit blendshape) → Blender 5.3 Hair Curves → GRM2 + динамические 4-зонные морщины**, сохранив узнаваемый облик из Gothic 2:
  - средиземноморский / иберийский тип лица с выраженной нижней челюстью, резкими носогубными складками и возрастной текстурой (`--wrinkle-age 1.2`, `--head-scale 1.18`);
  - глубокие тёмно-карие глаза с анатомичной посадкой зрачков, куполом роговицы и тенью верхнего века (`LidShade`);
  - иссиня-чёрные (`JET-BLACK`) гладко зачёсанные назад волосы с плотной кромкой лба и компактным низким хвостиком на уровне мочки уха с тонкой тёмной перевязкой;
  - густые тёмные усы-подкова, аккуратные бакенбарды и брови без паразитных волосков в носогубных складках (`--beard-style mustache`).
- Проверить в движке на дневном солнце и в сумерках, в 6 ракурсах (фас, 3/4, профиль, тыл, бюст) и на мимике (`S_ANGRY`, `S_FRIGHTENED`, `S_FRIENDLY`).

## Итог (v10, принят 2026-12-06)

- Сборка: `diego-head-1` подключена в рабочий набор `working-43` вместе с `PC_HERO` и `NONE_100_XARDAS` (`~/.local/share/gothic-ai/content/`). Попутно исправлен баг в `scripts/content/building_set.py` (`entry_maps` не включала вложенные карты `wrinkle`), из-за которого `compose` терял `skin_wrinkle_{mask,normal}.dds` у всех ICT-голов.
- Параметры сборки:
  `--instance PC_THIEFOW,PC_THIEF_NW,PC_THIEF_DI --slug diego --beard-style mustache --wrinkle-age 1.2 --head-scale 1.10`
- Бюджет генерации Tripo 3.5: `130 cr` (~`$1.30`, две модели `full` + `bald`).
- Ключевые доработки пайплайна `ict/` за итерации v1–v10:
  - **Мультиинстансность и масштаб головы:** поддержка списка инстансов через запятую (`--instance A,B,C`) и параметра `--head-scale` в `build_ict_head.py` / `ict_export.py`.
  - **Анатомия черепа, челюсти и глаз (`ict_fit.py`, `ict_export.py`):** 6-ступенчатый NRICP с сохранением опорных точек глаз (`36..47`), губ (`48..67`) и нижней челюсти (`Jaw Angle = 11.95` против `12.05 см`), защита ширины свода черепа (`parietal 14.77 → 15.45 см`), симметричная анатомическая посадка глаз (`IrisX = 0.558/0.556`, `IrisY = 0.409/0.407`), центрирование `eye_rim` по подогнанной коже и только фронтальный (`Vn_y < -0.25`) 0-penetration guard век.
  - **Текстуры лица, глаз и губ (`ict_bake.py`):** тёмно-каряя радужка (`RICH DARK BROWN`), корень ресниц без светлой «корки», очистка взорванных Cycles-нормалей на сомкнутых губах, исправление UV-координат губ в `skin_orm.png`, перенос рельефа носогубных складок с `full`-меша и широкий high-pass (`sigma=64`).
  - **Грум и низкий хвостик (`groom_shell.py`, `hair_curves_groom.py`, `facial_hair.py`, `groom_export.py`):** рампа `JET-BLACK`, детектор низкого узла хвоста на уровне мочки уха (`z = -0.37 см` вместо середины затылка `+3.11 см`), компактный наклонный хвост с тонкой 2-витковой перевязкой, пропуск пустых групп лицевых волос в `groom_export.py`, жёсткий фильтр тёмных волос (`d_crisp > 0.78`) против паразитных точек усов в носогубных складках.
- Грум `head.groom`: `71 972` пряди (`41 821` скальп + `2 379` компактный низкий хвостик + `2 924` пушковые + `24 848` усы/бакенбарды/брови, `20.1 МБ VRAM`, `0` отброшенных), `head.glb` (`7 parts, 24 069 vertices, 51 targets`, `23.7 МБ`).
- Последующий целевой дотюнинг (в т.ч. хвоста и мелких деталей) запланирован после реализации автоматического верификатора похожести — см. [#2071](https://github.com/kaifaty/GothicAI/issues/2071).
- **2026-12-07 (v15b, рабочий набор `working-45`):** переработан генератор усов `is_mustache_only` в `facial_hair.py`: 4-NN интерполяция UV-карты темноты (убраны 2–3 мм ступеньки вершин), переход с коротких 1.2–3.2 мм точек на зачёсанные 5.5–8.8 мм пряди (`72–104 мкм`, 16.6k прядей, микро-клэмпинг 240 пучков, подъём 11–18°, разброс тонов в пределах чёрной рампы), парикмахерская подрезка кончиков `_barber_trim_mustache_strands` по кромке верхней губы без выкидывания корней и чистая подрезка кончиков крыльев по низу нижней губы (`mustache_stray_cheek_pct = 0.0%`, `mustache_stray_island_pct = 0.0%`, 14/14 `pre-game PASS`).
- **2026-12-07 (v16, рабочий набор `working-46`):**
  - масштаб головы увеличен с `--head-scale 1.10` до `1.18` (ширина в игре `~20.6 см` с `uniformHeadFrame`, вровень с оригинальной `HUM_HEAD_THIEF × 1.10 = 20.57 см` на широких плечах `Mdl_SetModelScale(1.1, 1.0, 1.0)` в броне Призрака);
  - исправлена инверсия оси `Y` нормалей из Blender Cycles (OpenGL `+Y` вверх → Vulkan/DirectX `+Y` вниз под `mappedNormal()` OpenGothic) в `ict_bake.py`, добавлены лёгкое сглаживание гранёных рёбер Tripo (`sigma=1.0`), мягкое `tanh`-сжатие экстремальных уступов (`b_cap=0.48`) и запечённый Toksvig Specular AA по дисперсии итоговой карты нормалей в `skin_orm.png` (`pre-game` 14/14 `PASS`, `lip_normal_exploded_pct = 0.0%`, `skin_orm_lip_y_err_px = 0.2 px`);
  - в `head_paths.py` поддержана новая раскладка кэша базы (`<hash>/content/models`).

![Утверждённый концепт A](img/diego-concept-a.jpg)

![Форензик-сравнение лица v10 против концепта A (50/50 и зоны)](img/diego-v10-face-forensic.jpg)

![Аудит черепа, профиля и низкого хвоста v10 1:1 против концепта A](img/diego-v10-skull-tail-audit.jpg)

![Шесть ракурсов и бюст v10 в OpenGothic](img/diego-v10-angles.jpg)

![Мимика и сумеречное освещение v10](img/diego-v10-expr-light.jpg)

## Артефакты вне git

- Рабочие исходники (Tripo 3.5 `full/model.glb`, `bald/model.glb`, `raw.npz`, 4K bake, `hair_curves_groom.blend`): `~/.local/share/gothic-ai/mpfb/work/diego-ict/` (резервная копия без `*.npz`: `/mnt/shared/gothic-ai/npc-heads-backup/diego-ict/`).
- Staging-часть: `~/.local/share/gothic-ai/content-staging/diego-head-1/` (резервная копия: `/mnt/shared/gothic-ai/content-staging-mac/diego-head-1/`).
- Активный игровой контент: `~/.local/share/gothic-ai/content/` (`enabled.json` → `working-43`, `characters/diego/`, `materials/head_diego/`, резервная копия набора: `/mnt/shared/gothic-ai/content-staging-mac/working-43/`).
- Контрольные кадры проверок v9–v10 и live smoke: `.bench-out/diego-{v9,v10,live-smoke}/`.

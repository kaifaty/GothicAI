# Разделяемые glTF-анимации, ретаргетинг по `BoneRole` и базовый пакет `engine-core`

Дата: 2026-12-01  
Слой: `platform` (`OpenGothic/common/graphics/mesh/animretarget.{h,cpp}`, `gltfskin.{h,cpp}`, `skeletonprofile.{h,cpp}`, `resources*.cpp`), пакет `assets/engine-core/animations/humanoid_base.json`, генераторы `scripts/build_engine_core_assets.py` и `scripts/build_ashvale_world.py`.  
Связанные документы: [Архитектурный план RPG-движка](../2026-11-30-standalone-rpg-engine/README.md#7-принятые-решения-2026-11-30-уточнены-2026-12-01), [Исследование скелетов](../2026-11-modern-skeleton/README.md), [Свои персонажи](../../../docs/own-content-characters.md).

---

## 1. Цель

Завершить персонажный стек Phase R5:
1. Дать движку нативный **ретаргетинг анимаций между разными скелетами по `BoneRole`**, чтобы любой скиннинговый гуманоидный `.glb` (UE/MPFB, Mixamo, VRM/Godot, Blender, Quaternius — с любыми именами костей, локальными осями, ростом и числом костей позвоночника) мог играть общие клипы из внешней библиотеки (`.glb` или компактного `.json`) без дублирования дорожек в каждой модели.
2. Поставить в открытый системный пакет [`assets/engine-core/animations/humanoid_base.json`](../../../assets/engine-core/animations/humanoid_base.json) (CC0 1.0, без бинарных `.glb` в git) **базовый гуманоидный набор Action-RPG анимаций** (покой, шаг, бег, прыжок/падение, 1H-комбо и боковые удары с боевыми событиями `DEF_OPT_FRAME`/`DEF_HIT_END`/`DEF_WINDOW`, парирование `T_1HPARADE_0`, отскок/уклонения `T_1HJUMPB`/`T_1HDASH{B,L,R,F}`, получение урона `T_STUMBLE*`, смерть `T_DEAD`/`S_DEAD`, речевые жесты `T_DIALOGGESTURE_01`/`02` на слое 2).
3. Перевести гуманоидов `ashvale_demo` на общую библиотеку `engine-core` (0 дублированных встроенных клипов в 6 моделях людей; четвероногий волк `ash_wolf.glb` сохраняет собственные клипы и не получает гуманоидных).

---

## 2. Эталон с числами и чужие решения

| Система | Как решает ретаргетинг | Главные числа / формулы | Ловушки |
|---|---|---|---|
| **Godot 4** (`SkeletonProfileHumanoid` + `RetargetModifier3D`) | Нормализует исходную и целевую позы к общей семантической таблице ролей; переносит вращение через глобальную дельту от rest-позы (`global_rest`) | Точность совпадения ориентации костей при идентичном риге `< 1e-4`; масштаб перемещения таза `target_hip_h / source_hip_h` | Без выравнивания rest-позы (`T-pose` vs `A-pose`, угол плеч `35–45°`) руки либо торчат в стороны, либо проваливаются в грудную клетку |
| **VRM 1.0 (`VRMA`)** | Каноническая T-поза с мировыми осями (`+Y` вверх, `+Z` вперёд), перенос вращений в пространстве персонажа + масштабированный вектор `hips` | 15 обязательных + до 40 опциональных костей; 0 копирования raw-трансляций конечностей | Копирование локальных трансляций не-тазовых костей ломает пропорции (растягивает руки/ноги) |
| **UE5 IK Retargeter** | Перенос FK-цепочек в пространстве персонажа + масштабирование root motion и таза по высоте ноги | Порог длины кости для выравнивания направления `> 1 см`, ограничение коэффициента роста `[0.4, 2.5]` | Пропущенные промежуточные кости (`clavicle`, `spine_02`, `twist`) ломают дочерний локальный поворот, если не вычислять локальную матрицу от уже отретаргеченной мировой матрицы целевого родителя |

### Выбранная математика (в левосторонней сантиметровой системе OpenGothic)

Все расчёты выполняются в уже приведённом пространстве `asset::ModelHierarchy` (левосторонняя система, сантиметры; конверсия `mkMatrix` учитывает сопряжение `asset::Quat(w, -x, -y, -z)`):

1. **Выравнивание rest-позы конечностей (`T-pose` ↔ `A-pose`):**  
   Для канонических сегментов с известным потомком (`Left/RightUpperArm → LowerArm → Hand`, `Left/RightThigh → Calf → Foot`) вычисляются единичные мировые векторы кости в bind-позе:
   $$\hat{d}_S[b] = \operatorname{norm}(p_S^{\text{bind}}[\text{child}] - p_S^{\text{bind}}[b]), \qquad \hat{d}_T[b] = \operatorname{norm}(p_T^{\text{bind}}[\text{child}] - p_T^{\text{bind}}[b])$$
   При невырожденной длине (`> 1 см`) и угле `< 95°` (`dot > -0.1`) строится кратчайший мировой поворот $A[b] = \operatorname{shortestArc}(\hat{d}_T[b] \to \hat{d}_S[b])$. При совпадающей rest-позе $A[b] = I$.
2. **Мировая дельта вращения источника:**
   $$\Delta R_W[b](t) = G_S^{\text{anim}}[b](t) \cdot \left(G_S^{\text{bind}}[b]\right)^{-1}$$
3. **Топологический обход целевого скелета (родитель раньше потомка):**
   - Для сопоставленной по `BoneRole` кости: $G_T^{\text{anim}}[b](t) = \Delta R_W[b](t) \cdot A[b] \cdot G_T^{\text{bind}}[b]$, затем локальное вращение относительно **уже вычисленного** родителя:
     $$L_T^{\text{anim}}[b](t) = \left(G_T^{\text{anim}}[\text{parent}_T(b)](t)\right)^{-1} \cdot G_T^{\text{anim}}[b](t)$$
   - Для несопоставленной промежуточной кости (`clavicle`, `twist`, доп. позвонок): $L_T^{\text{anim}}[u] = L_T^{\text{bind}}[u]$, а мировая матрица накапливается $G_T^{\text{anim}}[u] = G_T^{\text{anim}}[\text{parent}_T(u)] \cdot L_T^{\text{bind}}[u]$, поэтому её потомок автоматически компенсирует пропущенный сегмент.
4. **Масштабирование трансляций (`Root` и `Pelvis`):**
   - Коэффициент пропорций $s_{\text{leg}} = \operatorname{clamp}(h_T^{\text{pelvis}} / h_S^{\text{pelvis}}, 0.4, 2.5)$ (при $h_S^{\text{pelvis}} < 5\text{ см}$ берётся $1.0$).
   - Кости кроме `Root` и `Pelvis` **всегда сохраняют целевую локальную bind-трансляцию** $t_T^{\text{bind}}[b]$ (никакого растяжения конечностей).
   - Для `Root` масштабируется перемещение от bind-позиции (сохраняет root motion шага/бега/уклонения пропорционально длине ног).
   - Для `Pelvis` масштабируется мировая дельта относительно bind-позы и переводится в локальное пространство родителя `Pelvis` (корректно переносит присед, дыхание и падение при смерти `T_DEAD` на пол для персонажа любого роста).

---

## 3. Аудит движка и пробелы

Проверено по текущему коду `origin/main`:
- **`SkeletonProfile` (`OpenGothic/common/graphics/mesh/skeletonprofile.{h,cpp}`):** уже распознаёт 46 ролей (BIP01, UE/MPFB, Mixamo, VRM/Godot, четвероногие), но **ловушка**: `hasHumanoidLegs()` возвращает `true` и для волка `ash_wolf.glb` (его задние лапы ложатся на `Left/RightThigh..Foot`). Нужен явный предикат `SkeletonProfile::isHumanoid()` (`Pelvis + Head + hasHumanoidLegs() + Left/RightUpperArm + Left/RightLowerArm`), чтобы четвероногие никогда не подхватывали гуманоидный пакет.
- **`gltfskin.{h,cpp}`:** сейчас умеет читать только `.glb` со `skin` и мешем (`loadGltfSkinnedModel`), и вшивать алиасы для 4 базовых состояний (`S_RUN`, `S_WALKL`, `S_RUNL`, `T_1HATTACK`). Нет загрузки animation-only `.glb` (без меша/скина), нет загрузки компактного JSON-пакета анимаций и нет ретаргетинга между скелетами.
- **`AnimationSolver` + `MeleeDodge` + `TalkGestures`:**
  - ближний бой ищет `S_1HATTACK` / `T_1HATTACK` / `T_1HATTACKL` / `T_1HATTACKR` (с событиями `OPTIMAL_FRAME`, `HIT_END`, `COMBO_WINDOW`), парирование — `T_1HPARADE_0` (с `COMBO_WINDOW` = `defWindow`), отскок/уклонение — `T_1HJUMPB`, `T_1HDASH{B,L,R,F}`, пошатывание — `T_STUMBLE`/`T_STUMBLEB`, смерть — `T_DEAD` → `S_DEAD`, речь — `T_DIALOGGESTURE_01`, `T_DIALOGGESTURE_02` (слой 2, чтобы ноги оставались в стойке).
- **Правило git (`scripts/large_files.py`):** файлы `.glb` запрещены в git. Поэтому базовый пакет в `assets/engine-core/animations/humanoid_base.json` хранится в детерминированном читаемом JSON (`format: 1`, `< 100 КиБ`, CC0 1.0, собирается `scripts/build_engine_core_assets.py`), а сам движок поддерживает **оба формата** — `.json` и внешние `.glb` (для модов, Blender, Quaternius, Mixamo).
- **Выключатель и кэш:**
  - `OPENGOTHIC_ANIM_RETARGET=0` (`AnimRetarget::setEnabled`) полностью отключает подмешивание и ретаргетинг общих библиотек (возврат к встроенным клипам `.glb`).
  - В `meshes.json` добавляется необязательное поле `"animations"`: строка (путь к `.glb`/`.json`), массив путей, или `false` (отказ от дефолтной библиотеки `engine-core`).
  - Библиотеки кэшируются в `Resources::animLibCache` — один разбор с диска на всех NPC.

---

## 4. Критерии приёмки

1. **Математические и кросс-скелетные контракты (`gothic-gltf-skin-test`):**
   - Идентичный скелет: ретаргетинг воспроизводит оригинальные матрицы `mkMatrix(sample)` с погрешностью `< 1e-4`.
   - Кросс-скелет (Mixamo с повёрнутыми осями и 2 позвонками ↔ UE/MPFB 24 кости с ключицами и 3 позвонками): `Head`, `LeftUpperArm`, `RightUpperArm`, `LeftThigh` достигают целевых мировых ориентаций с погрешностью `< 1e-3`, длины костей не растягиваются.
   - `T-pose` ↔ `A-pose`: выравнивание рук переводит T-позу в естественную стойку и не заворачивает руки в грудь.
   - Масштабирование роста (`1.80 м` → `1.44 м`, $s = 0.80$): `Pelvis` и `Root` масштабируются ровно в `0.80×`, локальные трансляции остальных костей сохраняют bind-длину целевого скелета.
   - Загрузка обоих форматов библиотеки: animation-only `.glb` (без меша/скина) и реального `assets/engine-core/animations/humanoid_base.json`.
   - Выключатель `OPENGOTHIC_ANIM_RETARGET=0`, отказ на битых файлах, `SkeletonProfile::isHumanoid()` (`true` для BIP01/UE/Mixamo/VRM, `false` для волка).
2. **Живая standalone-игра (`gothic-ashvale-demo-contract` + `scripts/check_ashvale_visual.py`):**
   - Все 6 гуманоидов `ashvale_demo` собираются без встроенных клипов и автоматически получают полный репертуар (`S_RUN`, `S_WALKL`, `S_RUNL`, `S_1HATTACK`, `T_1HATTACK`, `T_1HATTACKL`, `T_1HATTACKR`, `T_1HPARADE_0`, `T_1HJUMPB`, `T_1HDASHB/L/R/F`, `T_STUMBLE`, `T_DEAD`, `S_DEAD`, `T_DIALOGGESTURE_01/02`) из `assets/engine-core/animations/humanoid_base.json`, с активными боевыми окнами (`isAttackAnim()`, `isDefWindow()`).
   - Волк `ash_wolf.glb` сохраняет свои 2 клипа и не получает гуманоидных (`T_1HPARADE_0 == nullptr`).
   - Прогон под `strace` на Ryzen (`0` обращений к файлам Gothic II) + `scripts/island.sh` (обязателен для правок `platform`) + `scripts/check_ashvale_visual.py` (9/9 кадров с визуальной проверкой поз) + `SCENARIO=load_rewind` (0 регрессий Gothic II).
3. **Гарды CI:** `large_files.py check` (0 `.glb` в git), `debt.py check` (0 роста), `engine_layers.py check` (0 нарушений), `scripts/check.py run`, зелёные `tests`.

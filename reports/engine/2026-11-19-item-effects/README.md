# Effects of objects

## How it works now

With 2026-11-19, the subject in the world shows its effect (`C_ITEM.effect`) as in the original.

- **What it does.** The grid of an object and its effect is one object `ItemView`. It's made by one factory from the world and the record
  subject: `ItemView(World&, const ItemRecord&)`, grid within — `World::addView`. The effect —
  `loadVisualFx(record.effect)`, strenuous. Particles are born on the grid of an object (`Effect::setMesh`).
  The effect follows the grid matrix at each change and goes away with it.
- **Where the effect is:**
  - lying object (`Item`, `ObjVisual::setWorldItem`): grid and effect are made and left with a piece of world
    (`createView` / `releaseView`), no particles without a grid;
  - slots on the body (`MdlVisual`): sword, bow, shield, ammunition, subject of state, slot bones;
  - slot (`Interactive::setSlotItem`);
  - a torch in his hand if he has a net, not a set ZEN;
  - arrow and bolt in flight (`Bullet` of the subject, not spells) and sticking out in the world, in the body and in a moving object
    (`World::stickArrow`, `Npc::stickArrow`, `MdlVisual::stickArrow` whole-face). Levels are like
    `oCAIArrow`:  `KEY_INVEST_2` (`ItemView::setLevel`), the first shot in the world or body — `KEY_INVEST_3`; at
    fire arrow light 300 and 400 cm. A thrust-out arrow holds the 20 effect from game time (`ItemView::fadeEffectIn`,
    the arrow of the original dies,)then the effect goes away, the arrow remains. Preservation is the same: loaded protruding arrows
    effectlessly.
- **Where there's no effect:** inventory and its render, chest, side quiver (his arrows take a bare net), armor worn.
- **Modules:**
  - `common/graphics/itemview.*` — owner, RPG layer (line in `scripts/engine_layers.py`): key level and attenuation
    effect here;
  - `world/bullet.*`, `world/world.cpp`, `mdlvisual_quiver.cpp` — projectile;
  - `mdlvisual.*` (item slots – `ItemAttach`), `objvisual.*`, `game/inventory.cpp` – places that take the form
    subject;
  - `pfx/pfxbucket.cpp` — the point of the particle on the static grid given to the emitter is taken in the grid coordinates and placed
    emitter. Previously, such a grid without a posture gave a point not on the subject;
  - `resources.cpp` — grid-issuer named prototype: static grid it `.MRM` (previously was only on the basis of the
    `.3DS`, and the object had no grid for particles,)morph grid `.MMB` (bows).
- **Tick** — where the owner has: slots and arrows on the body tick in `MdlVisual::updateAnimation`, arrows in the world - in the
  `World::updateStuckArrows`. The reclining object and the projectile have no tick: the particles and light of the effect live in their own atmosphere
  systems.
- **Unknown name of effect** — one line of the "invalid visual effect"engine to a name in any register the (second time the name is not
  searched), object without effect.
- **How to disable:** `[GAME] itemEffects=0` (1 as in the original,) or `JIVAT_ITEM_EFFECTS=0` as in the default
  kick-off. The variable in `Gothic.ini` is not written. The key is read when the view is made and when the unloaded view returns:
  live effects remain until the change of (appearance wear, remove, unload a piece).
- **What's being tested:** `gothic-placed-items-contract`,  `itemEffects` function on base items NEWWORLD:
  - "live effect" - the emitter is active, particles take points from the grid of the object, the position - the emitter itself;
  - `ITPO_HEALTH_01`, the living effect on its grid, goes beyond the matrix from physics, after which the
    `releaseView` no effect; `ITMI_GOLD` without `effect`, no effect;
  - `ITMW_BELIARWEAPON_1H_01` harad: in the hand after pulling - the effect of bone `ZS_RIGHTHAND`, after shifting to 3 m
    followed; on the belt after removal - there is; stock-taken - no;
  - `ITRW_ADDON_FIREBOW` on the back, there is;
  -  `itemEffects` 1: `Settings::getI` and `ItemView::enabled` on empty INI without a key, not the value of the key
    `Gothic.ini` installation;  0 new species without effect;
  -  `arrowEffects` function: `ITRW_ADDON_FIREARROW` shot - live effect on `KEY_INVEST_2`, through the flight step it is
    projectile; rebound from stone - `KEY_INVEST_3` in flight; after hitting the ground - `KEY_INVEST_3` on the protruding arrow, on
    19 999 ms effect is, on 20 000 ms no, the arrow in place; arrow in Harad - effect at the point of "bone × displacement
    " and in the process of transfer and in the animation; arrow in a moving object - the effect goes with it; `ITRW_ARROW` and
    `itemEffects` 0 (until the very sticking) - without effect; record of the world's protruding arrows read in `main` markup, entry
    arrows in the body in `main` (APR1, version 1) loaded, loaded without effect; `item put` on `C_ITEM`, NPC and
    the name of the name is "no item" `bench.log`. The contract includes arrow sticking itself for the duration of the script.

  Streaming return of the species (`restore`) with the effect of the contract does not pass: the screenless world does not `WorldView`.
  Unloading and returning the grid of the reclining object and the slot of the object checks `gothic-mesh-gltf-test`.

  Stand: `item put <instance> <dist> <angle> [height]` puts the object in the hero (only an instance of `C_ITEM`, otherwise
  "no item"), `itemfx` writes the `bench.log` number
  living effects of objects and those that are closer to the range of particles ([`scripts/bench/README.md`](../../../scripts/bench/README.md)).
- **Limitations:**
  - particles born before the species die out 0,3–0,4 s, like any engine effect: no new without a grid;
  - particles of strained onions are born on the bow grid at rest: morph `S_READY` shifts it to 44 cm, the emitter does not see this;
  - arrow in NPC, which the animation pass is missed (outside the frame and shadows on LOD, far NPC screenless learning,
    the frozen world of the)arena loses its effect on its first update after 20 s, before it is seen again;
  - the radius of light of the effect screenless contract does not see (such a world does not have light sources): 300 and 400 cm are checked by
     `SPELLFX_FIREARROW` keys, the light itself - on the clip;
  - noise-price (2026-11-20, `PERF_ENV_A='JIVAT_ITEM_EFFECTS=0' scripts/perf-content.sh fb-view-45 fb-view-45 itemfx`,
    Ryzen, A B B A): p50 8,371 → 8,442 ms (+0,84 %), p95 10,074 → 10,011 ms (−0,63 %); triangles by 3 % greater,
    drawing-in 8. In no way, including the 24 of the subject in the hero, the difference does not come from the scatter of repetitions.
    The first measurement rested on the hanging of the video card with rays - it was fixed PR 1664
    ([analysis](../../render-features/2026-11-20-itemfx-rt-hang/README.md));
  - particle-type;  `particles.d` `replaces` particles named after the game particles.

## Plan and log

- 2026-11-19 — made by the owner of the "view of the object" and the effects of lying objects, slots on the body and slots of objects (section
  higher). Below is the study and design on which it is done.
- 2026-11-19 — arrows and bolts: projectile and protruding arrows take the appearance of an object, 2 and 3 levels over `oCAIArrow`, effect
  scaling arrows - 20 s Review Tails: `item put` only lets `C_ITEM` instance, contract takes built-in
  significance `itemEffects`.

Research and design, 2026-11-19. When the user learns that the engine does not show the effects of objects, he says, "Yes, come on.
we will return them, but let’s make it architecturally correct and convenient from the point of view of further development
work and modern tools». The reason - the fire of the bow and arrow ([magic](../../content/remaster/magic-fire/weapon.md)).

## Summary

- In Gothic, 280 objects have their own effect (`C_ITEM.effect`): runes, stones, amulets and potions flicker, claw smokes
  Beliara, burning fire bow and arrows, glowing staffs. Like Jivat, our engine doesn’t show any of them.
- The original rule is one: **the effect lives as long as the object is in the world**. It means lying on the ground, in the hand, on the belt
  or on the back, in the slot of an object at NPC or at an object, flies an arrow, sticks out. There is no effect in the inventory and in the chest.
  Particles are born on the grid of the object itself. The arrow effect when fired goes to the second level, when hit —
  third.
- Design: One owner of the "mesh of an object and its effect". Every place where you see an object gets it from one factory. The effect
  it is created and destroyed with the grid. Data from your records of objects, without VM. Species change with their particles
  name-name (`particles.d` `replaces`). The switch is the original key `[GAME] itemEffects`.
- Price: The world has 136–157 items with effect on the map. Particles are born only in 40 m from the camera. It's a mechanism
  the engine is already working for all effects. Measurement – one common run after merger.

## Original

Source: Recovered code Gothic II ([g2-rmk](https://github.com/Hedede/g2-rmk), `decomp/code/Game/oCItem.cpp`,
`decomp/code/AI/oCAIArrow.h`, `oCAIArrowBase.h`, `decomp/code/Core/StartUp.cpp`), linearly:

- `oCItem::InsertEffect()` this creates a `oCVisualFX::CreateAndPlay(effect, this, …)` effect when the global flag is switched on,
  there is no effect yet and the name is not empty. The object is the source of the effect; `SetPFXShapeVisual(visual)` gives particles a grid of an object.
- `ThisVobAddedToWorld`  `InsertEffect()` is called if the world is "not the inventory world"; `ThisVobRemovedFromWorld` — `RemoveEffect()`.
  An object in the hand or on the belt is also an object in the world: it is inserted into the slot of the bone NPC (`PutInSlot`).  `PutInSlot` bodies in
  no re-established code, this is the conclusion. It confirms it [task Jivat #494](https://github.com/Try/OpenGothic/issues/494):
  beliara's claw lacks black smoke in his hand.
- Arrow: when fired `effectVob->SetLevel(2,1)`, when hit by `SetLevel(3,1)` (in the code, the author's note "doesn't make
  much sense»). `RemoveEffect()` it is called when the arrow is thrown out.  `n` level – key to the `KEY_INVEST_n` effect:
  the light in the fire arrow grows from 100 to 300 and 400 cm.
-  `oCItem::s_bItemEffectEnabled` flag reads from `[GAME] itemEffects`, by default 1.
- Armor on the body is not an object in the world, but a change of the net of the body (`visual_change`). The effect of the object in the armor is not.
- Upstream Jivat the effects of objects do not: the task #494 open-mindedly. V
  [#871](https://github.com/Try/OpenGothic/issues/871) the author gives the reason for the price of particles on the grid, which are considered to be
  processor.

## Inventory

`census.py` in this folder (reads scripts and installation worlds):

```bash
uv run --no-project --with zenkit python reports/engine/2026-11-19-item-effects/census.py "<папка Gothic II>"
```

| The effect | Objects | Particles | Grid | Light | NEWWORLD | OLDWORLD | ADDONWORLD | Example |
|---|---:|---|---|---|---:|---:|---:|---|
| `SPELLFX_WEAKGLIMMER` | 113 | `WEAK_GLIMMER` 100.0/with | MESH | — | 29 | 36 | 30 | `ITMI_ADDON_STONE_01` |
| `SPELLFX_ITEMGLIMMER` | 63 | `ITEM_GLIMMER` 100.0/with | MESH | — | 8 | 8 | 6 | `ITAM_ADDON_FRANCO` |
| `SPELLFX_FIRESWORDBLACK` | 41 | `FIRE_SWORDBLACK` 150.0/with | MESH | — | 0 | 0 | 0 | `ITMW_BELIARWEAPON_1H_01` |
| `SPELLFX_WEAKGLIMMER_RED` | 14 | `WEAK_GLIMMER_RED` 100.0/with | MESH | — | 0 | 0 | 0 | `ITRU_ARMYOFDARKNESS` |
| `SPELLFX_WEAKGLIMMER_BLUE` | 12 | `WEAK_GLIMMER_BLUE` 100.0/with | MESH | — | 4 | 3 | 5 | `ITAM_ADDON_WISPDETECTOR` |
| `SPELLFX_WEAKGLIMMER_YELLOW` | 11 | `WEAK_GLIMMER_YELLOW` 100.0/with | MESH | — | 7 | 7 | 9 | `ITRU_CHARGEFIREBALL` |
| `SPELLFX_MANAPOTION` | 8 | `MANA_POTION` 100.0/with | MESH | — | 33 | 31 | 32 | `ITMI_FOCUS` |
| `SPELLFX_HEALTHPOTION` | 5 | `HEALTH_POTION` 100.0/with | MESH | — | 51 | 52 | 58 | `ITPO_HEALTH_01` |
| `SPELLFX_FIREARMOR` | 1 | `FIRE_MODEL_KAIRO` 180.0/with | MESH | FIRESMALL | 0 | 0 | 0 | `ITAR_FIREARMOR_ADDON` |
| `SPELLFX_FIRESWORD` | 1 | `FIRE_SWORD` 150.0/with | MESH | FIRESMALL | 0 | 0 | 0 | `ITMW_BELIARWEAPON_FIRE` |
| `SPELLFX_MAGESTAFF1` | 1 | `MAGESTAFF1` 120.0/with | MESH | — | 0 | 0 | 0 | `ITMW_ADDON_STAB01` |
| `SPELLFX_MAGESTAFF2` | 1 | `MAGESTAFF2` 100.0/with | MESH | — | 0 | 0 | 0 | `ITMW_ADDON_STAB02` |
| `SPELLFX_MAGESTAFF3` | 1 | `MAGESTAFF3` 100.0/with | MESH | — | 0 | 0 | 0 | `ITMW_ADDON_STAB03` |
| `SPELLFX_MAGESTAFF4` | 1 | `MAGESTAFF4` 100.0/with | MESH | — | 0 | 0 | 0 | `ITMW_ADDON_STAB04` |
| `SPELLFX_MAGESTAFF5` | 1 | `MAGESTAFF5` 100.0/with | MESH | — | 0 | 0 | 0 | `ITMW_ADDON_STAB05` |
| `SPELLFX_ARROW` | 1 | `MAGIC_ARROW` 50.0/with | MESH | AURA | 0 | 0 | 5 | `ITRW_ADDON_MAGICARROW` |
| `SPELLFX_FIREARROW` | 1 | `FIRE_ARROW` 120.0/with | MESH | FIRESMALL | 3 | 0 | 0 | `ITRW_ADDON_FIREARROW` |
| `SPELLFX_BOW` | 1 | `MAGIC_BOW` 100.0/with | MESH | — | 0 | 0 | 1 | `ITRW_ADDON_MAGICBOW` |
| `SPELLFX_FIREBOW` | 1 | `FIRE_BOW` 120.0/with | MESH | — | 1 | 0 | 0 | `ITRW_ADDON_FIREBOW` |
| `SPELLFX_BOLT` | 1 | `MAGIC_BOLT` 100.0/with | MESH | AURA | 0 | 0 | 10 | `ITRW_ADDON_MAGICBOLT` |
| `SPELLFX_CROSSBOW` | 1 | `MAGIC_CROSSBOW` 100.0/with | MESH | — | 0 | 0 | 1 | `ITRW_ADDON_MAGICCROSSBOW` |

NEWWORLD.ZEN: 136 world-effect
OLDWORLD.ZEN: 137 world-effect
ADDONWORLD.ZEN: 157 world-effect

All effects produce particles on the grid of an object (`MESH`). Light is only found in the fire sword, armor and arrows
(`FIRESMALL`), squirt-and-bolt (`AURA`).

## How other projects handle this

- **Unreal Engine.** The effect is a component of Niagara on the socket of the grid. Particles are taken from the surface of the grid through reading
  ([Skeletal Mesh data interface](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/Niagara/UNiagaraDataInterfaceSkeletalMes-)).
  In Lyra, equipment definition is a data asset with a list of what is put on sockets. The effect lives as long as the object
  wear, and the lying object is a separate object of selection
  ([Lyra](https://dev.epicgames.com/documentation/en-us/unreal-engine/lyra-inventory-and-equipment-in-unreal-engine)).
- **Unity.**  VFX Graph Sample Mesh operator takes static or skinned grid
  ([documentation](https://docs.unity3d.com/Packages/com.unity.visualeffectgraph@17.0/manual/Operator-SampleMesh.html)).
  The effect lives in the prefab of the subject and its variants.
- **Common pattern:** one definition of an object, the effect is tied to its appearance and lives as long as the species.
- **Pitfalls:**
  - hundreds of effects in the world without cutting off in range;
  - creation and destruction at each change of state without a pool;
  - the effect forgotten when leaving the item in the inventory;
  - particles on the grid that the renderer has already unloaded.

## Our engine's capabilities

Everything except the owner:
- `Effect`  `VisualFx`, particles on the grid (`Effect::setMesh`, `PfxEmitterMesh`), key levels
  (`Effect::setKey(SpellFxKey::Invest, n)` picker `KEY_INVEST_n`);
- body effect NPC — `MdlVisual::setNpcEffect` (`C_NPC.effect`), this is a sample;
- slots of objects on the body (`MdlVisual::MeshAttach`: sword, bow, shield, ammunition, subject of condition, slot bones), slots
  objects (`Interactive::setSlotItem`), projectile (`Bullet::setView`), protruding arrows (`MdlVisual::stuckArrows` and arrows in the
  the)object lying around (`ObjVisual::setWorldItem`, the grid is created and unloaded by the stream: `createView` / `releaseView`);
- particles are born only 40 m from the camera (`PfxObjects::viewRage`);
-  `effect` is in its subject record (`ItemRecord`, partition of the `items.json` database), you do not need to read VM.

Each place puts a bare net of the subject (`World::addView(const ItemRecord&)`). No one puts the effect of the object.

## Design intent

1. **One owner.** Type "of object type:" the grid of an object and its effect together. It's created by one factory from a record
   the object and the world, moves by one matrix, ticks, takes the key level and is completely destroyed. Layers: type lives in
    `rpg` layer, next to `Effect` and `MdlVisual`; line `LAYER_RULES`.
2. **All the places are through him.**
   - laying object, together with streaming netting;
   - slots on the body: sword, bow, shield, ammunition, subject of condition, slot bones;
   - slots;
   - shell;
   - sticking-out.

   In the inventory, its render and in the chest there is no object, so there is no effect. The lateral quiver arrows are ours
   decoration, they are not in the original. They have no effect.
3. **The original rule in code is one:** the object is there – the effect is there. Arrow: 2 level at shot, 3 at shot
   the effect goes away with the arrow.
4. **Data.** The name of the effect is from its subject record. Our kind of effect is our particles under the name of the particles of the game
   (`particles.d` `replaces`), fire-magic. No need for a new format. If you need different effects on the site
   (for example, "only in the")hand – the rule will be in one type, not ten places.
5. **Disable switch:** `[GAME] itemEffects`  `Gothic.ini`, default 1, as in the original. More
   `JIVAT_ITEM_EFFECTS=0` project-rule.
6. **Tools:**
   - `census.py` — census of objects and their effects;
   - A team of test bench that puts an object into the world next to a hero;
   - live effects of objects in the journal test bench;
   - feature-line.

## Cost

Particles on the object grid - 100–150 per second during 0,3–0,4 lifetime with: 30–60 alive on the subject while the camera is closer to 40 m.
The emitter is still without emissions. The scene with the most items next to the price "included | off" will remove one run
after merger (`perf.sh` with `PERF_ENV=JIVAT_ITEM_EFFECTS=0`).

## Acceptance

- test: the effect is in the lying and put on object, not in the object in the inventory, not with the switch, the arrow levels
  2 and 3;
- videos on Mac, night: a fiery bow on the ground, in hand and on the back, a fiery arrow shot, a shimmering rune and a potion on
  earth, Beliare's claw in his hand. The original particle is accepted by the user;
- then his fire of bow and arrow ([magic](../../content/remaster/magic-fire/weapon.md)).

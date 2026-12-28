# Differences in the removed Gothic 1 mode

 Gothic 1 Mode removed by 2026-11-07 by the user's Yes, remove "solution". Its branches were by then unattainable: `detectGothicVersion` always set the `game=2`, `patch=5`;  Gothic 1 data did not test these branches. The old code is in the base of the task [`714f7f1d08518b273bdd133fb3f0e833e8f8dc9a`](https://github.com/kaifaty/GothicAI/tree/714f7f1d08518b273bdd133fb3f0e833e8f8dc9a); the reference is compiled only on it (paths below `Jivat/`, lines from this commit, "Gothic 2"- path Gothic II NotR).

## Data and scripts

| What's in Gothic 1 | What's in Gothic 2 | Wherever |
|---|---|---|
|  `ItMiNugget` currency, `1` trading multiplier, `550` symbol time, key `itkelockpick`; `B_RefreshAtInsert` loadless | Currency from `TRADE_CURRENCY_INSTANCE`, multiplier from `TRADE_VALUE_MULTIPLIER` (by default `1`), time from `VIEW_TIME_PER_CHAR` (by default and with a negative value `550`), `ItKE_lockpick`, `B_RefreshAtInsert` | `common/game/gamescript.cpp:356` |
| In the absence of `player_mob_missing_item`, `player_mob_missing_key`, `player_mob_another_is_using`, `player_mob_missing_key_or_lockpick`, `player_mob_missing_lockpick`, and QQ, the game is played `T_DONTKNOW` | In the absence of the corresponding function – return without animation; if available, the script function is called | `common/game/gamescript.cpp:1058`, `common/game/gamescript.cpp:1069`, `common/game/gamescript.cpp:1080`, `common/game/gamescript.cpp:1091`, `common/game/gamescript.cpp:1102` |
| `invokeRefreshAtInsert` returned without calling the function |  `B_RefreshAtInsert` is triggered when a symbol is found | `common/game/gamescript.cpp:1250` |
| Spell collision: a test `target_collect_type` via `isTargetableBySpell`result `COLL_DOEVERYTHING` or `COLL_DONOTHING` | A challenge `C_CanNpcCollideWithSpell`; lack of function — `COLL_DOEVERYTHING` | `common/game/gamescript.cpp:1257` |
| If there is no `player_hotkey_screen_map`, search for `itwrworldmap_orc`, then `itwrworldmap`, use the found item; otherwise `-1` | If there is no function, `-1`, otherwise the function selects the card | `common/game/gamescript.cpp:1291`; remote-assistant — `common/game/gamescript.cpp:1275` |
| If there is no `player_plunder_is_empty`, it was played `T_DONTKNOW` | If there is no function, return without animation | `common/game/gamescript.cpp:1485` |
| `AIV_PARTYMEMBER=36` friendly-fire | `AIV_PARTYMEMBER=15` | `common/game/gamescript.cpp:1534` |
| If the addressee `ai_output`, `ai_outputsvm`, `ai_outputsvm_overlay` is not found, the `global_other` | Without the found sender and addressee, the action is not put in the queue | [`ai_output`](../Jivat/common/game/gamescript_externals.cpp#L424), [`ai_outputsvm`](../Jivat/common/game/gamescript_externals.cpp#L513), [`ai_outputsvm_overlay`](../Jivat/common/game/gamescript_externals.cpp#L523) |
|  `PERC_ASSESSMAGIC` used a `sendAssessMagic` of the selected collision effect (`emFXCollStat` or Q `emFXCollDyn`) | It is used separately `emFXCollDynPerc` | `common/graphics/effect.cpp:311` |
| Do 21 `T_DIALOGGESTURE_%02d`; all gestures were classed `Lively` | Up to 11 gestures; the first ten classes of `G2Kind`, for the rest of the `Lively`. Missing and Repeated Animations of the Former | `common/graphics/mdlvisual.cpp:2354`, `common/graphics/mdlvisual.cpp:2364`, `common/graphics/mdlvisual.cpp:2380`, `common/graphics/mdlvisual.cpp:2560`; determination of number - `common/utils/versioninfo.h:11`, classification — `common/graphics/mesh/talkgestures.cpp:134` |
| Block fist `T_FISTPARADE_O` | `T_FISTPARADE_0` | `common/graphics/mesh/animationsolver.cpp:128` |
| Weapons block `T_%sPARADE_O` | First `std::rand()%3`, then select `T_%sPARADE_0`, `_0_A2` or `_0_A3` based in the test environment; in the absence of a chosen — `_0` | `common/graphics/mesh/animationsolver.cpp:142` |
|  `GIL_G1_SKELETON=32` skeletons and golems drowned on the guild `GIL_G1_GOLEM=35` | The guild is drowning `GIL_GOBBO_SKELETON`, `GIL_SUMMONED_GOBBO_SKELETON`, `GIL_SKELETON`, `GIL_SUMMONED_SKELETON`, `GIL_SKELETON_MAGE`, `GIL_SHADOWBEAST_SKELETON`, `GIL_STONEGOLEM`, `GIL_SUMMONED_GOLEM`, `GIL_Stoneguardian`, `GIL_SummonedGuardian`. General model name check and `1.5` coefficient former | `common/physics/ragdoll.cpp:1300` |
| The extension of the name of animation was not replaced | Before downloading, replace `MDS` with `MSB` | `common/resources.cpp:2408` |
|  `spellId=47` (`SPL_STORMFIST`) spell was considered a forced projectile | General `target_collect_algo` heuristics only: excluded `NONE`, `CASTER`, `FOCUS`, `ALL_FALLBACK_NONE` | `common/world/objects/item.cpp:368` |
| Dragon exception when dead NPC returns to routine | `guild()==GIL_DRAGON` preserves an early return exception for the dead without missionary items | [`Npc::resetPositionToTA`](../Jivat/common/world/objects/npc_motion.cpp) |
| Party member index in blade contacts — `36` | Index `15`; allied testing | `common/world/objects/npc_melee_shadow.cpp:994` |
| Monster: `16 < guild < 37`; man: `guild < 16` | Monster: `16 < guild < 58`; man: `guild < 16` | [`isMonster`, `isHuman`](../Jivat/common/world/objects/npc_attributes.cpp); the guilds are `common/game/constants.h:8` and `common/game/constants.h:81` |
| Friend: type `NpcType::G1_FRIEND` (number `3`) | Type `NpcType::G2_FRIEND` (number `2`) | [`isFriend`](../Jivat/common/world/objects/npc_attributes.cpp); number — `common/daedalus/classes.h:109` |
| The presence of a block in the observation of the body was checked by `T_1HPARADE_O` / `T_2HPARADE_O` | Checking the suffix `0`; this viewing doesn't make a throw RNG | `common/world/objects/npc_observation.cpp` |
| The player's permitted states included `ZS_MAGICFEAR` | Instead of him `ZS_WHIRLWIND`; nine-state: `ZS_DEAD`, `ZS_UNCONSCIOUS`, `ZS_MAGICFREEZE`, `ZS_PYRO`, `ZS_ASSESSMAGIC`, `ZS_ASSESSSTOPMAGIC`, `ZS_ZAPPED`, `ZS_SHORTZAPPED`, `ZS_MAGICSLEEP` | [`Npc::isPlayerEnabledState`](../Jivat/common/world/objects/npc_routine.cpp) |
| In the absence of a loop function of the state `loop=0` | `loop=1` for NotR; former assistant demanded `game==2 && patch>=5`therefore G2 classic I got it `0` | [`Npc::tickRoutine`](../Jivat/common/world/objects/npc_routine.cpp); helper — `common/utils/versioninfo.h:10` |
| For Orc targets `trueGuild > 37`; dead — `GIL_G1_ZOMBIE`, `GIL_G1_UNDEADORC`, `GIL_G1_SKELETON` (30, 31, 32) | Orcs: `trueGuild > 58`; dead — `GIL_GOBBO_SKELETON`, `GIL_SUMMONED_GOBBO_SKELETON`, `GIL_SKELETON`, `GIL_SUMMONED_SKELETON`, `GIL_SKELETON_MAGE`, `GIL_SHADOWBEAST_SKELETON`, `GIL_ZOMBIE`. General `ALL`, `NPCS`, people tests | `common/world/objects/npc.cpp:8070` |
| `invokeSpell` at the final sending of the spell was missed | Called before the general logic of the projectile/effect | `common/world/objects/npc_ranged.cpp:30` |
| The beginning of the animation of the spell was tried only if there was `T_MAGRUN_2_<ani>CAST` | `startAnimSpell` call out without prior `hasAnim`; the result is treated as before | `common/world/objects/npc_ranged.cpp:169` |
| The dragon's sign in the rule of removing bodies is always false | Sign `guild()==GIL_DRAGON` | `common/world/world.cpp:725` |

## Rules

| What's in Gothic 1 | What's in Gothic 2 | Wherever |
|---|---|---|
|  NPC Manual Aiming Turned Off Regardless of the Setup | Works with `enabled!=0` | `common/game/archerai.cpp:98` |
| Aiming skill - dexterity / 100 | `hitChance` bow crossbow / 100 | `common/game/archery.cpp:174` |
| There is no lower limit to total damage | For a non-immune target, at least `MinDamage` | `common/game/damagecalculator.cpp:37` |
| Normal arrow: one `script.rand(100)` to hit the track traveled; linear interpolation from 100% to `hitChance` on 2000 cm, then to zero on 4500 cm. After hitting a nonimmune target, another critical damage throw, compared to `b.critChance()`, `DAM_CRITICAL_MULTIPLIER` (multiplier default 2) | A normal arrow: exactly one `script.rand(100)` after `vanillaChance` distance NPC and `b.hitChance()`. Previous General branch of the exact shot remains without throws. The second `else if(!b.isSpell())` after G2 is completely unattainable, including local range selection 1500/2000 | `common/game/damagecalculator.cpp:98`, `common/game/damagecalculator.cpp:120` |
| Near-Battle: `talentValue` 's talent compared to throw; the critical impact multiplied the weapon damage component by `DAM_CRITICAL_MULTIPLIER`, then added force and subtracted protection | `hitchance` compared to the same pre-made shot; slam-down `(vd-1)/10`. Ordinary monsters without talent are given the `-1` threshold, but the initial throw remains until this test | `common/game/damagecalculator.cpp:224` |
| No arrow damage added dexterity | Skill is added to each type of damage selected | `common/game/damagecalculator.cpp:297` |
| Reference range of bow in the combat algorithm — `ReferenceBowRangeG1=2000` | `ReferenceBowRangeG2=1500` | `common/game/fightalgo.cpp:382` |
| When controlling the spell let go of the movement forward **or** zero mana completed the caste | Just letting go of moving forward | `common/game/playercontrol.cpp:994` |
| In case of a hacking error, the threshold of a key breakage — `100 - talentValue(TALENT_PICKLOCK)` | The threshold is dexterity;  `script.rand(100)` comparison and subsequent `G_PickLock` calls | `common/game/playercontrol.cpp:1517` |
| On the Talent Screen 12 Positions, the Value of `talentValue` | 22 position (`TALENT_MAX_G2`), the value of `hitChance` | `common/ui/gamemenu.cpp:1265` |
| To crack the player had enough locks regardless of skill | You need both locks and non-zero `talentSkill(TALENT_PICKLOCK)` | `common/world/objects/interactive.cpp:676` |
| After `invokeMana`, the engine took the mana unit and for NPC, the result was no `SPL_SENDCAST` checked the remainder `>0` | This additional write-off and assert is not | `common/world/objects/npc_ranged.cpp:199` |
| The chance of hitting an arrow is dexterity / 100; separate chance of critical impact - the value of the bow/bowl talent / 100 | Chance of getting from `hitchance` bow/bow / 100; there is no separate critical impact parameter | `common/world/objects/npc_ranged.cpp:324` |

## Interface and start

- The default world: G1 — `world.zen`, G2 — `newworld.zen` (`common/gothic.cpp:258`). The profile was definitely defined as `game=2`, `patch=5` (`common/gothic.cpp:919`); `-g1`, `-g2c`, `-g2` the flags that were not used were (`common/commandline.cpp:93`), but now removed. `-g <путь>` remains.
- Window headline: `Gothic` / `Gothic II` (`common/mainwindow.cpp:61`). In the G1 boot screen, the band was 50% wide, 5% height and stood at 75% height; G2 uses texture size and position around 92% width, 12% height (`common/mainwindow.cpp:232`). Filling spacing: G1 — 30/5, G2 — 75/10 multiplied by the ratio of band size to texture size (`common/mainwindow.cpp:961`).
- Bow/bow-cage: G1 — `Normal`, G2 — `Ranged`; magician G1 — `Melee`, G2 — `Ranged` (`common/mainwindow.cpp:1265`). In the general step of the simulation, the choice of a long-range camera is also folded into `Ranged` (`common/game/simulationstep.cpp:91`).
- Management: G1 was forced to `g2Ctrl=false`; G2 reads `USEGOTHIC1CONTROLS`, setting saved (`common/game/playercontrol.cpp:87`). In the absence of a preset section, G1 selected the built-in normal/alternative set, G2 returns without changing the assignments (`common/utils/keycodec.cpp:179`).
- Debugging `printdebug`, `printdebugch`, `printdebuginst`, `printdebuginstch`: G1 was silent G2 writes `Log::d` with `[zspy]` and, if necessary, a channel (`common/gothic.cpp:1300`, `common/gothic.cpp:1305`, `common/gothic.cpp:1310`, `common/gothic.cpp:1315`). The observation of the test bench for the adopted weapon block was previously discarded G1; other conditions left (`common/testbench.cpp:1667`).
- The save title used to have `game` number, now literal `2` (`common/game/gamesession.cpp:245`); field, order and format do not change. The serialization version (`Serialize::version()` / `fin.version()`) is not included in the game profile and is saved.

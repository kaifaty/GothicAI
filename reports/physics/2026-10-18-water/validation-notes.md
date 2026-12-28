# Water - 18 October 2026

## Step 1

**Step 1 passed; [PR #173](https://github.com/kaifaty/GothicAI/pull/173) ready for a rev, normal PR.** Branch `codex/water-1`. After comments on the video, the buoyancy of vob is separated from the mass for pushing, the deep test bench will be reshooted in the harbor. Repeated affected sleep, shore, wind, save and OFF checks. Before the final assembly poured fresh main `a9bb76f4` committ `5288162d`, without conflicts. `shorts/tests/test_levels.py` I came from main and it’s not a change PR. Videos and saves lie outside git.

### Floating, mass and orientation

Water only acts on dynamic movable vob, Item and debris. The surface is taken from the water of the world: the ray begins from the lower boundary of the shell, so it finds water at the center of the body above it; cave inspection retained. Expulsion – `Body::ApplyBuoyancyImpulse` on an already active body, resistance without flow. Sleeping bodies are not re-activated by every impulse.

The basis of the contract is the clarification of the user after the video "review: Floating separately from the" mass "and consider the coefficient of ejection from it, not from the mass". For wood vob and debris, it replaces the original sludge requirement for weight/volume, saving the masses for pushing. For Item, the same clarification left the calculation of the material density.

For wooden vob, the ejection coefficient is now equal to `1 / доля погружения`, regardless of mass Jolt:

| Class class | Equilibrium proportion of the volume of the shell under water |
| --- | ---: |
| Closed barrel | 1/3 |
| Box | 0,5 |
| Table, closet | 0,9 |
| Wooden debris and other wooden vob | 0,6 |
| Item | material density / 1000 kg/m³ |
| Non-wood vob and debris | material density / 1000 kg/m³ |

`movable-vobs.csv`, the mass, inertia and number of failures did not change. The mass/volume density of whole barrels and furniture is still 21–28 kg/m³: it former mass slinging, not a new measure of displacement. Weight of the barrel of deep test bench 9,48189 kg, box 33,60004 kg, table 51,81580 kg.

Center of mass - a regular COM convex shape Jolt; center of ejection - calculated Jolt centroid of the submerged part of the shell with its real rotation.  COM displacement, artificial inverting and posture correction after falling. In the accepted run, the box itself leaned about 45°; the barrel and table remained vertical. The table is now submerged almost to the tabletop.

Default `[GAME] buoyancy=1`; shutdown — `buoyancy=0`, Marvin `toggle buoyancy`. Entrance uses a full-time `CS_INTRO_WATERSPLASH.WAV` and noise #93; volume and radius depend on mass and speed.  Item script materials are clearly translated into world materials; metal sword and stone ore sink.

### Sleep and contracts

The original dormant 0 fragment had a speed of 0,110494 cm/s via 30 s At the same time, the speed of the shell points reached 9,58583 cm / s; separate forced shutdown of bodies disrupted the contact group's sleep. After two seconds, the speed of the points <1 cm/s allowed regular sleep of the whole group Jolt. The threshold is not weakened, there are no exceptions for sleepless pieces.

With new precipitation, a separate source of sleep reset was discovered: reverse synchronization of the Item posture caused setter Jolt. Rounding the COM/rotation conversion could reset the native timer and keep the contact island active. Through 32 c after the fireball, 27/29 bodies slept: the arrow moved at a speed of 0,002485 cm / s, the colliding fragment of the barrel - 0,005325 cm / s. Now the native posture is transmitted to Item and the visual by one-way `setPhysicsMatrix`, without re-recording in the image Jolt. In the same **29/29 sleep** setting, all speeds are zero; the debris is asleep no later than 18,034 after hitting. The save test bench is further prohibited until at least one observed body is asleep.

The contract checks the independence of the barrel sludge from two different masses, preserving both masses, the fraction of the barrel/box/furniture/other tree, the former material densities of Item and sinking metal/stone barrels with a small CSV multiplier. All **8/8** debris have a 0,600000 ±0,05 immersion and sleep behind **13,800–15,767 with**, speed 0.  30 checks are saved from rest after loading, OFF/ON, shallow waters and caves. Build and `check-physics` after fresh main — PASS: `.ryzen/water/class-final-main-build.log`.

 F1 refining: `fragments()` requires for each piece of surface-shell intersection, `0 < submerged_fraction < 1`, 0,6 ±0,06 fraction, correct density and sleep. Sleeping pieces on 350–400 cm below water are deflected, as is one drowned among floating. Old 0,021/0,028 precipitation also deflects;  Item criteria unchanged. `server/.venv/bin/python -m pytest -q scripts/tests/test_water_compare.py`: **25 passed, 0,03 with**.

Ragdolls, NPC, CharacterVirtual, swimming/diving implementation, tracks, protocol, server and fabric were unchanged. Preparation test benchs place and stop the actors.

### Deep water - new precipitation and video

Khorinis Harbour `NW_CITY_HABOUR_02_B`surface Y=−701,885 cm. Data `.bench/water/class-item-sleep-fixed`. Before the arrangement confirmed depth of at least 220 cm; the sword and ore reach the bottom about 5,7 m below the water. A beam of depth from the center of an already submerged thing can get into its own collision, so it is not used as a depth measurement under furniture.

Precipitation – the distance from water to the bottom of the world shell; for drowned things, this is the position of the bottom point. The dip ratio refers to the volume, not the height of the world AABB: in a tilted box 0,5 volume gives 70,711 cm precipitation. The first dream is from the production, except for the wreckage.

| What | Result | Share under water | Sludge/position, see | First dream, with |
| --- | --- | ---: | ---: | ---: |
| Box NW_HARBOUR_CRATE_01.3DS | floats, bends | 0,500000 | 70,711 | 13,800 |
| Barrel OC_BARREL_V1.3DS | floating | 0,333331 | 38,790 | 8,700 |
| Tablet NW_CITY_TABLE_PEASANT_01.3DS | floating, countertop by the water | 0,899956 | 82,286 | 10,367 |
| Arrow ItRw_Arrow.3ds | floating, density 700 kg/m³ | 0,700153 | 4,840 | 5,733 |
| Sword ItMw_025_1h_sld_sword_01.3DS | sinking, density 7800 kg/m³ | 1 | 568,923 | 7,433 |
| ruda ItMi_Nugget.3ds | sinking, density 2200 kg/m³ | 1 | 567,099 | 13,333 |
| lute ItMi_Lute.3DS | floating, density 700 kg/m³ | 0,700054 | 5,781 | 8,100 |
| 12 box-busting | swim and sleep | 0,599962–0,600098 | 15,116–60,302 | 13,867–18,034 after-hit |
| 12 squash | swim and sleep | 0,599992–0,600006 | 19,131–52,105 | 13,334–16,501 after-hit |

All right 7 sleeve t=45 s A real fireball hit the ground t=54,600 s, affecting two vob: the entire box and barrel were replaced by 24 native debris. The resulting **29/29** bodies sleep at zero speed. Before the caste tested supported dry position of the hero and free native beam to the box; the shot is not blocked by a dock or boat.

The hero really swam and crossed the position of the barrel: the projection −280,000→+245,620 cm, the maximum step 11,232 cm for 33 ms. The barrel moved to 0 cm: the hero passes through / under it, does not push it. There's no getting stuck in this passage.

New video from `~/.local/share/gothic-ai/saves/water/water-deep-class.mp4`: 36,900 s H.264 1280×720/30 FPS + AAC stereo 48 kHz 38 168 821 byte. Only real footage and synchronous sound from `.bench/water/class-item-sleep-fixed/water-deep.mp4` and WAV; source intervals 0–9, 44–58 and 73–86,9 s Camera above the water and side, no grass in front of the lens. Output visible fireball and destruction near 19,6 s, at the end calm pieces. Video with the former sediment replaced to check the deep test bench.

### Fine water

The Khorinis Coast `FP_ROAM_FISHERCOAST_01`, Y=−701,885 cm. New data `.bench/water/class-shallow-stable`; starting-up Ryzen — `.bench/water/class-shallow-rest`. On the sloped bank there is not enough depth for free precipitation of some things, contact with the bottom is maintained. Figures lower after complete calm; the bottom point of a large tilted thing may be deeper than the water beneath its center.

| What | Result | Share under water | Sludge/lower point position, see | First dream, with |
| --- | --- | ---: | ---: | ---: |
| Box | on the surface, he's on the slope | 0,498220 | 71,796 | 61,933 |
| Barrel | floating, tilting | 0,333336 | 42,370 | 9,333 |
| Tablet | shore-side | 0,894512 | 84,314 | 35,233 |
| Arrow | at the bottom, the depth is not enough | 0,204007 | 7,866 | 7,100 |
| Sword | bottom | 0,528515 | 20,245 | 4,667 |
| ruda | bottom | 0,180922 | 3,159 | 5,167 |
| lute | at the bottom, the depth is not enough | 0,487912 | 11,484 | 8,033 |

The box and table are not declared asleep on 30 s: on Ryzen at that moment the speed of the 2,66 and 0,55 centers cm/s via 60 crate still moving at speed 0,28 cm/s and fell asleep about 62 s. It's the ultimate downhill twist. Sleep thresholds and depth of the test bench did not change. On t=75 all **7/7** sleep, and the next **30 with** shifting and changing the entire matrix **0**; speed **0 sm**. Native the contract of the pool depth of 10 cm and the cave also keeps 30 still.

Staff arrow pickup `ctrl.interact`: accepted=trueHero doesn't swim, inventory **0→1**. Video of the `water-shallow.mp4` shore saved from the original reception: it shows the selection and shore, but the previous sediment vob; table above and sleep re-measured with new fractions. New fireball and floating debris tested in deep water, repeated breakage at the shore for this editing was not launched.

### Entrance from a real fist of wind and noise NPC

Repeat test bench `.bench/water/class-wind` on Ryzen, low platform `NW_CITY_HABOUR_05`: dry-floor Y=−669,973 see water Y=−701,885 cm. Real map barrel `NW_CITY_WEAPON_BARREL_01.3DS`, ZEN id 12230, mass **8,36013 kg**. Dry support tested by native rays. After staging to cast sustained 1,2 s: **0** immersion, **0 cm** drift, speed **0 sm**; no fixation.

Hero releases real WindFist through normal beginCastSpell; NPC-the target is supported by a real dry floor, target_in_air=false. Release on t=11,800 c barrel-inlet t=13,600 s. After 30 with observation, the whole barrel sleeps at zero speed and **0,333333** immersion, the precipitation of 28,489 cm.

The same native barrels after release registered `CS_INTRO_WATERSPLASH.WAV`, played=true: **29,7853 Nh**, volume=**0,454799**, radius=**782,199 cm**. NPC #1 in 499,569 see occlusion=0,0359533, effective radius 754,076 cm; **callback_dispatched=true**, perception=14The culprit is the hero. The comparison connects the splash and callback by body=8391412 and t_game_ms=29394. Old wind video left as recording of original audible splash; new numbers and the share of immersion - from the repeated Ryzen test bench.

### Saving, new process, old save and OFF

New main save contains **29** of sleeping bodies after real fireball. A separate `.bench/water/class-reload` process restored **29/29** to the first native step and saved **29/29** via **30 with**: maximum save error in both **0,000120 cm** shots, subsequent **0 cm** drift, all asleep. In the original save, the farthest debris in **28,247 m** from the hero; after loading, the observer is selected no further than 27 m from each body, the nearest NPC is stopped. Removal of debris beyond 30 m saved; the postures of things test bench does not correct.

The old `legacy-khorinis.sav` successfully booted up in the preparation of new deep, shore, wind and torch test benchs.  Item physics recorded in optional `worlds/<world>/item-physics` record, without changing the version of the previous save.

Torch corrections are required by Item buoyancy: a separate ZEN visual and flame should follow the native pose without back-dumping sleep, and after loading retain the physical shell `ItLsTorchburned`.

 `.bench/water/class-torch` Test → A separate `.bench/water/class-torch-reload`: **8/8** bodies sleep before and after loading, **0,000061 cm** error immediately and through **30 with**, subsequent drift 0. Burning torch saves `torch_burning=true`, ZEN visual, **3,61403 kg** mass, density **700 kilome³**; immersion after **0,699943** loading, first sleep before save **6,833 with**.

OFF is repeated by loading a new water save on the Ryzen: `.bench/water/class-reload-off`, `[GAME] buoyancy=0`. All right **29/29** wake up;  **30 with**: the remaining **25/25** native bodies are below the former water and sleep, the highest upper face is already at **388,966 cm** below the water. Four Item shut down native physics after falling outside the radius of the hero's contact. All 25 of the remaining bodies have stopped, there are no sleepless exceptions in this run.  `.bench/water/off-final` 's former stand-off also gave 25/25 drowned sleeping bodies. Runtime OFF→ON and OFF-load passed native contract with new shares.

### Productivity and regression

Performance pair from the initial acceptance: Ryzen returned exit 75 due to the common gq,  Mac fallback (Apple M1 Pro, 32 GiB). Other people's tasks and locks were not enough. In both 30 variants, the same native barrels in 9,48189 kg; destruction is off, video is out, our builds and coding are stopped. Drift of the hero 0 cm, ON body no further than 21,51 m from him.

| Metrics, normal play | ON | OFF |
| --- | ---: | ---: |
| Window | 30,000 s | 30,000 s |
| Footage | 2005 | 2003 |
| FPS | 66,8043 | 66,7538 |
| p95 frame, ms | 17,1012 | 17,2788 |
| Native physics | 3578 | 3576 |
| p95 physicists, MS | **0,277750** | **0,246165** |
| Sleep | 30/30 | 30/30 |

Δp95 +0,031585 ms, FPS +0,0757%; budget ≤2 ms passed. `.bench/water/performance-mac.json`, `perf-on-mac`, `perf-off-mac`. This is the same measurement before the final main mergers and new dives. **At the user's direction, p95 was not reshooted:** the share replaces only the coefficient in the previous calculation, there are no new native requests or steppings; the path for the same 30 sleeper barrels has not changed. Reverse synchronization correction concerns ItemWhich are not in this pair.  main changes in Jolt setting for x86 do not affect this Mac pair.

| Verification | Result |
| --- | --- |
| `cmake --build Jivat/build --target Gothic2Notr check-physics --parallel 4` | PASS after main a9bb76f4; Physics contracts passed; 8/8 the wreckage sleeps behind 13,800–15,767 s `.ryzen/water/class-final-main-build.log` |
| `server/.venv/bin/python -m pytest -q scripts/tests/test_water_compare.py` | PASS, 25  0,03 test with; F1, new lobes and former densities Item |
| `python3 scripts/water_compare.py .bench/water/class-item-sleep-fixed --reload .bench/water/class-reload` | PASS; precipitation, hero swimming, 12/12 box pieces and 29/29 after loading |
| `water-shallow-rest`, `resting(sleeping)` + posture `sleeping`/`stable` | PASS, 7/7 sleep, matrices are unchanged 30 s, pickup 0→1; `.bench/water/class-shallow-stable` |
| `python3 scripts/water_compare.py --wind .bench/water/class-wind` | PASS, dry rest to real rune, 1/3 immersion after, WAV and callback NPC |
| `water-torch` → new process `water-reload`, `restored()` | PASS, 8/8, error ≤0,000061 cm immediately and through 30 s |
| `BUOYANCY=0 ... bench.sh water-reload`, comparison of the upper faces with the water of the save | PASS  Ryzen, 29 wake up, 25/25 remain drowned and sleep |
| `water_compare.py --perf-on perf-on-mac --perf-off perf-off-mac` | PASS starting-up; two full windows on 30 s |
| `movable-vobs` + staffed comparer | PASS initial acceptance, one correct run: 19 vob, 12 map; drift over 60 s 0 cm, 9 shifted things sleep. `.bench/water/movable-vobs-mac/functional.json` |
| `destruction` + staffed comparer | PASS  24 debris sleeps behind 15 s, 4 arrows break the box; 1 m is intact, 5 m is broken. `.bench/water/destruction-mac/functional.json` |
| `physics-noise` + staffed comparer | PASS starting-up, 24/24; 22/22  NPC rotates beyond 667 ms. `.bench/water/physics-noise-mac/functional.json` |
| `m5b`, fake-service, legacy SAVE | PASS initial acceptance, 14/14, 0 failures. `.bench/water/m5b-legacy-mac` |

Four regressions have already been completed in one correct run; only the affected water test benchs are repeated on the last task. Full pytest has not started. New OFFs and winds are on the way Ryzen; coastal inspection with 30 from complete rest used Mac fallback after exit 75 queue, and new video and final torch check — Mac. Before launching on Mac, the absence of another game was checked, on Ryzen a general tolerance was used gq.

Preparatory recordings with lake-covering reeds, camera dropped and jetty blocked shot excluded. The only correctly prepared sleep failure with new lobes (27/29) is corrected in the Item synchronization mechanics and confirmed by repeating the sleep (29/29). Sleep thresholds, swimming/save criteria and F1 were not weakened.

### Savings and video off git

V `~/.local/share/gothic-ai/saves/water/`:

- `legacy-khorinis.sav` — squirrel.
- `session-water-class.sav` — current 29 of sleeping bodies after deep test bench, **9 761 673 byte**.
- `session-water-torch-class.sav` — current 8 bodies with a burning torch, **9 742 727 byte**.
- `water-deep-class.mp4` — **new main video**, 36,900 s, 1280×720/30 FPS + AAC, 38 168 821 byte; detail and intervals higher.
- `water-shallow.mp4` — video of the initial acceptance of the shore and selection 33,900 s, 800×600/30 FPS + AAC, 3 632 774 byte;  vob precipitation on it was the former.
- `water-wind.mp4` — the initial audible splash after dry start and present WindFist, 31,200 s, 800×600/30 FPS + AAC, 3 186 768 byte; new share and callback retested in `class-wind`.

Previous `session-water.sav`, `session-water-torch.sav` and `water-deep.mp4` Remained as Historical Artifacts of Original Acceptance; for new shares to use files with `class`. The MP4/WAV source, events and metrics are found in the `.bench/water` directories. Videos are missing from git.

Acceptance of bodies is described in the following section.  Ryzen cleaning is performed after the merger of the corresponding PR.


## Step 2

**Ready, 2026-10-18. Branch `codex/water-2`.** Dynamic Ragdolls of the Dead and Stunned NPC they receive support and resistance through the same `prepareBuoyancy` / `applyBuoyancyStep` / `finishBuoyancy`what. For native-parts, a separate state of water is used without changing their owner and layer `C_Ragdoll`. Kinematic living rigs and temporally dynamic reactions of living are excluded from the original type of rig.

Share of volume: pelvis/torrow - **0,9**, head/neck - **0,95**, limbs and tail — **1,0**. Animal ankles counted `HORSELINK`. Mass and armor do not change proportions. Bones and stone use **1,5**, so they retain weight underwater; the species is also identified by the guild, as the NPC skeleton can be used by the guild `HUMANS`.  native save format v3 saved. Downloading keeps you sleepy and suppresses false splash; turning off `buoyancy` wakes submerged bodies and returns drowning.

### Deep water and video

Khorinis Harbour, **`NW_CITY_HABOUR_05`**, surface **Y = −701,885 cm**, depth of three selected positions not less than **220 cm**. Data: `.bench/water-2/deep-final`. Camera over open water, between boats and pier; there's no grass in front of the lens. Video checked by personnel.

Man gets real WindFist at dry edge of pier. The test bench includes a normal death after confirmed speed and movement from hit to entry into the water. At the point of death, movement from the edge of **65,052 cm**, wind speed `[-437,578; 33,690; 175,490] см/с`; native-part is born at speed `[-437,577; 67,009; 175,490] см/с`. Additional impulses are not added to the test bench. Wolf and skeleton are created dead in separate deep positions.

| NPC | Parts | Result | Body immersion | Dreaming of making ragdoll, with |
|---|---:|---|---:|---:|
| Man `BAU_904_BAUER` | 24 | floating, body part above water | 0,898152 | 17,834 |
| Dead `WOLF` | 34 | floating, body part above water | 0,919732 | 13,867 |
| `SKELETON` | 24 | sinking, lying at the bottom | 1,000000 | 12,267 |

Man fell asleep on **21,667 stand-up**, through **17,834 postmortem**. Lot of body - average by weight native-parts of the pelvis and spine; the joints redistribute support between parts. The skeleton has even the highest boundary of the native shape below water **465,765 cm**. The hand and finger on the bottom do not have their own result of a water beam due to the filter of the solid support: their complete immersion is confirmed by the boundaries of the shapes relative to the measured plane of water. After sleep, all **82/82** parts are still **30,000 with**: maximum displacement of the bone /COM and changes quaternion — **0**.

**Pleasant:** three-way `body splash` noise #93sound `CS_INTRO_WATERSPLASH.WAV`, `played=true`.  **36,622 / 121,742 / 401,123 Nh** pulses, **0,5043 / 0,9195 / 1,0** volume, radius **856,447 / 1479,212 / 1600 cm**. Native contract separately confirms one callback on the input of the whole body, volume increase with mass and speed. Neighboring parts share resplash delay.

**Mining:** hero swims received a regular focus on the same corpse and opened the real menu `Ransack`: `hero_swimming=true`, `interacted=true`, `opened=true`, inventory preserved; apples, cheese, gold and potion are available. Menu synchronously closes hook test after present opening. The test bench did not find a dry point within 300 cm from the calmed body; the ban on the game from the search from the land is not established by this.

### Shallow water, protection, save

- **coast:** `.bench/water-2/shallow`, one person, **24 part**, of them **10 partially submerged**; trunk **0,855977**. Sleep for **21,033 with**, then **30,000 with** without tremors: bone displacement /COM and change quaternion **0**. Camera on top, the shore is visible without vegetation in front of the lens.
- **The old one `immortal-return`: 6/6 PASS**, `.bench/water-2/guard`. Deadly Man Gets Real melee Damage **HP 2 → 1**. After water, exactly **1 return**, cause of `water`, dive/fall **706,185 cm**; after the cliff, exactly **1 return**. Point of return coincides with dry anchor; after the lifting is over, the water case position error **0,162 cm**, native-body removed. Safe KO, off protection, hero and troll retain the previous exceptions. Preservation/recovery of the protection state is also tested by the previous scenario.
- **New process:** `.bench/water-2/reload` downloaded the exact **10 080 441 byte** archive from a deep test bench. The initial shot is taken before the first positive native step. All **3 NPC / 82 part**, their sleep, native COM and quaternion matched;  **30,033 with** maximum displacement and rotation again **0**.  **1 cm** tolerance met.
- **Old save:** `legacy-khorinis.sav`, **9 277 540 byte**, successfully loaded in separate processes of test benchs and `m5b`.
- **OFF:** ten people drowned and fell asleep with `buoyancy=0`. Native-the contract further checked the switching off of the already floating sleeping body, loading such a body with the buoyancy turned off and re-energizing.

### Productivity

Ryzen / RTX 3080, **800×600**, same **10 person 240 native- parts**, standard queue `gq quick`. Both windows are **30 from normal game time wall clock**, without recording video and frame-by-frame images of the test bench in the measurement window. All 240 parts sleep. Data: `.bench/water-2/perf-on`, `.bench/water-2/perf-off`.

| Mode | Staffing | Physics records | p95 physicists, MS | FPS | p95 frame, ms |
|---|---:|---:|---:|---:|---:|
| `buoyancy=1` | 3987 | 3986 | **0,730567** | **132,891** | 8,813299 |
| `buoyancy=0` | 4299 | 4298 | **0,583940** | **143,300** | 8,257883 |

Difference in p95 physics **+0,146627 ms**, FPS **−7,263%**.  **p95 ≤ 2 ms** budget fulfilled.

### Checks

| Team team | Result |
|---|---|
| Build `Gothic2Notr` on Ryzen through `gq` / `scripts/bench.sh` | PASS, last revision of the classification of parts collected; `.bench/water-2/quest-return/launch.log` |
| `gothic-ragdoll-contract --water` | PASS after `HORSELINK`, **5 group**; wolf/Varg **1,799706 / 2,699559 kg**, both lobes **1,0**. Human/wolf fell asleep for **12,783 / 14,417 with**, cold **0 cm** recovery for 30 s `.ryzen/water-2/hock-contract.log` |
| `check-physics` | PASS, **1 launch**, `.ryzen/water-2/physics.log`; the proportions of 1 steps are retained |
| `check-ragdoll` | PASS, `.ryzen/water-2/ragdoll-2.log`, including a save contract. The first launch stopped at the old AimWalk booth: the entrance did not include `active`; one line of test preparation was corrected, the repeat was completed |
| `scripts/bench.sh immortal-return` + `immortal_return_compare.py` | PASS **6/6**, **1 launch** stand-up |
| `SCENARIO=m5b LLM=fake TTS=fake ASR=fake scripts/ryzen.sh e2e` | PASS **14/14, 0 rejection**, **1 launch**; `.ryzen/water-2/m5b-launch.log`, `.ryzen/water-2/m5b/` |
| `water_bodies_compare.py deep .bench/water-2/deep-final` | PASS, **3 NPC / 82 part**, 30 non-displacement |
| `water_bodies_compare.py shallow .bench/water-2/shallow` | PASS, **24 part**, 30 non-displacement |
| `water_bodies_compare.py reload .bench/water-2/deep-final .bench/water-2/reload` | PASS, **82/82** parts, exact archive and 30,033 with no offset |
| `water_bodies_compare.py perf .bench/water-2/perf-on .bench/water-2/perf-off` | PASS, **10/10**  **240/240** parts ON and OFF, p95 **0,731 ms. < 2 ms** |

During the preparation, the lake chamber with foliage and an attempt to cast into an already dead target are excluded. Separate `spell-quest-return` he did not get physically hit in the NPC (`npc 0`), therefore, the primary protection used `immortal-return`. The first correct deep test bench revealed a real error: `HORSELINK` used a lobe of the trunk **0,9**;  **1,0** fix confirmed by new native contract and one deep test bench replay. The analyzer takes into account the changing `World::npcId`, comparing the roles of the test bench and bone, and confirms drowning by the boundaries of the forms with an inaccessible water ray at the bottom. Sleep, swimming and 1 tolerance criteria retained. Total pytest and total e2e regression did not start. All games and heavy checks went to Ryzen with a security clearance `gq`; no games are played on Mac.

### Savings and video off git

V `~/.local/share/gothic-ai/saves/water/`:

- `session-water-bodies.sav` —  3 -accepted bodies, **10 080 441 byte**.
- `water-bodies-deep.mp4` — mainstand, **75,066 with**, H.264 **1280×720 / 30 FPS**, **37 345 429 byte**; WindFist, death at the edge and the fall of a man, a floating wolf, a drowning skeleton, calm bodies.
- `water-bodies-shallow.mp4` — shore, **60,000 with**, H.264 **800×600 / 30 FPS**, **25 716 701 byte**.
- `water-bodies-reloaded.mp4` — new process, **30,000 with**, H.264 **1280×720 / 30 FPS**, **14 383 571 byte**.
- `legacy-khorinis.sav` — save-off; preserved unchanged.

New videos without soundtrack; the scoring is confirmed by the replay events and native callback. No saves and videos were added to git. PR left on the Claude review without merger and calculation. `scripts/ryzen.sh clean` post-merger; A working copy of Ryzen is retained. The tissue remains open.

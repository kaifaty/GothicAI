# Arrow release and wiring in manual archery - research and plan of the pilot

Date: 2026-11-03. Branch `claude/bow-release`. The engine code hasn't changed.

**Goal.** At the time of release, the player must see the real archery, not a frozen pose:
- pulling arm goes back along the face;
- the ray hand is thrown to the archer for a moment and holds the line (correction to the brief: "suffers to the target" sources do not confirm);
- bow twists in hand;
- bowstring flinches and fades.

The force of motion follows the physics of the bow: a heavy bow at full tension gives more than the weak one at half. Line, accuracy, damage and pace do not change.

**Status of note.**  3 is broken down by code, the Pilot "section" is ready.  1 and 2: What is found in the sources; gaps marked "not found". The conclusions I made, not the source, are marked with the "conclusion".  G2 animation numbers and today's postings are taken by test bench [`scripts/bench/bow-release.bench`](../../../scripts/bench/bow-release.bench).

## 1. How this works in practice

### Arrow-out

- **Longbow model** (Kooi, dissertation 1983): the arrow descends from the bowstring through **16,6 ms** after release, at a speed ≈ 55 m / s. In another model - **18,1 ms**, and the tail passes the handle at 20,2 ms. After that, the jerk of the ray hand on the arrow no longer affects. Without the arrow bending, the arrow would be looking at 4,5° past the line. In the pictures of Klopstega, she manages to do before she leaves the bow 1bending cycle ([Kooi, thesis](https://www.bio.vu.nl/thb/users/kooi/thesis.pdf)). Klopsteg, by Kooi: a large force acts on the arrow "20–30 thousandths of a second after release".
- **Model of the Olympic bow:** gathering ≈ **16 ms** ([Zanevskyy, ISBS](https://ojs.ub.uni-konstanz.de/cpa/article/view/1666)).
- **The speed of the arrow of a traditional bow** — chronographs on forums only:
  - 50 pounds, arrow 560–590 gran: 159–164 ft/s (≈ 49 m/s);
  - 50 pounds, arrow 450–525 gran: 160–185 ft/s;
  - long maclure bow, 700 gran arrow: 132 ft/s (≈ 40 m/s) ([TradGang](https://www.tradgang.com/tgsmf/index.php?msg=110263)).
- **Conclusion.** At 60 k / s (16,7 ms per frame) the arrow goes beyond **1 frame**. We're taking off in the release frame; the bowstring is not visible to the eye, only the cross and trembling after.
- **Not found:** measured contact time for traditional 30–60 lbs. Park & Logan 2013, Proc. IMechE P 227(2):128, doi 10.1177/1754337112446406, fee-closed.

### Pulling arm

- **Where.** Back and slightly around the neck; going out or down is a mistake ([TIFAM](https://tifam.ie/you-are-a-spring-under-tension/)). Right back on the bowstring line, the hand comes off the bowstring as quickly as possible ([Improve Your Archery](https://improveyourarchery.com/mastering-the-follow-through/)). Ends in or behind the ear ([P. Hunnisett, "Ten Steps"](https://www.rlsas.co.uk/wp-content/uploads/2016/04/Ten-Steps-booklet-2014-Peter-Hunnisett.pdf)).
- **How many.** Fingers slide along the neck in (the archer without a sight - along the face) **no more than 3 backwards** ([Bow International, Dolgilevica 2023](https://www.bow-international.com/features/recurve-follow-through/)). In context, it's a jerk at the time of release, not the entire path of wiring. The "hand falls back because it cannot be stopped" (L. Morgan, [Bowhunter](https://www.bowhunter.com/editorial/stop-worrying-about-your-follow-through/310281)).
- **Fingers** (Horsak, Heller, Baca, ISBS; Vicon 500 Hz, one archer):
  - span of index 81°, average 58°, nameless 48°;
  - angular velocity of the middle joint to 5500–8400 ° / s;
  - graduation is approximately **60 ms** ([ISBS](https://ojs.ub.uni-konstanz.de/cpa/article/view/3413/3211)).

  Stronger rejects the bowstring - above the points ([Horsak & Heller](https://lida.sport-iat.de/twm/Record/4022052)).
- **Hand-to-hand graduation** (video 300 Hz, UK team) - visible at 70 m, at 5 m it is not. It's a form error ([Quintic](https://www.quintic.com/quinac/archery.htm)).
- **Muscles.** At the time of release, strong archers have a pause in EMG and a short ballistic burst in the biceps ([Nishizono et al.](https://busqueda.bvsalud.org/portal/resource/es/mdl-21576724)): wiring is a continuation of thrust, not a separate movement.
- **Not found:** the path of the brush for all the wiring in centimeters and milliseconds (Leroyer 1993, Stuart & Atha, Axford in plain text were not found).

### Ray arm and body

- Coaches agree: the ray hand is held up on the target line until the arrow descends, without falling and going sideways. Falling of the hand at release - among the frequent mistakes ([Improve Your Archery](https://improveyourarchery.com/mastering-the-follow-through/), [Legend Archery](https://legendarchery.com/blogs/archery-bowhunting-blog/developing-a-strong-bow-arm-for-straight-shooting)).
- In Klopstega's pictures, the ray brush after release makes **back-step**, to the archer (Kooi, with a ray brush. 72).
- The intentional throw of the ray hand after a bad release ("handle") is considered a bad habit ([PC Gamer](https://www.pcgamer.com/archery-in-games-is-bad-heres-how-to-make-it-better/)).
- Smooth repeatable wiring is more important for hits than small ([Song & Kim 2024](https://koreascience.kr/article/JAKO202411343416799.pdf)). Holding posture after shooting - part of the shot ([Frontiers 2025](https://www.frontiersin.org/journals/sports-and-active-living/articles/10.3389/fspor.2025.1650300/pdf)).
- **Not found:** centimeters and degrees.

### Bow in hand

- **Strength on hand** (Kooi)model: rises to **> 2× bow-tension**, then becomes **negative**. When clamped grip, the archer pulls the bow to himself, with an open bow at this moment leaves the hand. With a light arrow of spades ≈ **5×**. Open grip on efficiency and speed of the boom does not affect.
- **Open grip.** The onion pecks with the upper shoulder forward, it is caught by a dark man on his fingers or wrist. The torque of the grip gives a sideways turn ([Lancaster Archery](https://lancasterarchery.com/blogs/guides-and-information/wrist-and-finger-slings-do-i-need-one), [Improve Your Archery](https://improveyourarchery.com/is-it-really-necessary-to-swing-your-bow/)).
- **Closed grip.** Arab-Turkish school held the bow tightly so "it would not go away or" (turn Kooi). Outdoor Life: squirrel-sniffing ([Outdoor Life](https://www.outdoorlife.com/hunting/why-you-shouldnt-shoot-your-bow-with-an-open-grip/)).
- **Not found:** corner-time; how much does a traditional onion bite when it is closed.

### Vibration of the bowstrings and shoulders

- **Olympic bow** (Mosawi 2021, Chalmers, )measurement: **120 Hz** string and weak harmonic 240 Hz;  **18,3 Hz** in the arm and 15,6 Hz in the clamping. Human Hand Most Sensitive to 10–20 Hz ([Chalmers](https://odr.chalmers.se/bitstreams/9cd9358b-5021-421e-86bc-b548149cb6dd/download)). Another meter, strain gauges: **13,7 Hz** shoulder on strained bow ([Chengdu 2016](https://cdtyxb.cdsu.edu.cn/EN/10.15942/j.jcsu.2016.04.015)).
- **Attenuation** (block bow, accelerometer on the handle:)almost rest to **0,4 with** ([patent 6976484](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6976484)). The quencher reduces the peak of the blow to the arm by ≈ 20 % for the first 75 ms ([patent 6382201](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6382201)). The string fluctuates most strongly in the first milliseconds ([patent 6237584](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6237584)).
- **Conclusion for 30–60 k/s.**
  -  120 Hz – 7 periods per frame. It is not shown by movement, only blurring or shifting the middle on the 1–3 frame.
  - Shoulders and handle on 14–18 Hz - 3–4 frame for the period at 60 f / s. This is the **visible** movement fading behind 0,1–0,4 s
- **Not found:** string-swing.

### Heavy and light bow, full and incomplete tension

- Manufacturers put the lower mass limit of the **5 pound-grain** arrow tension. Easy - shot as idle, guarantee lost ([Hoyt](https://hoyt.com/pages/traditional-recurve-safety-and-warnings)).
- Light arrows have lower efficiency and higher speed. Recoil peak rises when arrow mass falls (Kooi).
- **Conclusion.** Energy of almost linear ~ `D·f²` (bow from rack, not from zero). Total tension versus half-tension — ≈ ×4. The arrow leaves most of it, the rest goes to the recoil.
- **Not found:** measurements of the wiring against tension.

### Crossbow (for reference)

There were only the speed of the bolt 260–400 foot / s ([Ancient Warrior](https://www.ancientwarrior.co.uk/blogs/articles/how-powerful-is-a-crossbow-speed-range-draw-weight)). No time for the bow and bounce bed found.

### Video

- Smarter Every Day, "The Archer's Paradox in SLOW MOTION", 2015, camera Phantom: <https://www.youtube.com/watch?v=O7zewtuUM_0>.
- **Time stamps not found.** Videos from Lars Andersen, Clay Hayes, Joe Gibbs, NUSensei must be manually viewed.

## 2. How other games decide

- **Skyrim.** Arrow flies off on `arrowRelease` / `BowRelease` animation event in `bow_release.hkx` ([UESP, animation](https://ck.uesp.net/wiki/Animation_Events)). Trap: Replacing release animations without these events turns off shooting ([Nexus](https://forums.nexusmods.com/topic/4594020-replacement-animations-are-breaking-functionality-bow-not-firing-bow-doesnt-unequip)). Another trap is the first-person fashion: the arrow goes past the crosshairs ([Nexus](https://forums.nexusmods.com/topic/6555371-bows-are-aiming-to-the-left-1st-person/page/2)).
- **Mount & Blade II.** Each attack has options for left and right racks, light and heavy. A short bow stretches faster and holds the sight longer, a long one – on the contrary ([GameBanshee](https://www.gamebanshee.com/k48d8), [Gamepressure](https://www.gamepressure.com/newsroom/ranged-combat-update-for-bannerlord-improves-bows/z1274d)).
- **Horizon Zero Dawn.** Motion capture plus manual key editing; on the run the bow follows the swing of the left hand ([80.lv](https://80.lv/articles/animation-details-in-character-movements/)).
- **Receptions Unreal** (forums):
  - the string is bent with a two-tier stretched rig or spline-IK;
  - tension leads to a number with a floating point;
  - right hand leads IK to socket on bowstring;
  - you need to bend the bow whole, not one string ([1](https://forums.unrealengine.com/t/bow-string-animation/77387), [2](https://forums.unrealengine.com/t/how-should-i-go-about-setting-up-a-bow-for-a-marketplace-asset-pack/598426)).
- **Polycount**, analysis of the animation of the shot: "the bow does not return the shape quickly enough", the advice is more recoil of the bow and body wiring ([Polycount](https://polycount.com/discussion/comment/1871164); you can only see the search excerpt, the page gives 403).
- **Not found:** the following is a test from the developers about the release in Kingdom Come: Deliverance 1/2, The Last of Us Part II, Tomb Raider 2013, Ghost of Tsushima, RDR2, Hunt: Showdown, Elden Ring.  GDC report on arrow release also no.

**Traps and our answer:**

| Trap | Our answer |
|---|---|
| Arrow tied to an animation event: dissynchron or disconnect (Skyrim) | The shot reads the arrow line in the release frame before any displacement (`releaseArrow` → `arrowRay`) and does not depend on the animation |
| Cotton pose at the junction with recharging | Recharging keeps the top of the body (`BowDraw::hold`); the pilot begins the path to the quiver from the designated point |
| Brush in the head | `hd_hand`, `hd_fore`, `hd_arrow` |
| Camera shaking knocks down sight | The recoil is only in position, the camera does not shake |
| Onions "'do not return shape'" (Polycount) | Overlapping of bowstrings and fading shivering of 14–18 Hz |

## 3. What our engine can do is code

### Where the release is happening

1. **Hero.** `PlayerControl` collects `Archer::Input` (`playercontrol.cpp:1403`) and calls `Npc::tickManualAim` (`playercontrol.cpp:1410`).
2. **NPC.** `ArcherAi` same-singer `Npc::tickManualAim` (`archerai.cpp:347`). The way forward.
3. **`Archer::tick`** returns `true` at the time of release (`archer.cpp:140`, `158`).
4. **`Npc::releaseArrow(draw, st)`** (`npc.cpp`, after `endManualAim`):
   - first reads the `visual.arrowRay` arrow line until the arms are moved;
   - `setAnim(Anim::Attack)` → `S_BOWSHOOT`, condition `BS_HIT`;
   - cone-scatter, speed `Archery::speedAt(st, draw)` = `speed·f`;
   - `shootArrow`,  `visual.dropAmmo()`: The arrow disappears from the hand;
   - `b.setPrecise(draw)`.
5. **`Archer::onShot(shot)`** →  `Reloading`, `disturb = ShotDisturb = 1` stage: the sight swings stronger and calms down `st.settle`.
6. **Next steps** `AimBow`  `BS_HIT` gives `T_BOWRELOAD` (`animationsolver.cpp:165`, chain `S_BOWAIM → S_BOWSHOOT + T_BOWRELOAD → S_BOWAIM`). Her speed on agility ×0,85…×1,6, `Npc::tickManualAim` puts her through `setAnimSpeed`.

At the time of release, known: `draw` (this is `f`), `Archery::Stats` (tightness `D`, `r`, speed), boom speed. In `MdlVisual::updateAim` (pose), only `Archer::draw()` and stage are now reached.

### What's playing after graduation

Measurement - test bench [`bow-release.bench`](../../../scripts/bench/bow-release.bench), Mac, 2026-11-03, 30 to / from recording:

| Animation | Talent 0 | Talent 1 | Talent 2 |
|---|---|---|---|
| `S_BOWAIM` | 1 frame | 1 frame | 1 frame |
| `S_BOWSHOOT` | 1 frame, 40 ms | 1 frame, 40 ms | 1 frame, 40 ms |
| `T_BOWRELOAD` | 29 personnel at 25 k / s, 1160 ms | 27 staff, 1080 ms | 23 frame, 920 ms |

- `T_BOWAIM_2_BOWSHOOT` and `T_BOWSHOOT_2_BOWAIM` is not in G2. The shot itself - **pose 40 ms**, immediately after it reloaded.  G2 does not have its own wiring, it must be done entirely.
- Recharging speed by dexterity ×0,85…×1,6 gives 0,6–1,4 s. According to the journal of the stage 2: 1,27 with the beginner, 0,83 with the master.
- Events after the shot: morph `S_RELAX` at 4–5 % recharge (≈ 50 ms; in manual mode, instead of it, `S_LOOSE`)is already going, an arrow in the hand at 21 %, `S_READY` on the left hand 98–100 %.
- **Wiring now** (`bd_follow`,  33)ms 0,5 → 1,7 → 3,0 → 3,9 → 3,9 → 3,0 → 1,7 → 0,5 cm  0,27 is a back and forth. In light and heavy onions **same curve**, it does not depend on on onions and tension.
- **Brush in the head while wiring:** `hd_hand` −1,7…−1,8 cm on 2 and 3 frames (light and heavy onions), that is, within the 3 cm. A larger lead back to the ear in the **duty** pilot to go slightly out, otherwise the brush will go deeper into the cheek.
- **Position leap:** `ZS_RIGHTHAND` in an animated pose jumps on 41–43 cm at the start of `T_BOWRELOAD` (40–42 frames, comparison with the pose before IK). The visible hand is `BowDraw`, but the pilot must maintain this guidance until the end of the wiring.
- `bd_bowmiss` 0,1–0,2 see, bow in hand.
- **What's wrong:** `volley 1 400 0.5` gave a `draw 0.93` shot, not 0,5 (`arrow shot … draw 0.93`). Half the tension of the test bench does not set that way. To accept the pilot, you need another method, for example, a bow tight for a weak (hero a flat limit 0,5). Take the pilot down.

- Recharge: the top of the body holds the sight position (`BowDraw::hold`, to `Aim`). The hand goes from the face around the head to the quiver: the arrow takes on `GrabAt = 0,12` recharges, but not faster `MinReach = 0,25 с`. The string comes to `NockAt = 0,75`.

### The wire that's already there

`BowDraw` (`bowdraw.cpp:35`, `216–224`):
- `Follow = 4 см`, `FollowTime = 0,3 с`;
- the hand extends back along the arrow at `4·sin²(π·t/0,3)` cm and **returns** to the face;
- starting – when the bow is no longer "ready" `draw ≥ 0,3`;
- offset is added to `implApply` (`move = … − axis·follow`) and `reload()`, so that the wiring is superimposed on the beginning of the recharge;
-  `f` and tightness are not dependent on;
-  60 c/s: maximum 4 cm on the 9-m frame, to 18-m again 0.

Inconsistencies with real shooting:
- the hand comes forward, and should stay behind and go to the quiver;
- 4 see - little, and the path goes along the axis of the arrow, and not back and down along the neck;
- ray-hand and bow don't move.

### Where to add displacements on top of posture

Order of passages in `MdlVisual::updateAim`:

`AimWalk` → `BowDraw::hold` (just recharging) → `Aim::apply` → `BowDraw::apply`.

| What we move | Location | Current design | Pitfalls |
|---|---|---|---|
| Both hands together (like a tremor #833) | `Aim::apply`, `in.shake` → shifting `armsTree` across the arrow | `aim.cpp:582` | The arrow line does not change, but after the release of the arrow there is no more: it does not matter, just do not shoot down `Aim::finish`. |
| Pulling brush | `BowDraw::moveHand(target, bend)` — double-link IK, brush holds a turn | `implApply`, `reload()` | In recharging, the path of the brush is already its own (`roundAxis`): the wiring must be sewn with its beginning, and not added from above. |
| Ray arm to target | `alignBow`: IK left-hand (`lUpper/lFore/lHand`) | Onions rise on `Shelf·align` | `bd_bowmiss` it grows when the arm is not reaching. Filing to the target - 2–4 cm, the hand is almost straight, the stock is (`Reach = 0,98`). |
| Bow in hand |  `tr[bowHand]` slot bone: it is already shifted (`slide`) and rotated (tilt `CantAngle`) | `bowdraw.cpp:311–346` | Turn around the grip point rather than around the slot, otherwise the bow will "slip out" of the fist (`bd_overgrip`). |
| Tetiva | archery | see below | |

### The string: morphs and their weight

- **morphos G2:**
  - `S_NORMAL` — peace;
  - `S_SHOOT` — tension;
  - `S_READY` — retention, string on 44 cm;
  - `S_RELAX` — letting go with vibration: animated morph with his shots.

  `straightenString` (`resources.cpp:635`) when downloaded, it makes copies of `S_DRAWN` (from `S_READY`) and `S_LOOSE` (from `S_RELAX`) with a straight stroke of the middle of the string.
- **While they pull:** `setMMShape(S_READY|S_DRAWN, 0,0,0, вес)`. Weight is circumcised in `[0, 1]` (`visualobjects.cpp:836`, `quantize` per weight `:267`).
- **On release** (`mdlvisual.cpp:1199–1207`):
  - both morphs are dropped and `startMMAnim(S_LOOSE или S_RELAX, 1, −1)` is run for the duration of the morph;
  -  `S_RELAX` event from animation is skipped during `LooseLate = 1000 мс`;
  - so the string is not "instantly at rest": there is an animated release of G2, but **with full force, regardless of `f`**.
- **Gap.** Morph can not be driven behind the rack: weight does not happen < 0. The strings overlap forward for brace on the half frame, which is visible in slow motion, through `S_DRAWN` can not be done. Need your own morph: for example, `S_OVER` in `straightenString`, the middle of the string on 1–2 cm forward, shoulders slightly straightened. Another option: the intensity of `S_LOOSE` from `f`, then the bowstring trembles weaker in a weak shot. The number of frames and fps morph `S_RELAX` test bench is not yet printed: it is visible only in the clip.

### NPC

U NPC same passages of postures `manual = npc.hasManualAim()` true `ArcherAi`therefore `BowDraw` active and. Same `releaseArrow`, same 4 cm. Only the recharging speed differs (`st.reload`). Pilot to get to NPC without separate work. The test bench has `aimat`/`archers` and `ArcherAi::subjectProbe`.

### Stands and measurements

- [`bow-draw.bench`](../../../scripts/bench/bow-draw.bench):
  - column `bd_w, bd_draw, bd_span, bd_travel, bd_miss, bd_follow, …, hd_hand, hd_fore, hd_arrow, bd_hold, bd_nock, rh_x/y/z, bd_overgrip, bd_atmiddle, bd_nockgap, bd_square, bd_cant, bd_bowmove, bd_bowmiss` (`testbench.cpp:2620`);
  - clips of the beginner and the master side and front, recharging from three cameras.
- [`aim.bench`](../../../scripts/bench/aim.bench), [`manual-aim.bench`](../../../scripts/bench/manual-aim.bench) — firing line and accuracy ("shot to shot").
- New [`bow-release.bench`](../../../scripts/bench/bow-release.bench):
  - `animinfo` onion animations on three levels of talent;
  - shot with a light bow on the half and heavy on the full (side and front) with the same columns.

  This is the pilot's acceptance routine.

**What's not:** columns of the ray hand after release, the angle of the bow in the hand relative to the posture and the bowstring phase. The pilot will add them.

## Pilot

Numbers - starting, they are selected by the clip.  `a` axis - arrow line forward, `b` - back, `u` - up, `s` - sideways from the (face outside).  `t` time - from release frame.

### The power of recoil

`k = clamp(f²·D / D_ref, 0,15, 1)`, `D_ref = 70` (tightness of heavy onions G2, 150 damage).

| Chance | `f` | `D` | `k` |
|---|---|---|---|
| Light onion on the half | 0,5 | 10 | 0,15 (floor) |
| Medium onion full | 1 | 27,5 | 0,39 |
| Heavy bow on full | 1 | 70 | 1 |

Why `f²·D`: Energy of the Nearly Linear ~ `D·f²` (Bow 1); the peak of force on the arm grows with a light arrow, but the arrows in G2 are one, so the mass of the arrow does not enter. The 0,15 floor is required to make sure that the weak shot is visible. The archer's power reserve (`r`) is not included in the recoil due to recoil: the recoil is from the bow, not from the archer's strength. The force only extinguishes it faster: the time of attenuation ×`clamp(1/√r, 0,7, 1,3)`.

### Stages

 G2 grip closed: fist embraces handle. Therefore, the onion does not peck freely, as with an open grip with a dark man, but "beats" into a fist, turns a few degrees and trembles.

| Stage | Time | Pulling brush | A ray hand and a bow | Tetiva |
|---|---|---|---|---|
| 0. Release | frame 0 | fingers are torn off the bowels (if the model does not have finger bones, only the hand) | — | `S_DRAWN` → 0 in the same frame: the arrow goes beyond 16–18 ms, that is, beyond the 1 frame at 60 k / s (Kooi) |
| 1. Deliverance | 0–60 ms | junction back over `b` to **3 cm** (Bow International: "No more than 3 cm" at release,)slightly outward on `s` at `0,5 + 1·k`; curve ease-out `1−(1−x)³` | brush first on 0–30 ms goes back to the archer, on `0,5 + 1·k` cm (Klopstega pictures), then returns to the line; the bow is twisted in the fist with the upper shoulder to the target around the grip at `2 + 6·k`° (closed grip) | clicking over the rack: new `S_OVER` morph with `0,6·k` weight on 1 frame, then `S_LOOSE` intensity `0,4 + 0,6·k` |
| 2. Wiring | 60–300 ms | continues back along the neck to the ear at `3 + 6·k` cm, totaling 6–12 cm (ends in or behind the ear); elbow on the line, hand not outwards or downwards | ray hand holds the target line, does not fall (coaches), before recharging; the onion quivers around the grasp of the fading sinus **16 Hz**, the amplitude of `1,5·k`° and `0,4·k` cm  `τ = 0,1 с` attenuation (to 0,35 with less than 5 %: 0,4 measurement with), and returns the rotation to the vertical after 150–250 ms | `S_LOOSE` squirts |
| 3. Transition to recharging |  300 ms | the hand starts from the designated point to the quiver: `reload()` starts from here, not from the face | the ray arm for 200 ms returns to the sight position (`align` already holds it) | peace |

16 Hz at 60 k/s is about 4 frames per period and this is visible. The string on 120 Hz movement is not shown, so it is only given overlap and `S_LOOSE`.

If the recharging starts before 300 ms (fast hands, ×1,6), the 2 stage is shortened: the `roundAxis` path starts from the current designated point. There is no cotton because the starting point is continuous. Today's brush-to-face return (`sin²`) is going away.

### Where in the code

-  `k` strength and damping time – from `Archery::Stats` and `f` at release: `Npc::releaseArrow` → new field in `Archer`, reads it `MdlVisual::updateAim`.
- Pulling brush - `BowDraw` (replacement `Follow`/`FollowT`).
- Ray arm and bow rotation – `BowDraw::alignBow`: turning `tr[bowHand]` around the grip point.
-  `straightenString` (`S_OVER`) and `startMMAnim` intensity in `mdlvisual.cpp:1204`.
-  `JIVAT_BOWRELEASE=0` brings back today's behavior.

### What's not changing

- line and accuracy: `releaseArrow` reads `arrowRay` to any offset, arrow is already in flight;
- damage, boom speed, `Archer` and pace (`ShotDisturb`, duration of reload);
- crossbow (pilot only on the bow), autosight (`manualAim=0`).

### Acceptance

View is taken by the user on the clip, numbers - only railing.

**Clips** ( `bow-release.bench`, 60 k/s, plus slowdown ×0,25):
1. Light bow, weak hero, tension 0,5 - side and front.
2. Heavy bow, strong hero, full tension - side and front.
3. NPC-archer (`archers`, same heavy bow) - sideways.
4. Series of three shots of the master (×1,45): joint with recharging.
5. The gaming camera from behind the shoulder (`cam game`).

**railing:**

| Mera | Goal |
|---|---|
| `hd_hand`, `hd_fore`, `hd_arrow` wiring | no deeper than 3 cm (as it is now) |
| `bd_bowmiss` | ≤ 1 cm |
| `bd_nockgap` release | unchanged (0 in full) |
| `bd_overgrip` bow-turning | 7–9 cm (onions do not slip out) |
| snatch stage-to-stage 3 | ≤ 5 cm (as recharging) |
| recoil amplitude: heavy/full vs. light/half | distinguishable 12 counter 7, turning the bow 8° against 3°, onion shaking 1,5° against 0,2° |
| `aim.bench`, `manual-aim.bench` |  `arrow shot` lines are by far the same |

## After editing

The pilot is made 2026-11-04 (branch `claude/bow-release`, commit `1e891f79d` and the following).

Numbers taken from the [`bow-release.bench`](../../../scripts/bench/bow-release.bench): Mac, all doubles with `slowmo 8`, one row of CSV — 1/240 from the game. Window - 1 from the frame of the release. "Spring" - shift of the hand in the body system per frame 60 to / s (4 series).

### Columns (clips 1–3)

| clip | `f` | `k` | `bd_back` max, cm | `bd_kick` max, cm | `bd_turn` max/min, ° | `hd_hand` / `hd_fore` / `hd_arrow` min, cm | `bd_bowmiss` max, cm | `bd_overgrip`, cm | snatch over frame 60 k / s, 0–300 ms, cm |
|---|---|---|---|---|---|---|---|---|---|
| 1. halfway, sideways | 0,51 | 0,15 | 4,6 | 0,65 | 3,0 / 0,0 | 9,1 / 9,1 / 8,7 | 0,10 | 8,4–9,4 ¹ | 4,7 |
| 1. half-light, front | 0,51 | 0,15 | 4,6 | 0,65 | 3,0 / 0,0 | 6,4 / 4,1 / 8,1 | 0,20 | 8,3 | 5,3 ² |
| same as `bowrelease off` (as it was) | 0,51 | — | 3,0 | 0 | 0 | 5,6 / 4,4 / 8,1 | 0,20 | 8,3 | 5,4 |
| 2. heavy at full, sideways | 1,00 | 1 | 7,1 | 1,50 | 8,8 / −0,1 | −1,5 / −1,8 / 8,1 | 0,50 | 8,0–8,1 | 4,5 |
| 2. heavy at full, front | 1,00 | 1 | 7,1 | 1,50 | 8,8 / −0,1 | −1,5 / −1,8 / 8,1 | 0,50 | 8,0–8,1 | 4,5 |
| 2 on `origin/main` (to), sideways, Ryzen | 1,00 | — | — | — | — | −0,1 / −1,1 / 6,7 | 0,50 | 8,0–8,1 | 4,8 |
| 3. NPC (bandit, his bow,)sideways | 1,00 | — ³ | — | — | — | — | — | — | — |

- `bd_back` — how much wiring adds to the path of the hand: back to the ear and out. The reload path to the quiver does not enter here.
  - According to the plan, the wiring gives `3 + 3 + 6·k` cm: 6,9 for light onions, 12 for heavy onions.
  - In fact, the recharge starts through 40 ms after release (`S_BOWSHOOT` - one frame) and beyond 0,16–0,25 c leads the hand to the quiver: the arrow appears in the hand at 21 % recharge. The wiring is stitched together with this path and goes out as the `1 − s²` walks to the quiver, so you can see a part of it: 4,6 and 7,1 cm.
  - The time of reloading and the moment when the arrow is in the hand, did not touch.
- **Brush and head.** The jerk back goes along the cheek, and the emphasis of G2 is already in it, so the brush went deeper.
  - In `manual-aim.bench` (30 k/s), the first version gave `hd_hand` / `hd_fore` −3,3 / −3,6 vs. −1,8 / −2,4 before the pilot.
  - Now the brush moves out with a jerk on `1,5 + 1·k` cm for 60 ms. If the displacement still leads her to the head deeper than the pose stood, and deeper than 1,5 cm, the hand is taken away from the axis of the head exactly for lack.
  - Bottom line: −1,5 / −1,8 in `manual-aim` and heavy video smaller than before the pilot.
- **railing:**
  - `hd_*` everywhere smaller than 3 cm;
  - `bd_bowmiss` ≤ 0,5 cm;
  - `bd_overgrip` 8,0–9,4 cm;
  - junction with recharging ≤ 4,7 cm, except ²;
  - heavy at full and light at half differ in three columns 7,1 against 4,6 see 1,5 against 0,65 see 8,8 against 3,0°.
- ¹ 9,4 cm holds 12 ms in the release frame: the shot on the half goes away while the bow still enters the pose for 0,3 s (`bd_held` 0,90). It was the same before the edit. Next steps 8,4.
- ² 5,3 cm on 129 ms - the previous jerk of the path to the quiver at short tension: the same take with `bowrelease off` gives 5,4 cm.
- ³ Stand writes columns only hero. NPC  `f = 1,00` (`arrow shot … by BDT_1003_BANDIT_M`) shooting, passes poses the same; check-up.
- **Trump 14,8 cm at 808 ms** in a heavy bow, the end of recharging, a frame where the body comes out of holding the pose (`bd_hold` 1 → 0). This is not the release junction: on `origin/main` the same junction - 14,9 cm at 812 ms.
- **`S_OVER` did.** The cross-hair of the strings - one frame per 1–2 cm at 60 f/s, and the second morph on the string layer would argue with `S_LOOSE` for a slot (`VisualObjects::setMMShape` takes the slot layer by layer). `S_LOOSE`  `0,4 + 0,6·k`: 0,49 in light onions and 1 in heavy onions.

### Shot line

- **Sight and wiring.** During reloading, the sight takes the beginning of an arrow from the brush (`Npc::aimDirection` → `arrowRay`, `Aim::finish`). That was before the pilot. The new wiring takes the brush away differently, so the sight and `aimat` test bench now take the arrow where the brush would have been with the former wiring (`BowDraw::seenOnly`): shifting the wiring just for the view, like a jitter jerk in #833.
- **`aim.bench`** (Ryzen,  `1e891f79d` and `origin/main`): 4 shot, direction and speed match, difference 0.
- **`manual-aim.bench`, Mac, single-assembly** (final code against `bowrelease off`, i.e. `main`): 42 from 44 shots match up to 2·10⁻⁵. Two shots of the segment `damage` (death peasant) - before 5,6·10⁻⁴, it 0,03°. The time and point of departure of all shots are the same.
- **The noise of the test bench itself.** Two identical `bowrelease off` runs on the same build diverge to 0,032 in 20 shots from the `master20_body` segment, the shot time is the same. So `manual-aim` is not determined from launch to launch, and the threshold 10⁻⁴ on catches that noise.
- **Comparison with `origin/main` on Ryzen.** The branch before the sight was adjusted diverged from `main` to 0,0117 from the `master30_body` segment, with the same pattern as the noise of the test bench. The final code run is in line.

### Clips

On shared storage, `/Volumes/shared/gothic-ai/bow-release/` (on Ryzen `/mnt/shared/gothic-ai/bow-release/`). Each clip has two files: `_60fps.mp4` - in real time, 60 k / s; `_x025.mp4` — deceleration ×0,25, 60 k/s.

| clip | Branch |
|---|---|
| 1. lightweight | `branch/light_half_side_*`, `branch/light_half_front_*` |
| control: the same as it was (`bowrelease off`) | `branch/light_half_off_*` |
| 2. heavy at full, side and front | `branch/heavy_full_side_*`, `branch/heavy_full_front_*` |
| 3. NPC-archer, sideways | `branch/npc_side_*` |
| 4. masters' series, three shots | `branch/master_series_*` |
| 5. play-camera | `branch/game_*` |
| 2 on `origin/main` (up to) | `main/heavy_full_side_*` |

Nearby are `metrics.csv`, `events.jsonl` and `report.md` run.

## Sources

- Kooi B. W., "On the mechanics of the bow and arrow", dissertation, 1983: <https://www.bio.vu.nl/thb/users/kooi/thesis.pdf>
- Klopsteg P. E., "Physics of bows and arrows", Am. J. Phys. 11, 1943 (by Kooi)
- Zanevskyy, ISBS: <https://ojs.ub.uni-konstanz.de/cpa/article/view/1666>
- Mosawi, Chalmers, 2021: <https://odr.chalmers.se/bitstreams/9cd9358b-5021-421e-86bc-b548149cb6dd/download>
- Chengdu 2016, shoulder-vibration: <https://cdtyxb.cdsu.edu.cn/EN/10.15942/j.jcsu.2016.04.015>
- Horsak, Heller, Baca, ISBS: <https://ojs.ub.uni-konstanz.de/cpa/article/view/3413/3211>; Horsak & Heller: <https://lida.sport-iat.de/twm/Record/4022052>
- Nishizono et al.: <https://busqueda.bvsalud.org/portal/resource/es/mdl-21576724>
- Quintic / GB Archery: <https://www.quintic.com/quinac/archery.htm>
- Song & Kim 2024: <https://koreascience.kr/article/JAKO202411343416799.pdf>; Frontiers 2025: <https://www.frontiersin.org/journals/sports-and-active-living/articles/10.3389/fspor.2025.1650300/pdf>
- Coaches:
  - <https://www.bow-international.com/features/recurve-follow-through/>
  - <https://tifam.ie/you-are-a-spring-under-tension/>
  - <https://improveyourarchery.com/mastering-the-follow-through/>
  - <https://www.rlsas.co.uk/wp-content/uploads/2016/04/Ten-Steps-booklet-2014-Peter-Hunnisett.pdf>
  - <https://www.bowhunter.com/editorial/stop-worrying-about-your-follow-through/310281>
  - <https://legendarchery.com/blogs/archery-bowhunting-blog/developing-a-strong-bow-arm-for-straight-shooting>
- Grab and temlyak:
  - <https://lancasterarchery.com/blogs/guides-and-information/wrist-and-finger-slings-do-i-need-one>
  - <https://improveyourarchery.com/is-it-really-necessary-to-swing-your-bow/>
  - <https://www.outdoorlife.com/hunting/why-you-shouldnt-shoot-your-bow-with-an-open-grip/>
- Patents:
  - <https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6976484>
  - <https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6382201>
  - <https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6237584>
- Hoyt, pulp: <https://hoyt.com/pages/traditional-recurve-safety-and-warnings>; TradGang: <https://www.tradgang.com/tgsmf/index.php?msg=110263>
- Video: Smarter Every Day, <https://www.youtube.com/watch?v=O7zewtuUM_0>
- Games:
  - <https://ck.uesp.net/wiki/Animation_Events>
  - <https://forums.nexusmods.com/topic/4594020-replacement-animations-are-breaking-functionality-bow-not-firing-bow-doesnt-unequip>
  - <https://www.gamebanshee.com/k48d8>
  - <https://80.lv/articles/animation-details-in-character-movements/>
  - <https://forums.unrealengine.com/t/bow-string-animation/77387>
  - <https://polycount.com/discussion/comment/1871164>
  - <https://www.pcgamer.com/archery-in-games-is-bad-heres-how-to-make-it-better/>

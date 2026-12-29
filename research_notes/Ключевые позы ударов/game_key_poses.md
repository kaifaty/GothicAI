# Key Poses of Shooting in Games: Charged Shot from Above, Repost with the Victim, Shoulder Push

Research note from 2026-11-01. What Game Animators Do (Not Biomechanics – It’s in the Next Note). Accepted designations: the hero looks at the target (+Z, "forward"), the sword in his right hand, heights - from the ground in centimeters for a Gothic man (pelvis in the battle rack `S_1HRUN` ≈ 79–84 cm, head knot ≈ 140–143 cm). Footage - at 25 k / s, as in the clips of Gothic, unless otherwise stated. "(estimate)" and "(opinion)" mark what is not taken from the source.

The Gothic measurements were made by me on the player's base videos `HUMANS_1HST1-S_1HATTACK`, `HUMANS_1HST2-S_1HATTACK`, `HUMANS-S_1HATTACK`, `HUMANS-T_STUMBLE(B)`, `HUMANS-T_DEAD(B)` events `HUMANS*.MDS` via [`gothic_anim.py`](../../scripts/content/anim/gothic_anim.py). It is a description of style in words and numbers, not postures for transference.

## 1. How to build a key pose, which is read from the camera from behind and above

### Takeaway
The key position of the blow is made with one clear picture: quickly come into it, hold it briefly, beat for several frames and again hold the posture after being hit; weight sells wiring and pause, not a long stroke. No one gives the finished percentages "as high as the real" – the rule is one: "reality never looks real enough", and the exaggeration should be the same throughout the game.

### Cited Findings
- **Three phases and management priority.** The strike is divided into anticipation, top (contact) and recoil;  NPC has a longer anticipation for the player to react, the hero has a short one to keep up with the button; "the feeling of" the hero is more important than the aesthetics of animation — [Game Anim, "Basics: Fast vs Slow", 2005](https://www.gameanim.com/?p=115).
- **Anticipation vs. responsiveness (Cooper).** Designers ask for a minimum of swing shots, animators - maximum; too short a stroke loses weight, too long takes away "the player’s sense of power";  NPC swings are preferably longer to read. There are no specific numbers of frames in the excerpt — [Jonathan Cooper, Game Anim, slur. 3, piece Game Developer, 2019](https://www.gamedeveloper.com/production/the-12-principles-of-animation-in-video-games).
- **Weight through time (Cooper).** "The faster the movement, the less weight, and vice versa"; the impact in the 2 frame is felt faster than in the 5; the sword can start quickly and the weight can be obtained by slow wiring back into the rack; the recoil of the gun adds weight without slowing down the shot — [Cooper, Game Developer](https://www.gamedeveloper.com/production/the-12-principles-of-animation-in-video-games).
- **Exaggeration (Cooper).** "Real life never looks real enough"; the strike is "sold" by throwing an enemy to be read from a distant camera; exaggeration must be uniform throughout the game, otherwise it stands out; arcs after mocaps cleaned; head after impact breaks off its arc later than the body — [Cooper, Game Developer](https://www.gamedeveloper.com/production/the-12-principles-of-animation-in-video-games).
- **Poses hold, not pull (Eric Williams).** In the swing position, you need to come quickly and briefly hold: Movement "is not necessary when the posture has already been achieved."; "crouch"; in contact - one of the best postures, like a stop frame; the attacker is strong, the victim is wounded; after getting hit, hold one key position and spend more shots on it than on returning to the rack — [pushing buttons, Attack Animations Part 1, 2009](https://pushing-buttons.blogspot.com/2009/01/attack-animations-part-1.html).
- **A long swing is allowed if the pose "jumps in".** Commentators of the same post: responsiveness is the time from clicking to visible reaction; A long swing of the hero is acceptable if the pose is achieved immediately and the reward is great (heavy weapon Ninja Gaiden, Benkei in the game Genji, Zangief) — [ibid., comments](https://pushing-buttons.blogspot.com/2009/01/attack-animations-part-1.html).
- **Number of personnel at Williams.** The animator is always given a range of frames - general or in four segments: swing, contact, wiring, rollback; the shot is the most powerful set the pace of the game; landmarks at 60 f/s: the 3D-fighting jab falls on the 8–10 frame, the first Kratos strike (square) - about 12-th (≈0,2 s a sq) — [Attack Animations Part 2](https://pushing-buttons.blogspot.com/2009/02/attack-animations-part-2.html).
- **Root movement in impact (Williams).** Modes of moving between strokes: "plant" (steps, right, but sluggish), "slide" (posture, then slip, good for long-distance), "shuffle"(stepping with slip, transfers the displacement to impact); decide beforehand whether the displacement is before, on or after hitting; too smooth curve boring, too sharp decline - turbulent — [Part 2](https://pushing-buttons.blogspot.com/2009/02/attack-animations-part-2.html).
- ** Dark Souls 3 numbers for enemies.** Attack signal + attack itself – not less than 340 ms (longer for the first meeting); hitbox 2–4 frame; final pose – not less than 170 ms (240 ms if it is bait); return is usually the longest phase; human reaction time – perception of ~100 ms, decision ~70 ms, movement ~70 ms; delay in DS3 input by the author's 60–100 ms; the same opening poses with different duration - the reception of complexity — [Jerry Zhang, Anatomy of an Enemy Attack in Dark Souls 3, 2022](https://www.gamedeveloper.com/game-platforms/anatomy-of-an-enemy-attack-in-dark-souls-3).
- **Silhouette in the third person.** The player reads the state of the character primarily by the outline; attacks need the strongest readability; with a free camera, a clean silhouette on all sides is not guaranteed; check - pour the pose with a solid color — [anim.works, 1st vs 3rd person](https://anim.works/?p=23594); [anim.works, Mastering your silhouette](https://anim.works/?p=28648) (search results, the pages did not open the entire page).
- **Mocap as a base, keys on top.** Naughty Dog (Uncharted, GDC 2008): keys over the mocap for exaggeration, which the actor will not play; mocaps were deliberately thinned, sometimes to some key poses; "mocap of the poor man" on the video: emphasize the poses, add "hit" at time, "click" extreme poses, remove unnecessary pauses; 40% mocapa and 60% keys — [Game Anim, Uncharted Animation pipeline](https://www.gameanim.com/?p=192).
- **God of War 2018.** Mocap is limited to what a human can play, it gave credibility; the first passage seemed bland, and the animation returned the style of the old parts (Bruno Velazquez, GDC 2019) — [GameRevolution, retelling](https://www.gamerevolution.com/?p=513433); the axe in Kratos' hand is increased by about 20%, the substitution hidden in the animation of the back-up shoot — [GamesRadar](https://www.gamesradar.com/god-of-war-dev-reveals-that-kratos-axe-grows-bigger-when-its-in-his-hand); entrance to the rack with the shield - a common whole body blend on 3–5 frames instead of individual transitions (assessment Kristjan Zadziuk) — [Game Developer](https://gamedeveloper.com/production/creating-fluid-combat-animations-for-the-new-i-god-of-war-i-).
- **Holding the posture.** "Moving hold" holds the key pose for a long time and is not dead: through a pose-flight (a slightly exaggerated version) with a long soft entrance, plus breathing, eyes, minor corrections of the head; risks: a "floating" CG movement or a frozen dummy — [Animation Mentor, Shawn Kelly](https://animationmentor.com/blog/why-all-animators-need-to-master-the-moving-hold); it is the easiest way to revive the breath — [Blender 2.5 Character Animation Cookbook](https://www.oreilly.com/library/view/blender-25-character/9781849513203/ch09s03.html).
- **Strong keys with a strict limit of personnel.** Mariel Cartwright (Skullgirls, GDC 2014): how to convey the swing and the time when the designer gives six frames to the stroke — [Game Anim](https://www.gameanim.com/?p=10818).
- **Kimodo "cautiously".**  kimodo-practical rule: wait for amplitude shortfall, generate natural pace and accelerate in the game [report Kimodo](<../../reports/Kimodo связки моделей и приёмы.md>).

### Inferences
- **Line of action (opinion).** In each key pose, there is one main curve from the supporting foot to the hand or shoulder: at the top of the swing, the "C" is backward (front foot → arched back → raised hand) in the hit - almost straight from the back foot through the pelvis to the blade, in the push - straight from the back heel to the leading shoulder. If the line breaks in the lower back or wrist, the posture is read weak.
- **Camera from behind and above (opinion).** Movements strictly from the camera to the camera are shortened in perspective and not readable. Therefore: hold the raised blade to the right of the head (5–15 cm), and not directly behind it; injection to lead slightly diagonally, not exactly into the screen; push shoulder to put side to the direction of travel - back and left shoulder are visible from the camera. On the side, check the "C" arc of stroke and the length of the drop, on the back - that the brush, blade and driving shoulder do not hide behind the head and body.
- **Exaggeration (estimation).** No one gives a number. Working rule: extreme poses on 10–20% beyond the real hand, top height and protrusion length, but not beyond the joints (biomechanics - in the next note). Kimodo lowers the amplitude, so the keys should be placed on the upper boundary of this stock. Style to keep one for all three moves and next to the original kicks (section 5).
- **Anticipation vs. responsiveness (conclusion).** The hero’s first visible response should be in the first 2–3 frame after pressing (the swing pose "jumps in"), and the length of the swing further sets the holding of the pose. Gothic does just that (section 5). For NPC, the opposite is true: the holding is visible at least 0,34 s before hitting (DS3).
- **Breakdowns (opinion).** Between the keys need at least one intermediate key with a "sequential fracture": the pelvis has already turned, the shoulders are not yet, the hand and blade lag behind. Without it, the interpolation of Kimodo or splice gives a simultaneous rotation of the whole body, which looks wooden.

### Gaps
- No source was found with the numbers of exaggeration of postures in percentages or centimeters against real movement - only qualitative rules.
- I have not read the entire Cooper book (chapters about combat and camera): only a passage of the book is available. 3.
-  GDC Vault (God of War, For Honor) Reports Closed: Retelling Used.

## 2. Charged heavy blows: holding posture, retention loop, time from release to hit

### Takeaway
In games, the charge is holding the top of the swing, where the growth of strength is read (steps, flash, squatting on the last step), and the time from letting go to hitting is constant and shorter than a full swing. The overloaded charge either weakens (Monster Hunter), or the impact is derailed by itself; heavy impacts are protected by super armor only for heavy weapons.

### Cited Findings
- **Elden Ring: let-off steady.** Note in the frame sheet: if you keep R2 longer than the initial period, the time from release to impact is always the same until the charge is full – [Elden Ring frame data sheet](https://docs.google.com/spreadsheets/d/1j_V6bqG87xOKjMwQLlfOQ2kEsMZyVCBPv0WV6xgciWo) (search retelling, the table does not open).
- **Elden Ring: how much charge is added (30 k/s).** Muleta: injection on the 36 frame (1,20 s), with a charge - on 69 (2,30 s a charge) — [eldenring.wiki.gg](https://eldenring.wiki.gg/wiki/Unique_Skill:_Muleta); Shield Crash: without charge, the jerk hits 33 (1,10 s), the ram - on 49 (1,63 s) the weak charge adds a kick to 40 and shifts the battering ram to 56 (1,87 s a slug) — [eldenring.wiki.gg](https://eldenring.wiki.gg/wiki/Skill:_Shield_Crash); Lightspeed Slash: with a charge of a jerk on a 52 frame instead of 30 — [eldenring.wiki.gg](https://eldenring.wiki.gg/wiki/Unique_Skill:_Lightspeed_Slash). The values of the wiki frames are at 30 k / s (1 frame = 0,0333 s).
- **Elden Ring: superarmour.** Heavy attacks with two hands give it to large swords, curved large swords, large katanas, large axes, hammers, large hammers, large spears; with a huge weapon, always; the mace gives it to one-handed heavy and charged blows and even **while the charge is held**; equally Ghiza's Wheel — [eldenring.wiki.gg, Hyper Armor](https://eldenring.wiki.gg/wiki/Hyperarmor). Direct Swords (our class) are not listed.
- **Monster Hunter World, sword.** Three charge stages on each of the three charged impacts; the hero glows brighter on each step; on the third makes a "quick squat", which is convenient to let go; third-stage overexposure reduces force to second; A hit on the hero, throwing away, dodging or breaking a combo drops the charge; the shoulder " ram (tackle) during charge retains True Charged Slash and extinguishes the flinching from the impacts — [Kiranico, Great Sword guide](https://mhworld.kiranico.com/guide/great-sword). There are no steps on the page.
- **Monster Hunter Wilds.** Let go when the hunter "flares up and glows red" - [Icy Veins, Great Sword Guide](https://www.icy-veins.com/monster-hunter-wilds/great-sword-guide) (search retelling).
- **For Honor: The heavy mark.** Unblockable strikes are marked with a red trace of weapons and a badge, they can still be parried and evaded — [Ubisoft, Terminology Guide](https://www.ubisoft.com/en-us/game/for-honor/news-updates/6XEM2qUiwcokp753uCzgkz/for-honor-terminology-guide); with the 6.65.3 patch (February 2026) tag unblockable shown by 600 ms instead of 500, the attack slowed down on 100 ms for readability — [patch 6.65.3](https://www.ubisoft.com/es-es/game/for-honor/news-updates/KIIUtpNbntJaWBcnulpun/patch-notes-6653-for-honor); chain heavy on top of Conqueror — 800 ms instead of 900 — [patch 2.36.3](https://www.ubisoft.com/en-us/game/for-honor/news-updates/1OBhqnANLD7C5Itm7ObLld/patch-notes-2363-for-honor).
- **For Honor: thrust charge Warden.** Fully charged Shoulder Bash gets "unstoppable," greater speed and snatch range and can nail a target to the wall - fan wikis before 7 season (search retelling, [wick](https://breezewiki.discard.no/forhonor/wiki/Warden) page closed from bots);  7 season can be cancelled later, and the goal is better to monitor — [Ubisoft, Season 7 Warden](https://www.ubisoft.com/en-us/game/for-honor/news-updates/1TijqKlLaPNoqGWJcPuPdN/season-7-fighter-update-warden).
- **Mordhau.** The times of the strokes in the patches are changed by steps on 25 ms; the longest "release"is called 525 ms – [devtrackers, Patch 7 rundown](https://devtrackers.gg/mordhau/p/9dd82f69-patch-7-rundown) (search retelling; full weapons table on wiki paid).
- **No Rest for the Wicked.** The hard blow started is brought to the end, the blunder is punished; special attacks of enemies with a separate flash are not marked, they are taught by swing - retelling sources in the [our report on the fight NRFTW](<../../reports/Боёвка No Rest for the Wicked на рельсах Готики.md>);  NRFTW special strikes praise weight "and how the whole body reacts to the sword hitting the ground" (Arthur Munoz, Maya) — [80.lv](https://80.lv/articles/a-closer-look-at-no-rest-for-the-wicked-s-attack-animations/). How their charged strikes are arranged is not publicly described.
- **Delayed strikes as a technique.** The same opening poses with different holding times, long final pose as bait — [DS3 anatomy](https://www.gamedeveloper.com/game-platforms/anatomy-of-an-enemy-attack-in-dark-souls-3).
- **Our sample Kimodo.** The three-part charged blow passed 8 's weedout from 8: sword overhead with blade back, hold down - brush falls on 111–116 cm at 5,6–6,7 m/s — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>).

### Inferences
Proposed move (estimates other than marked Gothic numbers). All ends in `S_1HRUN` of their talent level.

| Segment |  25 k/s frames | What's going on |
|---|---|---|
| Zama | 8–10 (0,32–0,40 s) | gothic swings in top of the impact from above - 10 frames |
| Retention (charge) |  25–30 frame loop, all charge 0,6–1,5 s | charge-step "  |
| Release → hit | 5–6 (0,20–0,24 s)continuously | gothic from the top to the hit of 4 frame |
| Wiring | 6–10 (0,24–0,40 s) | blade goes down-left |
| Post-impact holding | 5–10 (0,2–0,4 s) |  Williams Rules are longer than the return |
| Returns | 10–15 (0,4–0,6 s) | punishment window, no cancellation |

**Top of swing (holds all charge):**
- **Right hand**  45–55 cm above the head knot (≈185–195 cm from the ground). Gothic on top of the impact from above - about 42–45 cm. Brush on 5–15 cm to the right of the middle line.
- **Elbow** up and down, corner 90–110°.
- **Blade** head, point back and 15–25° to the right, 10–30° above the horizon. It reads diagonally behind, not with a dot.
- **Left hand** in front at the height of the chin or head, at 30–45 cm in front of the pelvis, elbow 100–130°. Gothic has it on top at 136–140 cm and 30–42 cm ahead.
- **Corps** directly or backwards on 5–10° (Gothic +3–4°). Shoulders turned right back to 30–45° (Gothic 22–25°). Pelvis twisted less shoulders, on 15–25°: the twist of the body is a spring.
- **taze** at 3–6 cm below the rack.
- **Feet** as in the Gothic stand: left in front, right on 40–50 cm behind (Gothic 48 cm) and on 35–45 cm to the side. Weight on 60–70% on the back leg, back knee 20–30°, front knee 10–20°.

**The containment loop:**
- breathing ≈1 cycle per second, shoulders ±1–1,5 cm;
- slow growth during charge time: brush still on 3–6 cm higher, body still on 2–4° back;
- at each stage - a "tic" on the 3–4 of the frame: the pelvis squats on 2–3 cm, the hand intercepts the handle. This is the equivalent of the Monster Hunter squat on the third stage;
- on full charge - fine trembling of the hand ±0,5–1 cm, 6–10 Hz.

After the maximum, the blow either breaks itself or weakens by a step - this is a decision of balance, not animation. The sound and flash of the stage signal to both the player and the enemy: the NPC position should also be seen by the player.

**Breakdown of release (frame 2 from the 5–6):**
- the pelvis is already leaning forward at ≈30°, the back foot is pushing;
- shoulders still behind, elbow begins to fall, blade lags behind the hand;
- on 3–4, the right foot walks forward in a step.

**Position of hit:**
- **Feet.** Right foot ahead of left at 50–65 cm (Gothic 59–61 cm), front knee 40–60° and above ankle. The back leg is long, the knee is no bigger 170–175°.
- **taze** at 10–15 cm below the rack. In Gothic at the 80–84 rack, the pelvis drops to 65–74 cm in the first stroke of the series and to 70–72 cm in the wiring of the blow from above.
- **Corps** tilted forward on 25–35° (Gothic in a stroke from above 27°). The shoulders were on the right 60–80°: from the top it's100° (Gothic −23° up to +70°).
- **Right hand** almost straight (elbow 155–170°), hand on 110–130 cm and on 55–70 cm in front of the pelvis. Wrist in line with forearm, blade on 20–40° below horizon, hit on target collarbone.
- **Left hand** pulled to the left thigh: the oncoming turn adds strength and opens the silhouette from behind.
- **Head** over the front knee, a look at the target.

**Wiring and holding.** The blade continues down and across, the brush comes to 60–70 cm at the left knee. Gothic's first punch of the series ends with a brush on 59–66 cm. The body folds to 30–40°, the posture holds. Returns with a right foot step backwards, into the stand with the left foot in front.

**How to set the course.** Holding the hero is a separate cycle between two clips (smack and release), letting go always triggers the same release. So the time before hitting is constant, as in Elden Ring. Super Armor Holding – Balance Solutions;  Elden Ring only has heavy weapons and maces.

### Gaps
- No exact seconds of charge stages were found Monster Hunter and the time of automatic release of the charged R2 in Elden Ring for straight swords and long swords: frame table not opened (403), wiki gives numbers for skills only.
- No public descriptions of the device charged NRFTW and top impact Chivalry 2;  Mordhau time table behind the paywall.
- Numbers of the retention loop (trembling amplitude, frequency) - my estimates; there's no play source.

## 3. Repost and other paired beats: injection, distance and alignment of the pair, the reaction stages of the victim

### Takeaway
Games make a double stroke as follows: the attacker starts a solo clip, and the pair clutch only under the conditions performed (range, view, line of stroke) in a given frame. The root of the attacker is pulled to the target outside the window from the beginning of the clip to the contact, the victim is only unfolded. After the coupling, both are invulnerable. The victim’s reaction begins immediately with a pain posture, without a blend, and lasts longer than the pause until the next blow.

### Cited Findings
- **Dark Souls 3, back-kick.** Pressing in the activation zone triggers the attacker's solo clip; if the enemy remains close, at a certain moment an invisible unblockable hitbox appears and drags it into joint animation, the transition is smoothed out with a blend; if the enemy is out of the zone, the clip is played as a regular, slower attack;  Demon's Souls and DS1 are both invulnerable during co-creation; DS3 removed the "knock" DS2 and the instant start of the early parts — [critpoints, The Majesty of Dark Souls 3's Backstab](https://critpoints.net/2017/06/10/the-majesty-of-dark-souls-3s-backstab/).
- **Dark Souls 1, ribod.** Reposting is "synchronous animation", so two characters can be seen "stuck" to each other – [video essay "Which Dark Souls Has the Best Parry Animation", subtitles](https://amara.org/subtitles/Dkszke7reRsm/en/1/download/Which%20Dark%20Souls%20Has%20the%20Best%20Parry%20Animation.en.txt) (retelling search).
- **The Last of Us Part II (Allen Chou, GDC 2021).** The melee strike contains clips of the attacker and defender; begins only if the conditions of range, view and line of travel are met; in the clips marked shots of hit, segments of tracking the target and windows of invulnerability; the swings of the enemies were lengthened compared to the Uncharted 4 and the first part of the game — [Game Developer](https://gamedeveloper.com/design/how-naughty-dog-defined-melee-attacks-and-behaviors-in-i-the-last-of-us-part-ii-i-); the technique of synchronization of animations in the first part is devoted to the report Anthony Newman 2014 — [GDC Vault](https://gdcvault.com/play/1020368/Unsynced-The-Last-of-Us).
- **Motion Warping in Unreal.** The window of the root deformation is set in the clip; recommended to start at the beginning and finish at the time of impact; separately deformed transfer and rotation (turning "as at the goal" or "face to the goal"), you can not touch the height; Skew Warp turn and turn the target towards the end of the window; the point of alignment can be a bone (hand, foot) — [Epic, Motion Warping](https://dev.epicgames.com/documentation/en-us/unreal-engine/motion-warping-in-unreal-engine).
- **Point of synchronization of finishing.** The attacker approaches the victim, the victim only turns to him; these values define the point from which both play synchronous animation without seam — [Game Creator, Melee: Motion](https://docs.gamecreator.io/melee/skills/motion/).
- **Victim's reaction (Eric Williams).** Reaction is selected for the blow: a blow from above falls on the knee; start the reaction from the pain posture, not from the stand, so that the first visible frame is strong; do not bleed reactions - blend makes them soft and lethargic; the reaction must be longer than the pause until the next combo strike, otherwise the victim "falls out" of the series; line the enemy's head — [Attack Animations Part 3](https://pushing-buttons.blogspot.com/2009/02/attack-animations-part-3.html).
- **The length of the reaction increases with the force of the impact.** In Smash Bros. the length of the flinch is associated with the hitstan, and it is associated with the throwback — [SmashWiki, Flinching](https://www.ssbwiki.com/Flinching).
- **Cycle of fall.** Commercial kits build knockdowns from parts: falling, lying down, lying down, rising, dying, with options in the direction of impact — [Fab, kit-out](https://www.fab.com/listings/17ffa308-76fe-4b5a-918e-32012ad8a580).
- **Gothic (my freeze).** `T_STUMBLE` — 9 frames (0,36 s) at 25 c / s: the first frame is the impact posture (body thrown back to 18°), to the frame 2 pelvis sags on 9 cm, to the frame 8 - again the rack;  0,1 entry and exit blend with. `T_DEADB` (fall back:)in frames 4–12 pelvis falls from 77 to 4 cm, that is, from feet to the ground for ≈0,32 s - faster than the free fall of the pelvis from this height (≈0,39 s); the case to the frame 12 is rejected on 86°, total 22 frame (0,88 s). `T_DEAD` (drop forward:)≈2,5 s (26 clip frames at 10 k / s;  MDS indicates the 1–64)range, first knees (pelvis 29–37 cm around 0,6 s), then face down. Finishing recumbent `t_1hSFinish` — 89 frames (3,56 s).
- **Our sample Kimodo.** The repost with the key of the full injection pose passed 8 from 8: a lunge, a blade forward at waist level, a hand on 52–58 cm in front of the chest; with one brush key – 1–2 from 8 (the body bends more strongly 35°);  7 from 8, "bends and falls"; the attacker and victim were generated separately with a common synchronization frame — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>); [report Kimodo](<../../reports/Kimodo связки моделей и приёмы.md>).
- **Gothic magnet.** The magnet gives a swing to the target to 120 cm — [report NRFTW](<../../reports/Боёвка No Rest for the Wicked на рельсах Готики.md>).

### Inferences
The proposed repost after a successful parrying; slugger.  0 frame - the blade input, this is a synchronization frame. Everything except Gothic and Kimodo numbers are estimates.

**Attacking.**
- **Platoon, footage −10…−6.** The swordbrush goes to the right thigh, the blade horizontally, pointing at the victim, elbow back. Shoulders back on 20–30°, left hand reaches for right shoulder or gate of victim. This is the main move signal, it can be clearly seen from behind.
- **Prick-prick, shot 0.**
  - Legs: Right step on 50–70 cm forward (junction), front knee 50–70° and above ankle; back leg long, knee no bigger 170°.
  - Pelvis on 10–15 cm below the rack, body forward on 10–20°, shoulders forward on the right 45–70°.
  - Right hand is almost straight (elbow 150–165°), hand on 95–110 cm (belly of the victim) and 55–65 cm in front of the chest - coincides with successful samples Kimodo.
  - Blade horizontally, point on 5–10° upwards (under the ribs), wrist in line with forearm.
  - The left hand holds the victim by the shoulder and pulls the blade; in the solo version, it is set back for balance.
- **On the blade, 8–15 frames (0,3–0,6 s).** The blade rises at 3–5 cm, the body presses at 5–10 cm.
- **Pulling and repulsion, 6–8 of personnel.** Right elbow back, left hand repels. Then return to `S_1HRUN` for 10–15 frames.
- **Camera at the back.** To prevent the hand from going exactly into the screen, the attacker enters just to the left of the line on the victim, the hand goes diagonally. The main reading is given by the victim: she faces the camera.

**Victim (clip in the attacker's coordinate system):**
1. **Before contact:** posture stunned after parrying - open, arm with weapon thrown away.
2. **Strike, footage 0–3:** the clip begins immediately with a pain posture, without a blend like `T_STUMBLE` Gothic. The pelvis is thrown back on 5–10 cm, the body folds forward over the blade on 20–30°, the head forwards and downs, the shoulders are rounded, both arms go to the stomach or forearm of the attacker, the knees 10–20°.
3. **Bending on the blade, 8–15 frames:**  40–60° body, 30–45° knees, pelvis lower on 15–25 cm. One hand clutches the blade or the attacker's hand, the weapon falls out.
4. **Fall, 25–45 frames:** the lethal variant - on the knees (pelvis 35–45 see as the knee phase in `T_DEAD`), then face down or on the side; you can give physics after the knees. Non-fatal – 2–4 step backwards and bent wound posture.

**Couple alignment:**
- **Distance between roots in the frame 0** ≈ hand removal + (blade length - depth of entrance) + half-body of the victim. For the 80–90 blade and the input 20–30 see ≈1,1–1,3 m. Count by the actual length of the sword in your hand.
- **Start conditions:** victim stunned, in the range of the magnet, ahead in the sector ±30–45°, the line of stroke is free (as in the TLOU2).
- **Lift-up:** pod-window 0. The attacker's root moves no more than 0,3–0,5 m and rotates no more than 30–45°, the victim only turns his face.
- **After the shot 0** the root of the victim is rigidly tied to the root of the attacker by author bias, both invulnerable.
- **Failure:** if the victim left the zone before the frame of the coupling, the injection is played with a solo clip, as in the case of the DS3.

**For Kimodo:** the attacker and the victim are generated separately, with the 0 frame shared and the full pose key (in it test recipe). In the 0 frame, the blade's input is checked by numbers: the tip in the victim's body, handle outside.

### Gaps
- No datamine distances and zones of activation of repost and back kick Souls; choreography of reposts Souls has not yet disassembled and (do not need to - section 7).
- Open parsing of pair synchronization in For Honor and God of War was not found;  Newman 2014 report closed in the GDC Vault.
- The length of the victim’s reaction stages in the game with the source was found only for Gothic; rest - evaluations.

## 4. Shoulder Push in Games: Swing, Contact Pose, Why It Reads Like a Shoulder Blow, Recoil

### Takeaway
A shoulder push in games is a short jerk with super armor or protection that can't be blocked. In the ram shield Elden Ring hit comes through 0,87–1,07 s, miss punished by a long rollback (For Honor — 800 ms). The shoulder stroke is read when the body stands sideways, the shoulder goes in front of the head, and from the back foot to the shoulder a straight line stretches.

### Cited Findings
- **Elden Ring, Shield Bash (30 s/).** "Take cover behind a shield and ram enemies with body weight, while maintaining a protective stance"; the weak repel and can overwhelm; small and medium shields: protection from the frame 8 (0,27 s) impact on the frame 26 (0,87 s) protection up to 46 (1,53 s), total 47 frames (1,57 s); big shields 10 / 32 (1,07 s)/ 52 / 56 frames (1,87 s); the guards will not be able to hold him in the; who is the right or left shoulder, he said — [eldenring.wiki.gg, Shield Bash](https://eldenring.wiki.gg/wiki/Shield_Bash).
- **Elden Ring, Shield Crash.** The charge lengthens the jerk and adds punches before the battering ram; without charge ram on the frame 49 (1,63 s) — [eldenring.wiki.gg](https://eldenring.wiki.gg/wiki/Skill:_Shield_Crash). I didn’t find a skill called "Shoulder Bash"in Elden Ring; the nearest Shield Bash and Shield Crash.
- **For Honor, Shoulder Bash and Warden (pattern 1.06, 2017).** The cancellation was postponed to 300 ms until the end of the initial phase was the (first phase 100); "instopping" fully charged thrust reduced by 100 ms; cancellation in the rack now gives 200 ms rollback without protection; rebound of the uncharged push miss - 800 ms instead of 700 — [TrueTrophies, Update 1.06](https://i1.truetrophies.com/n11309/for-honor-update-106-detailed).
- **For Honor, general rules.** Tremors cannot be blocked or parried; "unstoppable Stand" is a part of animation that cannot be interrupted, but can be evaded or parried — [Ubisoft, Terminology Guide](https://www.ubisoft.com/en-us/game/for-honor/news-updates/6XEM2qUiwcokp753uCzgkz/for-honor-terminology-guide); in the 7 season, the push became better at tracking the target: avoidance of the quick option is caught fully charged — [Ubisoft, Season 7 Warden](https://www.ubisoft.com/en-us/game/for-honor/news-updates/1TijqKlLaPNoqGWJcPuPdN/season-7-fighter-update-warden).
- **Monster Hunter.** The shoulder "ram" of a large sword rests on the blows, reduces flinching and damage and maintains the level of charge — [Kiranico](https://mhworld.kiranico.com/guide/great-sword).
- **Kingdom Come: Deliverance 2.** I did not find a separate push with a sword in my hand; there is an unarmed "throw over the shoulder" (down, down, right) and a clinch, and a run on an attacking enemy is called a frequent cause of a failed clinch — [PCGamesN, combos](https://www.pcgamesn.com/kingdom-come-deliverance-2/combat-combos); [clindist](https://lootlore-d2ce2.web.app/en/kingdom-come-deliverance-2/mechanics/kcd2-combat-clinch-guide) (search retelling, source weak).
- **Our sample Kimodo.** Push shoulder with key of position of contact - 31 from 32: run, long thrust, in the frame of contact shoulder on 18–22 cm in front, body tilted to the front 42–46°; after contact, the body remains bent for too long. Key test: legs of fallout, body turned on 35° left shoulder forward and tilted on 28° — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>), [`probe2_poses.py`](../../scripts/content/anim/probe2_poses.py).
- **Move in impact.** "Slide" — posture, then sliding forward, good for long distances with selected curves — [Williams, Part 2](https://pushing-buttons.blogspot.com/2009/02/attack-animations-part-2.html).

### Inferences
Proposed push (estimates other than Gothic numbers and Kimodo).  0 frame - contact.

- **Leads the left shoulder (output).** The left hand is free, in the Gothic stand the left leg is already ahead, and the right shoulder is withdrawn. The sword remains on the right, away from the victim and from his body. A right shoulder push would have made you hide the blade in front of you.
- **Platoon, footage −12…−8 (0,16–0,24 s):**
  - pelvis squats on 8–12 cm, the body stands sideways - the line of shoulders under 60–80° to the direction of stroke, the left shoulder forward;
  - chin pressed, left elbow pressed against ribs, left forearm across the abdomen or fist at the chest;
  - right hand with a sword goes to the right thigh, blade back and down, for the hero.
- **Snapshot, frames −8…0 (0,2–0,32 s):** 1,0–1,5 m with a path profile like our snatch - fast start, peak speed at the contact. In Gothic, the root passes ≈75–80 cm in one stroke of the series.
- **Contact posture:**
  - left foot is placed almost reaching the victim, the pelvis passes further;
  - the back right leg pushes and is almost straightened (knee 160–170°);
  - line of action straight from the back heel through the pelvis to the left shoulder. Body tilt 30–40°;  Kimodo has 42–46°, it's on the upper limit;
  - shoulder at 15–25 cm in front of head, head behind shoulder and slightly lower, look forward on top of shoulder;
  - pelvis on 10–15 cm below the rack;
  - shattering surface - the front of the left delta and shoulder, the elbow is pressed;
  - right hand behind, hand at the thigh;
  -  2–3 frame retention plus frame stop when hit.
- **Victim:** the clip begins with a punch posture - the body is thrown back on 20–30°, hands are thrown forward and up. Then 1–3 step back for 0,6–1,2 s; loaded version falls off the feet. `T_STUMBLE` Gothic (0,36 s) for push short.
- **Recoil after hit, 8–12 frames (0,32–0,48 s):** the body is straightened for the first 6–10 frames - a correction of what is seen in the Kimodo. **Failure:** 0,6–0,8 with a step forward, a penalty like 800 ms in For Honor.
- **Why it reads like a shoulder:** side, shoulder in front of head, straight push line, squat before jerk and victim's reaction exactly at the point of contact. From the camera behind you can see the back and left shoulder of the hero, and the victim is left of him.

### Gaps
- No frame-by-frame data For Honor on the starting and active frames Shoulder Bash (only changes in patches) and descriptions of which shoulder leads Warden.
- KCD2 the shoulder with the sword, according to the found, no; other examples (Chivalry 2 - kick, Mordhau - push) did not check.

## 5. Gothic combat animation style 1/2 (in words, according to the player's base measurements)

### Takeaway
Gothic beats sharply, and keeps for a long time. The strike takes 3–5 frames at 25 f/s from the position of readiness to hit, after it wiring into a new position of readiness, which is held by 0,3–0,65 s the help of the sensing; in this pause is taken the click of the next blow. Steps and turns of the shoulders are large (≈75–80 cm forward per impact, ≈80–100° rotation of the shoulder line), and the slopes are moderate. Power is given by speed and "jumping" into a pose, not extreme forms.

### Cited Findings
- **Origins.**  `BIP01` skeleton and format `.ASC` — Biped 3ds Max; mocap Gothic 2 is not confirmed, Gothic 3 part of the animations shot inertial suit Animazoo, Risen 2 called the first game of the studio on the mocap; gothic 2 is more likely to be animated manually — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>). I did not find any community materials about the Gothic animation style;  REGoth notes that Piranha Bytes made separate transitions between states — [REGoth, character state machine](https://regoth-project.github.io/REGoth-bs/_sources/case-studies/character-statemachine.rst.txt).
- **Series mechanics (engine code).** In MDS: `OPTIMAL_FRAME` (hit frame), `HIT_END` (hit end), `COMBO_WINDOW` (click window) — [`ModelScript.hh`](../../Jivat/lib/ZenKit/include/zenkit/ModelScript.hh); when you click inside the window, the clip time is transferred to the `HIT_END` frame of the current strike, and the next hit comes from there – [`pose.cpp`](../../Jivat/common/graphics/mesh/pose.cpp) (about the lines 1214–1260).
- **Numbers of series (my measurement, `HUMANS*.MDS`):**

| Set | clip | Length | Footage of hits | Click windows |
|---|---|---|---|---|
| talentless | `s_1hAttack` | 40 staff (1,6 s) | 6, 30 | 12–26 |
| 1H level 1 | `s_1hAttack` | 140 frames (5,6 s), 4 impact | 4, 37, 74, 110 | 12–36, 47–71, 82–106 |
| 1H level 1 | `t_1hAttackL` | 24 frame (0,96 s) | 4 | 10–24 |
| 1H master | `s_1hAttack` | 114 frames (4,56 s), 4 impact | 4, 36, 73, 107 | 10–33, 42–65, 78–97, 110–113 |
| 1H master | `t_1hAttackL` | 19 staff (0,76 s) | 3 | 8–19 |

  In the impacts of the input blend 0, at the side blends of the output 0,2 s, in the reactions the input and output of 0,1 s
- **Impact shape (my freeze, `HUMANS_1HST1-S_1HATTACK`):**
  - **Stand `S_1HRUN`.** Right hand on 92 cm, on 13 cm ahead and on 35 cm to the right of the pelvis. Left foot in front, right on 38 cm behind and on 43 cm sideways. Shoulders back to ≈27°, body forward to 8°.
  - **First strike.** The clip begins with a raised brush (153 cm at the stand 92 cm and zero blend) – that is, in strokes "jump in". Getting caught on the shot 4. The right leg moves forward to 59 cm, the shoulders turn forward to +48…+72°, the pelvis sags at 10–19 cm, the body tilts on the right 11–16°. The hand is then held almost motionless near 100 cm at the left side from the 14 frame over 28 (0,56 s, drift 2–5 cm).
  - **Top impact (third).** Smash to the top for 10 frames (38→48). Top held from the 48 frame by 64 (0,64 s): right hand on 184–187 cm (≈42–45 cm above the head node) almost above the center of the body, left at 136–140 cm and at 30–42 cm in front. Body almost straight (+3–4°), shoulders right back on 22–25°, left foot front, right on 48 cm back. From the top to the hit of the 4 frame: the brush falls at ≈112 cm, in height on average ≈7 m / s. In the hit, the body is tilted to 27°, the shoulders are trusted to +70°, the right leg is on 61 cm in front, the root passes ≈75 cm for 12 frames.
  - **The whole series.** The root passes ≈317 cm per 4 impact.
  - **No talent.** Visible swing - 2 frame (brush from 108 to 172 cm), hitting the 6-m.
  - **Master.** Stand with brush down (84 cm). In one of the pauses, both hands are raised on 152–161 cm next to each other: the left is on the right, interception or cover - you can not distinguish by numbers.
- **Guidelines with rules of play.** Coming to the pose "leap" and short holding – the rule Williams — [Part 1](https://pushing-buttons.blogspot.com/2009/01/attack-animations-part-1.html); pain-reaction — [Part 3](https://pushing-buttons.blogspot.com/2009/02/attack-animations-part-3.html).

### Inferences
- **Gothic rhythm (conclusion).** "Pose jump → 3–5 shots → posture → hold to 0,65 s → either a new hit or a return to the stand for 3–4 frame". Our charged kick falls into it naturally: holding the top is Gothic's sprawling pause before being struck from above. The 5–6 frames vs. 4 from the original read harder and does not get out of style (estimate).
- **Proportions (inference).** The forms of Gothic are moderate: the tilt of the body in hits to 27°, the pelvis squat to 19 cm, the brush in the top at ≈42–45 cm above the head. Large step (≈60 cm foot crossing, ≈75–80 cm root path per impact) and shoulder rotation (≈80–100°). Our postures should be kept within these limits with 10–20% margin on the "charge" rather than doing acrobatics: a deep drop in 1 m or a tilt in 45° will look alien next to the original beats (opinion).
- **Reactions (conclusion).** Gothic reactions are short and begin with extreme posture (`T_STUMBLE` 0,36 s), falling sharply - back faster than free fall. Reposting and pushing require longer reactions than the original, but with the same beginning with a posture of pain.
- **End of moves.** The beginning and end of each move is exactly in the `S_1HRUN` of your talent level: this is the rule of the project ([report](<../../reports/Свои анимации для боя.md>)).

### Gaps
- No found community materials (World of Gothic, forums) about who and how animated the fight Gothic 1/2; the style description is based on my measurements.
- The direction of the blade in the poses along the axis of the `ZS_RIGHTHAND` slot I did not check on the model of the sword, so the angles of the Gothic blade are not given here.
- Gothic 1 did not measure: in the database – clips of Gothic 2 (Night of the Raven).

## 6. How to put key poses on the riga and what pose mistakes are typical

### Takeaway
Poses block from pose to pose, with IK on the hands and feet and a library of poses, and the mocap is thinned to keys and ruled from above. Typical errors are mirror postures (twinning), broken wrists and ankles, over-opened elbows and knees, feet that do not hold weight, a blade through your body. They're caught by a checklist by numbers, not by eye.

### Cited Findings
- **From posture to posture.** For most game animations, the pose-to-pose method is preferred: the design and animations change late, so first block key poses and keep the work rough for as long as possible; with the mocap, the intermediate movement is already there, and the animator adds key poses and rearranges the time; "solid drawing" in games is an understanding of the mechanics of the body: center of mass, balance, chains of reaction along the limbs and back — [Cooper, Game Developer](https://www.gamedeveloper.com/production/the-12-principles-of-animation-in-video-games).
- **Tools Naughty Dog (Uncharted).** Library of poses iToons - insertion of body and brush postures and ready-made animations; FK-squatting that can be managed as IK; mocap on 120 f/s, when transferred to the rig by default key every 3 frame; archer corrective-point; time-line of the entire clip — [Game Anim, Uncharted pipeline](https://www.gameanim.com/?p=192).
- **Combat animation course.** Process: Reference → Key Poses → Time Reconstruction → Breakdowns → Arcs – [Gnomon, Combat Animation for Games](https://nua.thegnomonworkshop.com/workshops/combat-animation-for-games) (search retelling).
- **Twinning.** Mirror posture is boring and gives inexperience; treated by shifting hands and feet, for example, one foot to turn stronger than the other — [Animation Mentor, Feature Geek](https://newsletters.animationmentor.com/newsletter/0307/feature_geek.html).
- **Broken wrists and ankles.** First on the list of subtle animator errors Pixar Eddy Okba; check whether the hand or foot can naturally come into this position — [CG Channel, Eddy Okba](https://www.cgchannel.com/?p=134054).
- **Overexposure.** Excessively unbended knees and elbows are impossible for the body – [FAQ pose](https://www.hitem3d.ai/ai-faq/what-are-the-common-mistakes-when-pose-armature-3d-models) (weak source); in the analysis of animation with a staff on Polycount marked "reopened and broken" wrists and hands - [Polycount](https://polycount.com/discussion/comment/2608297) (retelling search).
- **Arcs and weights.** The body parts that break the arc look wrong, but everything on the clean arcs "is light and floating." — [Cooper](https://www.gamedeveloper.com/production/the-12-principles-of-animation-in-video-games).
- **Our experience.** The full Kimodo key holds only the joint points, so turning the hand between the keys is not set – you need a brush key with a turn; hand key holds the direction of the blade with the error 1,4°; in the sliding and falling blades pass through the floor; weeding out samples by numbers in world coordinates (slipping of the support foot faster than 0,12 m / s, miss on the rack more than 0,22 m) — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>), [report Kimodo](<../../reports/Kimodo связки моделей и приёмы.md>). The poses of the sample are collected by a script from Gothic frames with IK hands on two bones and turns of subtrees — [`probe2_poses.py`](../../scripts/content/anim/probe2_poses.py).

### Inferences
- **How to put our postures (opinion).** Build from scratch in Blender or script to the 2–4 partition tables: pelvis and feet are put first because they hold weight. Then the back (three links `BIP01 SPINE…SPINE2`, tilt and twist are distributed in the links), then the IK hands on two bones to the points of the hands, then turn the hand in the direction of the blade. Gothic frames are used only for comparison of numbers, as in the 5 section, not as the basis of (poses section 7).
- **Keys for Kimodo.** For each pose - a full body key and a separate brush key with a turn. Breakdowns (1 section) – separate full keys between top and hit.
- **Check each key posture (assessments):**
  - elbow and knee no more than 175°, except for the back leg of the push 170°;
  - wrist in line with forearm: deviation is not more 20–25° sideways and 30–40° up and down more (precisely - in the note about biomechanics);
  - the blade is no closer to 3–5 cm to its body and hips, except for sheaths; in the ground, not below the floor;
  - projection of the center of mass inside the support in the held (positions top, contact, holding after impact); in the position of the push contact - on the front edge of the support or slightly ahead, this is "falling into a blow";
  - against mirroring: left and right hands, left and right legs differ at least on 15° in the main joints or on 10 cm in position;
  - the foot on the support does not slide beyond the dropout thresholds of the project.

### Gaps
- I did not find game sources with numerical limits of joints for checking postures - they will give a note about biomechanics.
- How to put up Moon Studios (NRFTW) and Santa Monica (God of War), not publicly described.

## 7. The Copyright Boundary: A reference for ideas and time or copying poses and frames

### Takeaway
The idea of the move, its mechanics and time by phases (swing, hold, hit, rollback) in the United States are not protected: it is an idea and a process. A specific expression is protected - a clip, its data and recognizable choreography. The 9 District Court called certain poses insufficient for the protection of choreography, but the combination of poses with time and transitions can be protected. It is safe to watch games for ideas and numbers and build poses from the move function. Copy frames, circle other people's clips and take animation data can not be.

### Cited Findings
- **Hanagami v. Epic Games (9-district, 1 November 2023, 85 F.4th 931).** The court overturned the refusal in the suit about the gesture Fortnite and returned the case: the court of first instance was mistaken, reducing the choreography to a set of separate unguarded poses; poses are individually "not dynamic enough" to convey the expression of choreography; result not substantially — [Eric Goldman, Technology & Marketing Law Blog](https://blog.ericgoldman.org/archives/2023/11/ninth-circuit-revives-choreography-copyright-claims-over-fortnite-emotes-hanagami-v-epic.htm).
- **Bikram's Yoga College v. Evolation Yoga (9-district, 2015).**  26 Poses Sequence – Unprotected Idea and Process under §102(b); it is not protected as a compilation or as a choreography, because it is chosen for the sake of the function — [Mondaq](https://www.mondaq.com/unitedstates/copyright/448408/ninth-circuit-holds-bikram-yoga-sequence-is-an-idea-and-therefore-not-a-copyrightable-compilation-or-choreographic-work); comments reduce this to the fact that basic movements, simple ligaments and standard techniques are not protected by choreography retelling of (the search, not the text of the decision).
- **Rules of draft.**  NC/ND, Mixamo and store data never hits the tree; each clip is recorded with origin; positions of nodes in the clips of Gothic - the length of the original bones, they are not put in the supply; sample poses are taken from Gothic clips and are suitable only for the test, for delivery you need your own — [report "His animations for combat"](<../../reports/Свои анимации для боя.md>), [`probe2_poses.py`](../../scripts/content/anim/probe2_poses.py).

### Inferences
- **Safe (opinion, not legal advice):**
  - watch video games for ideas and time phases - "getting through 0,87 with", "rollback miss 800 "MS, "squatting on the third stage";
  - to build a pose from its function: where the support, where the force goes, what you see from the camera;
  - write descriptions and tables, as in this note;
  - compare your poses with the original Gothic by numbers.
- **Unsafe:**
  - to circle the frames of someone else's video (rotoscope) and transfer poses frame by frame;
  - take animation data from other people's game files, including Gothic, in the supply;
  - copy the recognizable "brand" bundle of a particular game of pose in a pose and at the same time. For example, a specific repost of Souls as a whole - after Hanagami, such a bundle may be enough for choreography.
- **Practice (opinion):** each key in the origin file has a mark "built according to the N"partition table "rather than from the frame of such and such a game". Gothic frame sample keys replaced by built from scratch to delivery.

### Gaps
- I did not look for the EU law (the main audience of Gothic) for the protection of poses, choreography and game animations: I need a separate request or a lawyer.
-  Hanagami case outcome after return unknown.
- A separate solution, where the time-lapse transfer of game animation is recognized as a violation, I did not find.

# Combat No Rest for the Wicked on Gothic rails

Research from 2026-10-29. Continues [ 7 "stage Combat - Hybrid"](../docs/physics.md#stage-7-combat-is-a-hybrid): author's animations and combos, physical blade, damage G2 × limited multiplier, body reactions, balance.

## Summary

The Rest for the Wicked (NRFTW, Moon Studios) is held by four people:

1. One endurance scale for everything: impact, roll, block and parry.
2. The action cannot be cancelled. The enemy's blows can be seen honestly by the swing.
3. Blocking and parrying are different things. Block eats stamina. Parrying is caught in time and it knocks the enemy off his feet.
4. The Poise Scale. A heavy blow fills it more light, heavy armor holds longer, full scale stuns on 2–3 s a slug.

Around this are the weight of the equipment (it depends on the type of evasion), the focus scale for special blows, a blow in the back and treatment with food.

Two out of four we already have. Gothic does not allow you to cancel the animation of the impact, and the equilibrium of the 3 (`melee_posture`) is almost the same position. The main thing is missing: **gothic fight has no price**. The block in front extinguishes the blow completely and costs nothing, the rebound is also free, and you can swing as much as you like. So Gothic fight is the rhythm of clicks and block spam, not the distribution of forces.

I suggest you move it in order:

1. Feeling of impact.
2. Endurance.
3. Divide the Gothic block into time-pairing and late defense.
4. Two levels of balance: standing stunned and knocking down only from heavy blows.
5. A stab in the back through "Sneaking" and finishing off after parrying.
6. Weight of armor and type of evasion, their animations.
7. Treatment that derails the blow.
8. Re-education P30.

The growth of strength remains Gothic: teachers raise talent, talent makes the fighter faster, more economical and more accurate. No new scaling lines are introduced. User decisions from 2026-10-29 — [end-of-life](#user-decisions).

2026-11-14 repost and shoulder push from 5 and 6 steps removed (19 and 20)solutions, two-handed got its role (solution 22). Shields are separate [concept](Щиты%20и%20роли%20оружия.md).

## What makes a fight NRFTW

The game was released in early access Steam 18 April 2024. Last big early access update - Together, 22 January 2026.  1.0 release, according to press reports, postponed to March 2027.

**Endurance.** Hit, parry, block and evasion spend one scale ([Fextralife](https://norestforthewicked.wiki.fextralife.com/Combat)). The price of evasion depends on the weight of weapons and armor. In Together, the baseline recovery was raised from 30 to 35, the price of some attacks (Siren's Call) has been increased. Heavy armor slows down recovery more, light accelerates focus set ([patchwork Together](https://forum.norestforthewicked.com/t/no-rest-for-the-wicked-together-update-patch-notes-sneak-peak/21726)). Players describe the rule as follows: do not start an attack unless you have enough for two evasions and parrying. The empty scale leaves defenseless.

**No cancellations.** The heavy blow started is brought to the end. Mistake leaves fighter in animation and he gets punished. Observers praise "'weight'" and hit reactions ([The Outer Haven](https://www.theouterhaven.net/2024/04/no-rest-for-the-wicked-early-access-impressions-wicked-enough)). The main criticism of players is that the fight is reduced to a passive cycle of "wait → hit → step back", players ask for cancellation windows ([forum](https://forum.norestforthewicked.com/t/high-priority-issues-that-hurt-the-game-right-now/16491)). The studio did not add the cancellation, but only corrected the input buffer: after the last combo strike, an extra attack is now put in the queue less often. Special enemy attacks that cannot be countered are not marked with a separate flash: they are taught by swing ([forum](https://forum.norestforthewicked.com/t/boss-attacks-telegraphs/11233)).

**Block and parry.** The block lifts the protection that extinguishes the damage and evenly spends the endurance. Parrying – a separate button: press right before hitting ([compendium](https://www.norestforthewicked.gg/compendium/combat/combat-parry)). A successful parry stuns most enemies on 1–2 s, after that simple enemy can be bypassed and hit in the back. There's no separate repost. In Together, 50 focuses instead of 100, bosses are no longer completely stunned, and a miss with a subsequent hit is now punished: spamming parrying has become unprofitable.

**Poise** ([wiki.gg](https://nrftw.wiki.gg/wiki/Poise)):
- Every fighter has a gray scale next to HP. Its size is poise armor, the amount of armor parts, no more than 50: 33 lats, 22 mail, 11 leather, fabric 6.
- Strike adds damage to the zip. It depends on the weapon and the combo strike number: the Whetted Wedge 12, 12 and 24 sword for the third strike.  HP damage does not affect him. The enemy has damage to the 5–30, usually 10–20.
- The full scale stuns at 2–3 s, and only this state is considered "a punched poise.". Knockdown and shoulder push - separate outcomes.
- Some attacks (kicking a giant, hitting a knight with a shield) always roll, no matter what the armor.
- With Together, the elite can only be stabbed in the back with a punched belt.

**Weight and evasion.** The weight of the equipment sets the class ([GamerGuides](https://gamerguides.com/no-rest-for-the-wicked/guide/gameplay/basics/equip-load-and-dodging)):
- easy - short jerk with almost no recovery, cheap, with a short window of invulnerability;
- medium-sized;
- heavy - slow expensive roll and a push of the shoulder, which briefly stuns.

**Focus.** The scale is scored by punches, parrying and consuming. A full scale is spent on a special rune strike of a weapon, and it's not worth endurance.  1.0 promises to remove numerical characteristics: 24 class on weapons and interchangeable features ([AllKeyShop](https://www.allkeyshop.com/blog/no-rest-for-the-wicked-traditional-leveling-combat-overhaul-1-0-news-r/), retelling of the announcement).

**Treatment.** Food is cooked by the fire. There is no standard treatment, there is a rune of treatment ([Fextralife](https://norestforthewicked.wiki.fextralife.com/Combat)). Death reduces the strength of equipment.

## Current implementation

**Gothic 2** (code [`damagecalculator.cpp`](../Jivat/common/game/damagecalculator.cpp), [`npc.cpp`](../Jivat/common/world/objects/npc.cpp)):
- **Damage.**  1H/2H Talent Percentage – Chance of Full Strike. Otherwise, damage `(сила + оружие − защита − 1) / 10`. Beasts always beat full.
- **combo.** Click to get into `COMBO_WINDOW` animation, early click tears up series. The set of animations, and with it the length of the series and the speed, changes with the growth of talent. Blows to the left and right - separate animations.
- **Block** — parade-animation. While the position opens the window of protection (`isDefence`), the blow from the front is extinguished completely, without a price. The rebound (`isJumpBack`) also extinguishes the impact in its coal. There are no shields in Gothic 2.
- **No cancellations:** the animation of the impact is not interrupted, as in NRFTW.
- **Finishing** `T_1HSFINISH` / `T_2HSFINISH` only has a lying.

**Our stage 7** ([physics.md](../docs/physics.md#stage-7-combat-is-a-hybrid)):
- The hit solves the blade on the capsules of the body.  G2 damage multiplied by 0,5–1,5 in speed, blade point and angle.
- The magnet gives a swing to the target to 120 cm.
- Body reaction to impact.
- Balance and knockdown `melee_posture`. The threshold depends on the attacker’s talent and strength and the target’s (talent the user’s decision 2026-10-29). Block also accumulates balance.
- The hit on the wall bounces. And then there's the top-down finishing.

 2026-10-29 ([results](melee-physics/2026-10-29-balance/results.md)):  0,66–0,75 knockdowns on native NPC and 1,06 duel P30.  24–34% fight is longer than original, it's kept misses. P30 falls into 48% swings and is not retrained under physical hits.

**Behavior NPC** selects native `FightAlgo` (G2 distances and FAI scripting tactics: attack parade, rebound) or P30 — 184 input, GRU-256, is considered in the engine.

## Comparison

| NRFTW | Gothic now | How to transfer | Cost |
|---|---|---|---|
| Endurance for everything | no, the block and bounce are free | The scale of the man and the hero. Kick, bounce and parade waste her. Economy grows with talent, stock with strength. Empty scale - breached defense | engine, `FightAlgo`, HUD strip, balance |
| No revocation, honest swing |  G2 animations are not canceled | Leave it. Add a stop frame when hit and check that the swings of NPC are visible | few |
| Block   parrying | one parade animation extinguishes everything | Early part of the defense window is parrying: the attacker is stunned, the defender has almost no price. Late - Protection: the blow is extinguished, but pays with endurance and balance. Window miss - fine | engine, `FightAlgo` |
| Poise: stunning 2–3 s | balance accumulates, with 100 - knockdown by ragdoll | Two levels. 100 — stunned standing on 1,5–2,5 s, it has higher damage. Knockdown only from heavy blows (2H from above, push, blow to stunned). Poise armor - from armor |  `melee_posture` rework, balance |
| Super-armour heavy impact | no |  2H swing and top kick are not interrupted until the damage is below the threshold | few |
| Back kick | no | From the back to the one who does not see you and the one who is stunned - a strong blow, "you need talent". Witnesses through the system of crimes | animation, crime |
| Weight → evasion | one-bounce | Armour class. Light is a quick short rebound, medium is the current one, heavy is slow and expensive, plus a shoulder push | animation |
| Focus and runes of weapons | runes only for magic | Not now. If you take it - as receptions from teachers, not as runes | animation, design |
| Food heals over time | potions and food instantly | Question to the user | few |
| Strength | no | We can not bear it: in the economy of Gothic it is not | — |

### What it's all about Gothic

**Talent is the main lever, as before.** Teacher raises the percentage. Percentage already gives a chance of a full blow, combo length, speed and knockdown threshold. Add to that:
- the price of the strike: the master spends less;
- the width of the paring window: the master catches wider;
- levitation.

Strength sets the endurance reserve and the impact weight. Armour gives protection, position armor and weight class. No new features appear in the hero (sheet user decision).

**Symmetry.** NPC they live by the same rules as the hero: endurance, parrying and stunning they have the same. It's already done with bows ([aiming](../docs/manual-aim.md)).  native `FightAlgo` needs rules:
- not launch an attack without a margin;
- step back;
- parry on talent, catching the swing of the attacker;
- smack.

P30 sees the world through 184 input, where there is no stamina and stunner. Without retraining, he will play worse, so his retraining is a separate step.

**Connection to the rest of the game:**
- Empty endurance and stunning are good reasons for [mercy](../docs/npc-agent.md#mercy): a person without strength rather gives up.
- A stab in the back of a sleeping person or a guard gives evidence and a witness is a [pillar](../docs/crime.md#how-it-works-now).
-  Gemma lines get new events: "parried,"exhausted".

**Against passivity NRFTW.** The "wait → hit → step away" cycle occurs when waiting is most profitable. Break it like this:
- late protection wastes stamina, and standing in a block is expensive;
- endurance is not restored until the parade is raised;
- the stunning after parrying is short and profitable only if you hit immediately;
- NPC two or three people are in the crowd in Gothic.

## Order of steps

Each step is a separate `[GAME] melee_*` flag, and is enabled by default after the test bench and the user test as in the stages 1–3. Checking each step:
-  64 matrix duels native 1h/2h on Ryzen (`melee-balance-remote.sh`) against the last step;
- length of fight, knockdowns and stunners on duel, share of misses, share of parries, fraction of time with empty endurance;
- eye-plate.

1. **Feeling of impact** (`melee_hitstop`). Stopping the frame at 40–80 ms at the attacker and the target when hit, by contact of the blade of the stage 2. Strength depends on damage and weapons, plus a short jolt of the hero's camera. Pass all NPC G2 swings and mark unreadable. It's a view Claude.
2. **Endurance** (`melee_stamina`). Humans and Hero. Initial numbers for the search in the test environment, not the solution:
   -  80 + 0,2 x force;
   -  8 + weapon strength requirement / 5, × (1,3 − 0,006 x talent);
   - rebound 20;
   -  35/s recovery via 0,8 after spending;
   - at zero, you can't start a kick or rebound until the scale reaches 25%.

   The scale is hidden: in the hero’s sheet it is not visible, only a strip in battle. The strip next to HP is my part, logic and rules `FightAlgo` — Codex. Animals without endurance.
3. **Parrying and protection** (`melee_parry`). The first 120–250 ms parade windows (by talent) - parrying. The attacker gets stunned by balance, the defender has a price 5. The rest of the window - protection: the blow is extinguished, endurance pays its damage to the poise, at zero the protection is broken and stunning occurs. Parade without impact - endurance penalty. The attacker's reaction is an animation of the repulsed strike (original `T_*PARADE*` / `STUMBLE`), the view I check.
4. **Two levels of equilibrium** (alteration `melee_posture`). Full scale - stunned standing, damage on stunned ×1,5. Knockdown - from heavy blows, shoulder push and blow to the stunned. The threshold of talent (#546) a is retained. Poise armor in the class of armor, super armor in 2H swings and blows from above. Animals have poise in size: a wolf can be shot down, no troll. Target - knockdowns 0,2–0,5 duel, stunners 1–2.
5. **Back-punch and finish.** From the back to the unseen (NPC perception already exists) – damage ×3 or stun knockout, you need "talent Sneaking". The front is deafened and its repost is in step 6 (solution 2026-11-01). Witnesses through `crimes`.
6. **Weight and Dodging with Their Animations.** Class on armor: light - jerk, medium - roll, heavy - slow roll and push shoulder. Animations make their own immediately, without an intermediate option on the parameters of the original (bounce user decision). There is also a charged heavy blow (clique retention, super armor) and a repost - finishing the blow on the stunned front. Animation is my part, the logic of windows and prices — Codex. How to make animations — [research 2026-11-01](Свои%20анимации%20для%20боя.md).
7. **Treatment in combat.** Potion cures only if the animation of drinking has reached the end: the blow breaks it. Food heals a little, over time.
8. **P30.** New entrances - their endurance, endurance and stunning of the goal. Retraining on Ryzen on the finished circuit.

Later, if you like: receptions from teachers instead of runes NRFTW.

## User decisions

2026-10-29:

1. **Endurance is a Hidden Scale.** The reserve of strength, the economy of talent 1H/2H. There is no new character in the hero’s sheet, teachers do not change.
2. **Rhythm combo - Gothic.** Clicking the window, early clicking rips the series. Do not take the NRFTW input buffer.
3. **Knockdown - two levels.** Full scale - stunning standing, falling only from heavy blows. The threshold of talent (#546) remains.
4. **Beasts are just poises.** They don't have the stamina.
5. **Treatment.** Potion heals immediately, but the blow breaks the drink. Food heals over time.
6. **Animations are their own.** We make the jerk, roll, shoulder push and charged blow new, without an intermediate option on the parameters of the original.

2026-11-01:

7. **Balance is a separate task.** Transfer steps check the mechanics, numbers do not adjust to them. Guidelines like 0,2–0,5 knockdowns to duels remain for the future overall balancing system with their test benchs and models. The duel matrix on the step shows the shift and that nothing has broken.

8. **Backstroke - ×3 damage.** Any weapon and fist. HP gothic rules: peaceful loses consciousness, enemy dies. Big beasts — ×1,5. The talent of "Sneaking" is only needed to hit the one who does not see or sleep. Everyone beats the stunned in the back, as in NRFTW.
9. **The rhypost is in step 6.** The original `T_1HSFINISH` by standing stunned is not suitable: it is a prick in the ground on 2 s, and the stunning lasts 1–1,5 s Front finishing blow make their animation together with a jerk and roll.
10. **The basis of movement — Kimodo.** The NVIDIA motion generator gives the basis, I transfer it to the Gothic skeleton and bring it to the ground Blender. First, try all the moves for the day: go this way or not. Spare tracks - Mokap CMU for rolling and my keys. [Study](Свои%20анимации%20для%20боя.md).
11. **Evasion - in four ways:** back, left, right and forward, as in NRFTW. I'm the first to dodge back.
12. **Evasion Management – Individual Action + Direction** (2026-11-01), like NRFTW. Direction is taken from the motion keys at the time of pressing, without direction - back. New action in settings; with weapons in the hands by default hangs on the jump key. The "back" key remains the same bounce. The view of the jerk back accepted: 1, `T_1HDASHB` variant for three levels of talent 1H.

2026-11-02:

13. **Shoulder push - avoiding forward in heavy armor**, like NRFTW. Back and side in heavy armor remains a slow roll. A push is worth endurance, like a slow roll. The type of push, charged kick and repost taken from the video from the game.
14. **Charged Strike – Holding Attack.** Pressing shorter than 0,2 c gives the usual kick when releasing the key. Longer 0,2 starts with charge swing, release hits. So the impact of a weapon that has a charge is delayed by the time of pressing, and the rhythm of the combo is tied to the release. In the end (PR #749) the charge starts only from the rack: the first blow from it is delayed until released, and the combo clicks are triggered when pressed, as in Gothic.
15. **Repost received by video from the game** (PR #757). Direct blow from the 1H counter on the stunned person in front of the hero, closer to 2,5 m, immediately begins the repost instead of the charge. For 0,4 with the victim comes up on 165 cm from the place where the hero started the blow. At the blade input, one hit ×3 instead of ×1,5 and the victim clip, on the pull (0,84 c) the victim falls. Hero under super armor until the end of the blow, price - one usual punch.
16. **Enemies take advantage of new moves** (2026-11-02, [design](Враги%20и%20новые%20удары.md)). These are people with 1H, according to the same rules as the hero. Armor evasion replaces FAI rebound: back or sideways, reaction to visible swing through 250–400 ms on talent, no more than two in a row. Repost on the stunned, including the hero, with a chance equal to talent 1H. Charge and push - rarely: charge - the first blow from the rack, push - in heavy armor against the block; one special move at a time. P30 receives the same substitutions of rebound and repost without retraining. Made in PR #789 and #808; view received on two rollers from the game 2026-11-03.
17. **P30 off until full retraining** (2026-11-03). The network will be retrained entirely, so while the fights in the live game are native `FightAlgo`, and `--neural-body` includes P30 only for experiments. The following steps of P30 are not taken into account. Its substitutions from 16 remain in the code, but without P30, they don’t work.
18. **Treatment in combat** (2026-11-03, [design](Лечение%20в%20бою.md)). Potion heals at the end of drinking. The blow before that breaks the drink, there is no treatment, the potion remains in the bag. Food gives the same amount of HP per 10 with after the end of the meal. In battle, they drink and eat with a sword in their hand, their animation with their left hand. You can walk slowly. Made in PR #821, #825, #828; play-by-play 2026-11-03.

2026-11-14, revision of techniques: the user doubted that the repost and push shoulder fall on Gothic, and accepted the analysis entirely.

19. **Repost cleaned up.** This is the only paired method of combat: the victim pulls up, both play a finished clip, damage ×3 and guaranteed fall. One parrying almost solves the fight, and enemies make the riffus a hero. There is no repost in NRFTW itself. What remains is what came before him: a blow to a stunned ×1,5, a heavy or charged blow to a stunned shaft, a blow to the back ×3.  9 and 15 solutions and repost from 16 solution cancelled.
20. **Shoulder push, pull out.** He substituted for forward evasion with attack only because of heavy armor. In NRFTW weight - assembly choice, in Gothic armor - story ladder. Block and without push breaks through the pressure on endurance and charged impact. Dodging forward in heavy armor - slow roll. The thrust mechanics will return as a shield strike if the shields reach implementation.  13 decision and push from 16 decision cancelled.
21. **Parrying - your response.** Now it plays the animation of the block without sound and sparks, the only sign is the enemy is staggering. You need a ring, sparks at the point of contact, a longer frame stop and your short clip of a chop.
22. **Two-handed: "Not dodging, but pushing.".**  1H is not copied. There are no sliding and jerking: from evasions there remain a rebound and short steps to the side. Adds a charged punch from above, super-armour swing is already there. This changes the 3 solution in ["My own animations for combat"](Свои%20анимации%20для%20боя.md#user-decisions): instead of 36 evasive clips, the two-handed needs steps and charge. We don’t do push and repost for kulaks either.
23. **Special moves - from teachers.** The charged kick and, later, the shield kick the hero receives from the teacher, not from the beginning of the game. NPC they have them at the threshold of talent.
24. **Shields are just a concept so far,** implementation. [The concept of shields and the roles of weapons](Щиты%20и%20роли%20оружия.md).
25. **The concept of shields is accepted as the basis** (2026-11-14, "I accept"). The shield is the physical body on the forearm and does not fend off; the block holding costs stamina and stops beasts and arrows; shieldless; magic passes; shield impact - former mechanics of the push, it is taught by the teacher; wear militia, part of the paladins, bandits and skeletons. [Six answers](Щиты%20и%20роли%20оружия.md#user-decisions). Implementation not initiated.

Repost and push removed from the engine in PR #1358The filming test benchs are corrected in PR #1359.  `T_1HBARGE`, `T_1HRIPOSTE` and `T_RIPOSTEVICTIM` Clips remain unused in content.

## Sources

- [Combat — Fextralife](https://norestforthewicked.wiki.fextralife.com/Combat)
- [Poise — wiki.gg](https://nrftw.wiki.gg/wiki/Poise)
- [Parrying — norestforthewicked.gg](https://www.norestforthewicked.gg/compendium/combat/combat-parry)
- [Poise Defense — norestforthewicked.gg](https://www.norestforthewicked.gg/compendium/combat/poise-damage)
- [Together Update Patch Notes — forum](https://forum.norestforthewicked.com/t/no-rest-for-the-wicked-together-update-patch-notes-sneak-peak/21726)
- [Equip load and dodging — GamerGuides](https://gamerguides.com/no-rest-for-the-wicked/guide/gameplay/basics/equip-load-and-dodging)
- [Boss attacks telegraphs — forum](https://forum.norestforthewicked.com/t/boss-attacks-telegraphs/11233)
- [High-Priority Issues — forum](https://forum.norestforthewicked.com/t/high-priority-issues-that-hurt-the-game-right-now/16491)
- [Backstab post-par — Steam](https://steamcommunity.com/app/1371980/discussions/0/599651516483147327)
- [Early access impressions — The Outer Haven](https://www.theouterhaven.net/2024/04/no-rest-for-the-wicked-early-access-impressions-wicked-enough)
- [1.0: weapon-class — AllKeyShop](https://www.allkeyshop.com/blog/no-rest-for-the-wicked-traditional-leveling-combat-overhaul-1-0-news-r/)
- [Wikipedia: No Rest for the Wicked](https://en.wikipedia.org/wiki/No_Rest_for_the_Wicked_(video_game))

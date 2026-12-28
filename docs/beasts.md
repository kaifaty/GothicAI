# How wolves hear the player

The first step (2026-10-14) is to "calm down and pass," with a chance, only wolves. The idea of the author: with the wolf at the tower of Xardas you can talk like a dog. He attacks, the hero says, "Stop! Good boy, I'll pass by here, and" the wolf growls, but lets it pass.

 [agent NPC](npc-agent.md) (Companion Orders – Same Fast Track Without a Speaking Model), [protocol v21](protocol.md#wolves-hear-the-hero-v21).

Code:
- the server is [beasts.py](../server/src/gothic_ai/beasts.py), who is told — [talk.py](../server/src/gothic_ai/talk.py);
- bridge — [beasts.cpp](../Jivat/ai_bridge/beasts.cpp).

## How it works now

The hero tells the wolf that roars at him, attacks, listens to him or has already missed him. The wolf hears not words, but tone, and on the roll of the cube passes the hero, runs away or throws himself. This is how all the wolves of the `GIL_WOLF` guild behave: young (`YWOLF`), common (`WOLF`), warg (`WARG`), ice (`ICEWOLF`), black (`BLACKWOLF`). No domestication yet.

- **Bridge** ([beasts.cpp](../Jivat/ai_bridge/beasts.cpp))  `beasts` sends twice a second: wolves are closer to 25 m and what each of them does to the hero. The wolf who listens or passes, the bridge leads and ends (`beast_event`). After downloading the save, the report goes away immediately: the hours of the game are taken from the save and after an early save go back.
- **Server** ([beasts.py](../server/src/gothic_ai/beasts.py)) decides who the phrase is said to ([talk.py](../server/src/gothic_ai/talk.py)), recognizes its tone in Gemma or by the rules, throws a cube and sends a message `beast`. No conversational model is called up.
- **Turn it off:** `gothic-ai serve --no-beasts`.
- **Checks:**
  - [test_beasts.py](../server/tests/test_beasts.py);
  - e2e `wolf` — 12 smear-testing;
  - e2e `wolf_load` — after downloading an early save: the young wolf is back on the list, hearing the hero both when roaring and when it is already biting; warg, Ice and Black Wolf Can Also Be Heard;
  - test bench `scripts/bench.sh wolf`.
- **Limitations:**
  - wolves, tone, not voice, according to words;
  - A wolf who is not engaged in a hero (his own business, fights with another), does not hear the phrase, even if the hero looks at him.

## How the player sees it

1. The wolf noticed the hero: he got up, turned to him and growled. It's the game itself: through 4 with it will throw itself. So meets the hero a young wolf on the road from the tower of Xardas to the farm (`NW_XARDAS_MONSTER_INSERT_01`).
2. The hero clamped T - the wolf is alert (`T_PERCEPTION`) and waiting. As long as the hero says, 4 doesn't go.
3. Quiet and gentle: "Quiet, quiet, good boy, I will pass by". The wolf roared again and sat down (`T_STAND_2_SIT`). He looks, but he doesn't.
4. The hero walks by.  4 m approached - wolf gets up and growls (`T_WARN`), warns. Closer to 2 m - throws.
5. Gone beyond 15 m - the wolf returned to his business and 2 mine hero does not touch even if he returns. If you hit him or a wolf, he will immediately throw himself.

The wolf is already biting "— Stop.! Good boy, I'll pass by here": the chance is lower (0,4 instead of 0,8), but if you believe - moves a couple of steps and then the same looks and misses.

Another tone, another outcome:
- "Wait!,"Ugh!,"Sit! "- team:" the chance is slightly lower, the wolf (stands "with"Sit!, "Place!" - sits down);
- "Get out! Threat:" the wolf can run away (`ZS_MM_FLEE`), does not run away – rushes;
- "Come here, you beast, I will" finish! - anger: rushes immediately, without throwing a cube;
- unlucky with a throw - "did not believe": throws, and the next attempt with it is more difficult.

## The Wolf in the Original

 G2 (`GOTHIC.DAT`, disassembled by disassembler):
- all wolves (`MST_DEFAULT_WOLF`, `_WARG`, `_ICEWOLF`) guild `GIL_WOLF`flag `AIV_MM_ThreatenBeforeAttack` and `AIV_MM_Packhunter`;
- `B_MM_AssessEnemy` → `ZS_MM_ThreatenEnemy`: the wolf gets up, sends a pack of `ASSESSWARN`, turns to the hero and plays `T_WARN` (sound `WOL_WARN`). Toss (`ZS_MM_Attack`) if the hero is closer to 7 m (`FIGHT_DIST_MONSTER_ATTACKRANGE`) or has passed 4 s (`MONSTER_THREATEN_TIME`).  15 m (`PERC_DIST_MONSTER_ACTIVE_MAX`) - lagging behind;
- A wolf that receives `ASSESSWARN` from an attacking pack member joins the attack.

The wolf model has `T_WARN`, `R_GROWL` (`WOL_GROWL`, quiet growl), `T_PERCEPTION` (watch out), `T_STAND_2_SIT` / `S_SIT` / `T_SIT_2_STAND`, `R_HOWL`.

## Who hears who

The phrase is for the wolf, not for the people around you:
- the hero looks at the wolf (focus);
- or the wolf on it - growls, attacks, listens, misses - closer to 15 m, and the hero did not call anyone by name and does not look at the person.

Orders to the companions remain them ("Follow me!", "Attack!"), except for "Stop!" - he takes the wolf: so in the original "Stop!" to the one who beats the hero - the words to him.

The phrase is heard by all the wolves that are on the hero, and each decides for himself: a pack of three - three throws. People around him hear her as usual ("The hero said wolf…"). No conversational model is called up.

## Tone

The wolf doesn't understand words. The code asks for a fast model (Gemma 4 12BThe same thing that says in battle `--quick-url`), as the phrase sounds to the wolf  `calm` (calms), `command` (team), `threat` (chasing), `hostile` (anger), `other` (nothing of this). No answer for 1,5 s, or the word is not from the list – decide the rules: the basics of the words "kill", "creature" → anger; "Take"it "away,"Take "it away," Take it away.; "quiet, "good, "boy,""bypass, "not" to touch →; "Stop, ""Foo," Sit. Anger is more important than threats, threat is calming down, calming down – commands.

## Chance

Chance to miss = base × tone × view × weapon × wound × strike × pack × attempt, no more 0,95.

| What | Multiplier |
|---|---|
| base: growls or listens / already attacks / has missed | 0,8 / 0,4 / 0,95 |
| tone: calming/command/nothing of it | 1 / 0,85 / 0,4 |
| type: young / ordinary / ice, black / warg | 1,15 / 1 / 0,8 / 0,6 |
| hero in Hand: Nothing / Fists / Weapons or Magic | 1 / 0,8 / 0,5 |
| wolves injured (less than half of health) | 0,7 |
| hero beat his last 5 min | 0,25 |
| plucking | 0,9 |
| every failed attempt in a 2 min | 0,6 |

Threat: the chance to escape 0,3, +0,35 wounded, +0,25 young, +0,15 with weapons in hand; vargu ×0,5; try ×0,6; more 0,9. Anger — 0.

A shout does not anger an already calmed wolf: he will run away or remain as he was. He just throws himself at anger.

Every decision is in the magazine (`beast`) and track: phrase, tone, who called it, how much MS, chance, throw, outcome.

## Bridge

The bridge leads the wolf himself, without a server, while he listens or misses: external control, like the attached NPC, scripts are. The bridge launches itself, not through the AI queue: animation that can’t start now would keep the queue forever (the engine puts it back), and the wolf would freeze. Distances:

| | |
|---|---|
| he was very quiet (he bit the hero): first he moves away from the point |  4,5 to 9 m from the hero, no longer than 4 s |
| he says, He’s coming closer. | 5 m (original 7 m) |
| he gets up and growls closer | 4 m |
| he's getting closer | 2 m |
| let go of the hero | 15 m |
| A hero's blow to a wolf so many meters away from him breaks peace | 15 m |
| he does not touch the hero after rest or flight | 2 min |

"It does not" touch the bridge extinguishes perceptions that would lead the wolf to the hero (`ASSESSENEMY`, `ASSESSPLAYER`, `ASSESSWARN` packs to the hero). The strike (`ASSESSDAMAGE`) goes to the scripts.

Companions do not rush at a wolf who listens to the hero, lets him pass or leaves him alone ([orders.py](../server/src/gothic_ai/orders.py)).

Included by default; `gothic-ai serve --no-beasts` switch off.

## Plan and log

### 2026-10-14: step-step

- **Autotests:** [test_beasts.py](../server/tests/test_beasts.py) — tone by rules, chance and its multipliers, who is told (focus, "Stop!" against the order to the companion, name and person in focus), pressing T, fast model and rules instead, companion and calm wolf; [test_protocol.py](../server/tests/test_protocol.py) — message v21. All pytest: 560 has passed.
- **Game, `SAVE=… SCENARIO=wolf QUICK_URL=… scripts/e2e.sh` — 12 from 12.** The road from the Xardas Tower to the farm; the young wolf of the road is first removed, the wolves appear on the `NW_XARDAS_MONSTER_INSERT_01`in 9 m hero. The script sets the cubes itself, the tone is live Gemma (without `QUICK_URL` - the rules).

  | Verification | Previous state |
  |---|---|
  | growl | `threaten` in 8,8 m - game scripts |
  | listener | T pressed: `listen`, 6 s - longer than its 4 s, no bite |
  | calm down | "Quiet, quiet, good boy. " `calm` (tone calm per 0,4 c), via 0,6 with after the phrase |
  | settled | via 2  |
  | past | hero in 5 m behind him - sits, does not touch |
  | left alone | he went to 19 m and returned: `routine`, `tolerant`, no bite for 8 s a scorching scoring |
  | anger | "Come here, you bastard, I" will kill you 0,4 s |
  | "Stop!" | without focus, wolf, not companion; team → `calm` |
  | closely | the hero came to calm on 1 m → rushed |
  | threat | "Get out! Run" away, 8,8 → 13,5 m for 3 s |
  | I didn't believe it |  0,99 throw at 0,8 chance rushed |
  | "bite! Good boy…" |  0,2 chance (bits, has not believed it once), the throw passed: ran from 1,3 to 5,4 m, no bites anymore |

   Gemma 's tone is correct in all phrases, for 0,15–0,42 's (the first is longer: cold)"cache! She" calls it `calm`, and `command`: both are good.
- **Test setup, `scripts/bench.sh wolf`** (without server, `ai beast` in the bridge)console: video of a wolf - alerted, growls, sat down, got up and roared at the approacher, sat down again, ran away after a bite. Camera on the road looking through the bushes.

What was in the game and corrected:
- `AI_RemoveWeapon` the wolf never ends (nothing to remove) – the AI queue stood, and the wolf did not sit down and did not leave. Now the rack is off right away (`closeWeapon(true)`).
- Animation that can’t start now is returned by the engine to the beginning of the queue – the same eternal queue. Bridge plays wolf animations by himself, without queue.
- Calm in the middle of the bite, the wolf stood close and immediately "thrown" according to the 2 rule. Now he's running away first.
- `AI_Flee` he leaves the queue immediately, although the wolf still runs: the end of the departure is in distance or time, not in empty queues.

### 2026-10-21: after loading the early save, the wolves were silent

The user played Ryzen. He downloaded a late save, then an early one, and met a young wolf on the road from the tower. He said to him, "Slow, quiet, good boy," "Stop, stop," "Pecker, quiet, stop"—the wolf heard no word and attacked him; killed him. Cavalorne. There was no server log for the entire session `beasts`.

Reason: Game hours (`tickCount`) are taken from saves, after an early save they go back. The bridge was `nextReport` -reported and did not reset when it was loaded, so reports waited until the game caught up with the old time. Here it would be a clock.  `clear()` resets its term and `tick` reports immediately if it is beyond one period. The protocol hasn't changed.

E2e  Ryzen (without `QUICK_URL`, script cubes):

| Run | Previous state |
|---|---|
| `wolf_load` bridgeless | `rewound` — rollback 30,2 s; `listed` the young wolf is not in `beasts` and through 8 s the |
| `wolf_load` edited | 5  5: Young wolf on the list via 0,6; it calmed down when it roared (8,8 m) and when it bit (2,7 m); warg, Ice and Black Wolf – 3  3 |
| `wolf` edited | 12 from 12 as before |

The same mistake with the clock is in other parts of the bridge (`npcview`, `storyworld`); it's being repaired separately.

### Then

- Taming: gave meat - followed the hero like a companion.
- Other animals: dogs, boars, obscurantists (they do not)give in, (orcs they say separately).
- Tone of voice: loudness and shouting from the microphone, not just words.
- People nearby see that the hero calmed the wolf: the shepherd who ran, stops.

# Crime and reputation

Status: layers 1–3, 4ah 4b 5 done. Crime "and Reputation phase" closed; further extensions are listed in "Not included" "and Open Questions". [Plan and log](#plan-and-log).

## How it works now

- [Protected animals](modding.md#how-it-works-now) come from the game’s `rules.crime.protected_animals`. The engine detects the deed and witnesses. Local perception and the bridge snapshot use the same classification, including the ownership exemption. Without AI the local witness still records the crime and can attack. With AI, WorldPack supplies community law and the server selects a response by witness role. The existing `AR_SHEEPKILLER` token maps to the package attack reason. No witness means no inferred community or owner. Omit the rule to disable protection. Check with M5a, M5b, `test_crimes.py` and the `crimes` scenario.

When the mercy is turned on (`--no-mercy` turns it off), killing a person with fresh change gets `murder.surrendered=true` until the end of the next game day, including in the first 20 with waiting for the hero to respond. It doesn't get it `lawful_fight`; the past fight and the defense of the hero's group do not give the witness or listener an excuse `fought`/`companion`. The remaining independent grounds of the witness's party shall be retained. The witness's remark clearly states that he killed the one who surrendered. The law adds 250 gold to the usual severity of murder (single case: 800 instead of 550, total limit 1000). Ordinary murders and surrenders are classified according to the same rules. The change is stored in `Chronicle` of the current saving branch; modular checks – `test_crimes.py`, `test_mercy.py`, e2e delivery — `mercy`.

The surrendering of the hero - in the same feature of mercy. The lawyer can accept `accept_surrender` with `fine`: the hero leaves the exact amount of the known unpaid community debt with real gold, then `CrimeLaw.absolve` repays these cases. Without debt, the non-lawyer, or the lack of gold, the refusal. The blow to the released NPC in the first 60 with the surrender is noted `yield_broken` in Chronicle and in `attack`: witnesses know that the hero surrendered and then struck. Previous fight doesn't rule out this attack from the count; usual severity, without a surcharge for the murder of a surrendered. `--no-mercy` turns off those rules, too; test `test_mercy.py`, `test_crimes.py`, e2e `hero_yield`.

- [crimes.py](../server/src/gothic_ai/crimes.py) records thefts, assaults, killings of people and alien sheep, owners and real witnesses from the `hero_deed`. Cases are kept in the chronicle of the save branch.
- The thing with the obvious owner-monster is prey, not theft. The same is true of the dead's thing if the hero has no case of his murder without `lawful_fight`, and of the enemy's thing after a legitimate battle with the hero or his companion in the last 10 minutes, unless there is a hero's assault case against the owner and no murder case without that marking. Killing an enemy remains a `murder` affair, but gets a `lawful_fight: True` if the victim was the hero's enemy, started a fight, was a tough guy or belonged to the guild `TOUGH_GUILDS`;  `victim_in_fight` is not enough. The mark only affects the extraction; the remaining consequences of the murder remain. Old facts without marking retain their former effect. The chest and the house of the dead owner are still protected: taking things on the owner of the chest or room is considered theft. Refusal to accept an assignment or to give an unverified reward names the real reasons for distrust: lies, unconstrained words and known deeds of the hero, in this order; the crime itself is not called a lie.
- NPC distinguish what is seen, heard and suspected. [sightings.py](../server/src/gothic_ai/sightings.py) keep personal evidence; rumors and testimony pass knowledge to others, deals allow you to forgive a case, promise silence or cover up `cover`. Cover and fear hide the information in the testimony, keeping the truth in the chronicle; disclosure records `exposed` without rumors or trust in witness ([layer 1](npc-wave3.md#how-it-works-now)).
- Found body (protocol v58, engine `[GAME] body_traces=1`) - trace `body`. His first observation of NPC is a find ([found_traces.py](../server/src/gothic_ai/found_traces.py)): one stimulus `trace_found` scheduler on a pair of NPC-footprint, noticeable and not urgent, and "knowledge of here" someone killed in the "track line Traces you saw". Suspicion is only by the box rule: the finder remembers who he saw in the same place in the book of places within ±30 game minutes from death (`view.time − age`). Hero is `crime_suspected`, people are `npc_crime_suspected`, both with `crime: "murder"`, `body`, `trace`, `died`, `place` and the recording of what you see; repeating the same pair is not written. Unsuspected dead, found, other bodies, footprints and animals. No time of death (`age: null`), no place in the book when the finder saw the murder himself (`crime_seen` of this victim's `murder` case or) was there at death (saw it the victim is alive in the same place no earlier than 5 game minutes before death: the NPC NPC killing has no act and the killer should not suspect others; You were "here when he died is") not a suspect. The stimulus comes immediately, and suspicion is solved on the first view of the finder from a later game minute than the sight of the find; the types on request are also considered, real time is not involved the (order is described below). The decision marks a fact `trace_judged{npc, trace, kind, suspects}`; the find saved before the solution is solved after downloading, twice - never. Such suspicion has no id case: `Crimes.known`, law, cares and attitudes do not see it; the model sees it only in the line of the "track: About that time you saw here yourself: the hero is a suspicion, not a proof" or "Who did it - you do not know.". Who killed - the engine, it does not go to the server. Shutdown – `--no-found-traces`: the body remains the usual trail.  [test_found_traces.py](../server/tests/test_found_traces.py), e2e `body_found` (group 1).
- Blood found (v60 protocol, `[GAME] blood=1` engine) – `blood` trace: spots in 2 m from each other – one trace. The first observation is the same finding: a `trace_found` stimulus with its own ("words someone got hurt here") and a string of blood "traces; …; shed about N min before". Suspicion - according to the coffer rule near the appearance of the freshest spot (`view.time − age`, ±30 game minutes, the same place book of places): the hero - `crime_suspected`, people - `npc_crime_suspected`, both with the help of the stain `crime: "attack"`, `trace`, `bled`, `place`; the finder himself and the traces, the animals, are not suspected. Without `age`, without a place, or when the finder saw an attack or murder there (`crime_seen`/`npc_crime_seen` `attack` or `murder` in the same location within ±30 minutes) no suspicion; I didn’t see anyone, just "someone was injured here, you don’t know who or who.". Blood under the body, which still lies in the world, the engine does not give away after: the find is one - the body. Solution, `trace_judged` and save - like the body.  [test_found_blood.py](../server/tests/test_found_blood.py), e2e `blood_found` (group 1).
- Body and Blood Solution Order: Each Passive and Requested Species Gets a Game Minute from `world.time()` in General [writeView](../OpenGothic/ai_bridge/npcview.cpp#L338). [Gothic::tick](../OpenGothic/common/gothic.cpp#L674)  `onTick(dt)` is caused before `game->tick(dt)`, so the single-stroke types carry one minute. At the beginning of the update, [WorldObjects::tick](../OpenGothic/common/world/worldobjects.cpp#L418) takes away the world `auto passive=std::move(sndPerc)`; then the slap creates a trail and puts the act into a new one `sndPerc`. It will go to [end of the next update](../OpenGothic/common/world/worldobjects.cpp#L590), `Gothic::inst().onHeroDeed(*r.deed)`: after the first possible track view, but until the later game minute view. `GameLink` maintains flow order, `Crimes` synchronously writes `crime` and everything `crime_seen`. Therefore, the first type with `time` more than a minute of finding already takes into account the act of the; the same minute does not decide how much time has passed. Species on demand (`npc_view` → `result`) are considered on a par with passive: the finder who is far from the hero receives only them. If a species of find or subsequent species does not have `time`, the next species after the find will decide. After downloading, the saved find without a solution is solved on the first form, including on request; `trace_judged` rule out. Checks for both tracks, requests, missing time and downloads `test_found_traces.py`.
- In one move, `catch_lie` may accept different refutations of a single phrase: a personal fresh track (`В…`) and a deposition about the case (`С…`).  `caught` fact on the testimony contains id case and witness's words; the fact of the wreckage does not contain `crime`. The age of the trace does not prove the authorship of the theft and does not turn the case heard into the one seen. [trust.py](../server/src/gothic_ai/trust.py) he is a liar and every case he has been proven to be true.
- [crime_law.py](../server/src/gothic_ai/crime_law.py) the law of the city, farm, monastery and old camp: the guard reports immediately, the other witnesses of his community - on the playing term. Silence or forgiveness can stop the news that has not yet come.
- [crime_react.py](../server/src/gothic_ai/crime_react.py) the rules choose the reaction of a free witness to a held theft, an attack on another, the killing of a person or another's sheep. The role is taken from the truth of the case, the character from the card. The model doesn't solve them. Witness is recorded before being held;  `server` verdict is lawful and without action when the witness is silent or does not intervene. If `Crimes` has already recognized the case as non-criminal (for example, a draw item is taken), the retention is immediately given to scripts with a reason `noncrime`.
- [crime_meet.py](../server/src/gothic_ai/crime_meet.py) decides on `player_near` and `enter_room` meetings based on branch knowledge and character. For the victim with the courage of 3 launches an approach to an existing important conversation `Amends`; the model writes the demand and the payment, the decision to demand the rule. A guard of his community attacks a known murderer, even if he saw nothing. Only the other ones are brave from the (other 4) from the community of the murdered; the coward runs, the others turn away and refuse to speak.
- When refusing to speak, `talk` writes to the NPC, id log the case, view, victim, role and reaction (`refuse`/`flee`), and the player is shown a Russian notification with names from the register of people or cards. `CrimeMeet.refusal` gives the reason, `refuses` retains the previous Boolean interface for voice and native TALK.
- [crime_sides.py](../server/src/gothic_ai/crime_sides.py) up to `crime_seen` synchronously determines the side of the witness of the murder and saves the `crime_side{npc, crime, why}`.  `crime` case and personal testimony remain true. Witness `ally` if he fought or threatened the victim; if he follows the hero ( `follow` order, `follow_hero` intention or `NPCTYPE_FRIEND=2` in the act), and the victim attacked/threatened the hero or companion or was the enemy of the hero; if the witness guild is hostile to the victim's guild; or the witness issued an open commission from the director to `kill` the victim. The same grounds are tested for the listener before the recording of `rumor` or `testimony`: he gets his own `crime_side`, regardless of the version of the narrator. Listener and victim guilds are taken from `crimes.people`, the victim prefers the saved `victim_guild` case; the unknown victim guild does not prove the hostility. Directed combat pairs are stored 10 minutes, survive a reset of intent in `none` and cleared on the `Loading`/`Session`. The guilds' relationship table is read once to the world through `story_eval`; when downloading, the previous table is stored until successful replacement. A window without a matrix remains only until the first successful reading in the process. Reactions repeat unsuccessful reading of the matrix no more than once in 5 seconds, without rereading ready-made people; `Rumors.tick` also prepares the matrix, and the error of reading is written in the log and does not stop the rumors. The side is kept chronicled and stored with a branch.
-  `ally` 's role is tested after `owner`, before `guard`: the Allied guard does not judge the hero either. On-site retention gets `server`/`ignore` without action, subsequent meeting without reaction. For NPC with a recorded side, the matter does not change `crime_attitude`, undermine trust, become a message of law, or project as guilt into the native memory. It does not breed concern for the price of silence and fear of the hero; other known cases of violence can still be frightening. The context of the model preserves the degree of knowledge and "explains: The victim was your enemy: you don't blame the hero". The rule for outsiders is unchanged: their knowledge of `seen` is not justified by someone else’s story.
- The ally's acquittal comes with a rumor of murder all along the chain to the previous limit of four retellings.  `rumor` is the `excuse` (`fought` / `companion` / `hostile` / `quest`), `excuse_by` and `excuse_by_name`: first, you take the narrator's own side or else his first heard version with the same justification, with the same source. Showing a witness with a side gives the same reason to the listener. Knowledge adds up: for `heard`, justification beats the conventional version regardless of order, and `seen` remains the witness rule. Re-telling the justified version to the person already familiar with the case is only allowed to an outsider with knowledge of `heard` and confirmed basic role `stranger`; no `CrimeReact` is allowed to be repeated. Witnesses, members of the victim community and guards do not spend retelling or start a live scene. The outsider listener with justification becomes `ally`: does not refuse to speak, does not run, does not start a meeting, is not afraid of the hero because of this case and does not get blame in his native memory. Even the refusal or running that has already begun stops when he hears the excuse. The owner/victim, the victim community member and the guard without their side retain the same consequences: reaction, law, fear, native memory and attitude. Hearing memory, `Crimes.situation` environment and live gossip name cause and source; the situation explains to the justified outsider that he does not blame the hero. The murder itself remains chronicled.
- [crime_memory.py](../server/src/gothic_ai/crime_memory.py) projecting personal knowledge into vanilla memory. Killing in combat projection is limited by the level of theft: vanilla does not start an uncontrolled deadly fight, and native news gets the true look of the case. In a private home, the exile remains in `ZS_ClearRoom`. For a public portal of his own home (Lobart), `crime_meet` holds the entrance, warns `GETOUTOFHERE` and after 5 seconds, a non-lethal one begins to leave `AR_CLEARROOM`. The house is proved by a map of places, routine and a real common room; portal ownership does not change. When approaching `Amends`, the projection is suspended in the native range of the dialogue or after walking is completed: non-zero wine prevents vanilla from starting important dialogues.
- [Patches of dialogue](../server/src/gothic_ai/crime_law_graph.py) and [synchronization](../server/src/gothic_ai/crime_law_runtime.py) keep native lines and fines, but the law reads our known unpaid cases. At the city gate and the upper quarter, the law is projected before the native programs; under pure law, `FIRSTWARN` continues to stop the hero. A known unpaid assault, theft or murder closes the passage, including bribery, plot passes and adverts [voice-over](gates.md). Payment to the lawyer removes the ban and the reaction of the guards; the victim’s personal claim remains until forgiveness or reparation.
- [Director](../server/src/gothic_ai/showrunner.py) get things done; [chains.py](../server/src/gothic_ai/chains.py) he orders the return of stolen goods. You can bring your own loot and lie; the completion of the order does not in itself forgive the crime.
- [Concerns](../server/src/gothic_ai/concerns.py) give the witness an excuse to come up and offer silence for a fee. [amends.py](../server/src/gothic_ai/amends.py) allows the victim of theft or assault to claim compensation if he knows the culprit; suspicion is not enough.

Shutdown: `gothic-ai serve --no-cover` turns off cover and fear; `--no-crimes` disables them, case records, law, memory projection, meetings and retention of affairs and entrances to the house (`threat_control.deeds` not sent). Perceptions and reactions are completely vanilla. The orders and claims for compensation already recorded remain; flag does not remove them from preservation. Threats to others are addressed independently through `hold`. The approach to compensation works without a behavioral model and with `--no-director`: background story writing is not required for it.

 `crime_ally`, `crime_law`, `crime_talk`, `trace_crime`, `cover`, `cover_subject`, `cheat`, `frame`, `crime_meet`, `crime_director` and `npc_director` are the 2 group of "fake solutions" `LLM=auto` selects total `off`, other backend is prohibited. Brago's attack, offers of silence/coverup, questions to witnesses and `catch_lie` are declared "given" and pass a true test of available tools. Witness testimony has a predetermined line for the chain `_speak` → `_react`, service continuations are silent; checks evaluate the consequences, not the choice of model or text of a line. Situation and witness warnings read via `DialogueManager.situation` without model move. Each scenario requires `model_off: done` and `givens_used: done`; the solutions used are seen in the log as `given: дано: …`. The solutions of the showrunner, the author of chains and Amends use the same backend and are announced by the keys of the modules. In `crime_meet`, the mandatory requirement for Amends opens as a rule without a model, the amount is checked by the price of the item, and at an unaffordable price VM - by the staff limit of theft (50 gold). In `cheat`, refusal and payment define the code of integrity, the situation is checked without a model move. Live branches of these scenarios are removed. `crime_ally` it requires a new game without `SAVE`, and the rest of the game is — `SAVE=save_slot_1.sav`; timeouts are indicated in [scripts/e2e.sh](../scripts/e2e.sh). `crime_react`  `crimes` is tested separately without a model. [trace_crime.py](../server/src/gothic_ai/scenarios/trace_crime.py) converts fresh wreckage and Hilda's words about real theft in one branch and one move by Lobart, then checks to preserve knowledge, facts and trust after downloading. Tests: [test_crime_meet.py](../server/tests/test_crime_meet.py), [test_crime_react.py](../server/tests/test_crime_react.py), [test_crime_memory.py](../server/tests/test_crime_memory.py), [test_crimes.py](../server/tests/test_crimes.py), [test_crime_knowledge.py](../server/tests/test_crime_knowledge.py), [test_sightings.py](../server/tests/test_sightings.py), [test_crime_law.py](../server/tests/test_crime_law.py), [test_amends.py](../server/tests/test_amends.py).

The junction of the law and the book checks [quest_law](../server/src/gothic_ai/scenarios/quest_law.py): the quest accepts the stolen thing from Matteo and pays a reward up to a fine, and Andre learns about the theft on time and demands payment. Save and download both states; surrendering of the quest does not remove the penalty and memory of Matteo, payment of the fine does not repeat the reward.

Restrictions: There are no reward hunters. The gangs have no lawyer, `GIL_OUT=12` is not in the community. Self-defense, weapons and threats of the hero remain scripts. The director may not be able to create a line; refund limited to 100 gold. Vanilla restrictions of the house (room, guild, visibility and attitude) are maintained.

 `Amends` approach, automatic conversation, payment and next meeting without reaction
 `crime_meet` is checked on `off` with mandatory rule requirement. Murder with a guard is modularly checked:
rules, Graph and C++ Reader. The conversational passage at the gate is described in
["City gate"](gates.md);  `gate` script verifies the transaction, entry and accepted statement.

## Plan and log

**2026-12-25 — [#2491](https://github.com/kaifaty/GothicAI/issues/2491).** Moved protected guilds and the bought-animal exemption into game data. The server accepts explicit negative sheep flags and retains the old non-human cutoff only for Gothic and unidentified clients.

**2026-11-03 — find-decision (#800).** Removed the wait for two real seconds. Decides the first view of the finder from a later game minute regarding the find, passive or on request: the engine has already sent the deferred action to him, and the server recorded witnesses. Views of the same minute waiting. Far from NPC hero, the solution is promoted by requests; the first time is the first time, and the first time is the first time. Incentive immediately, rules of suspicion and single-fold saves are saved; engine and protocol format previous.

**2026-11-02 — blood as trace and find (step 8, step 4, evidence).**  `blood` v60 trail, same `trace_found` stimulus with its own words, suspected assault by the chest rule near the freshest spot: `Crimes.suspect_blood`, `NpcCrimes.suspect_blood`. Decisions — [blood-note](../reports/physics/2026-11-02-blood/README.md).

**2026-11-01 — body as a trace and a find (stage 8step 4b, the server part).**  `body` v58 trail, `trace_found` stimulus, chest rule murder suspicion: hero through `Crimes.suspect_body`, people through `NpcCrimes.suspect_body`. Decisions — [footprint](../reports/physics/2026-11-01-traces/README.md).

**2026-11-01 — five scripts of deception and directorial lines on `off`.** `cheat`, `frame`, `crime_meet`, `crime_director`, `npc_director` grouped 2. Model swapping and live branches removed; decisions and official silence declared clearly. Removed text checks and repetition of a given choice, saved money, chronicle, testimony, fights, menu and download.

**2026-11-01 — six scenarios with announced solutions.** `crime_ally`, `crime_law`, `crime_talk`, `trace_crime`, `cover`, `cover_subject` transferred from own fake-substitution to general `off`. Removed checks of the given answer / choice, preserved the consequences of crimes, real verification of evidence, transactions and preservation branches. Live offshoots of the theft talk and buying cover stand out in future live sets.

2026-10-26 — surrendering of the hero: a fine in real gold on the known debt of the community and its repayment; perfidy after surrender is seen by witnesses as a common attack. Facts live in the save branch.

**2026-10-26 — surrender.**  `surrendered`, increased severity and witness remark added.  `lawful_fight` and justification of previous fight excluded; checks on a routine murder, a flag switched off and a surrender expired retain the same consequences.

**2026-10-21 — predation after the battle and the cause of distrust.** In the live game on `main 4ef3d1b6`, the gun of a goblin and three bandits mistakenly became four thefts: Cavalorn became wary, the rumor reached Hagen, and the refusal of trust called the hero a liar.
For the apparent owner of the thing, the exceptions to the prey of a monster, dead without a murder case and an enemy after a legitimate fight with a hero group are added; chests, rooms and recorded violence keep the old rules.
Refusals of commission and reward list real reasons from trust; memory of battles and its preparation general with the definition of the witness side.

 F1: Killing an enemy is kept as `murder` marked `lawful_fight` for enemy, instigator or strong guy and for the purpose of `TOUGH_GUILDS`; this marks the ban on mining, but not other consequences of murder. One `victim_in_fight` and old cases without this exception do not give.

**2026-10-21 — talk-pass and upper-quarter.** Expansion
[gates.py](../server/src/gothic_ai/gates.py), default-on
(`--no-gates`), gives the gatekeepers the `let_pass` tool: native
the basis verified through `story_eval` or a specific statement to which
NPC believe. The `MIL_310`/`MIL_333` bribe is made through a transaction and Y,
with a minimum of 60 gold. All tracks of execution are checked `city_entry_blocked()`;
known unpaid assault, theft or murder neither cause nor bribe
pass over.  `gate_claim` fact remains in the branch's chronicle; guarantee and
disclosing lies is the next step. Existing graph programs are used,
the protocol number does not change.

`MIL_305`  `PAL_205` is translated into the same method of patching the law as the
the city gatekeepers use: projection before the native program instead of the project
`DIR_CRIME_LAW_CITY` as conditions for the whole dialogue. Under the pure law again
native `FIRSTWARN`;  `PASSAS*` and `PERM` resolution are closed when
notoriously unpaid crime. Checks — `test_crime_law_graph.py`,
`test_crime_law_runtime.py`; new-side — `SCENARIO=gate LLM=fake`.

**2026-10-20 — ally's excuse is passed on with hearing.** User decisions
after the case of Cavalorne, Brago, and the refusal of the peasant who heard:

1. The cause of the narrator side (`fought`, `companion`, `hostile`, `quest`) goes
   with knowledge of murder. A stranger with such a `heard` does not judge a hero:
   there is no abandonment, flight, encounter, fear and guilt in the native memory. Owner/victim,
   the victim community and the guards without their side react as before;
    `crime` case remains true.
2. Each retelling retains the cause and the same source; kill-off
   remains `HOPS=4`. Fact is `excuse`, `excuse_by`, `excuse_by_name`.
   The narrator's own side is preferable to the excuse he hears.
3. The usual and justified versions are in favor of justification independently
   erect. It only works for the purpose of `heard`;  `seen` witnesses are still alive
   rule #326. The testimony of a Union witness conveys the same reason.
4. The listener receives a normal `crime_side` to `rumor`/`testimony` if
   he's an enemy of the guild victim, issued an open `kill` assignment, fought her
   in the last 10 minutes, it was either a companion that it attacked.
   Reasons common to witnesses. This includes the Allied Guard: he does not carry
   news-book. Guilds are taken from `crimes.people`, preserved `victim_guild`
   priority; the unknown victim guild does not give `hostile`.
5. `Rumors.tick` prepares the guild table through `crimes.sides.prepare()`;
   reading error logged and does not interrupt the spread.

Texts of memory, situation and live gossip call the reason in Russian and
sourceless name-declination; the rightful outsider is clearly told,
that he doesn't blame the hero. Modular checks cover the chain and loading of stored
head, both versions, termination of the reaction already begun, previous consequences
for the community and the guard, the listener's own side and the order of the facts.
 F1 Refurbishment: Repeat justified version is only allowed for `heard` and baseline
the role of `stranger` in the presence of `CrimeReact`; others know not to spend
`TELLS_PER_DAY` and they don't start live gossip.

**2026-10-20 — remaining consequences for ally and matrix loading.** Case on point
the witness is excluded from the care of the payment of silence and from the cause of fear;
the context of the model explains why the witness doesn't blame the hero. `crime_side`
cripples the cache of care. Reading people separate from reading the matrix: when mistaken
only the matrix is repeated with an interval of at least 5 seconds. Primary `Loading`/`Session`
the last table read is saved until a successful update. Target seven
 pytest files, including `test_concerns.py`: **505 passed  6,13 with**; Ruff pure.
Tests check for an outsider witness, another scary case, model text,
restricting repetitions and killing old matrix during unfinished reading
after `Session`. E2E never re-started on assignment; results are saved below.

**2026-10-20 — witness to the hero in the murder of his enemy.** By the user's decision, after the live case of 18:42–18:43 (Cavalorn, Brago at Xardas Tower), the murder and the testimony are preserved, but the memory of the previous battle, companionship, guild feuding or the open `kill` assignment give a preserved role `ally`. Meeting, attitude, trust, law and native memory take it into account. The visible rejection remains for outsiders. `crime_ally` now it also checks for `crime_side` and requires a response.

Target six files pytest: **483 passed  5,79 with**; Ruff pure. On Ryzen,
`LLM=fake`: `crime_ally` **20/20  58 with**, `crimes` **28/28  53 with**,
`crime_react` **41/41  42 with**, `crime_meet` **37/37  89 with**,
`crime_law` **20/20  88 with**. Four previous scenarios have been completed
 `save_slot_1.sav`: `crime_meet` with one repeat after correction
synchronization of the check, the rest - once. In `crime_ally`, the murder of Brago and Cavalorne in
 `crime_side` with cause `fought` recorded before
`crime_seen`, the answer came from **3,4 with**, the lines of failure **0**. Before the successful scene
one launch stopped at `follow` preparation for 52 s, before the fight. World table
read: **66 guilds, 2797 directed hostile pairs**.

First run of `crime_meet` gave **36/37  92 with**: `victim_meeting` read blank
list moment `crime_meet{reaction: demand, source: personal}`.
`initiative` it appears during the approach and `CrimeMeet._record` after the return
`approach.approach`. The test now awaits the **10 with** condition through the
`_until`; other checks are retained. The only replay of Ryzen was given
**37/37  89 with**, code 0; approach, native conversation, payment and forgiveness passed.

**2026-10-20 — visible companion failure after Brago's finish.** New scenario
[`crime_ally.py`](../server/src/gothic_ai/scenarios/crime_ally.py) new-game,
`LLM=fake`,  `SAVE`-free: Cavalorne follows hero to `XARDAS_BANDITS`, Brago
via `set_intent fight` attacks Cavalorne, the hero knocks down Brago and finishes off
parental `ASSESSMURDER`. The script requires murder in the chronicle with Cavalorne
in the witnesses and the companion's response to the following phrase of the hero. Before changing the rule
`murder`/`stranger` no response expected: `answers` remained strict
failure, and the refusal received a line of log with the case and notification to the player. This run
recorded the initial conduct before the decision of the crime rule.

The training strengthens the hero and temporarily makes Brago neutral to him
knockout; his enmity to Cavalorne persists. After the first present
brago strikes the fight interrupted by a staff `stop` and after a knockout Cavalorn gets
the order to retreat and turn to the hero. Brago's initial relation
recover finish off; the witness and the witness come from the game.

Final run to Ryzen: **18 `done`,  `answers` is the only expected `failed`**
after 15 waiting; all e2e — **77 with**, code 1. Cavalorn is recorded in witnesses
brago's murder, the denial line contains the case, `kind=murder`, `role=stranger`,
`reaction=refuse`. Eight launches have only been scheduled for preparation
route, signal of attack, knockout and witness's gaze. Targeted `test_talk.py`
and `test_crime_meet.py`: **134 passed  5,32 with**; Ruff pure.

**2026-10-19 — witness-cover.**  `cover` deal includes previous silence on case; fear and alibis change only what is said in the testimony. Disclosure preserves the personal memory of the requester. The `--no-cover` switch (also `--no-crimes`) ignores the old cover, keeping the usual cover `silence`. The results of modular, three consecutive game and one live run - in [layer 1](npc-wave3.md#plan-and-log).

**2026-10-19 — layer 4a. reaction on the spot.** Adding v44 protocol, separate retention
hero cases, witness rules and vanilla memory projection. Copy that #189:
the fight/flight states are triggered by its mechanism, the cry is transmitted within the action;
the verdict of a silent witness does not require the occupation of the body. Full pytest on Ryzen:
**1888 passed, 3 skipped  334,45 with**. While PR was being prepared, `main` entered the #241
 v45 protocol: the common number and `body_watch`; crime-figure
`CRIME_REACT_PROTOCOL=44` preserved. After the **231** test was completed, the protocol,
reactions and observations of the body **1,51 with**. Final Linux-Assembly on the Ryzen
with v45: **126 with**;  Mac and `ruff` builds are clean. New `crime_react`
on saving 1, `LLM=fake`, after 75 code on Ryzen is executed on the Mac:
**41/41**, including the re-assembly of the final v45. Hilda has exactly one `seen`, the retention and verdict of `server`, hers
`DIRTYTHIEF` completed, vanilla fighting has not begun. The real Lobart with `courage=2`
demand; A separate copy of the `courage=3` card checks native combat
`AR_THEFT`: hero unconscious with **1 HP**, alive, cup returned to owner
(Lobart **1**, hero **0**). With `deeds:false`, theft remains without retention.
Preparation awaits both native callback, standing posture and actual visibility;
the perception and information about the owners are not replaced. Threat regression: `m5c` **4/4**,
`rescue` **8/8**, `wolf` **12/12**, `crimes` **28/28**; `crime_law` **18/18**, including
law to carry in personal memory of Matteo `3`, fine **50** and his payment. After
revision corrected return with several fighters: if the first out of battle,
the second is also tracked, and one case allows only one transfer
stuff. All right **67** test `test_crime_react.py` passed Ryzen for **1,24 with**,
including simultaneous drop on two copies of the thing and cancellation by download.
City stage replaced by modular checks:
the guard within the radius receives `heard`, the general path of the law writes `how=called`, the closest
free guard gets a fight with `AR_GUARDCALLEDTOTHIEF`.

**2026-10-19 — revue 4a, neighbouring scenarios (#245).** V `crime_talk`, `trace_crime`
 `crime_director` general training awaits native callback theft (`theft_ready`),
`ZS_STAND_WP`, standing posture without weapons and actual visibility of the hero. Hero stands
at the entrance to the house, Hilda turns after initializing the activity; cup-taking
he is the only family member `player_take`. Hilda's move to the next scene
allowed after a single `server/shout` and completed `DIRTYTHIEF`.
Initial checks on the owner, single witness, knowledge, rumors, two grounds
lies, Deals, Director and Refunds Retained.  `crime_talk` could have been used before
fallback `deadline`, a in `crime_director`, a fixed pause allowed the capture
without witnesses until Hilda's turn is completed; now both cases are a clear failure.
No-one's thing and other confirmed exceptions immediately release the retention from the
`scripts/noncrime`. Incomplete data, unknown outcome, no branch and duplicate
cases don't give that signal. The final `test_crimes.py` tests and `test_crime_react.py`
on Ryzen: **149 passed  1,33 with**; `ruff` pure.
 e2e on Ryzen, save for the 1, `LLM=fake`: `crime_talk` **30/30  45 with**,
`trace_crime` **19/19  41 with**, `crime_director` **35/35  84 with**.
All five of the Hilda burglaries ended with `server/shout` and native SVM before the next
play-off; baseline checks passed. One previous launch `crime_director`
 `SIGKILL` was terminated via 8 before screenplay checks; final recap completed.

**The intersection of trail, lies and knowledge of crime — 2026-10-18.** New e2e `trace_crime`
 1, `LLM=fake`: Hilda sees a native theft at Lobart's house and informs him;
later, Lobart returns to the fresh fragments of the fence. One hero's line is a model that calls
`catch_lie` the age of the wreckage and Hilda's words about the stolen. Nine major inspections separately
 `heard` source, trace age, both lines of the query, two `caught` facts and accepted
call, trust without double theft, lack of `seen` from the wreckage and keeping the branch after
load. Native perceptions of theft included; the trace is not used as proof of authorship.
With eight preparation checks - 17 checks all. Verified: 137 pytest by sightings,
crimes and crime_knowledge, clean `ruff`; two consecutive runs on Ryzen — 17/17 per
42 and 41 s Both `catch_lie` accepted, theft in trust one, after download remain the same
five facts and knowledge of `heard` by Hilda. One launch was previously cut off by `SIGKILL` to the stage;
two successful replays are done on the same code. The test bench is completed before the world is loaded,
 `KEEP=1` leaves the game running to check the branch.

**2026-10-18 — false-failure `crimes/house_theft`.** Hilda missed the cup theft: `B_ASSESSQUIETSOUND` from the noise of Lobart's thing turned off perceptions, and a new state waited for 2 from the turn. In the engine, the state and its starting function are now executed immediately after the colback; crime server and script have not changed.

## Goal

Now the crimes of the hero are entirely in scripts G2. Scripts are omniscient: someone saw a theft from a city dweller, and the city's `PETZ` counter is growing, Andre immediately knows about it. The server does not record these cases at all: events `theft`, `attack`, `murder` live in the scheduler’s memory up to 10 minutes as a background.

The goal is to remake crimes on our basis as lies:
- **code-truth** — the chronicle knows what the hero did, where, who and who saw it;
- **conviction NPC** — only those who have seen, heard or understood know; the message goes from person to person and may not reach;
- **the action can be concealed, challenged and smoothed out** — lie, bribe a witness, return the thing, pay a fine to a lawyer. We do not block lies, we give them consequences ([lie](story-graph.md)).

Reputation is what the community thinks of the hero: what has come to its people and to its law from his affairs.

## Border: Who owns what

- **Engine and bridge** — bodies, perceptions, who saw what in the world, owners of things, rooms and chests. Bridge reports on the case of the hero with id: what was taken, from whom, who saw.
- **Server** — truth (chronicle), beliefs and rumors, the law of communities, decisions NPC.
- **Count** — vanilla surface remains: Andre, Lee, Parlan, Hagen and Garond demand fine with their voices and native dialogues. Only knowledge changes behind them: their conditions read our law, not script counters.

## Vanilla: How it's done now

- **Hero perceptions** — `ASSESSTHEFT` (lifted the thing,) `ASSESSUSEMOB` (trap), `ASSESSENTERROOM` (entered the house), `DRAWWEAPON`, `ASSESSTHREAT`, `ASSESSDAMAGE`/`ASSESSOTHERSDAMAGE`, `ASSESSMURDER`, `ASSESSDEFEAT`. Free NPC they get them right in scripts; our (`NpcObserver::intercept`) does not hold them: it only takes threats from others.
- **Memory and counters.** The script decides whether it is taken (owner of things, rooms, guild), beats the thief (`B_Attack`, `AR_THEFT`), remembers (`AIV_NPCSAWPLAYERCOMMIT`) and adds the community counter: `PETZCOUNTER_{CITY,FARM,MONASTERY,OLDCAMP,BL}_{THEFT,ATTACK,MURDER,SHEEPKILLER}`.
- **Communities** — five, by the earl's lifted assistants `C_NpcBelongsTo{City,Farm,Monastery,OldCamp,BL}`:
  - township — VLK, MIL, PAL;
  - farm — BAU, SLD;
  - monastery — KDF, NOV;
  - old camp `NPCTYPE`;
  - bandits.

  `GIL_OUT=12` (Lobart, farmhands, hunters) are not members of any of the five communities: cases against them preserve personal memory, but do not go to the lawyer and do not give a fine to the community.

- **Law** — five lawyers, 2 important dialogue and 3 choices for each:
  - `DIA_*_PETZMASTER`: condition `B_GetGreatestPetzCrime(self) > X_LASTPETZCRIME`; fine - counters × 50, murder +500, no more 1000;
  - `_PAYNOW` → `B_GrantAbsolution`;
  - `DIA_*_PMSCHULDEN` — duty-mongering.

   13 nodes of the guards (city gates, MIL_310/333, PAL_205) and `DIA_AMBIENT_NEWS` ("I heard you stole…", `B_GetPlayerCrime`).
- **Pocket theft** — just dialogue, 255 pieces:
  - 227 general: `C_Beklauen(ловкость, золото)` and opaque `B_Beklauen`;
  - 28 keys and things, failure — `B_Attack(AR_THEFT)`.

  The bridge sees only `dialog_chosen` without outcome.

## Map of vanilla encounters in front of layer 4b

Map removed from installed `GOTHIC.DAT` utility `storygraph --program`:
`B_AssessPlayer`, `B_AssessTalk`, `C_WantToAttackMurder`, `B_AssessEnterRoom`,
`C_NpcIsBotheredByPlayerRoomGuild`, `C_WantToAttackRoomIntruder`, `ZS_ClearRoom`
cyclically, `C_RefuseTalk`, `C_NpcHasAttackReasonToKill`, `DIA_AMBIENT_NEWS`
dialogue `MIL_310`/`MIL_333`. Below is described vanilla with projection 4and patches
layer 3before the addition of the rules 4b. Guild conditions apply to NPC,
unless it is explicitly written "hero".

`B_GetPlayerCrime` level back `sheep=1`, `attack=2`, `theft=3`,
`murder=4`. Sheep and attack are in effect until the day is shorter
`Wld_GetDay()-2`; theft and murder are indefinite. Memory only works when
`AIV_CRIMEABSOLUTIONLEVEL >= B_GetCurrentAbsolutionLevel(NPC)`. Source
projections: `seen`/`heard` without files removed; knowledge of the law in 4
it doesn't fill the memory of every guard.

 **P** — `B_AssessPlayer` at the sight of a hero, **T** — `B_AssessTalk`
"Conversation" means no ** refusal or fight because of it
affairs**; previous enmity, another's guild, masking of a bandit and other reasons
inspected separately. None of these ways require the return of the thing.

| NPC | `sheep` | `attack` | `theft` | `murder` |
|---|---|---|---|---|
| Guards `MIL`/`PAL` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | P: a deadly fight in `PERC_DIST_INTERMEDIAT`; T. Same fight |
| Townman `VLK` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | P: a deadly fight in `PERC_DIST_INTERMEDIAT`; T. Same fight |
|  `BAU` peasant, inhabitant `OUT` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | P: a deadly fight in `PERC_DIST_INTERMEDIAT`; T. Same fight |
| Mercenary `SLD` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | P: a deadly fight in `PERC_DIST_INTERMEDIAT`; T. Same fight |
|  `KDF` Magician, novice `NOV` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | P: a deadly fight in `PERC_DIST_INTERMEDIAT`; T. Same fight |
| Bandit `BDT` | SP: No fight; T: Talking | SP: No fight; T: Talking | SP: No fight; T: Talking | T: No murder fight; T: Talking |

Both branches of murder cause `B_Attack(self, other, AR_HUMANMURDEREDHUMAN, 0)`.
 `C_WantToAttackMurder` has no character check, community killed and distinction
between "saw" and "heard". Excluded `BDT`, `DMT`, `STRF`, `DJG`,
`AIV_IGNORE_MURDER`, `NPCTYPE_FRIEND` under the hero, guard of the passage
(`C_NpcIsGateGuard`) and a target with an already deadly cause of battle
(`C_NpcHasAttackReasonToKill(other)`). So the guard line in the table
it does not apply to the gatekeepers, and the mercenary line is to `SLD`, not to the magistrates `DJG`.
`B_AssessTalk` does not check the distance for this branch. For any non-zero
 `B_AssessPlayer` also suppresses the usual independent beginning of important
dialogue; the gatekeepers are excluded from this restriction. `C_RefuseTalk` self-indulgently
the crime does not read: cold refusal to hear about the murder must be ensured
rule 4b. a single lowering of the projection is not enough.

Home – a separate check after the murder in `B_AssessPlayer` and its own
perception `ASSESSENTERROOM`. `B_AssessEnterRoom` he's not gonna want to be a hero anymore
1000, NPC in the hero room or with negative portal guild, no
`ZS_Attack`, `NPCTYPE_FRIEND`, friendly attitude to the hero and the role of the gatekeeper.
For a standing or stealing hero, visibility is required, except for the one already going
`ZS_ObservePlayer`. `GIL_NONE` excluded; sleeping NPC outside the room does not respond.
In a public room, surveillance begins, not expulsion. For a private room
`C_NpcIsBotheredByPlayerRoomGuild` requires a positive portal guild,
co-existing with or friendly to the NPC Guild. Room guild checked,
not the exact id of the owner of the stolen item.

| NPC privately | No business | `sheep` | `attack` | `theft` | `murder` |
|---|---|---|---|---|---|
| Guards `MIL`/`PAL`,a hired man `SLD` (also `DJG`) | `GETOUTOFHERE`, fight | Same thing | Same thing | Same thing | Same thing if the murder fight didn't start before |
| Townman `VLK` | `WHYAREYOUINHERE`, wait-and-see | `GETOUTOFHERE`, fight | Same thing | Same thing | Same thing if the murder fight didn't start before |
| peasant `BAU`/`OUT` | `WHYAREYOUINHERE`, wait-and-see | `GETOUTOFHERE`, fight | Same thing | Same thing | Same thing if the murder fight didn't start before |
| Maggie `KDF`/`NOV` | `WHYAREYOUINHERE`, wait-and-see | `GETOUTOFHERE`, fight | Same thing | Same thing | Same thing if the murder fight didn't start before |
| Bandit `BDT` | `WHYAREYOUINHERE`, wait-and-see | `GETOUTOFHERE`, fight | Same thing | Same thing | Same thing |

`ZS_ClearRoom` he approaches the nearest point of the hero’s path, turns and chooses
weapon `GETOUTOFHERE`. If the guild of the room still interferes NPC,
 ** 5 seconds** after warning, causes
`B_Attack(..., AR_CLEARROOM, 0)`. `AR_CLEARROOM` missing from the list of reasons
killing: This is a fight before falling. The hero’s exit from the appropriate room or transition
c Publicly completes the state, gives `YESGOOUTOFHERE` and returns the schedule.
 NPC appeal within `ZS_ClearRoom` repeats warning. In a suitable
the way with `theft` gives the desired expulsion; we keep it.
But `INIT_SUB_NEWWORLD_PART_FARM_01` clearly does `farm01`, `farm02`, `farm03`
 `GIL_PUBLIC` Guild (for `farm03` after clothing sales — `GIL_NONE`). Therefore
lobart's house doesn't pass a private branch even in a known theft: one projection
here isn't enough. Layer 4b He holds the door and drives out the householder according to knowledge; and
the real house from the routine, without changing the portal guild. The very presence in a private house on vanilla
the rules remain an independent reason: the ignorant of NPC from the first line
they can kick out without a crime.

News is not about courage. `DIA_AMBIENT_NEWS` available `ZS_Talk`
non-zero: `sheep` → `SHEEPKILLER_CRIME`, `attack` → `ATTACK_CRIME`,
`theft` → `THEFT_CRIME`; there is no separate `MURDER_CRIME`. He goes on to say his own
law, if the lawyer does not have a debt, and completes the processing of dialogues:

| NPC | Remarks on the law after the case's remark |
|---|---|
| `MIL`/`PAL`, `VLK` | `PAL_CITY_CRIME` for a paladin hero without debt to Hagen;  `MIL_CITY_CRIME` for a hero-policeman without debt Andre;  `CITY_CRIME` without debt Andre |
| `BAU`, `SLD` | `FARM_CRIME`, if `LEE_SCHULDEN <= 0` |
| `KDF`, `NOV` | `MONA_CRIME`, if `PARLAN_SCHULDEN <= 0` |
| `OUT`, `BDT` | There's no proper line of the law; there is a line of the case, if there is one |

The old camp members are also using the `OC_CRIME` absent
debt. The 3 layer is already replacing the level source in the condition and program
information on the personal knowledge of the speaker, maintaining SVM and other conditions. This way
it is necessary to leave without giving to the hearer another’s knowledge of the law and without transforming the
news-suspection.

### City gate after the layer 3

 `MIL_310` and `MIL_333` have native `FIRSTWARN` resetting `AIV_PASSGATE` if
`B_GetGreatestPetzCrime >= CRIME_ATTACK` and the current level of release is the same
personal-level gatekeeper. Threshold includes assault, theft and murder,
but not a sheep. If the previously allowed entry and non-match levels again
permit passageway. `MIL_310` he is questioned from the outside beyond 700
`NW_CITY_ENTRANCE_MAIN`, `MIL_333` — further 1000
`NW_CITY_MERCHANT_PATH_29`; failure to speak in 5 seconds is more likely.
The guard must be at his post, `GP_NONE`, without refusing to speak.
The theft is a very important "line: We will not tolerate dirty thieves here.!"; further
warn at the next step on the 50 units inwards and attack at another
step.  `AR_GUARDSTOPSINTRUDER` is on the list of reasons to kill,
so it can't be used as a new reaction just to meet a thief.

Current execution of the gate after layer corrections 4b and the speaking step 1
from 2026-10-21:

| Gateway | How it works now |
|---|---|
| `MIL_310/333_FIRSTWARN` | PETZ projected before the native program without the condition `DIR_CRIME_LAW_CITY` for the entire dialogue. Empty law keeps the usual stoppage; known unpaid crime revokes former `PASSGATE` and bribe exemption |
| `MIL_310_PASSIERSCHEIN` | Native Pass and first entry are available on the initial condition after payment; before the condition and execution is checked `city_entry_blocked()` |
| `MIL_310/333_BRIBE` |  100 Gold natives put `PASSGATE` on both and the speaker's personal level is a current plus 1. A conversational deal with `let_pass: true` start 100, allows for trading before 60 and performed Y. Both tracks closed in known unpaid crime; `absolved` write |
| `MIL_310_ZUMSCHMIED`, `DIA_ADDON_MIL_310_STADTWACHE_CONSTANTINO` | The permission branch of the native node is checked through `story_eval`, the same law applies when executed. Herbs and journals also pass through `accept_quest`: `_bridge` translates `AIV_PASSGATE` and `B_CHECKLOG` into internal effects |
| `MIL_310/333_PERM` |  `ZS_Talk` and `PASSGATE=true` are still in existence; additional checks of the law are valid after the old bribe |
| `MIL_305`, `PAL_205`: `FIRSTWARN`, `PASSAS*`, `PERM` | The program projects the law before the native logic instead of the condition of having a case on the whole dialogue. Under Pure Law `FIRSTWARN` is Once Again Available, a Known Unpaid Crime Closes Permissive Nodes. Conversational `let_pass` eat `305`He's not taking bribes |
| `let_pass{basis: "claim"}` | The guard at the post allows entry after the line and writes the accepted `gate_claim` statement with text, a reference to NPC and game time. Crime closes this path too; the revelation of lies is the following PR |

Full description of the expansion, switch and scenario — ["City gate"](gates.md).

Solutions of the layer 4b maintain non-fatal exile from home and native news,
a the victim's claim shall be directed to the existing `Amends`.
Noncombat hearing does not leave vanilla level `murder`; community-minded
and the guard of a known murderer chooses our rule. Corrected patch
 3 layer retains normal entry after payment and closes bypasses through permitting
dialogue;  1 's conversational step uses the same law check.

## What we already have is a pattern of lies

Everything that crime needs is done for lying. It's a pattern, generalizing it:
- ** NPC saw** — `Sighting` each NPC, in `memory.sqlite3` on the save branches (sightings.py). But there is the place and the look of the hero, not his deeds;
- **catch** — `catch_lie` (the lines "seen" and "from"words,) `ask_witness` → `testimony`;
- **rumor** — `Rumors` (social.py): communication by routine and quests, robbers only among themselves, freshness of 2 day, number of transitions by type. Now there are only lies, broken duty, missed meeting;
- **trust** — `Trust.of` from the facts of the chronicle, without numbers, in the summary of the conversation;
- **attitude** — `Intent.attitude` (hostile…devoted); battle-fight — `B_Attack`;
- **care** — `concerns.py`: NPC he's approaching the hero on the case;
- **consequences**:
  - `LieConsequences` rewrites his victim dialogues with count patches;
  - `Amends` — plot "sweep": fine, denial of services before payment;
  -  `forgive` and `silence` deals – forgiveness and payment for silence;
- **chest** — the owner knows the contents and notices the missing ("someone was rummaging through it"), but without the fact and the suspect;
- **traces** — physics writes debris and noise (v36–v40); `catch_lie` traceable.

What's not:
- file-book;
- witness;
- community and law;
- your reaction to the hero's actions.

## Design

**Case** (`crime`) — factually, really:
- vanilla:
  - `sheep` — slay;
  - `attack` — kick human;
  - `theft` — I took someone else's, cleaned my chest or pocket;
  - `murder` — killed;
- who is affected: person or community;
- what's taken and how much;
- where and when;
- witnesses, who have taken him away. The witness is NPC, who has reached the perception of the engine, that is, who was in its range and saw it.

Entering someone else’s house and nude weapons are the reasons for the reaction of the 4 layer, not the types of crimes.

There are truths in a case without witnesses, but there are no witnesses.

The community is defined strictly by vanilla assistants: `GIL_OUT=12` (Lobart, farmhands, hunters) has `community: null`, no lawyer; there are personal memories, rumors and the opportunity to make amends to the victim.

**Knowledge** — each NPC has its own three degrees:
- **saw** — witness, I'm sure;
- **heard** — rumour, from what so-and-so, on the connections `Rumors`; number of transitions by severity;
- **suspect** — the owner noticed a missing person in a chest or house and remembers who he saw next to him at that time (`Sighting`). Suspicion is not knowledge: NPC asks, hero can lie.

**Law** — the city, farm, monastery and old camp have its own lawyers: the petsmaster and the guard. The gangsters don't have a lawyer. The law knows about the case when the news reached one of the lawyers.
- **The news is coming.** A witness from the community carries it to his law. The delay depends on the severity and distance to the lawyer: for theft – game day, for murder – hours. The witness guard is the law itself.
- **News can be stopped**, until she got there:
  - witness (`silence`);
  - make amends to the victim (`forgive`, return the item);
  - killing a witness is a new matter for your witnesses.
- **Knowledge of the law** — our variable plots by community: the hardest known case and the fine. The terms of vanilla lawyers are rewritten by a graph patch on these variables. No one reads script counters anymore.
- **Fine paid** (`_PAYNOW`) — fact `absolved`. The law of the community forgives, but the victim remembers and trusts less until he forgives himself.

**Community reputation** — what her people know. It's seen by a summary of a conversation from a person in this community:
- "they say you are a man," for those who have heard this NPC;
- "the guard is looking for" a thief, if he knows the law.

The merchants and customers of the community decide on it themselves, the character: refuse, raise the price, watch the thief.

**Reactions on the ground** — what does a witness do at the time of the case. This is the last layer, the most risky: the bridge holds the perception of the hero, the server decides, and with silence for 0,6, the perception goes to scripts, as with threats now. Witness menu:
- shout;
- demand;
- beat the thief and take yours (`AR_THEFT`: fight before falling, not to death);
- call out;
- run away;
- silence;
- overlook. The robber doesn't care about stealing from strangers.

## The example we're checking on

 1 Preservation, Lobart Farm, Head 1:
1. Hero takes the thing at Lobart's house under Hilda.
2. Hilda saw and says to Lobart.
3. Lobart in conversation knows about the theft. Hero unlocks - Hilda saw, lies caught.
4. If you buy Hilda's silence before she tells you, Lobart won't know. If he already knows, you can return the thing and make amends with him.

Lobart and Hilda - `GIL_OUT`: This case has no community and no lawyer. Checking the witness’s personal memory, lies and silence.

The second example is theft without witnesses:
1. Hero clears Lobart's chest when no one is around.
2. Lobart opens the chest, notices the missing person and remembers seeing the hero outside his house during the day.
3. He's asking. A hero can lie, and Lobart will believe it or not.

We check the law separately, on theft from the citizen:

1. The hero takes someone else's property in front of a witness; community.
2. Through the game day, the witness delivers the news to Andre. Andre's native dialogue demands fine.
3. The hero pays Andre – the law forgives, but the victim remembers until he forgives.
4. If you negotiate with the only witness about silence before the transfer, Andre will not know.

## Layers

Each layer has its PR and its e2e on the save 1. Everything is on by default, `--no-crimes` turns off.

**Layer 1. Case and witnesses (bridge and protocol, server).** Maintains the server, the reactions are still in scripts.
- Bridge reports on hero case with id: `hero_deed`.
  - View that is taken: thing and number.
  - Whose is it: owner of the thing, room (`Wld_GetPlayerPortalOwner/Guild`), chest; guild.
  - Who has received the list of NPC in the range of perception.
  - Sources:
    - pick up (`ASSESSTHEFT`);
    - opened up (`ASSESSUSEMOB`);
    - killed or killed a man, killed a sheep.

     `theft` now comes without a thing and a host, and `attack`/`murder` comes with a victim name instead of a host id.
- Pocket theft: `_DOIT` (Success or Failure) on the gold and the hero's belongings before and after `AIV_PLAYERHASPICKEDMYPOCKET`. Failure is a victim witness, success is without witnesses.
-  `crimes.py` Server, `Crimes` Class: Decides whether a case was a crime, according to vanilla rules. The alien is the owner and it is not a hero; your room is not theft. Write `crime{…}` and for each witness `crime_seen{npc, crime}`.
- Communities for assistants to the count `C_NpcBelongsTo*`, lawyers - five petzmasters and the guardian of the community.
-  `crimes`: Branch cases, witnesses, communities.
- Check: Theft from Lobart under Hilda; chest witnessless; punch; sheep-killing. Scripts react as before.

**The 1 layer is made ✅ 2026-10-18** (protocol v42, [protocol.md](protocol.md#hero-affairs-v42)).

- The v42 Bridge transmits the original `hero_deed`, owners and real receivers of perception.
  The item is fixed before the combination with the inventory, the victim's condition - before the reaction to damage.
  `npc_event`, `NpcObserver::intercept`, delivery to scripts and PETZ counters unchanged.
- [crimes.py](../server/src/gothic_ai/crimes.py) writes `crime` and `crime_seen` in the Chronicle Branch;
  `--no-crimes` disables recording, `crimes` console shows cases, witnesses and communities.
  The community and petzmasters are taken from the assistants and nodes of the count.
- Pocket theft is determined by the hero’s complete inventory and the victim’s before/after flags
  choice.  255 options are covered, including `DIA_CASSIA_PICKME_DOIT`.
  The growth of things confirms success even in the old `AR_Theft`; no witnesses of success.
- Opening the chest - the initial action without `crime`; theft is recorded when carrying the item.
  Vanilla does not store a NPC-host: its hero has `AIV_ToughGuy`, someone else does not;
  the community is determined by a real witness. Without data, the community remains unknown.

**In game:** `SCENARIO=crimes`, preservation 1, `LLM=fake` — **27 checks 0 mistake**:

- The thing Lobart threw away in his native way and raised by a hero in the house: `theft`,
  `owner: BAU_950_LOBART`, witnesses, Lobart and Hilda. `GIL_OUT=12` stay out of the community:
  `community: null`, no lawyer. Personal memory of vanilla is preserved.
- Matteo's `NW_CITY_BED_MATTEO` House: Theft Inside, Real Owner - Matteo,
  community - `city`, lawyer - Andre; perception was obtained by `MIL_325_MILIZ` and `VLK_458_RUPERT`.
  The bridge passed and the owner of the room with his data. Classification by room only covered
  modular tests: the game cup had a NPC-owner, separately this branch in e2e was not checked.
- `CHEST_LOBART` without witnesses: `theft`, the real owner — `BAU_950_LOBART`,
  `witnesses: []`. Chest Guild – 8, NPC – 12: community of cause remains `null`.
- No one's apple in the field was a crime. Lobart's hit is recorded as `attack`
   id victim and witnesses;  `sheep`, without a fictional host or community.
-  `C_Beklauen(65, 80)`: with the agility of 100, the hero received 80 gold, no witnesses;
  with the agility of 55, gold did not increase, the witness of the unsuccessful attempt was the victim.
- Save and Download Save **2 from 2** Facts `crime`/`crime_seen`;
  loading a clean branch returned **0  0 evidence, case studies**.

**Checks:**  **121 passed** (69 crimes, 33 protocol, 19 CLI).
 `pytest` on Ryzen — **1416 passed, 4 missed**, 292,55 s `ruff check` server-clean.
After the last changes in the script and documentation, the full run was not repeated.
Game checks are performed on Mac after the 75 ("Ryzen is busy"), with fresh build,
waiting for a free window, individual ports and log catalogs; all models are offline.
`rescue` — **8 checks 0 mistake**; `m5c` — **4 checks, 0 errors**.
In `m5c`, only the test planner is given a different posture than the current one;
workplanner hasn't changed.

**Layer 2. Knowledge, Rumors and Conversation (Server) – done ✅ 2026-10-18.**
- `crime_seen` — witness:
  - line "saw" for `catch_lie`;
  - reply `ask_witness`.
- Rumors of communications cases `Rumors`. New species:
  - `theft`, `attack`, `murder` others;
  - weight-transition;
  - `silence` stops the narrator.
- Suspicion: the owner noticed the missing in the chest → who he saw next to at the time (`Sighting`) → concern to ask the hero (`concerns`). Loss of home and successful pickpocketing - later.
- Summary of conversation: what this NPC knows about the hero's affairs and from whose words. Attitudes and trust change, as if they were caught lying.
-  `forgive` – to forgive the case, `silence` – to keep silent, `repay` – to return the thing or value.
- Model – only conversational, in conversation, without new challenges.
- Check: Lobart knows from Hilda's words; hero lie; A silent plea with a witness stops hearing; chest-suspecting.

Implementation of the layer 2:

-  `Crimes.known(npc)`: `crime_seen` gives "seen," `rumor` or
  `testimony.crime_told` — "heard" with the narrator and the number of transitions, `crime_suspected` —
  "suspect". All beliefs and transactions are read from the current branch of the chronicle. The victim
  without observation, knowledge is not automatically acquired. The report only shows his actions.
- Own business - `Д1…` lines for existing `catch_lie`; witness--individuals
   `С1…` next to the usual location indications. `ask_witness` only
  the real `crime_seen` of the witness the day before the verified words, takes into account the promise to keep silent.
   `heard`, `caught`, memory, trust, and hearing use a common lie path;
  fact is additionally `crime`. Quest persuasion is not created for ordinary words.
- The first story comes from a real witness through `Social` connections, then through the,
  heard. There are no separate challenges to the model for knowledge and transfer. Automatic storytelling
  and explicit transmission on behalf of respect the heaviness, freshness and border of the robbers.

| Type | Witness-by-witness transitions | Freshness after receipt |
| --- | ---: | ---: |
| `theft` | 2 | 2 playday |
| `sheep` | 2 | 2 playday |
| `attack` | 3 | 2 playday |
| `murder` | 4 | 4 playday |

The case remains in memory after the cessation of retellings. Several witnesses - sources of one
hearing. The knowledge gained by `ask_witness` can also be transferred to the.

|  NPC knowledge of unforgivable case | Attitude | Trust in words |
| --- | --- | --- |
| I saw it; or the person who has been exposed to the hearing or testimony | `wary` | Undercut: credit requires proof |
| Knows about the murder of a man in his community | `hostile` | Blown |
| Heard a case against another, killing not his community | No forced shifts | Model takes into account hearing; no formal ban |
| Only suspects | No forced shifts | A hero can lie |
| Forgive the case | It's not getting worse because of this case anymore | This case is no longer undermining trust |

Killing your community takes priority; we do not calm down the already hostile NPC until `wary`.
This is a single initial reaction in `crime_seen`, `rumor` or `testimony` about the case.
 `crime_attitude{npc, crime, attitude}` keeps its use in the branch, including
 NPC was already wary or hostile. Next, the relationship is decided by the conversational model:
subsequent moves, re-information and downloading saves do not cancel it `friendly`.
`prepare`  `GUILD`/`NPCTYPE` and can apply a delayed feud for murder once
of the community, even if it has already been used before `wary`; then it's also considered counted.
The change of attitude is transmitted without a command to the body: perceptions, attacks and PETZ remain in scripts.
Forgiveness does not erase other offenses and separately caught lies. The community of the speaker is specified through
existing `story_eval` (`GUILD`, `NPCTYPE`) without changing the protocol.

- Suspicion appears after `ChestDesk.looked`: missing item is matched to real thing
  `crime` this is the owner and the owner. People in the same place are remembered from the book of places
  ±30 of minutes from theft. `crime_suspected` keep the suspect and the original `Sighting`.
  The hero gives a one-time concern to ask; other suspects are still being recorded.
  No one was seen or the location is unknown - no suspect. The case itself doesn't prove suspicion.
- `CrimeRef`  `crime:<id>` expands existing transactions. The victim can forgive
  famous; the real witness is to promise to keep quiet. `repay` returns the full stolen
  A quantity or agreed positive amount of gold through `hero_gives`, without a second transfer.
  `forgiven`/`silenced` only after successful acceptance and transmission. It's still in the report
  "forgiveness/Pledge"to be silent"; there is no further NPC than the case or the rumor of lying about it.
  The law and the denunciation have not yet been implemented.

 `crime_talk` script uses native silver cup theft at Lobart's home. Others
farmers stand far away; Hilda is free and gets real perception. After the record
`start_activity` he ends her vanilla fight, the hero has a reserve HP. It's a conversation preparation,
not interception. Hilda's meeting with Lobart selected via gate rumors: randomness
first transition removed, checks of knowledge, silence, freshness and transitions preserved.
Between scenes, clean preservation loads. Only the first scene is in live mode,
 `catch_lie` lines and call remain the solution to the model.
To open the chest, Lobart is put on the floor in front of him, and the hero is placed elsewhere in the house:
 `BED_02` bed point is not suitable for starting interactions. Lobart's native action
the player takes out one coin, and `looked` takes this into account separately from the coin stolen by the hero.

Checks 2026-10-18:

- After editing the single ratio: `test_crimes.py` + `test_crime_knowledge.py`  Ryzen —
  **116 passed**, including saving the model solution after the move and load and delayed feud.
  Repeated `crime_talk`, `LLM=fake`, Ryzen — **26 checks 0 mistake**. Ruff pure;
  full pytest and live run after this edit was not repeated.
- New e2e `crime_talk`, `LLM=fake`, preservation 1, Ryzen: **26 checks 0 mistake**.
  Hilda is the only real witness; Lobart recognizes the hearing and catches the denial by her
  testimony. The accepted deal of silence stops the first story. Third scene
  real theft from `CHEST_LOBART` without witnesses, native discovery by owner, missing,
  `crime_suspected` and the care of asking the hero. Preparation is based on positions and expectations;
  mechanics code for the game result was not replaced.
- Total `scripts/ryzen.sh pytest`: **1556 passed, 3 missed**, 309,51 s Prior to him, target
  modules: **213 passed**. The latest community clarifications and resetting cares are checked separately:
  `test_crime_knowledge.py` + `test_concerns.py` — **47 passed** on Mac, 6,11 s
- Existing e2e `witness`, `LLM=fake`, preservation 1, Ryzen: **9 checks 0 mistake**.
  Location lies still caught on evidence, `wary` attitude, trust eroded.
- One live `crime_talk`, `LLM=chatgpt`, 1, Mac after fresh assembly:
  **11 checks 0 mistake**. In Lobart's request - the theft of the cup "from the words: Hilda".
  A: "And Hilda says you took my silver cup. I didn't see it myself,
  but I won't believe a word you say. Where did the cup" go? Model **didn't call `catch_lie`**
  and didn't ask for a certificate; the clue for this was not changed, there was no re-live run for this.
- `ruff check src tests` — purely. The protocol remains **v42**, the engine and PETZ are unchanged;
  law, denunciation and interception of perceptions remain the following layers.

**Layer 3. Commons Law (server, graph patches) - done, 18 October 2026.**

The law only counts cases from the Current Branch Chronicle (`crime_law.py`) owned by the community
law-abiding.  `community: null` and gangsters have no law and community penalty. The law-breaker witness
or the guard reports immediately; another witness **community** - by timer. Hearing or testimony
from the 2 layer, those who reached the lawyer or the guardian of this community, immediately report. Stranger townie
he doesn't report back to the farm. There is no physical path to the lawyer yet.

The Guardian is determined by real `GUILD` and `NPCTYPE`, with the same community assistants as the layer 1:

| Community | The lawmakers | Guard |
| --- | --- | --- |
| township | Andre, Hagen | MIL  PAL, except those belonging to the old camp |
| farm | Lee | SLD;  BAU farmers carry the news with delay |
| monastery | parlan | magician KDF;  NOV novices carry with delay |
| camp | garond | MIL and PAL with camp NPCTYPE 3/4 |
| bandits | no | law |

Lawyers are always considered to be the representatives of their law. Eyewitness metadata is preserved
 `crime_seen` so that the download does not depend on the cache of people in the server. For the old facts and
the server reads two existing fields through the `story_eval`.

The first values of delays are the `REPORT_DELAYS` constant, in game minutes:

| Case | Delay |
| --- | --- |
| stealing, stranger sheep | 1440 minute, day |
| assault | 720 minutes, half a day |
| murder | 120 minutes, 2 hours |

Deadline counts from the game clock of the case. He's been stopped by the death of this witness,
 `silenced` in the case, `forgiven` of the victim and return through `repay` (`forgiven.paid`).
Several witnesses, several ways: one's silence does not close the other. After delivery
knowledge of the law is not abolished retroactively. The arrival is recorded once:
`crime_known{community, crime, how: guard|witness|rumor, via, at}`. Deals and rumors are now preserved
play-clock. For facts without hours, such as death, the first survey
`crime_law_time{event, at}`; reloading does not set them a new time. The poll is one-time
in a second of real time, you wake up in the middle of a day. After loading, deadlines and stops
recover from the facts of the loaded branch.

`crime_law_graph.py`  `DIR_CRIME_LAW_<COMMUNITY>` is added to all conditions **24 real-node**:
10 lawmakers, 13 Guards and `DIA_PARLAN_DONTDISTURB` (city 17, 2 Farm, 3 Monastery, camp 2).
The native condition remains entirely. The castle is open only as long as there are known unpaid
affairs. Before opening, the server records four `PETZCOUNTER_<LOC>_*` scripted:
one known thing is one addition, regardless of the number of things. The bandits have nothing
non-recordable.

One server survey is not enough: scripts can wind up the counter of a new case while the lock is not enough
it's open now. Therefore, before the native program of each 24 condition and before the
`PETZMASTER` the `DIR_CRIME_PETZ_*` counters are assigned only when the lock is open.
The program after them is maintained unchanged. With the lock closed, scripting
counters may grow, but the law's dialogues are closed. A regular validator checks these programs
with a narrow resolution only on the listed nodes of the law in the plot NPC; common
the rules for the director don't change.

Lines, votes, elections, gold transfers and `B_GrantAbsolution` remain native. The real earl
counts: one theft is **50**, usually number of cases × 50, while killing another 500, ceiling 1000.
If the hardest thing is a sheep, the fine is **flatly 100**, not a surcharge 100. `LASTPETZ*` drop off
first open without debt already issued; existing `_PAYLATER` debt and reminder
`PMSCHULDEN` natively.

Successful native `_PAYNOW` records `absolved{community, crimes}` with an accurate payroll list
affairs. In the existing bridge, `dialog_chosen.made` means **server-added dialogue**;
this is `false`, not a sign of success. The server checks the reset of native `SCHULDEN`.
Immediately after the native `B_GrantAbsolution` call, the program closes our lock and resets the system
projection so that the next survey conditions do not restore paid counters. Later
the new business remains a new duty. The memory of the victim from the 2 layer is not erased.

Other Native Traits:

- `DIA_PARLAN_WELCOME` → `B_GrantAbsolution(LOC_ALL=6)`  `absolved` of all communities
  on existing cases, including those still pending. The old case does not come back after this.
- `B_THORBEN_DELETEPETZCRIMEGRITTA`, three choices `DIA_THORBEN_GRITTAHATTEGOLD_*`, ** left
  vanilla **: removes Gritta's plot charge without id overseen case. You can't do it arbitrarily
  to write off the actual theft of another victim for him; our unpaid cases are retained.
- `DIA_HILDA_PFANNETOOLATE` → `B_MemorizePlayerCrime` **vanilla**: script-penalty
  for an expired quest about a pan, not an engine-received theft. Native quest effects
  carry out; the law is not a witness and the witness is not a witness. The meter won't open
  castle. In `--no-crimes`, both assistants define the vanilla law again.

 `DIA_AMBIENT_NEWS` replaces only the `B_GetPlayerCrime(self)` source in the condition and program:
home crime branch gets the hardest case **this NPC** has seen or heard
via `Crimes.known`; suspicions do not become news. Other branches and native SVM voices
preserved. The usual steps are followed by `set DIR_NEWS_CRIME = 0` for each program
 NPC `if HLP_GETINSTANCEID(SELF) == sym NPC` is a recorder of his level; home-program
read `DIR_NEWS_CRIME`. The same entry is conditional if it reads a crime.
Resetting at the beginning of each call does not allow the knowledge of the previous speaker to pass to the next one.
The expression `cases` engine within the programs does not accept; search expression not used.
With new lead and boot, the server reassembles the introduction from the knowledge of the loaded branch.

`crimes` the truth and the law, then the law-known cases, the unpaid debt,
the paths to play with the deadline, the news stopped and the reasons. Patches of the law - only current
static projections: they are not written in the log of the patches of the branch. With `--no-crimes` service law
no locks, no replacement programs, no counter records. Engine and protocol v42
unchanged; perceptions and bodily reactions remain a layer 4.

Layer checks 3:

- `crime_law`, `LLM=fake`,  1, Ryzen — **18 checks 0 mistake**, 44.
  Matteo is the only witness to the theft; and then immediately after that, the theft counter is home 1,
   0 and `PETZMASTER` Castle are missing. Through the game day comes `crime_known`,
  andre has a native dialogue with a fine 50. `_PAYNOW` reduce **100 → 50**,
   `absolved`, closes the lock and leaves Matteo's knowledge behind. After loading a clean branch
  the second theft and the accepted transaction `silence` do not allow to conduct even after the deadline.
  The engine accepted all 24 lock and 37 replacement programs without deviations; before loading —
  208 program executions, 0 errors, 0 discrepancies between conditions and the graph being checked.
- `vlie`, `LLM=fake`,  1, Ryzen — **14 checks 0 mistake**, 28.
  Lobart learns about lies, loses trust, rewritten native dialogues remove discounts,
  repeated performance does not pay a second time, after it the discount is returned.
  Preparation uses existing Yora on Lobart's waypoint: Finding a place to
  spawn-the duplicate near the farm wall failed to pass visibility checks.
- Full `scripts/ryzen.sh pytest`, once before PR — **1691 passed, 3 missed**,
  319,75 s Three passes – checks of the original ZenGin saves, which are not on the Ryzen.
   **64 new-test**: 44 Law, 10 Patches (with real graph export included),
  10 server synchronization. Guards checked, deadlines, hearing, four reasons for stopping,
  `community: null`, counters before locking, payment and `LOC_ALL`, download before and after,
  lack of transference of knowledge between speakers and inaccessible witness to another world.
- Ruff all modified Python files are clean. The Living Model and Total Regression e2e
  never-start.

**The 4 layer. Witness reaction to place - done 2026-10-19 (bridge v44 and server rules).**

The bridge holds `ASSESSTHEFT`, `ASSESSOTHERSDAMAGE` from the hero and the `ASSESSMURDER`
A man or a foreign sheep is only in the possession of a living free man, outside of conversation and combat,
without `owner`. `ASSESSDAMAGE` left to scripts for self-defense. `DRAWWEAPON` and
`ASSESSTHREAT` they are also left behind: warnings, distance and escalation are already linked
with script self-defense, and the tested rules of the 4 layer describe exactly the deeds performed.
Entrance to the room and pickpocketing are not held back.

`HeroDeed` get id before receiving perceptions. Witness added before interception,
once; late `releaseHeld` does not add it again and restores it `ITEM`
held-back. `perception_held.deed` and the subsequent `hero_deed.id` match.
The server waits for the fact and takes action no longer than 0,5;  0,1 left on the
delivery of the verdict to the native 0,6 timeout. Clear negative result
 `Crimes` immediately gives `scripts` with a cause of `noncrime`, even if
`hero_deed` came after the hold. Duplicate of the already recorded case and absence
save branches are not considered a negative result; still-unknown
wait beforehand. Cache of negative results is reset when changing the game session.
No business, role, free body or
confirmation of action - one verdict `scripts`. Confident silence — `server`
non-corporeal;  `seen` knowledge is retained for the layer 5.

Roles: Owner of a thing, room or chest; court-guard; same
community; stranger. Bandits don't protect a foreign community. Business without community. (- Lobart,
`GIL_OUT`) the same guild and the same house according to the real schedule of sleep
`ZS_GOTOBED`/`ZS_SLEEP`: famous home `kind:house` from `PlaceBook` or native
room `story_people.home_room`. Both Lobart beds have a portal sector empty;
the existing map refers them to the same house `FARM1_INHOUSE`. New insights on
no prefixes. Unknown house leaves the role of uncertain — `scripts`.
No character card — `courage=honesty=3`.

The real Lobart `courage=2`: Without guards nearby, he demands the item back.
The script first checks this card, then temporarily puts only in his own
copies of `courage=3` to check host combat. The production card does not change.

The first table is the constants in `crime_react.py`; coward — `courage≤2`:

| Case | Master | Guard | Yours | Alien |
|---|---|---|---|---|
| Theft | `courage≥3`: screaming and fighting before falling; call of the nearest guard or demand to return | Fight before the fall | `honesty≥4`: caller; `honesty≤2`: silently; shout | Don't interfere |
| Attacking another | Victim defends himself with scripts | Fight before the fall | `courage≥4`: victim-assistance; or else scream, coward runs | Looking |
| Murder | — | Vanilla death fight with killer | `courage≥4`: fight; squirming | Coward runs, the rest of us are silent |
| Alien sheep | Fight before the fall | vanilla `AR_SHEEPKILLER` | Screaming | Don't interfere |

Call heard within 2500 cm radius from witness: community guards receive `heard`
the general path `CrimeLaw` immediately writes from the caller `crime_known how=called`.
The nearest free guard begins the battle before the fall. The guards are not getting the information
other communities or outside of the screaming.

 SVM relatives tested for `GOTHIC.DAT` and `OU.BIN`: `DIRTYTHIEF` – Theft/Indignation,
`HANDSOFF` — warning of the owner when requesting to return,
`GUARDS` —  `HELP` – Assault, Murder and Screaming for a Stranger Sheep.
They're not fighting `say_svm`;  `fight`/`flee` is a cry that is transmitted to `args.svm`
mechanism #189 after immediately starting the state to clean the old queue
I didn't erase the line. The voice and voice of NPC are always used, without the TTS or the spoken model.
 SVM doesn't have a literal "take back" line: `HANDSOFF` is a native requirement to remove your hands;
the new dialogue on returns is 4b. Reasons for combat — `AR_THEFT`,
`AR_GUARDSTOPSFIGHT` with the help of the victim, `AR_GUARDCALLEDTOTHIEF` when calling for a thief,
`AR_SHEEPKILLER` and `AR_HUMANMURDEREDHUMAN`. Bridge puts combat AIV as `B_Attack` but does not cause
`B_MemorizePlayerCrime`, not to write a crime a second time.

Vanilla checks clarify previous return plan: `ZS_RansackBody_End` takes away
gold and individual quest items, an arbitrary cup does not return. Therefore
after our fight for theft, the server separately confirms `ZS_UNCONSCIOUS` live
hero and returns to the owner taken in this case, only from cash inventory.
Each participating fighter is tracked separately; general right of return is taken
before sending the transfer, so several winners will not take the extra copy.
Loading the world cancels waiting. Things don't come back together.

 `crimes` displays `crime_reaction` in each case: witness, role,
selected reaction, hold, verdict and cause fallback; holding off
visible.

Vanilla memory up to 4b:

- `crime_memory.py` it only projects `seen`/`heard` on the hero `Crimes.known`.
  Suspicions, personal `silence`/`forgive`, paid `absolved` and dead NPC
  excluded. The hardest thing left is taken, and the next day is equal.
-  `crime_memory` Effect Writes `AIV_NPCSAWPLAYERCOMMIT` (Index 1),
  `AIV_NPCSAWPLAYERCOMMITDAY` (2; name without emphasis before DAY),
  `AIV_CRIMEABSOLUTIONLEVEL` (46). The last one is current
  `B_GetCurrentAbsolutionLevel`, so that the new case does not disappear after payment.
- A direct reader of these three fields — `B_GetPlayerCrime`. It's the projection that's read through it
  `B_AssessPlayer`, `B_AssessTalk`, `C_WantToAttackRoomIntruder`,
  `C_NpcHasAmbientNews`, `DIA_AMBIENT_NEWS_CONDITION/INFO`,
  `B_MemorizePlayerCrime`, `B_DeletePetzCrime`. For patchy layer news 3
  same projection. There are no readers who are deliberately left without memory.
- Vanilla forgets the sheep and the attack, if the day of the case is less than the current day minus 2;
  theft and murder are indefinite. These deadlines have been maintained.
- When a known theft `B_AssessPlayer`/`B_AssessTalk` does not start the fight for the cause;
  killing him could start him. But `C_WantToAttackRoomIntruder` counts anything
  famous guilt base for vanilla `ZS_ClearRoom`: a hero in someone else's house
  you may get a warning, then fight for refusing to leave. It's separate
  perception of the room and saved reaction when meeting before 4b, not late
  delivery.
- Second direct reader of 1 — `SPELL_LOGIC_CHARM` (Ignaz test `CHARM_TEST`).
  He reads the projection and can clean it locally. No fixed values are written
  repeat, so the effect is maintained until the projection or loading changes. The spell
  it does not erase objective facts and our knowledge; postloading
  projected again. Writers `B_MemorizePlayerCrime` and `ZS_Dead` remain vanilla;
   PETZ records are not the source of the law layer 3.

**Layer 4b. Reaction at the meeting - done 2026-10-19 (server and bridge v46).**

The solution source is active knowledge of the branch: `Crimes.known`, only `seen`/`heard`
no `forgiven`, `silenced`, or the Dead. The guards are adding to it
`crime_known` its law without the appropriate `absolved`. Personal silence or
forgiveness turns off the response of a specific NPC; knowledge of the law is not erased.
Suspect remains in the conversational layer 2.

| Case and role | Characteristics | At the meeting |
|---|---|---|
| Theft/assault knowing the victim | `courage >= 3` | Approaches `initiative.ImportantApproach` to an important `Amends`, requires refund; pay-off `forgiven{paid}` |
| Same thing | `courage < 3` | It doesn't fit; cold attitude and distrust in the conversation layer 2 |
| Theft, owner or household member in their home | Anybody | Private portal: native `ZS_ClearRoom`. Public Portal of Your Home: Keeping `ASSESSENTERROOM`, Native `GETOUTOFHERE`, 5 with Going, Then Non-Lethal `AR_CLEARROOM` |
| Theft/assault, guard | Anybody | The meeting itself does not give a fight; fine lawman 3 |
| Murder, the guardian of his community, the law knows | Anybody |  `AR_HUMANMURDEREDHUMAN` combat, without requiring a personal certificate |
| Murder, knowing from the community of the murdered | `courage >= 4` | Same fight |
| Murder, the rest of the people who know | `courage <= 2` | Native flight |
| Murder, the rest of the people who know | `courage > 2` | Refusing to speak and turning the hero, without attack |
| Sheep, passerby; mystery; suspicion | Anybody | Without a new battle response; past news/conversation |

Thresholds - `3` for claim of victim, `4` for community assistance,
`2` cowardly. Removal survey – once per second and waking up on the fact.
`player_near` comes at the entrance to 500 cm, after exiting 700 cm;
the bridge limits repetition to one event per 30 seconds. New model of reaction
 `Amends` is just writing a conversation about a decision already made.
His `none` doesn't override the rule: the checked backup conversation goes through the same thing
builder, validator, important dialogue and payment.

All murders in actual vanilla memory are limited to the level of the `theft=3`,
 `C_WantToAttackMurder` does not start a fight, regardless of character.
Death Fight Launches the Rule of Meeting; background knowledge and news
retain `murder=4`. The Guardian reads the law directly: it covers and
the gatekeepers that vanilla excludes from its response to the murder.
When approaching `Amends`, the combat projection is suspended as soon as the NPC
within the native `PERC_DIST_DIALOG` or walking ended: when non-zero
 `B_AssessPlayer` does not start important dialogues. The range is read from the script,
 `AI_GotoNpc` 's short range doesn't delay conversation. Expectation of perception —
12 s; started native `TALK` is given to 60 with finish lines. After the conversation,
interruption or cancellation of the approach, the projection is recalculated from current knowledge.

`silence`, `forgive`, `forgiven{paid}` and death removes the corresponding reaction
same-survey; `absolved` drop off. Ours already sent
approaches, failures, and fights are canceled to check that the body is not engaged in another activity.
Personal damage is not compensated from payment to the lawyer. Download cleans up
old World activities and builds meetings on the chronicle of a loaded branch.
 `crimes` Console Outputs `crime_meet`: NPC, Business, Knowledge Source, Event, and Reaction.

Bridge v46 extending `threat_control.deeds` on `ASSESSENTERROOM`:
`perception_held{kind:enter_room}` fresh-faced. Free, knowledgeable householder
the brothel warns the native SVM and gives 5 seconds after the line is finished to leave; for this verdict
`server` legal without body capture. Repeated perceptions do not repeat the warning.
Survey checks real shared room and roof, not just distance to NPC.
Term begins with `npc_idle done` warning; mistake or substitution
play-off. Before escalation, the common room and distance are checked again.
Unknown house, suspicion, unaware or occupied NPC return perception of vanilla;
the private portal keeps the correct `ZS_ClearRoom`. Care, deal, death and download
cancel our wait/fight. The planner gets the context of the input and the solution of the model
in the case of the crimes involved, it does not cause. The refusal of the hearing about the murder is effective
also in a voice and text conversation through `TalkDesk.refuses`.

Gate fixed inside 3 layer law patch: mixed `FIRSTWARN` more
not completely closed under an empty law; his own criminal branches read
ours PETZ. Famous unpaid `attack` to `murder` case recalls old
pass and closes the bribe, pass and plot alternatives. Native pay
lifts the ban right inside `B_GrantAbsolution`. Votes, a routine bribe
for non-criminals and other gate conditions are retained.

**2026-10-19 — check-up 4b and stop on the way to Amends.**

- Assemblies v46 passed Mac (`scripts/build-engine.sh`) and Ryzen via `gq`.
  On Ryzen, the incremental build of two modified files took 18 s, 4 stream, 8 GB.
- After corrections: `test_crime_meet.py` — **103 passed**, `test_amends.py` —
  **31 passed**; ruff  `server/src` and `server/tests` are pure.
  Checked cancellation warning, 5 seconds after its completion, present
  common room before the fight and no record of old callbacks Amends new-line.
- Final full `pytest` on Ryzen — **2101 passed, 3 skipped**, **377,18 with**.
- Regression on Ryzen: `crime_react` **41/41**, `crimes` **28/28**,
  `crime_law` **18/18**, `crime_talk` **30/30**, `trace_crime` **19/19**;
  everything **136/136**. `crime_director` not checked: the first application was returned 75,
  replay after 247 with waiting received a window, but the game was `Killed` via 12 with a scoring
  pre-script. Reason for journals not established; there were no new launches.
- `crime_meet`, saving 1, `LLM=fake`, Mac after the 75 code from Ryzen:
  **26/27**, stop `victim_initiative`. The house passed completely:
  `GETOUTOFHERE` → 5  `AR_CLEARROOM`: Hero Unconscious, Alive, **1 HP**.
  The training uses `prepare_theft_witness` and `WitnessReaction`;
  perceptions included. Before the scene, the hero is transferred to the farm; before-test
  the native `turn_to` is completed, then the hero comes out and enters again.
- Short live run of the 2 scene on Mac, `LLM=chatgpt`: **13/14**.
  The model created an important requirement for **50 gold**, but the 120 did not appear
  `initiative`. Script repetition for 30 C also did not complete the approach:
  `go_to_npc` received, distance **228 cm**, `body:walk`, `npc_idle` missing.
  These are two failures of the mechanics themselves; further corrections and new runs are stopped.
- Murder and guard without personal evidence, `absolved`, and gates
  `MIL_310`/`MIL_333` checked modularly according to the rules, this graph and C++-reader
  programme. The murder and gate scenes were not played.

**2026-10-19 — follow-up `victim_initiative`,reception 4b.**

- Lobart's temporary queue tracing revealed: `AI_GotoNpc` received and extracted
  the goal is the hero, the front is the front `AI_TurnToNpc`. Repeated `AI_GotoPoint`
  no;  `ZS_STAND_WP` cycle does not overwrite. About a distance **230 cm**
  native movement registers collision with the relief (`land=1`, `vob=0`,
  `other=-1`), but waiting for range **170 cm**. So `npc_idle` doesn't come.
  The same waypoint name on the cards does not mean the same physical position:
  the assistant of the meeting puts the hero 490 cm from NPC.
- In the usual `initiative` another production: the hero on 900–1500 cm ahead;
  the approach is checked by distance, and the non-zero projection of the crime is not
  locks up important dialogue.  `ImportantApproach` only corrected: projection removed
   `PERC_DIST_DIALOG` or at the end of walking – what was the first. Native `TALK` can
  begin first-step. Interrupted conversation immediately returns projection.
  Normal `InitiativeDesk`, routines and motion mechanics did not change.
  Temporary tracing removed; clean assembly of `scripts/build-engine.sh` passed.
- Targeted `test_initiative.py`, `test_crime_meet.py`, `test_crime_memory.py` —
  **163 passed  10,59 with**. After adding borderline cases and cancelling the conversation
  final `test_initiative.py` — **38 passed  7,81 with**; ruff modified files are clean.
  Checked the boundary of the native range without `npc_idle`, the hero is already near, preservation
  projection taken during the lines and its return when canceled before the request.
   pytest has not been re-started: previous results — **2101 passed, 3 skipped**.
- `crime_meet`, preservation 1, `LLM=fake`, Ryzen — **37/37  88 with**.
  The house again passed the warning and non-lethal fight. In the second scene, Lobart
  he went about **207 cm**, started an important conversation, got a 1 gold;
  recorded `forgiven{paid}`, the next meeting without reaction.
- Then short live `crime_meet`, `LLM=chatgpt`, Mac, your port 47983,
  fresh-up — **24/24  58 with**. Lobart's demand:
  "I saw you take a silver cup in my house. I thought I wouldn't notice?
  Fifty gold. And until you pay, you don't have to ask about work.
  Thieves, I'm not an employer». The conversation started after the adoption `go_to_npc`,
  shiftingly;  **50 gold** 's payment recorded `forgiven{paid}`,
  next `player_near` didn't react.
- `crime_director` launched on Ryzen and came to the script: first **21/22  101 with**,
   `witness_initiative` timeout at Hilda. Diagnostic repetition on the same code and
  the same coordinates – **35/35  85 with**, paid silence and Amends – were passed.
  There's no record in Hilda's logbook of stuckness; the reason for the first timeout is not established.
  The script code and mechanics of the usual initiative did not change. The remaining five regressions
  already passed higher (**136/136**); there were no new launches of full regression.

**2026-10-19 — instability of `crime_director`: Comparison with `main`.**

On Ryzen performed five runs without behavioral edits: branch `7ffa3a58`
clean `origin/main` `69e7e8cf` without 4b. Everywhere `LLM=fake`, `TTS=fake`,
preservation 1 (SHA-256 `c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f`).
Time is lower – e2e time without waiting for queue and preparation.

| Running | Branch 4b | `main` without 4b |
|---|---|---|
| 01 | 35/35, 85 s | 35/35, 84 s |
| 02 | 35/35, 90 s | 35/35, 84 s |
| 03 | 21/22, 105 s: `witness_initiative` | 35/35, 85 s |
| 04 | 21/22, 101 s: `witness_initiative` | 35/35, 87 s |
| 05 | 35/35, 85 s | 21/22, 100 s: `witness_initiative` |

Totally **2 fall from 5 on the branch, 1 from 5 on the `main`**. In all three falls
one test: `witness_initiative failed ([])`, the reason for the usual initiative —
`missed: timeout, 7 м` at Hilda's. Failure exists without 4b; sample
does not establish frequency equality. `OPENGOTHIC_STUCK_LOG` was only on
for `branch-01..03` and `main-01..02`; there is a fall with him and without him.

The server and game logs of each launch are saved separately, outside the deleted ones
runner: `/home/kaifaty/gothic-ai/crime-meet-stability-logs/branch-01..05/`
and `/home/kaifaty/gothic-ai/crime-meet-stability-logs/main-01..05/`.
In each folder – `server.log`, `game.log`, launcher, settings, hash source
result. Local copies - `.ryzen/director-stability/` of this worktree.

Passive diagnosis repeated the same timeout. After the adoption `go_to_npc`
the server did not send Hilda any other actions or clear the queue; all 22 events
preserved. The native goal remained a hero, `ZS_STAND_WP` did not replace it:
 `AI_TurnToNpc` is the only one ahead, expectations have expired. Hilda's frozen in
`(14197.821, 1710.995, -15829.413)`,  **733 cm** from the hero at the threshold **170 cm**.
Projection – common theft of `3`, `Npc_RefuseTalk=0`, `TalkDesk` failure turned off;
server-interrupt 4b there is no such thing as a re-reproduction.

The stage was fragile, with `PATH_01` and `ENTRANCE_03` connecting through the
`OUT_01`,  `AI_GotoNpc` is straight and does not build a route waynet.
In addition, the old check read the outdated **556 cm** distance from the roster
roughly **958 cm**. Specific physical contact during a stop
 `onMoveFailed` tracing has not been registered; type of obstacle not identified,
motion physics hasn't changed.

 `crime_director` Fixed: Hero on neighboring `PATH_02`, presence of direct
rib-tested; the scene is waiting for the native `start_activity: arrived` and `turn_to: done`,
 `ZS_STAND_WP`/`stand` checks fresh `npc_view`, distance 500–1500 cm and difference
height to 200 cm - fresh snapshot. The usual initiative and 4b not changed.
All time tracks from `movealgo.cpp`, `npc.cpp` and script removed.

Additional diagnostic launches before fix: server record of events —
**35/35  85 with**, later **21/22  101 with**; native-tracing —
**21/22  105 with**, later **35/35  87 with**. Both falls are just again
`witness_initiative` / `missed: timeout, 7 м`. Their journals are preserved in
`diagnostic-branch-01..02` locally (`diag01..02` on Ryzen) and
`native-diagnostic-01..02` locally (`native-diag01..02` on Ryzen).
Another launch was `Killed` before the script (**11 with**), the next one was canceled
interrupting the session (**code 143**, prior to the initiative scene); it's not the results
mechanical-check. Save separately as `native-diag03..04`.

Acceptance after correction, Ryzen, same save 1, `LLM=fake`, `TTS=fake`:
`crime_director` **5/5 consecutive 175/175 checks**,  **35/35** per
**80, 83, 78, 79 and 79 with**. In all five, Hilda's approach, proposal, completed
paid silence, payment and withdrawal of knowledge; `skipped`/`missed` no.
In the first fresh shot, the distance **753 cm**; `arrived`, `turn_to: done`,
`ZS_STAND_WP`/`stand` and the straight edge confirmed before the launch of the initiative.

All five launches used a single script source
(SHA-256 `adde244e4b0b2af514f3fed260c161034639c8b235464df2f568efb52a542d25`)
clean-engine **`74cf597f1c85`**. Surrounded by real-world gameplay
no `OPENGOTHIC_CRIME_MEET_TRACE`/`OPENGOTHIC_STUCK_LOG`, no game magazines
time-track. Journals in the same absolute catalog Ryzen,
`final-01..05/`; locally — `.ryzen/director-stability/final-01..05/`.
 `final-01-infra-startup` (`Killed` per **10 with**, prior to inspection)
 `final-04-infra-cancelled` (**143**, prior to session interruption).
They do not replace the results of the five completed scenarios.

Then the full `crime_meet` — **37/37  86 with**, without a scene limiter:
home Warning → `AR_CLEARROOM` → Non-fatal Fall, Approach
related: `forgiven{paid}` → Next meeting without reaction.
Journals kept close by, `final-crime-meet/`.

Ruff  `server/src` and `server/tests` are pure. Complete pytest did not repeat itself:
this edit only affects the scene; line-up — **2101 passed,
3 skipped**.

**Layer 5. Director and Crime (Server, Model) – Made ✅ 2026-10-18.**
- `crime`  `deed` is a id case. Murder doesn't give a second reason through `died`:
  death waits for one sample to receive the following case report.
- Showrunner sees the truth, the knowledge of the victim and witnesses through `Crimes.known`,
  and the existing state of the law: the message on the way, known, paid.
  People only know their own. The line has `crime` and the customer knows about the case
  he was injured by theft and may be missing. The rest reject the canon.
- The victim may ask to return the item or find the thief, not knowing that the thief is a hero.
  The builder gets the context of the case; this is the thing that can be used for the purpose of
  lineage `ITEMS`. The hero can bring his prey: it ends
  commission, but does not forgive the crime. Lies remain possible.
- The witness who saw the case is not injured and is not a guard, is given care:
  tell, keep silent or offer paid `silence`. Approaching the hero chooses
  model by character, once-on-case and witness. After the transaction of silence or
  delivery to the victim or the law cares. No separate line is needed.
- The Common `Amends` Way Works for Lies and Actions. Victim of theft or assault
  the culprit must know (`seen`/`heard`, not the culprit `suspects`). He's getting an important dialogue
  pay; limit - the value of the taken, not higher than 100 gold, or the severity of the case
  (no available price: up to 50 per theft, up to 100 per assault). Payment records
  `forgiven{crime, paid}`. Limit - no more than two stories per case.
- Included by default; `--no-crimes` does not create reasons, worries and new stories
  crime-fighting. Preserved instructions and stories can be completed;
  their payment keeps the case tied. Director's budgets and community law unchanged.
- `none` cause-of-the-moment. We do not impose a line on every case.

Layer checks 5:

- `SCENARIO=crime_director`, `LLM=fake`, preservation 1, Ryzen — **31 check, 0 errors**.
  Hero takes `CHEST_LOBART` cheese without witnesses; Lobart opened the chest and noticed
  I lost, got a line with `crime`, took the same cheese, the errand ended without a query
  `forgiven`. Scene Two: Hilda came up with care herself, deal `silence` for 25
  I took it off gold. Three: Lobart heard from Hilda, got `Amends`, accepted
  1 gold, recorded `forgiven{crime, paid: true}`.
  First run: **19  1 error** approach preparation - arbitrary point
  field-time-out. Replaced with open path points with position check;
  the speed and mechanics of the movement did not change.
- Script `showrunner` on Ryzen — **16 checks 0 mistake**;
  `occasions` — **6 checks 0 mistake**, including one count of murder.
- One live `SCENARIO=crime_director`, `LLM=chatgpt`, Mac, fresh build —
  **9 checks 0 mistake**. Lobart Cup theft at Hilda gave a real reason
  showrunner. The usual tip and budgets are saved; result — `line_none`.
  Reason: The only "customer available is a witness to the theft. Hilda can
  ask for an explanation or decide whether to speak to Lobart in a normal conversation;
  you don't need a separate line for that. Lobart doesn't know about the missing person yet
  candidates are absent».
- Target `test_concerns.py` and `test_crime_knowledge.py` on Ryzen — **63 passed**.
  Previous Failure of paid `silence` was a mistake in preparing the test: the name of gold
  not enough, you need `fake.symbols[ITMI_GOLD] = "item"`. Catalogue and gold reserve
  pre-submission; the working code hasn't changed.
- Complete `scripts/ryzen.sh pytest`once before completion PR — **1735 passed,
  3 omitted **, 316,70 s Passes – checks of the original ZenGin saves that do not exist
  on Ryzen. Ruff servers and tests - pure. Successful e2e and live run were not repeated;
   e2e regression has not been fully triggered.

## Not coming in

- The case for the community and the reward hunter who is looking for a hero, later.
-  NPC Harming Each Other, Collusion, Deception NPC in Trades - Third Wave, [npc-wave3.md](npc-wave3.md).
- Glory to good deeds: rumors of help and exploits. Same mechanism; whenever necessary.
- Prison, arrest with a lead, head rewards from scripts.
- Editing the pickpocket itself: the throw of agility remains vanilla.

## Open questions

- **Delay in driving.** A day to steal, a hour to kill, the first estimate. Check in the game.
- **Forgetting by spell.** `Charm` it cleans vanilla projection locally, but not our knowledge. Keeping this solution in `Crimes.known` is a separate task.

# NPC tools for a living world

Status: Deals, perceptions, cards, general conversation, guide, meetings, errands and chests work; development [plan](#plan-and-log).

## How it works now

Model receives the terms of the transaction, prices, information about trust and crimes, orders and results of quest instruments in English. The deal window and player notifications use the language of the game. The server generates both versions from the same conditions, saving ID, quantity and term. For items in the context of the transaction, the English name for ID is used, if it is in the reference book. Names from the installation and quotes are saved.

The model receives English instructions for appraising, proposing and withdrawing deals, including the guide and meeting hints. A cover story supplied in `cover.vouch` is speech and uses the game language.

For the internal context of the conversation, the server takes English descriptions from `characters.json`, `lore.json` and `places.json`. For example, Cavalorn gets the same fact about the bandits’ cave in both the Russian and Polish séances. In the old sets of the world, a fact can only have source text. In this case, it remains available NPC. Original quotes and lines of the player keep their language.

The spoken language is defined by the game session (`game.language` / `GAME_LANG`, otherwise the language of the established edition). Ordinary conversation, quick response, gossip, and generated quest dialogues get this requirement before the model is called. Text of the answer is sent to subtitles and speech synthesis. The basic setting unit describes in English the time, inventory, intention and current body response. Item and Character Names are taken from the Game. Perception and memory describe what they see in English. Time, place and source separate personal observation from witness testimony. Names, hero words and evidence identifiers are saved when the model is transferred. Transfer of other service templates to English is tracked in [#2076](https://github.com/kaifaty/GothicAI/issues/2076).

- [npc_tools.py](../server/src/gothic_ai/npc_tools.py) gives models of intention, transfer and selection of things; [executor.py](../server/src/gothic_ai/executor.py) checks intent and transmission.
- Items in the "On the Ground" line and `take_item` check are taken from a single shot of the course view. When moving from a brief setting to a full dynamic list of tools is updated with a new image; clearly defined list is retained. A new review or its expiration date during the model response does not change the list of items. Selection in the world is performed after a line and may not succeed if the object has already disappeared; radiations didn't change.
- NPC offers a deal taking into account the game prices and can evaluate the things of the hero through `appraise_deal`. The hero accepts the `Y` key conditions or rejects the keys `N`. Debts, forgiveness, reimbursement of thefts, silence and cover fees (`--no-cover` or are available `--no-crimes`). Instructions, experience and training lead [contracts.py](../server/src/gothic_ai/contracts.py). [Deals](#deals)
- [purse.py](../server/src/gothic_ai/purse.py)  `propose_deal` keeps `purse` limits from `gamedata/stash.json`: Xardas gives money only on request in the current meeting, up to 50 free per branch and up to 200 unpaid debt; rewards of orders are unlimited, deleting NPC records removes limits.
- Only a bandit can include in `propose_deal` condition `truce{hours}` on 1–24 game-hour. Gold or the hero's belongings for this condition. For `truce`, the playing time must be known before the exchange. After `Y`, the exchange is executed, the fact of the truce is written in the chronicle, the ultimatum is removed; the gangs’ attacks started and delayed cease immediately, without waiting for the end of the line. The agreement protects against attack by this NPC and its gangs (thugs in conversation or in the same place in a transaction); timeline. New weapons head, hit, steal or kill their own break the agreement; the previous claims are not cancelled. The reason for the break is valid only until the last agreement is made; new truce closes old gap. [parley.py](../server/src/gothic_ai/parley.py) it also gives bandits `ultimatum{demand, seconds}` (10–60 s QQ). `--no-parley` turns off these conditions and returns the previous fight at the model's intention.
-  `secret: client_name|client_place` 's `propose_deal` condition sells a notorious bandit a secret about the hero hunt: Dexter's name or the location of his lair. Minimum gold payment – 10 for `BDT_1013`, 150 for Brago; lower price code rejects prior to exchange. After the transaction is accepted, NPC discloses through the `tell_secret{secret}`. Without payment, the instrument requires a hero’s victory followed by `calm` or a vanilla `BDT13_FRIEND` friendship `1013`; A simple request or threat is not a lever. The fact of disclosure, vanilla consequences and individual hearing creates [bounty.py](../server/src/gothic_ai/bounty.py), re-calling them does not duplicate. Detailed — [knowledge](npc-agent.md#how-it-works-now).
- [witnesses.py](../server/src/gothic_ai/witnesses.py) he uses cover for a deal and fear: the words of an alibi do not serve as evidence, and another source of truth reveals the lying witness. `ask_witness{about}`  NPC: A true testimony counts the code. In the hint to the witness there is no "without armor" if the hero was without armor all the time: otherwise the model says it out loud; the witness's armour is called. The error of one long-term question does not delay the rest; after three unsuccessful attempts, the question is removed with an entry in the log and `inquiry_lapsed`.  `None` 's answer without changing the branch also removes the question. `blame{who, crime}` it lets the victim decide who to blame; the truth of the code is checked by returning the thing ([third-wave](npc-wave3.md#how-it-works-now)). The questioner hears the witness’ answer in his course `witness`: he waits until the turn started, and the first step requires a call (`event_turn(act=True)`, `tool_choice="required"`) — `catch_lie` or `set_intent`, so that "liar" without catching does not remain. If the hero in his phrase calls a friend from the list ("ask Vatras"), the situation says this and reminds that he asks only a call `ask_witness`.
- [perception.py](../server/src/gothic_ai/perception.py) gives both models visible NPC, familiar names and `look`; [characters.py](../server/src/gothic_ai/characters.py) — character cards for words and decisions. When you load a save, the `npc_views` timer is reset; the rollback of the game clock does not delay the following messages.
- [group.py](../server/src/gothic_ai/group.py) conducts a general conversation: neighbors hear lines, speak in turn, can call each other. The Occultated responds in `answer` (only `set_intent`); it is not received by the one who is waiting for the answer of the witness, the questioning of the witness ( `testimony` move) and the witness who is called `ask_witness`: he speaks only on his own prompt of the testimony. [interject.py](../server/src/gothic_ai/interject.py) intervention through a rapid model; when the witness is asked, she does not ask.
- [guide.py](../server/src/gothic_ai/guide.py)  [meetings.py](../server/src/gothic_ai/meetings.py) makes appointments through a deal; [errands.py](../server/src/gothic_ai/errands.py) executes the instructions "to tell" and "take": near the body, far away the final fact.
- [chests.py](../server/src/gothic_ai/chests.py): NPC he goes to his chest and remembers the contents; discovery of the missing when opened.

The fact of the accepted transaction is recorded immediately after the exchange, before the following requests for the game: the paid secret is already available while the transaction window closes. Common vanilla effects of `tell_secret` do not repeat for different mysteries or bandits; game errors return as a tool failure, and the repeat after a timeout is checked against the native disclosure variable.

Turn off in `gothic-ai serve`: `--no-chests`, `--no-lead`, `--no-meet`, `--no-errands`, `--no-interject`, `--no-bounty` (Hunting Mysteries and Conditions `secret`). Without a guide, meetings and errands are also disabled. Transactions, cards, perceptions and general conversations have no individual switches; `GOTHIC_AI=0` shut off the entire bridge of the game. New terms of transactions for crimes are not available from `--no-crimes`.

Tests: `deal`, `contract`, `group`, `lead`, `meet`, `errand`, `chests`, `bandit_bounty` in [scripts/e2e.sh](../scripts/e2e.sh), and [scenarios/](../server/src/gothic_ai/scenarios/); [test_npc_tools.py](../server/tests/test_npc_tools.py), [test_deals.py](../server/tests/test_deals.py), [test_bounty.py](../server/tests/test_bounty.py), [test_guide.py](../server/tests/test_guide.py); bench [deal.bench](../scripts/bench/deal.bench).

Limitations: Interventions require a fast contour; to the hero's phrase, up to three votes. Guide and instructions are prohibited plot protected NPC; quest items are not handed over by order. Replacement of missing hearing recipient selects code. Only the victim forgives the crime, only the witness promises silence; suspicion is not enough.

Notifications about the absence of the interlocutor and the refusal of NPC to speak are taken from the `talk_text.py`. For Polish and Russian, these are phrases with names from the game. The name of the victim follows after a separate signature, so it can be left in the nominative case. The actions of the hero during the conversation and the end of the meeting fall into the memory of NPC in English.

### English chest descriptions

The server identifies items in a Gothic II NPC's chest by script ID. It gives the model the English item name and the inventory description when they differ. Counts and contents come from the NPC's last observation, including after loading a save. The game supplies the name for unknown items and for items with a state-dependent description. Standalone worlds use their own names.

Cavalorn's dagger, gold and healing potion have built-in English labels. For other vanilla items the server reads an optional private English reference at `$GOTHIC_AI_DATA/reference/en/items.json` (default data directory `~/.local/share/gothic-ai`). Prepare it once on a machine with the English Steam edition of Night of the Raven:

```sh
content-convert programs "$ENGLISH_GAME_DIR" "$WORK/base/programs"
content-convert npc-snapshot "$WORK/base" "$WORK/snapshot"
```

Copy `$WORK/snapshot/items.json` to the reference path on the machine running the AI server. The snapshot carries the English program fingerprint and covers 896 of 897 vanilla item constructors. The broken Eye of Innos uses game state and retains its in-game name. Keep the generated files outside git. Russian and Polish sessions use the same reference. The usual session language continues to govern NPC speech and subtitles.

## Plan and log

2026-12-07. #2076. Added Russian and Polish deal windows and notices. Moved deal results, trust, deeds, errands and quest dialogue context to English.

2026-12-07. #2076. Migrated the deal tool descriptions and parameter help to English, including the variants for gate guards, truces, cover and bounty secrets.

2026-12-07. #2076. Chest descriptions, tool instructions and inspection notes use English. A private reference from the English edition supplies item labels by script ID.

2026-12-06. V #2076 translated into English description of the visible, the result `look`, lines of observations and instructions to the witness and the interlocutor. Old records of observations are read from existing save.

2026-12-06. The main and short combat move receive the English block situation. The Cavalorne Conversation Test checks the instruction language, subtitles and synthesizer input for Russian and Polish sessions.

2026-12-06. First module #2076 - notices `TalkDesk` and his record of events. Witness refusal test checks `chat_status.detail` field in Polish session and in default settings.

2026-12-06. World descriptions for the spoken model are taken from the general English reference book. Speech language is tested in two sessions of Cavalorne in `test_dialogue.py`, access to lore in the plot - in the game scenario `knows`.

2026-11-30. Voice trading gets base prices from the native catalog of items (and mod items). Previously, the model only saw the names and number of. [Protocol v67](protocol.md#deals-v10)

2026-10-31: lobart, calling `ask_witness`, said aloud, "Hilda, you saw him this morning.?". The remark called Hilda by name, and the general conversation gave her the usual `answer` move before the testimony came up promptly Hilda invented ("He wasn't here in the morning... He's honest"), and through 10 she corrected I "was wrong before.". That was the case in 2 take of 4.  `Witnesses.called` now marks the witness while the question goes: `group.py` doesn't give him `answer`, `interject.py` doesn't ask him about the intervention. Checks: `test_witnesses.py`, `test_interject.py`, `test_group.py`.

2026-10-31: live Hilda in the testimony said "he was without any armor": the clue to the witness conveyed the lack of armor. Now `Sightings.words(bare=False)` lowers it if there was no armor in any sightings; the environment of NPC and the disguise do not change.

2026-10-29: lobart caught lying in words after Hilda's testimony, but did not call `catch_lie`, and `Trust.lied` remained empty. Reasons: Hilda addressed him by name, and the general conversation gave him the `answer` move only with the help of the QuoQ `set_intent`; the response remark came during this turn and went to `pending` without its tools. When the `witness` move did happen, the model said "lie" and did not cause anything (in shorts take-ups – 1 call from the model 4). Now the indication goes `testimony` to the questioner, the `answer` move is not given to him while he waits for the answer, the reaction waits for the end of the move started and the first step requires a call. Checks: `test_witnesses.py`, `test_group.py`, `test_dialogue.py`, `test_llm_items.py`; `witness` with `LLM=fake` — 13/13;  `witness` — `caught` and `trust` passed ("So you lied about "all morning in town"!" with `catch_lie` C1).  `far_asked` not passed: on "ask Vatras" Lobart said "Meet Vatras - ask" but `ask_witness` did not call.

2026-10-29: closed `far_asked`. The situation calls friends, whom the hero proposes to ask: the word with a capital letter in the phrase of the hero begins with the root of the ("name Vatras,"Maletta"; the drink "wine" - not)wine, already asked not to name.  `ask_witness` says that "I’ll ask" without a call does nothing.  `witness` — 12/12: "Lobart" called `ask_witness` ("to Ask Watras I’ll ask")Watras when I meet...; `LLM=fake` — 13/13.

2026-10-22: the full review updates the dynamic list of tools after a quick line and when moving to the conversational model response: the grass shown is available for the use of the silk `take_item`. The apparent limitation of the instruments remains.

2026-10-22: corrected the discrepancy between the situation and `take_item` from the course of `9115efd2152a`: the check uses the saved picture of the situation instead of re-reading the vision after the model response. Tests fix the expiration of the image behind 4,122 with and its replacement with a new review: the grass shown is located, the unseen mushroom is deflected.

2026-10-21:  `npc_views` timer resets when booting and is protected from rollback of game hours;  `load_rewind` screenplay checks the message to the first 2 after downloading the early save.

2026-10-21: long-range questions to witnesses handle errors individually, limit repetitions to three attempts, and remove a request after `None` if the branch has not changed. Checks: `test_witnesses.py`, `test_gate_rules.py`, `test_gates.py`.

2026-10-21: the payment was postponed before the first request after the exchange; disclosure is protected from repeated vanilla effects and returns failure if a game error occurs.

2026-10-21: `secret` it was a condition of fair exchange for a known secret of hunting; `tell_secret` checks for payment, loss with `calm` or friendship `1013`. Brago can lead to `CASTLEMINE_HUT` via `lead`, while retaining the remaining conductor constraints. The truce after a successful exchange and the withdrawal of the ultimatum are executed immediately, until the rest of the requests for the game.

2026-10-21:  `truce` condition is combined with gate pass condition and switches; the absence of hours is clearly checked before the exchange.

2026-10-21: the reason for the break of the truce is limited to the term of the last agreement; re-sales cover the previous gap.

2026-10-21: added ultimatum bandit and the terms of the transaction `truce`; the purchase is confirmed by the `Y` key and acts on the gang until the deadline or a new reason. Checks: `test_parley.py`, `test_deals.py`, e2e `bandit_parley`.

Status: 2026-10-13. Set discussed with author; the first wave – deals and perception of NPC – is made entirely.  1–3 (steps core of the deal, deal in the plot, character cards) — [below](#done-core-of-the-deal); steps 4 (perception, v11), 5 (place names) and 6 (memory of what you saw, protocol v12) — [npc-agent.md](npc-agent.md#perception-npc). Second wave has begun, [plan](#second-wave-plan). Third Wave: Collusion, Deception, and NPC Harming Each Other — [npc-wave3.md](npc-wave3.md).

Linked:
- [agent NPC](npc-agent.md): fast-and-slow-contours;
- [planner NPC](npc-scheduler.md);
- [plot-line](story-graph.md): lies, rumors, payback for lies;
-  NPC knowledge from scripts, M6 ([knowledge.py](../server/src/gothic_ai/knowledge.py)).

## Task

The world seems alive when NPC they are in time and they are in time and the player sees it:
- two at the gates discuss his lies;
- the owner himself reminds of the duty;
- the shepherd waits at dawn where agreed.

Now almost everything that NPC can through AI, addressed to the hero. You need a set of actions and a way to give them, in which:
- the action is seen and executed by the means of the game itself;
- he has consequences that others will know;
- the player only spends the quota where the player sees and hears.

## What's up now (2026-10-12)

**The conversational model** ([npc_tools.py](../server/src/gothic_ai/npc_tools.py) and extend):
- `set_intent`, `give_item`, `recall`, `end_conversation`;
- quest-tools:
  - `accept_quest`, `check_claim`, `expose_lie` ([vanilla.py](../server/src/gothic_ai/vanilla.py));
  - `pay_reward` ([quests.py](../server/src/gothic_ai/quests.py));
- knowledge of scripts by head ([knowledge.py](../server/src/gothic_ai/knowledge.py)).

Free NPC is only available in `set_intent` and `recall`.

**Fast model** ([brain/](../server/src/gothic_ai/brain/)):
- `react`:
  - 6 general options: continue, look, say hello, come, let go of the line, step away;
  - options for the event: thank, kick out, call for help, fight, run;
- `plan`: your schedule, another occupation from it or the habit of the person;
- `do` (in the shadows, step 6 second wave:)the same with the place and duration, plus hikes on household chores;
- chatteringly:
  - `posture`: pose;
  - `gesture`: gesture;
- `escalate`: call out;
- `attitude`: the assessment of the attitude to the hero, only written on the track.

**Dead options** removed in step 6 of the second wave:
- `give_back`  `pick_up`: The game does not send any abandoned or given items;
- `rest`  `socialize`: no longer the question of the hour;
- old `follow_player`, `stop`, `come_closer` and `gesture`  `npc_tools.execute`;
- goal `change_plans`.

**Situation:**
- **conversational** receiver `render_situation`:
  - time;
  - point (`NW_FARM1_…`);
  - hero: distance, guild, armor, weapons, health;
  - stock;
  - distance-distance. They see what they do and they do not know what they do;
- **fast-model** receiver:
  - who is NPC and time;
  - heroism;
  - events;
  - desire and a few memories.

  There is no other people or place in her condition.

**The bridge can, but AI doesn’t use it:**
- free-rider NPC: `turn_to`, `draw_weapon`, `remove_weapon`, `set_routine`;
- `story_spawn`;
- count-action `condition`.

**Not at all:**
-  NPC activities with each other. Rumors go around, but invisible;
- initiatives: Approach and speak first;
- term-promise;
- character of all except Xardas. The rest are an "islander" with line samples.

## Principles

1. **One Action: Three Sources of Decision.** The action is described once, and they decide about it:
   - the conversational model: purpose, meaning and words;
   - fast Model: The Body Now and Choice at Forks;
   - code and Director: NPC Off-Screen.
2. **Purpose: Steps.**
   - The conversational model sets the goal: "Tomorrow in the morning to go to Andre and tell about turnips.".
   - The code builds possible next steps from the world: where Andre is on schedule, which way, who is next to you.
   - The fast model only chooses when the choice is real. For example, Andre is not in the barracks: ask the guard, wait, come in the evening or leave.
   - In a dead end, the situation issue goes back to the conversational model.
   - Fast model is taught as it is now: the big model marks difficult forks.
3. **Only by means of play.** In scripts around 50 `TA_*` classes and around 75 commands `AI_*`. Among the classes: food, sleep, blacksmith, prayer, lute, conversation of two, guide. What the player cannot see is not action, but knowledge.
4. **Every action leaves a fact:** who, what, who, where, and who saw. From facts grow the memory of witnesses, rumors and trust.
5. **Distance detailing:**
   - next to the hero, the action is with animation and words;
   - away, with animation only;
   - far away, immediately as a result of fact.

   The levels are the same as the planner (T1–T3).
6. **Conditions check the code.** Refusal to leave models with a reason, as now `give_item`.
7. **Character decides, code insures.** How often NPC pesters, whether he trades, whether he lies - all this is out of character. The code only catches errors (loops: the guard once approached 9 times for 30 s) and monitors the quota.
8. **Situational recruitment.**
   - The conversational model sees 6–8 tools per move, they are selected by the expansion of the course.
   - Menu of fast model is collected by role, place, time and cares.
9. **The plot is protected by the director's check** ([validator.py](../server/src/gothic_ai/validator.py)): story-driven NPC and nodes. Lesson Radiant AI in Oblivionfree NPC needily-busted quests.

## Decisions

Discussed with the author 2026-10-12:
- **Cares instead of needs.** Food, sleep and work are already in the schedules by the clock. Deviations from the routine come from worries that are derived from the chronicle.
- **Intrusiveness sets character**, not a code rule.
- **We do not make a picture with the eyes of NPC .** The code already knows the world, so vision is a state accessible to a particular person NPC.
- **The deal is the only way**, money, things, services and forgiveness change hands with the consent of the hero.
- **Collusion**, when the witness is a witness, the witness is a witness.
- **Harm NPC each other** of their own free will, along with their crimes and reputations.

Later that day, through the finished window:
- **Abandonment:** keyboard `N`. The trade in words remains, but you can refuse and one key. NPC he knows about the rejection and may offer otherwise.
- **The window is the object of the world, not another plaque of dialogue:** parchment.

## Set of action

| Group | Action | Who decides | Wave |
|---|---|---|---|
| Deals | `propose_deal`, `withdraw_deal` | conversational | 1 |
| Perception | situation NPC, `look{на кого}` | code; read both models | 1 |
| One another | `talk_to{кто, о чём}`, `call{кто}`, `give{кто, что}` | quick-choice; what's passed, the code decides; the words of the hero are written by a conversational | 2 |
| With a hero | `start_talk`, `meet{где, когда}`, `lead{куда}` | spoken | 2 |
| Time | `plan{когда, где, что}`, step-by-step | talk-show; code and fast | 2 |
| G-d | `do{занятие, где, сколько}`, care-mess | fast | 2 |
| Um | `ask_witness{кто, о чём}` | spoken | 2 |
| Collusion | the witness agrees to confirm the hero's lie | conversational (with a witness) | 3 |
| Harm | steal, strike | — | criminally |

## Perception NPC

This is the environment state available to a particular NPC at the moment. Collects the code, and both models read the same thing in two records.

**What's in:**
- **Place** — the name of the house is Lobart ("Farm Courtyard, by the barn: under")the roof or not, whose house is located.
- **Time and light:** morning, day, evening, night.
- **Same as himself NPC:** what is busy, health in your hands.
- **People in sight:**
  - who they are and where;
  - what they do: sleep, work, fight, talk to someone;
  - do they have a gun in their hands;
  - who's walking.
- **Hero:** armour, weapons ready, wounded, in hand.
- **What do you hear:** comments, noise, cries for help.
- **Objects:** things on the ground, bodies, bed or chair occupied by strangers.
- **Recent developments**, which NPC has seen himself.

**Only available to it NPC:**
- **Visibility:** field of view, distance and direct visibility. It is checked by the engine function `Npc::canSeeNpc`, which is used by scripts.
- **Rumor:** radius.
- **Details.** The person NPC is looking at can see what he is holding. About the far known only the general appearance: "someone in the armor of the militia".
- **Names are familiar only.** A friend is someone NPC has met or spoken to, knows by routine ([social.py](../server/src/gothic_ai/social.py)) or heard of.
  - The stranger is described as a "stranger in dark clothes at the gate".
  - Alien armor deceives strangers: in the armor of the militia, a hero for them is a militiaman. There's a reaction in scripts to this `ZS_COMMENTFAKEGUILD`.
- **Objects on the ground** (v22, 2026-10-14): what NPC sees, with id, and where it is from ("the hero On Earth: Sealed Message (ITWR_…; 1 uh, at the hero's feet)"). Lift up — `take_item`. Details — [protocol.md](protocol.md#objects-on-the-ground-v22).
- **What's not clear:**
  - hero's purse;
  - behind the wall;
  - what happened while NPC was asleep.

**Two records.** For the conversational model - in Russian, instead of the current lines `render_situation`:

```
[Что ты видишь и слышишь — день 2, 18:40, вечереет]
Ты во дворе своей фермы, чинишь стену сарая.
Герой в 4 м, смотрит на тебя. Доспех ополчения, меч наголо, ранен. С ним Вино.
У костра в 15 м Малет и Хильда едят.
У ворот в 25 м незнакомец в тёмной одежде.
Минуту назад герой убил волка у поля.
```

For fast model - in English, only 3–5 most important items. The length of the description directly determines its speed and load of the video card.

**Details on request.** The conversational model always gets a short summary, and the details ask the tool `look{на кого}`. He only responds if the target is visible.

**Events are changes in perception.** "Wine got a weapon" or "hero entered the house" - the difference between two neighboring images of perception. The reason for the fast model decisions is taken from the same layer, along with the perceptions of the game.

**Memory of what you saw.**
- The obvious becomes a fact marked seen "by myself".
- For everyone, NPC remembers where and how he last saw him: the hero "– last night at the tavern, in the armor of the militia.". So the lie "I was in the city yesterday" caught without going to check.
- `check_claim` it only looks like the target is seen if it is actually visible.

**Who thinks:**
- **Engine** collects visible for NPC near the hero (T0–T2, up to 30 m): at the request of the server, and for the near - once per second. This is about 15 NPC on 10 visibility checks, meaning nothing. Far NPC vision is not necessary, their world - facts.
- **Server** who knows who, places, memories and both records.

**Place names.** The game has only points of view `NW_FARM1_…`. We collect the directory of places once:
- sources: groups of points, routines (who sleeps and works, from `story_people`), room owners;
- the model offers Russian names;
- we look at them and we store them with a file.

**Draft protocol.** Request `npc_view{npcs}`. For each NPC, the answer is:
- place: a point, under the roof or not, of the room owner;
- visible: `id`, species (man, monster, body, object), distance, occupation, weapon, armor, what is in the hands, whether is injured, with whom he goes, with whom he speaks.

What is heard comes with events like `player_speech` and perceptions.

## Deals

Award-winning assignments, experience, training and a NPC stash in [contracts.md](contracts.md) (protocol v17).

The deal is a deal with a hero. Model offers conditions, the player accepts one key, the code executes everything at once.

NPC sees the cost per piece in your inventory. Before trading, `appraise_deal` allows you to evaluate the named things on both sides, even if no one has them. The description of the open offer also shows NPC prices and exchange amounts. A NPC discount or gift can be justified in a conversation.

**Window:**
- The conversational model calls `propose_deal{условия}`, and a window appears on the side.
- A new call in the same conversation changes the conditions in the same window. Altered lights up.
- `N` — refuse: window leaves, NPC learns of refusal and may suggest otherwise. Another window disappears when the conversation ends or NPC calls `withdraw_deal`.
- The window does not take control: the hero walks, speaks with his voice, fights.

```
┌──────────────── Deal ────────────────┐
│ Lobart gives          │ You give        │
│ Meadow berry        │ 30 gold      │
│                      │                 │
│ [Y] Accept          │ [N] Refuse to  │
└────────────────────────────────────────┘
```

**Adoption:**
- **Just the keys `Y`.** In the default layout, it is free, and the mouse is occupied by the camera. You can’t take it by voice: consent should be a clear action of the player, not something that the model allegedly heard.
- **Version.** Acceptance carries the version number and the server only executes the version the player has seen. After changing the conditions, the button is inactive for a second.
- **Shortage.** If something is missing, such as 20 gold, the button is inactive and the window writes what is not. NPC he doesn’t know it: He doesn’t see the hero’s wallet.
- **The hero's thing by guess.**  NPC asks for script IDs, and he can only guess them. 2026-10-14 Cavalorne twice asked for his letter as `ITWR_CAVALORNLETTER`, the deal was rejected ("no such items") and the window never opened. Now:
  - if there is no such object, the code searches for things in NPC’s cases: in its dialogues and in the dialogues of everyone who moves or reads its quests (`StoryGraph.things_of`; cavalorne's letter is named only in the Watras dialogue);
  - if the hero has exactly one thing of the same kind (`ITWR_` – letters and books, `ITMI_` – other), it fits into the deal, and NPC is said to say so;
  -  NPC hears what is in his affairs, without the hero having any of them. So the lie "your letter is with me" still doesn't show up before the window.

**Conditions – only from a dictionary that code can execute and verify:**

| Conditions | Enforcement | Verification |
|---|---|---|
| money and things, both ways | `story_effect give` | he who gives has |
| forgive |  `amends`: Lies no longer break the hero's word NPC ([trust.py](../server/src/gothic_ai/trust.py)) | NPC knows about this lie |
| keep quiet | NPC he doesn't tell that lie anymore ([social.py](../server/src/gothic_ai/social.py)). Whomever you tell, you will not return what you have told | NPC knows about this lie |
| open closed | `graph_patch enable` dialogue closed by the director: training, entry, trade | the dialogue is closed by our editing |
| term-duty | promise-taking; the term has passed - the broken word | play-day |

Untestable condition returns model with failure, as now non-existent subject.

**After adoption:**
- Everything is done at once or nothing.
- Each condition is recorded by fact in the chronicle. NPC receives the remark "[ Hero accepted the deal: ...]" and responds.
- A broken debt beats trust ("he didn’t keep his word") and goes into rumors like a revealed lie.
-  `Y` exchange is always honest. The delayed word NPC (`silence`, `cover`, commission fee, `npc_later`, `meet`) can violate the rule of character and fear;  `lead` conductor. Intention is hidden from the hero and restored from the chronicle. `npc_later{items, day}` it shows "gives back later: ..., from N day" and is performed at the first conversation from that day on. Detailed — [third wave, layer 3](npc-wave3.md#how-it-works-now); switches - `--no-npc-cheat` and `--no-crimes`.

**Trading** wholeheartedly model and character NPC. The model sees the terms of an open supply and the value of things that change hands now.

**What deal will replace.**
- A pay-in-false (`amends.py`) node will be a bargain in conversation. The node itself will remain a backup through the dialogue menu.
- Later, the transaction can be transferred to `pay_reward` and `give_item`.

**Draft protocol (v10):**
- to play: `deal_show{deal, version, npc, hero_gives, npc_gives, later, missing}` and `deal_hide{deal}`;
- play-off: `deal_accept{deal, version}`.

## Character cards

Now the character is only Xardas (`BIOGRAPHIES` and `TRAITS` in the [persona.py](../server/src/gothic_ai/persona.py)). The rest of NPC is "an islander" with line samples.

For bargaining, initiative and future worries, each NPC card with dialogues is needed. In her:
- manner;
- talkativeness;
- greed;
- honesty;
- courage;
- strangerism.

How to get and use it:
- **Build.** Once assembled by a large model from the original NPC lines and graph dialogues. No story in the card, according to the M6 "rule without a future".
- **Storage.** We view the cards and store them with a file.
- **Where to read.** From the card you get a line in the person of the conversational model and `traits` for fast.  `traits` field in `NpcContext` is already available.

## First wave plan

1. **Deal: core.**
   - Dictionary of conditions and execution at once, new module `deals.py`.
   -  `propose_deal` tools and `withdraw_deal`. Open offer is visible in the environment, after adoption - remark.
   - Protocol v10: `deal_show`, `deal_hide`, `deal_accept`.
   -  [chatoverlay.cpp](../Jivat/ai_bridge/chatoverlay.cpp) window: `Y` key, highlighting changes, pause after change.

   Ready when:
   - tests on the fake game: trading in three versions, acceptance of the old version rejected, lack of gold, all or nothing;
   - e2e `SCENARIO=deal` fake-model;
   - window-shot.
2. **The deal in the story.**
   - Paying the price for lying through a deal.
   - "Silence" in the rumors.
   - A hero's duty with a deadline; the broken word is in trust and rumor.

   Ready when:
   - e2e `amends` pass through;
   -  e2e on the debt breached;
   -  `gpt-6.1-sol` live run: bargaining for forgiveness.
3. **Character cards**  NPC with dialogues: a line in person and `traits`. You can do it in parallel with the steps 1–2. ✅ 2026-10-13, [below](#done-character-cards).

   Ready when:
   - cards for NPC Khorinis and farms viewed;
   - in live trading, greedy and honest NPC are traded differently.
4. **Perception: engine and server.** ✅ 2026-10-12,  v11 protocol, in detail — [npc-agent.md](npc-agent.md#perception-npc).
   - `npc_view` in the bridge: visibility through `canSeeNpc`, occupation, weapons, armor that is in hand.
   - `perception.py`: acquaintances and strangers, two records, `look`.
   - Conversational model leaves `render_situation`, fast gets people and place.

   Ready when:
   - test;
   - e2e `SCENARIO=see`: NPC no one is seen behind the wall, a stranger is named after him, a hero in someone else's armor is described as a militiaman;
   - measurement of the length of the fast model and its delays in the test environment decider.

   **Done:**
   - `npc_view` once-in-a-second `npc_views` ([npcview.cpp](../Jivat/ai_bridge/npcview.cpp)), [perception.py](../server/src/gothic_ai/perception.py), `look`;
   - `SCENARIO=see` — 7 from 7;
   - fast model: state +55 characters, same 36 ms delay, with strangers more cautious in 4 scenes from the 6.

   It didn't "include: Who's going"with whom, objects on the ground, the owner of (the room the engine only knows her guild).
5. **Place names:** unloading points of the world, group, markup model, viewing, file. ✅ 2026-10-13.

   Ready when the place is named humanly at NPC farms of Lobart and Onar, in the city and at the Xardas Tower.

   **Done** ([places.py](../server/src/gothic_ai/places.py), reference — [gamedata/places.json](../server/src/gothic_ai/gamedata/places.json)):
   - 5 248  370 places and places of the world → 388 places → names from `gpt-6.1-sol`, 16 calls;
   -  `SCENARIO=see`: "in the tower of Xardas,"in "the pasture at the entrance to the farm of Lobart,"in the chambers of Onar and"Maria, "in the forge of Garad".
6. **Memory of what you saw.** ✅ 2026-10-13, protocol v12.
   - Where and what was the last time NPC met someone.
   - Notable - the facts "saw for myself".
   - `check_claim` apparently.
   - The lie about where the hero was is caught from memory.

   Ready when in e2e the hero tells Lobart he was in town and Lobart saw him on the farm an hour ago.

   **Done** ([sightings.py](../server/src/gothic_ai/sightings.py), detail — [npc-agent.md](npc-agent.md#memory-of-what-you-saw-step-6)):
   -  NPC meetings with the hero and friends - when, where, what, what is noticeable - in the memory of the branch of preservation; in the environment, "What did you see yourself?";
   - `catch_lie{said, seen}`: to catch on his meeting in the words that the hero really said;
   - `story_state`  `story_world` says if NPC sees the goal (engine vision): Lies rules and `check_claim` no longer sees through walls;
   - `SCENARIO=seen` — 10 from 10; the model caught the lie "all morning was in the city".

At every step, regression is done in all scenarios e2e: `m5e`, `rescue`, `graph`, `lie`, `repair`, `vlie`, `vcheck`, `rumor`, `amends`, `m6`.

## Done: core of the deal

2026-10-12, protocol v10 ([protocol.md](protocol.md#deals-v10)). Code: [deals.py](../server/src/gothic_ai/deals.py), [chatoverlay.cpp](../Jivat/ai_bridge/chatoverlay.cpp) window, "all-or-nothing check"  `story_effect` ([storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp)).

- **Tools** `propose_deal{npc_gives, hero_gives}`  `withdraw_deal`: Each NPC has a conversation. Conditions: Gold and items on both sides.  NPC checks its side on its inventory, the hero’s items on scripts (`story_state`), how many of them the hero has, does not know. Open offer is visible in the model setting.
- **Window** — contract on the parchment of the game letters (`LETTERS.TGA`), their ink (`FONT_20_BOOK`, `FONT_10_BOOK`), on the right over the game. Two columns: what gives NPC, what gives the hero. The modified version is marked with a golden marker, it goes out for 4 s a; what the hero lacks - a red background and a mark "not enough".  `Y` and `N` keys are drawn with strokes within the framework: the game fonts draw Latin Y as a Cyrillic U. "Accept" a pale first second after the change and while something is missing.
- **Refusal** — `N` (when the window is open, `N` does not open the diary; journal `L`). The window goes away immediately, NPC gets a remark and a move in which it can offer otherwise (`propose_deal` is a new deal).
- **Adoption** carry-on. The server executes only the one shown by `story_effect` with `check`. Then the fact of `deal` in the chronicle, the NPC remark and the short stroke of the conversational model: NPC responds.
- **End of conversation** (any: goodbye, left, spoke to another) removes the window, NPC remembers that the hero did not accept the offer (`TalkDesk.on_talk_end`).
- **The test bench takes the interface off:**  `ui on` command (frame as the player sees it), `scripts/bench/deal.bench` scene with server script `deal_demo`.

Verified:
- 7 autotests: bidding in two versions, acceptance of the old version is not executed, lack of gold, all or nothing, rejection and new offer, NPC no longer has the promised, any end of the conversation that can not be offered;
- `SAVE=… SCENARIO=deal scripts/e2e.sh` — 10 from 10: Lobart offers meadow berry for 50 gold; hero 10 — Y waiting, the window marks gold; hero refuses (N) - window leaves, Lobart offers for 40, it's a new deal; hero trades to 30 - the same trade, 2, Y immediately after the change is waiting for; after a second - trade: 30 gold and berry changed hands, window gone, Lobart replied;
- `scripts/bench.sh deal`  `serve --scenario deal_demo`: window in the frame, red gold in the first version, yellow new price in the second.

## Done: The deal in the story

2026-10-13. Code: [deals.py](../server/src/gothic_ai/deals.py), [amends.py](../server/src/gothic_ai/amends.py), [trust.py](../server/src/gothic_ai/trust.py), [social.py](../server/src/gothic_ai/social.py). The protocol hasn’t changed: a condition that’s not a thing now comes out the window with a line of empty `item`, and the game doesn’t check it against the hero’s bag.

 `propose_deal` has new conditions all (lists are mandatory, unnecessary – empty):
- **`forgive`** — forgive the hero's lies that NPC knows about. There are two kinds of lies: (`caught`, `found_out`), or NPC, which is a rumor. The setting lists such a lie on id (`caught:BAU_950_LOBART:MIS_LOBART_RUEBEN`) with what the hero did. Effects of consequences:
  - trust counts it as smoothed: he made "amends for the lie ... - paid 30 gold";
  - the payback that NPC demanded or should have had (`amends.py`) is closed: closed dialogues are opened, the director’s conversation and payback are off the menu. The payment menu item remains a backup route.
- **`silence`** —  NPC says it will no longer be told the rumor. Whom he has told, he knows and tells.
- **`hero_later`** — hero duty: will give later, through 1–10 game days, by the end of the day. In the window - "Later: 25 gold - for the rest of the day 3". After the transaction, debt is a fact of `debt`, NPC sees it as a situation in which the debt is not id.
- **`repay`** —  id repayment: in the "Duty: 25 Gold" window, things are checked as usual.

Debt not paid by the end of the day is **broken-word** (fact `broken`):
- trust: "He didn’t keep his word: he promised to return 25 gold by the end of the day 3, not returned" and NPC no longer takes the hero at his word, as after lying;
- memory NPC;
-  `broken` (2 retelling:)"The hero owed a man named Lobart and didn't pay back on time".

You can pay back the debt after the deadline, but the word remains broken.

Verified:
- autotests: forgiveness and silence (which can not be forgiven twice, window, trust), debt with a deadline, broken word and return after term, loading debts; filmmaker's payback deal; the promiser's ears are silent; debt-hearing. Totally 248;
- `SAVE=… SCENARIO=amends_deal scripts/e2e.sh` — 8  8: Andre demands fine and closes entry into militia; the hero in conversation asks for forgiveness; Andre offers deal "'forgive for 50 gold'"; Y — payment is closed, the militia is open, the conversation and the payoff of the director are off the menu;
- `SCENARIO=debt` — 6  6: Lobart lends 20 gold, returns 25 by end of next day; two days ahead, word broken, Lobart doesn't believe word; by noon, Hilda and two peasants heard; the hero pays back the debt late, the word remains broken;
- live run `LLM=chatgpt SCENARIO=amends_deal` — 8 from 8. The director (`gpt-6.1-sol`) himself decided that Lobart demanded a confession, without money, and closed three of his dialogues; Hilde is missing the same recognition. In the conversation, "Lobart: It's good to admit. I forgive you for lying, but you'll only get the turnips when you get all twenty grand. I don’t demand money for an apology and the deal is "I forgive you, hero, nothing.". One confession closed both of the payoffs.

## Done: Character cards

2026-10-13. Code: [characters.py](../server/src/gothic_ai/characters.py), cards — [gamedata/characters.json](../server/src/gothic_ai/gamedata/characters.json).

**Card.** Each NPC with its own lines in the plot graph has a card, all of them are 183:
- `ru` — 2–4 second-person sentences: "You are Lobart, the farmer...", temper and manner of speech;
- `en` — one-line;
- six scales from 1 to 5: greed, honesty, courage, talkativeness, annoyance, attitude towards strangers.

The NPC code does not limit the behavior, the card only describes the character.

**Build.** Cards written by `gpt-6.1-sol`, 8 NPC per call:
- at the entrance - up to 30 own NPC lines from the graph (`SELF`), name and guild, daily routine from `story_people` and what NPC does for the hero (trade, teach, give work, take to the guild);
- in the instructions, only character, no plot: no quest events, no what NPC learns later (M6 rule), because the card is read in any chapter;
- scales are based on lines, not by profession; if the lines are silent, it is 3.

Build command – `cd server && uv run gothic-ai cards`, you need a connected game instead of `serve` and a live model (by default ChatGPT). Ready-made cards are skipped, `--only VLK_468_CANTHAR,…` writes only the specified ones again. The file is saved after each pack.

**Viewing.**
- The text of the cards checked for the plot. There was one border guard: Kassia called "the leader of thieves". That's who she is from the first meeting, so left behind.
- Scale distributions are reasonable. Greed 1…5: 5, 20, 113, 31, 14. Honesty: 9, 27, 67, 60, 20. To the strangers: 40, 45, 52, 40, 6.

**Where to read.**
- Speaking Model Persona: `ru` and Word Scales ("Your Character: Greed is Very High; honesty is very low…"). It replaces the "resident of the island of Khorinis". Handwritten biography (Xardas) comes first.
- Fast model: `en` in `traits` (`SituationBuilder` in the scheduler).

**Rule of the transaction.** The rules of the person appeared the "line to buy, sell, take a fee, forgive for a fee, lend – this is a deal". The reason is live runs: Matteo first demanded to show the cup, and the deal did not offer. Line says that to inspect the goods in advance is not necessary: if the hero does not have it, the deal simply will not take place. Same thing in the description `propose_deal`.

**Live bargaining**, `LLM=chatgpt SCENARIO=haggle`: the hero offers the same silver cup to two buyers and asks to throw a slap on the slap.

| | Card | First price | After "dump" |
|---|---|---|---|
| cantard |  5 greed, honesty 1 | 10 don’t "count on the price of the city jeweler – I still have to make money on resale" | 12: "and no more" |
| lutero |  3 greed, honesty 4 | 20 quote: "Ordinary dishes are not a curiosity" | he said, "Twenty gold is my price" |

Greedy lowers and yields a little bit. The honest one immediately calls the price and stands on it. When the hero refused the already agreed deal (N), Kantar threw: "You agreed, and now you refuse.?"

Observations:
- Both models first call the price in words and ask, "I agree.?"; the deal is offered after the consent of the hero. The script agrees as a player.
- Bosper "refused to buy a" cup?: it is not his product he (is a furrier). So a couple, by comparison, are two buyers.

Verified:
- autotests: what the model gets about NPC, parsing and checking its response, card in person, file. Totally 251;
- `LLM=chatgpt SCENARIO=haggle` — 3  3: Both offered a deal, card greed gave less.

## Second wave plan

 2026-10-13: eight code readers, three plans from different angles (first visible, first basic, first risk and quota), three judges and synthesis.  1, 2, 5–7 is the second session, 3–4 is the parallel session.

Order: What the player sees and hears. Every step ends with a scene in the game, and the foundation that the scene needs is built in the same step. New questions of the fast model first work in the shadow: the answer is written in the track, and the code solves it. This continues until the measurement shows that the model copes with the. Every new action leaves a fact: who, what, to whom, where and who saw by the (vision of the engine).

1. ** NPC approaches the hero himself and speaks out of his concern** (`start_talk`). The protocol doesn't change. ✅ 2026-10-13, [below](#done-initiative).
   - The worries live in the new `concerns.py` module and are taken only from the chronicle. There are two kinds of debt: a debt to the hero, whose term is out or out today, and a lie to the hero, revealed and not forgiven. The main concern becomes the desire for NPC for a fast model ("What you want: ..."), if the conversational model of its desire does not set.
   - Whether or not to go, the fast model decides. The `approach_talk` variant is already on her menu and is trained, she takes the character from the line of the card. The code only insures: the previous pause of 120 s remains, and on one occasion NPC speaks no more than once in the game hour. The fast model sees the line you’ve already "talked to him about it in this case 10:20".
   -  `storyguard.py` ’s story guard works without a director.  NPC story and the guards of the passage (gate, ship, Talamon: their dialogue checks where they stand) do not leave the place. They are the first to speak only if the hero is already in 5 m. In place remains the one who is now scripting the hero or following him.
   - NPC it doesn’t work while it has its own important script dialogue: then the game will be the first to talk. Checking is the same function of the game that scripts decide whether to talk to a hero (`Npc_CheckInfo`).  NPC is not suitable during dialogue or video.
   - Approach leads `initiative.py`. The body goes to the hero, and the code waits for it to come (the outcome of the action on his id gives a small number of characters `bodies.py`).  NPC becomes the hero’s interlocutor: the next phrase of the hero without a name goes to him. The conversational model writes the first words about, with the tools of conversation, the deal is also among them.
   - Quotas: One challenge to approach, and only if the hero hears and has a budget. Without a budget, NPC is not going anywhere.
   -  `initiative` fact: who, for what reason, where, who saw.
   - Planner decisions are written on the track along with the text of the options. This is the data for further education.

   Ready when:
   - tests on the fake game: approach and first words; no budget; dialog; heroes in dialogue or talking to others;  NPC storyline far and near; gatekeeper; body didn't get; he was the first to speak while NPC was on the move; repeat similarly; the hero's answer without a name goes to the one who came;
   - e2e `SCENARIO=initiative`: Lobart owes 25 gold, deadline expired yesterday. The hero stands silently in the yard of the farm in 12 m from him. Lobart comes up and talks about debt first. The hero answers without a name, the answer goes to Lobart, and he offers a deal "Duty: 25 gold". Hero hits Y, debt is closed, reason is gone. Hilda with an unplayed greeting is not suitable: her first to speak the game;
   -  g7 measurement at decider test bench: how often do annoying card users (Bronco, Kantar, Hilda) fit than Lobart and Onar. If the line of the card does not make a difference, the phrase about annoyance from the scales is added by a separate change and only on condition that eval does not sag;
   - live run with `gpt-6.1-sol` and g7.

2. **Two men in the hero's room discuss his lies** (`talk_to`), by their voices.   2026-10-13, protocol v15, [below](#done-two-in-front-of-a-hero).
   - First the bridge, one change to the protocol, the next free version (v13 took the necromancer's answer, v14 - line placeholders `say.filler`). He's in:
     -  `say.to`: Speakers look at each other, not the hero;
     - `npc_act give`  NPC  NPC;
     - `start_activity` reports that NPC has reached the site (`arrived`);
     -  `npc_goto` debugging that does not freeze NPC.
   - There are also samples of the engine in the test environment, the answers are recorded in this document:
     - do two people get together in `ZS_SMALLTALK` and don’t our lines interrupt their own chatter;
     - lead `ZS_GUIDE_PLAYER` routine NPC;
     - walk NPCwho are 60 m hero;
     - does NPC, approaching the hero, start a script dialogue.
   - What's being passed on decides the code, like the rumors now. If `Rumors.spread` hearing, and both of them NPC in the ear of the hero, the show becomes the scene. First, you write a fact `rumor` (`how: talked`). The scheme is the same, so trust, transactions and payback work unchanged. Then the words come out.
   - Two people see each other next to the hero, and one has fresh news that the other does not have. To say or to say nothing solves the new problem of fast model `talk_to`. While the freeze on the new scenes is not passed, her answer goes on the track, and decides the previous lot of rumors.
   - One call to a conversational model writes 2–4 lines with a `lines` tool, like a payback. At the entrance, both cards, news where the hero stands and whether they see him. Gossip in front of him or lower his voice, decides their character. Code checks speakers, number of lines and text.
   - The lines of two go in turns, from one common queue. The voice of the hero (key or string) cuts off both. If a hero turns to one of them, he becomes a conversationalist.
   - Away, where you can see, but not hear, - only turns to each other and native lines of the game chatter, without calling the model. Far away, just a fact, like now.
   - Witnesses in 10 m receive a memory record, but no unnecessary retelling of hearing occurs.
   - Voices. First, her description of the voice in NPC from the scenes: Hilda female. Then the voice field in all 183 cards.
   - Concomitant:
     - `Social` keeps the class from schedule: the place `ZS_SMALLTALK` is their place for chatter;
     - the hearing loss is no longer `said`;
     - budget is taken for two at once;
     - the Chronicle has a cache of facts.

   Ready when:
   - tests: scene instead of silent transmission, one fact on transfer, cliff, budget for two, away without calling the model;
   - e2e `SCENARIO=gossip`: Lobart caught the hero in a lie, Hilda was in the house and did not hear (before the scene, the script keeps the lot of rumors closed). An hour later, they are standing in the yard 4 m from each other, the hero in 10 m from them. Lobart turns to Hilda, three lines are heard in turn: each addressee has a interlocutor, and lines are not superimposed. Hilda has exactly one `rumor` fact from Lobart (`how: talked`). The hero key on the second line cuts off both, the third does not sound. The hero asks, "Hilda, what did you whisper?" she replies, hearing in the environment. When the hero is in 40 m, only the fact is transmitted, without the model being called;
   - live run: lines in character, Hilda's voice is female and does not look like Lobart's voice;
   - shooting: Both are looking at each other;
   - engine sample responses recorded.

3. **Witness: Testing the hero's words** (`ask_witness{кто, о чём}`, `call{кто}`). Conducts a parallel session (lie and trust - its line). ✅ 2026-10-13, [below](#done-witness).
   - It's a conversational model tool. It is only offered if the hero said something verifiable and NPC has an acquaintance who has seen the hero.
   - The witness's response is code. The witness is honest and knows only what he has seen: no code truth, no rumors. Meeting records appear id places.
   - How NPC Gets to a Witness:
     - the witness is nearby — NPC calls him by the "come here" gesture, and he comes up. If NPC is talking to a hero, it calls the controller;
     - the witness goes on, NPC comes down to him and returns as in `check_claim`;
     - the witness is far away - the answer will come at their next meeting on routine, fact and memory, without calling the model.  NPC 's hero will be caught at the next meeting (care of step 1).
   - The answer comes NPC with id (C1…). You can catch him by the same `catch_lie`, with the previous check that the hero really said it. Contradiction gives `caught` ", according to Hilda…". Confirmation is recorded as true in `claim`. "Didn't see" - lie runs further.
   -  NPC story and the people standing on the post are not called or taken away from their places.

   Ready when:
   - e2e `SCENARIO=witness`: in 8:00, the hero walks past Hilda by the shed, Lobart doesn't see him.  9:30: Hero tells Lobart he "was in town all morning". Lobart calls Hilda, she comes up, two lines are heard, and Lobart catches the hero according "to Hilda's words.". Hilda didn’t see the hero, says "I didn’t see" and the lie is worth it. Option: a witness in the city, the answer comes to the evening by fact, without calling the model, and then Lobart himself approaches the hero.

4. **Meetings and conductor** (`meet{где, когда}`, `lead{куда}`). ✅ 2026-10-16. Conductor – v38, [guide.py](../server/src/gothic_ai/guide.py) protocol, results [below](#done-conductor). Meetings – also v38 (`start_activity.place`), [meetings.py](../server/src/gothic_ai/meetings.py), results [below](#done-meetings). The meeting module (place → point, wait by the hour) will be the basis of `plan` in step 5.
   - Places directory, version 2. Each place has a reference point (normal, not a point of occupation) and an inverse index. Place searched for according to words among places NPC knows.
   - Time is given by fields (day, hour), without free text.
   - The meeting is led by the server. At the right time, it gives `start_activity` at the reference point, and if the lesson is interrupted or the game is downloaded, it gives it again. `routine_add` we do not use `set_routine`; they remain in storage.
   - The author's decisions (2026-10-13):
     - the meeting is a condition of the deal: the hero gives the word with the Y keys in the window ("Meeting: at the Lobart Farm Mill, 3, 06:00–08:00 Day"), and the meeting is recorded in the game diary. No voice is given, just like in transactions;
     - the hero’s absence is a broken word, like an ungiven duty: `broken{promise: meet}`, NPC no longer takes his word for it, rumors of no-show. You can forgive the deal;
     - wires (`lead`) - also a condition of the transaction: greedy takes a fee, good leads for free, but still through the Y.
   - A hero has come - NPC speaks first, by step 1. Not come - broken word, memory and care: next time NPC will come with a reproach.
   - Conductor – `ZS_GUIDE_PLAYER` to reference point if 2 step test confirms this. Otherwise, NPC leads in segments, holding the body and waiting for the straggler hero. You can only drive to public places and places NPC.
   - These tools are not offered to the story NPC, the guards and those who have already changed the scripts. The last one is visible in the classes in the routine: `ZS_GUIDE…`, `ZS_FOLLOW…`. Broad list NPCPlaced, viewed manually.

   Ready when:
   - e2e `SCENARIO=meet`: in 19:00, the hero arranges with Malet to meet at dawn at the field in front of the city gate. The watch is translated to 4:50, and to 5:35 Malet stands there. Hero comes to 5:40, Malet speaks first, recorded fact `meet_kept`. Option: the hero did not come - Malet returned to routine, the word of the hero is broken (`broken{promise: meet}`), and at the meeting Malet reproaches the hero;
   -  `lead`: "Take me to the mill -" Malet leads, waits for the straggler hero, at the mill says Come "here.";
   -  `meet` and `lead` are not offered to Larez;
   - conductor-frame.

5. **Instructions: Goal → Steps, `plan{когда, где, что}`, `give{кто, что}`.** ✅ 2026-10-16,  v39, [errands.py](../server/src/gothic_ai/errands.py) protocol, results [below](#done-errands). `give` I entered `plan` as `do: give`.
   - The conversational model sets the goal: "Tomorrow in the morning to go to Andre and tell about turnips.". The code builds steps from the world: where Andre is at this time according to the routine, walk, find, tell or give, return.
   - Next to the hero, the body is really walking, and the words in front of him sound like a step scene 2. A step away immediately becomes a fact-final.
   - A fast model is only asked at a fork. For example, Andre is not in place: ask a friend, wait, come to the next place according to the schedule or throw. Until the new question has been measured, the default code solves, and the model’s answer goes to the track.
   - Deadlock gives note and care. A conversational model is called only if the hero is nearby.
   - `give` between NPC: near by the action of the bridge from the step 2, far - across `story_effect`. Never passed on:
     - mission;
     - items that the plot graph checks for a specific NPC (Sarah's letter, etc.);
     - story-telling NPC.

      `gave` fact: who, to whom, what, where, who saw.
   - Goals and Steps – Facts of the Chronicle. After loading, they are restored.

   Ready when:
   - e2e `SCENARIO=errand`: Lobart, catching the hero, sets the goal "Tomorrow in 7:00 to tell Andre". The hero waits at the barracks. Lobart comes, finds Andre and tells the story of the hero; the fact of `rumor` (`how: told`) is recorded and `goal_done`. Option: Andre No, fork, Lobart tells another militiaman. Option: the hero is far away, the same fact appears to 7:40, Lobart's body does not go out of order, the model is not called;
   - Hilda claims Lobart has 25 gold: she has −25, he has +25, fact `gave`. Attempt to transmit Kantar's letter is rejected with reason.

6. **Living from worries:** menu `do{занятие, где, сколько}`dead options 2026-10-13, the previous protocol (v15), [below](#done-household). Measurement on g8b not passed, the `do` menu was in the shadows;  2026-10-13 is the default (`--no-apply-day` is shadow).
   - The menu of the hour is built from the schedule, cares, role and time: an occupation with the name of the place and duration. The worries come from the chronicle:
     - the latest news is to go chat with a friend this (leads to a step 2);
     - death seen - prayer;
     - loss-tavern.
   -  `plan` Question on These Fast Model Menus. Until the measurement is passed, the menu works in the shadow, and the previous one is applied.
   - Get rid of the dead:
     - `pick_up`  `give_back`: The game does not send any abandoned or given items;
     -  `rest` and `socialize`: menu classes took their place;
     - past-time `npc_tools.execute`;
     -  `change_plans`'s target has been replaced `plan`.
   - Fix the planner:
     -  NPC no longer cancels the day plan;
     - failed schedule request does not repeat every second;
     - the rules are reset when loading.

   Ready when:
   - e2e `SCENARIO=day`: Wine hears about lies away from the hero, and on the menu of his hour "appears to go chat with Malet on the pasture (about an hour.)". Option chosen, wine coming. If the hero is near, the step scene sounds 2; without a hero, Malet learns the fact;
   - no `pick_up`, `give_back`, `rest`, and `socialize` menus, tests updated;
   - measure the accuracy of the fast model on the new menu and the state length, as in the 4 step of the first wave.

7. **Extra training of a fast model - only if necessary.** S 2026-10-13 on dev-ubuntu work g8b (Next session completed g7 questioningly `voice`), so the next one is g9, and you have to learn it with you `voice`.  6 step measurement showed what you need: news and death in the menu of the hour g8b does not notice. Trained g9–g9d (2026-10-13, [tuning README](../decider-service/tuning/README.md#next-hour-class-question-do-g9g9d-2026-10-13)). Best is g9d, g8b training with her as a teacher on the lines of Gothic menu of the day reads (P(chat) news - without cause +0,49, `do` is true 88%), voice and cards at the level g8b; on 76 summation 0,5 — 91% against 96% (4 scenes three of them are on the verge of g8b).  2026-10-13 — g9e, same recipe plus new lines of voice. The day's still on it; the 2026-10-13 menu is still used by default (`--no-apply-day` is shadow). Scenes are taken from 1–6 step tracks and synthetics. Two-pass markup and referee, learning on dev-ubuntu in agreed window.

   It is done when one of the two is completed:
   - there is a g8b and g9 table by category; no category has been more than 2 p.; wave scenarios with `DECIDER_URL` pass; menu out of the shadows;
   - or written "g8b is enough" with numbers.

At each step, regression is performed in all e2e: `m5e`, `rescue`, `graph`, `lie`, `repair`, `vlie`, `vcheck`, `rumor`, `amends`, `m6`, `see`, `seen`, `deal`, `debt`, `amends_deal` and Second Wave Scenarios from Past Steps.

## Done: initiative

2026-10-13,  1 second wave. Protocol old, v12; the bridge was only counted in `story_eval` and `Npc_CheckInfo`. Code: [concerns.py](../server/src/gothic_ai/concerns.py), [initiative.py](../server/src/gothic_ai/initiative.py), [bodies.py](../server/src/gothic_ai/bodies.py), [storyguard.py](../server/src/gothic_ai/storyguard.py), traps in [planner](../server/src/gothic_ai/brain/planner.py).

- **The worries are only from the chronicle:** the debt of the hero came out or goes out today, lies are revealed and not forgiven. The main concern is the desire for NPC for a fast model ("What you want:")... if the spoken model does not set its own. The desire that is put for a lie ends with it: after forgiveness, NPC does not fit for it.
- **Whether or not to go, the fast model decides** (`approach_talk`): character-card. Code only insures:
  - not in dialogue or video, not when the hero talks to another, not in a dream, not out of ear, not two at once;
  - story NPC and the guards of the passage (14 in the graph: gate, ship, Talamon, Lares...) do not leave the place; the first to speak is only if the hero is already in 5 m;
  - the game is the first to speak (`Npc_CheckInfo`, with director's dialogues);
  - on one occasion, no more than once in a game hour; the fast model sees "You already spoke to the hero about it today at 10:03"is a new character.
- **Approach.** The body goes to the hero, the code awaits the end of the action id ([bodies.py](../server/src/gothic_ai/bodies.py)). Previous NPC becomes the interlocutor: the phrase of the hero without a name goes to him. The conversational model writes the first words about - one challenge from the budget, with conversation tools, a deal among them. If the hero spoke first while NPC was walking, there is no call: NPC just knows why it was going.
- **Fact fact `initiative`:** who, what, where, who saw.
- **Planner decisions** written in the track with texts of variants (`type: brain`): data for further training.
- **After the deal** NPC he can withdraw the wish he has granted (`set_intent`), otherwise he would come to demand the already given wish.

**Measurement g7** ([initiative_probe.py](../evals/npc-decisions/initiative_probe.py), P(`approach_talk`),  8 average):

| NPC | bothersomeness | for no reason | debt |
|---|---|---|---|
| Bronco | 5 | 0,08 | 0,72 |
| cantard | 5 | 0,77 | 0,95 |
| Hilda | 4 | 0,19 | 0,97 |
| mallet | 3 | 0,11 | 0,90 |
| Lobart | 2 | 0,02 | 0,87 |
| nahar | 2 | 0,13 | 0,95 |

With overdue debt, everyone is suitable: for their money, a sullen Lobart will also suit. For no reason, the character is visible: Kantar, who himself starts deals, fits, the rest are rarely. Intrusiveness will affect repetitions and words; no separate phrase for a fast model.

Verified:
- 290 auto tests, including 17 on the initiative;
- `SCENARIO=initiative` — 8 from 8, and also with live g7 and `gpt-6.1-sol`. Lobart came up with 13 himself "with: You promised to return my 25 gold yesterday. The time has passed and I haven't seen the money. Let's return - I don't need new promises." Then the deal "Debt: 25 gold", and after it: "Here's the settlement. Next time, return on time – I can count" my coins. Hilda with an unplayed greeting is not suitable: the first says the game;
- the first live run: model added debt to `hero_gives` again, and the hero would pay 50. Now the description of `repay` it is forbidden, and the outcome of the transaction calls the total amount.
- regression: all 25 e2e, including `seen`, `deal`, `debt`, `amends_deal`, `rescue` and `rescue_self`.

How to do: 8 of code readers, 3 of plan, 3 judges and synthesis; 5 the parts were written in parallel, each has its own review. Three full-step reviewers found 13 comments, all corrected. The bridge did not allow `Npc_CheckInfo` to enter the `story_eval`; permanent important dialogues (lease, fines) are not taken into account; the desire for lies is forgiven; the approach broke when the hero spoke first.

## Done: Two in front of a hero

2026-10-13, second wave 2 step, v15 protocol (above v14 line placeholders). Code: [gossip.py](../server/src/gothic_ai/gossip.py), scene player in [dialogue.py](../server/src/gothic_ai/dialogue.py), hearing passage in [social.py](../server/src/gothic_ai/social.py). Bridge: `say.to`, `hush.line`, `npc_act give` from NPC to NPC, `start_activity` with a message of arrival, debugging `npc_goto` ([protocol.md](protocol.md)).

- **What is transmitted decides the code, as before** (`Rumors.spread`): who and by what lot. The scene is only how it looks, by what the hero hears:
  - **word-word** — both in 15 m from the hero: one call `gpt-6.1-sol` writes 2–4 lines ( `lines` tool), they sound in turn, each addressed to the interlocutor, with their own voices;
  - **see, but not hear** — turns to each other and native lines of the game chatter, without a model;
  - **farther** — just a fact, as before.
- **First, the fact** `rumor` (`how: talked`), word-word. Trust, deals and payback read it as before.
- **Wait.** If the bodies are busy (the hero is talking to one of them, someone is talking or going to the hero, there is a dialogue of the game), the live passage waits for the duration of their meeting, but not longer than the game hour; then remains a fact.
- **Speakers held for stage time.** Otherwise, the routine turns them to their points, and their own chatter interrupts our lines (tests 1 and 5). Guards are not kept on duty and guides are not kept.  NPC storylines talk, but don't walk.
- **The hero interrupts, both of them fall silent**; his next sentence without a name goes to one of them. Witnesses in 10 m remember what they heard.
- **Budget for two at once**, taken right before the scene is recorded.
- **Second reason:** two friends see each other next to a hero. New `talk_to` fast model question is set in the shadows (track only), decides the lot of rumors.
- **Voices.** Five NPC scenes have their own voice descriptions; female voices by actor number (16, 17). Voice height on VoxCPM: Lobart 84 Hz, Hilda 159, Wine 135, Malet 111, Andre 132.
- **Along the way:**
  - cache of facts chronicle (previously the whole branch was dealt with at each turn);
  - A line that didn’t start with 20 s no longer keeps NPC "talking": away from the hero, the game doesn’t start line.

**engine test in the test environment** ([scripts/bench/probe-*.bench](../scripts/bench)):
1. **Pair in `ZS_SMALLTALK`** stands facing each other and speaks in turn about once in 4 s a s. Free their chatter interrupts our cue in 5 cases from 5 captured - no.
2. **`ZS_GUIDE_PLAYER`** unchecked: Malet immediately began his important dialogue with the hero. The conductor needs `skip_important` (step 4).
3. **NPC  60 m from the hero walk:** The wine passed 45 m for 50 c and came.
4. **Approached NPC:** Lobart hasn't started the scripting dialogue; Hilda from the stove did not reach - not checked.
5. **`say.to`:** the speaker turns to the other person, and both look at each other. Free Lobart a second after the line turns away to his point, captured - no.
6. **Hilda by the stove:** the free one does not turn, but looks; then he pulls it up from the slab, and then he turns.
7. **chatter from afar** not fully tested; the voice is only heard up to 20 m.

Verified:
- 379 autotests, including 27 on stage;
- `SCENARIO=gossip` — 27 from 27, and with live `gpt-6.1-sol` and VoxCPM — 27 from 27. Lobart: This "stranger claimed to have removed the turnip field. Today he caught him: not a turnip out of twenty, and the work" is supposedly "done! Others work, and he makes us fools." Lobart: "I won't believe him anymore." To the hero's question "what was whispered about" Hilda: "On your lies! Lobart says you assured him you took the turnips out, and you didn't pick anything up. Until you obey him, I'm not going to trust you with anything.";
- test bench frame (`scripts/bench.sh gossip` with `serve --scenario gossip_demo`): Hilda's gaze on Lobart — 5°;
- regression – all 26 scenarios e2e.

Not included (in a separate 2b step): votes in all 183 cards are `voice` field and around 183 votes VoxCPM.

## Done: witness

2026-10-13,  3 second wave. Protocol old. Code: [witnesses.py](../server/src/gothic_ai/witnesses.py); line-c `catch_lie` — [sightings.py](../server/src/gothic_ai/sightings.py).

**Tool `ask_witness{who, said, about?}`** talk-model. `said` — the words of the hero that NPC checks; the code confirms what the hero said. Who can I ask, I can see in the scenery:

> Whomever you know can be asked about the hero (ask_witness):
> - Wine is near, in 9 m: you will call out
> - Malet in 35 m: you will come and ask
> - You will be asked about it when (you meet today 16:00)

Familiars: those with whom NPC meets or does business, and people of his order; live. Who saw the hero, NPC does not know: there is no hint in the list. As you say, it depends on the distance:
- **(near 15 m)** — NPC waves "come here", the witness comes up and answers aloud with his voice, if the hero hears him and has a budget. Then the questioner answers. Just two model calls;
- **distance (up to 60 m)** — NPC he comes to the witness and returns as if in `check_claim`. If they don't find a way, but they're within the range of the call, they'll still ask;
- **farther** — they will ask you about their next meeting not the one (they are currently meeting). The answer is fact and memory, without a model challenge. If the witness saw the hero, it is the concern of the questioner on 12 game hours: he can approach the hero himself (step 1). Once, after talking to her, care goes away.

 NPC storylines, who are in office and those we already hold (follows the hero, is busy), are not called or taken away. A sleeping, fighting or speaking witness refuses with a reason. The same question to the same witness within an hour gives the same answer without new challenges.

**The answer is code.** Without cover, the witness tells only what he saw (memory of what he saw, step 6 of the first wave), a day before the words of the hero, and nothing after them. No truth, no rumours. I have not seen it, and it is worth lying.

The third wave 6 layer adds `about`: the name of another NPC from the setting, other than the hero. The parameter is optional in meaning; strict circuit requires a field with a string or `null` for the former question about the hero, old calls without a field are also accepted. The witness describes the `npc_crime` of the culprit and the named man’s own `Sightings` in the ±1 game hour window around the case under discussion, no later than the hero’s words; if not, one day before the words of the hero. The item is saved in `testimony.about` and line "C:"Hilda saw Malak by your chest this morning".  NPC witness tells the truth; the cover and fear of the 1 layer are only for the hero. Previous `--no-npc-crimes` and `--no-crimes` are removed `about`. Testing of someone else’s guilt and setup – [layer 6](npc-wave3.md#how-it-works-now), `frame` scenario: three final runs in a row **43/43**. Neighboring `witness` passed **13/13**; full pytest  Ryzen — **2981 passed, 14 skipped**.

 `testimony`: Who asked, who answered, what the hero said, and when he said it, what the witness saw (`saw`) and what he said (`told`). Covering up the deal `cover` or fear keeps the truth in the `saw`/`crime_saw`but hiding it in `told`/`crime_told`; the alibis are a separate line "C" without evidence. Catching the same words in another way records `exposed` and personal memory of a lying witness ([layer 1](npc-wave3.md#how-it-works-now)). The answer becomes a line C1What "other people told you about the hero from (their words, you yourself did not see it)".

**Catch** could `catch_lie`number C1I have to admit that the hero said that. Words that were asked by a distant witness count even when they left the last lines of the hero. Author's decision: according to the witness - as difficult as with his own eyes. This is a full `caught` "learned from the words: Wine ..." with fields `witness` and `testimony`, then the old chain: trust, alertness, hearing, repayment. If the witness of the hero did not see, `catch_lie` deflects: "nothing to catch".

Along the way:
-  id places appeared in the meetings records (`place_ids`);
- the same lie cannot be caught twice and after downloading;
- the lie in words in the transaction and cares "sounds said "... and this is not" true – just as in the step branch 2;
- while NPC goes to the witness (or checks the words in `check_claim`), the conversation with the hero does not end as "the hero is gone".

Verified:
- 10 auto Tests: A Witness Is Being Indicted Nearby; seeless; refusal; long-term question, loading, care and its end in time and capture; budget; foot and back; witness interrupted by hero; the meeting that is going on now is not the same;
- `SCENARIO=witness` — 10 from 10. In 8:00 Wine in the Field Sees Hero, Lobart No. An hour and a half later, the hero approaches Lobart and lies. Lobart: "Wine! Come here. Did you see him this" morning? - The wine fits in at 1,8 m: He "was here in the morning, on the farm.". Lobart catches "with words," alert, trust. Wattress, which is far away, Lobart asks when meeting in 16:00: the answer comes by fact, without calling the model. I haven't seen the hero's wattress, and the lie is worth it;
- live `gpt-6.1-sol`, three runs:
  - when Lobart stood in front of him for a long time, he caught the lie with his "own eyes: I have seen you here for ten minutes". The scene was corrected: the hero is only fit to say;
  - lobart is indifferent ("to lying without a"bet) I was in town all morning: "I don’t care about your walks around the city". But on "Ask Watras," he himself asked a distant question;
  - A bet alibi I wasn't ("the one who stomped your turnips this morning - I was in town all morning"). I didn’t "see who was stomping on the turnip myself, so I won’t blame you". He "went to him" and returned to him: Wine "saw you in my fields at eight in the morning and later. So you lied about "all morning in town"! Whether you have trampled or not, I don’t know, but don’t lie to" me `caught` as Wine says. 8 from 8.

How did they do: 3 reader code, 2 sketch on feature, critic. Then adversarial code review: 4 angle, each find rechecked by a skeptic. 25 confirmed comments, all corrected. Main ones:
- the witness's answer, interrupted by the hero, ended the whole task;
- the "flag was removed" from a witness with whom the hero is already speaking;
- the window of testimony of a distant witness was considered from the meeting, not from the words of the hero;
- the long-distance response has not expired;
- the conversation ended while NPC went to the witness.

Not in:
- confirmation of the hero’s words as true in `claim`: Lies with words have no bid to count;
- "seeing him" (kill `monster_killed` and `murder`): a separate step, along with the crimes;
- the lie and the lie are made out of fear [third-wave 1 layer](npc-wave3.md#how-it-works-now);
- `call{кто}` as the action of a fast model: while the occultation is part `ask_witness`.

Observation: from house to yard bridge finds no way beyond 60 s (Hilda by the stove, Lobart in the yard). The witness shall then answer from the place, if within the call-out.

## Done: household

2026-10-13,  6 second wave. Protocol old, v15. Code [daylife.py](../server/src/gothic_ai/daylife.py)menu of the hour [brain/day.py](../server/src/gothic_ai/brain/day.py)question `do` in [planner](../server/src/gothic_ai/brain/planner.py)The end of the repressed action in [bodies.py](../server/src/gothic_ai/bodies.py).

- **Menu of the hour `do`:** "as usual", hiking for cares (no more than two), other activities of your routine and habits - no more 8 options. Each option has a place on the book of places and duration ("about an hour"). The model reads short keys (`keep_routine`, `a1`, `h2`, `chat`, `pray`, `tavern`), stable tracks id (`routine:ZS_SIT_BENCH@…`, `chat:BAU_954_MALETH`).
- **Domestic care** they are taken from the chronicle and live only in the menu, not in the desire for NPC: no one approaches the hero about prayer.
  - **Fresh news** — if the date of the meeting was missed today, he is not asleep, within reach (120 m) and their schedules will not bring them together and so on in the next hour.
  - **Death seen** A friend (new `death_seen` fact in NPC) is to pray to Innos at the nearest free place of prayer.
  - **Loss** (the hero lured the reward or did not return the) debt – drink in the tavern.
- **Code insures:**
  - on post, accompanied and in a dream there is no question;
  -  NPC remains in place: only "as usual", the habit is the same, another occupation at the same point;
  - no sleep, fasting, speeches, chatter without a companion, practice with a sword and the occupation in which NPC already has;
  - the place is free if there are fewer people in the routine there now and there are fewer trips there than it accommodates;
  -  06:00 to 21:00 only, robbers don't pray or drink in taverns.
- **Hiking.** The chosen hike leads to `DayDesk`: holds the place, leads the body (`start_activity` with `arrive`) and does not give the planner other actions on it. The news on the spot passes by the lot of code (`how: visited`); when a hero is a step scene 2. Each trip leaves the fact of `day`: who, what, to whom, why, where, how much, what ended, who saw. The missing one is just a log entry, care will return in the next hour. Fighting or running on the road displaces the hike immediately, not through 240 s the.
- **Shadow.**  2026-10-13 `--apply-day` is enabled by default: only applicable `do`. With `--no-apply-day`, the scheduler sends one request with two questions: the old `plan` applies, `do` is only written to the track (`why: shadow`, with what has been done `plan`).
- **Planner:**  NPC no longer cancels the day plan; the unsuccessful schedule request is repeated with pauses of 10, 30, 120, 300 s, rather than every second; the schedules are reset when downloaded and updated once in 10 minutes.

**Freeze on g8b** ([day_probe.py](../evals/npc-decisions/day_probe.py), pass rule written before run in [README](../evals/npc-decisions/README.md#read-menu-of-the-hour-wave-2-step-6), report — [preds/day-g8b.md](../evals/npc-decisions/preds/day-g8b.md)). 31 NPC, 249  169 with a question;  `gpt-6.1-sol` in two passes (the menu is straight and turned), consent 90%.

| rule | final | significance |
|---|---|---|
| 1. menu faultless | yes | 100% |
| 2.  `do` p95 ≤ 700 characters | yes | 440 sign; 99 / 166 / 201 token (p50 / p95 / max) in the old `plan` 86 / 143 / 143 |
| 3. two questions no longer than one + 15 ms | yes | +4 ms (27 vs. 23 ms, p50) |
| 4. P(chat): news - for no reason ≥ 0.15 | no | −0.01 (0.29 and 0.29) |
| 5. precision `do` ≥ 75% | no | 52%;  82%, 6% news, 26% death, loss 44% |
| 5. `do` not worse than `plan` − 2 p. | no | −20 pp. (61% vs. 81% on general lines) |
| 6. same choice with the reversed menu ≥ 85% | yes | 92% |

Menus remain in the shadows, `--apply-day` not included.
- The reason in the text of the g8b variant is not read: "go to Malet ... to tell the news" she chooses as rarely as the same hike without a reason. Prayer after the death of a friend almost does not choose (P 0.21).
- The tavern is chosen after the loss (P 0.79, 19 from 23), but in these lines it is possible to take care of the hero’s lies.
-  `plan` g8b has not been measured or studied. Measurement lines and shadow tracks from the game - step material 7; NPC we don't take measurements in training.

**e2e `SCENARIO=day`** — 25 from 25, with live g8b 27 from 27. Wine's decision in the script is fixed, and its own answer is fixed g8b it says, "as usual," P(chat) 0.33 and 0.34.
- Lobart catches the hero, Wine hears it away from him.
- The menu of the hour is exactly two options: "As usual" and "go to Malet on the road from Lobart's farm to Khorinis to tell the news: the hero lied to Lobart (about an hour)", 61 minute.
- **Next to the hero.** The wine goes 56 m to Malet (72 s), they speak with the scene of the 2 step in three lines, each other and aloud. Malet has the fact of `how: talked`, and the campaign – the fact of `day`, which the hero saw.
- **Far from the hero.** After downloading the same hike ends with the fact of `how: visited`, without lines and without calling the model.
- Post-loading procedures are asked again; for no more than three requests for a NPC.

## Done: conductor

2026-10-16,  4 step of the second wave, half `lead`.  v38 protocol: tempo in `go_to_waypoint` ([protocol.md](protocol.md#action)). Code: [guide.py](../server/src/gothic_ai/guide.py), Terms of the Transaction — [deals.py](../server/src/gothic_ai/deals.py).

- **Wires are a condition of the deal** `lead`: id  `where` or its name. Greedy takes the fee, good leads for free, but the hero still agrees with the keys Y. In the window: "Holds: Lobart farm mill".
- **Where to go:**
  - commonplace;
  - and in their place, they are in the order NPC;
  - into another’s house – only before the (entrance entrance and side outside knows the map of places M3): "Lobart's house, to the entrance";
  - not further than 800 m; you can’t lead where they are already.
- **Who's not leading:** story NPC (Larez, Xardas), guards on the post, the one who is already being scripted or who is accompanying the hero (`ZS_GUIDE…`, `ZS_FOLLOW…` in routine or now), the companion - he goes first in the field `go_to`. Refusal comes with a reason. Whoever can lead, the situation says: You can take "the hero to the place ... Where is the place and how to go there. — where".
- **Path.** The body holds as long as the wires last (talk.py, as an errand: a conversation awaits them). NPC he walks the network of paths at the pace of the hero (`pace: hero`): runs while he runs. Answers the hero on the move, gestures of conversation do not knock the way.
- **A retarded hero.** If the hero is further 12 m behind (and further away from the place than NPC), the conductor stops, turns and calls him. Calls no more than twice for the road, waits for a minute. He's coming, he's going. He doesn’t come back, he goes back to his business and remembers it.
- **Come here.** NPC he waits for the hero to come, turns around and says, "Here's Lobart's mill, here we go.". If the conversation is ongoing, NPC stands by until it is over. The fact of the `led` chronicle: who, where, on what transaction, what ended (`arrived`, `lost`, `failed`, `taken`), when.
- **Stuck.** Six seconds without moving: Returns to the nearest point of the network and builds a path again. After two times like that, he says there's no road.
- **Along the way, free points.** Go to the free point of place (`FP_…`) is impossible: it is not in the network of paths, and the engine goes to it straight. So Malet rested on the fence of the pasture, although on the way to the mill 110 m. Now both the conductor and the companion's `go_to` go only to the network points (`Place.waynet`).  74 places have only free points, the bridge leads to them to the nearest point of the network.

Verified:
- 7  `test_guide.py` test, v38 test in `test_protocol.py`;
- e2e `SCENARIO=lead` — 5 from 5 scripted 5 from 5 lively `gpt-6.1-sol`. Live Malet: "To the mill? " `where` - "All right, I'll take you to Lobart's Mill. I have to go back to the sheep. - I have to" go back to the sheep Y lead. The hero was called: "Hey, where are you going?? Come to my voice, I'm waiting for you here!". At the mill: "Here comes Lobart's mill, come. And I have to go back to look after the sheep. At" the pace of the hero runs about 2,9 m / s, step went 0,85 m / s.

Not included: meetings (`meet`) - the next step; conductor-frame.

## Done: meetings

2026-10-16,  4 step of the second wave, half `meet`. Protocol v38: `start_activity.place` ([protocol.md](protocol.md#action)). Code: [meetings.py](../server/src/gothic_ai/meetings.py), Terms of the Transaction — [deals.py](../server/src/gothic_ai/deals.py).

- **Meeting - condition of the deal** `meet`: where (place, as in the conductor), day and hour in fields (day - as in the environment, "Time: N day"), how many hours NPC waits (1–4). Hero gives keyboards a word Y. In the window: "Meeting: at the field in front of the city gate, day 2, 06:00–07:00". The game diary begins the theme "Meeting: Malet, 2 day": came - success, did not come - failure.
- **Who and where** — as a guide: plot, guards, accompanying and companions of meetings are not appointed; door-house; not further than 800 m. Time - no earlier than after 10 game minutes and no longer than three days; two meetings of the same NPC do not overlap.
- **Meeting is run by a server, not saved.** In advance, with a margin for the road (the path along the network of tracks is about one and a half times longer than the straight line, plus 15 minutes), it gives a NPC `start_activity` at the reference point of the place: NPC goes there and stands cross-armed until the end of the term. Interrupted (conversation, fight, download) - gives again, up to three times. Refusing to "conversate" an attempt is not considered. The body planner does not give such NPC other things. `routine_add`  `set_routine` is not used.
- **Point of reference.** Each place in the book now has a reference point - the point of the network of paths closest to its middle: its own, and in 76 places where there are only free points - the nearest in the world ([places.py](../server/src/gothic_ai/places.py), field `anchor`). The field in front of the city gate is `NW_FARM1_PATH_CITY_05_B`, a meter from the middle.
- **I came** —  8 m from waiting NPC, not earlier than half an hour: the fact of `meet_kept`, and NPC speaks first, as on its own initiative (step 1).
- **Didn't come** — by the end of the term: broken word as unpaid debt.  `broken` with `promise: meet`, NPC no longer takes his word for it ("promised to come to the meeting ... rather than come"), rumor of no-show goes on.  `meet_missed` care - an excuse to approach the hero with a reproach. Once: Once NPC told him about it, she leaves. The way things go is by now.
- **I didn't get it myself NPC** — the hero's word is unbroken, the fact `meet_failed`.
- **A hero's dream.** When the clock jumps forward (the hero is asleep, `Wld_SetTime`), the engine immediately puts all NPC on their order points (`World::setDayTime`), and the NPC meeting points too. The server notices the jump: the game clock has gone farther than the past real time allows (more than on 45 game minutes). The world has lived in this time, so:
  - if NPC is already in place by this hour, it is immediately in place (`start_activity` with `place`), without a path;
  - if the meeting ended during sleep, NPC waited for it, and the hero overslept: his word is broken.
- **After loading** the meetings are read from the chronicle again.

Verified:
- 8  `test_meetings.py` tests (two are the hero’s dream), reference points in the `test_places.py`;
- e2e `SCENARIO=meet` — the clock jumps beyond Malet's output, 25 minutes to an hour, as in a dream, and he immediately stands still (on Ryzen: in 04:40, a meter from the point); 5 from 5 with a scripted model. Live runs with `gpt-6.1-sol` — 5 from 5, before going to sleep, when Malet walked by himself. The living Malet first asked what it was about: "For the sake of empty chatter, I will not leave sheep at dawn". When he heard about the bandits, he agreed: "OK, I’ll meet you tomorrow at six in the morning at the field in front of the city gate. I will wait an hour, then I will return to the" sheep the first one to say, "You came as promised. We'll just deal with wolves first, we're not talking about them now!";
- e2e `SCENARIO=meet_missed` — hours before the exit, Malet goes to the place himself; 6 from 6 scripted 6 from 6 lively `gpt-6.1-sol`. Live Malet, when the hero came after the absence: I "waited for you for an hour at the field. He asked me to meet without any ears, but I didn’t bother to come! What do you want now?"

Not included: Forgive the non-appearance of a deal (like a lie, `forgive`) - the next step; conductor-frame.

## Done: errands

2026-10-16,  5 second wave.  v39 protocol: `mission` flag on item in inventory, `npc_act give` failure on mission item, `give` effect on NPC to NPC ([protocol.md](protocol.md)). Code: [errands.py](../server/src/gothic_ai/errands.py), hearing transmission - `Rumors.tell` to [social.py](../server/src/gothic_ai/social.py).

- **Tool `plan`** the conversational model `do` — `tell` (to tell the story of a hero that he does not know) `give` (take the item from the inventory) `who` – to whom (name or id, first among acquaintances), when to leave – day and hour, like a meeting, or day 0 – now. One open commission for NPC.  NPC story, guards on post, escorts and companions do not take orders (the same check as the conductor).
- **Steps build code.** Where to go – the addressee’s point of order at the time of arrival (`Social.spot`), the free point is replaced by the reference point of the place. Travel time - like a meeting: straight × 1,5, 3 m per game minute.
- **Next to the hero, the body really goes.** "Nearby:" A hero in 60 m from NPC at the time of exit or from where he is going. NPC goes there (`start_activity` with `arrive`), searches for a destination in 15 m (`story_nearby`) and tells `how: told`; if both are in sight of the hero - a scene of two voices, as in rumors (step 2). The thing gives `npc_act give`: it comes, it turns, it gives. The NPC Body Planner is not touched on the way.
- **Away, a fact.** The body does not go out of order, the model is not called. The minute NPC is in place, it's written a hearing or transmission (`story_effect give` to NPC, `check` - it has everything). The leap of the clock (sleep) leads there: the world lived during this time.
- **Fork is solved by code.** The addressee is not in place: the story hears another of his guild in 15 m in (the distance - according to the schedules, and he does not sleep).  NPC waits until 20 game minutes and throws: note in memory. If you don't carry it, it's `errand_failed` 's concern for the rest of the day: NPC can tell the hero that it didn't work out. The question of a fast model at the fork is not yet asked.
- **What you don't give:** mission subject (bridge flies flag, v39, and fails itself); what the plot graph checks for a specific NPC (`Npc_HasItems` on NPC, not the hero) except gold – it is checked by 74 dialogue;  NPC (stories they don't take orders).
- **The facts:** `goal`, `goal_done` (`to`, `how`: near/far/knew, `instead_of`), `goal_failed` (`why`), `gave` (who, who, what, where, `seen_by`). After loading, orders are read from the chronicle.

Verified:
- 10  `test_errands.py` test, v39 test in `test_protocol.py`;
- e2e on Ryzen with a scripted model:
  - `errand` — 6 from 6Lobart, having caught the hero, "puts himself tomorrow in the morning" to will you tell "someone? 7:00 tell Andre". The night passes by a leap of hours, the hero waits at the barracks. Lobart himself walks from the farm, about 6 minutes of real time, stands a meter from Andre's point and tells when the hero is in the room.  `how: told`, `goal_done`, two-voice scene: "Andre, listen. This man lied to me about" his "turnip? I remember". Wulfgar heard the scene next to him;
  - `errand_fork` — 6  6: Andre is led away before Lobart arrives, story heard by Wolfgar (`instead_of`);
  - `errand_far` — 6  6: Hero at the Tower; no one goes to 7:00, Lobart's body stays a meter away from the routine. In 08:55, when he would have walked (from the farm almost two hours walk), there is a rumor. Model's not called;
  - `errand_give` — 4  4: Hilda went out to Lobart herself and gave her 25 gold (she has −25, he has +25, fact `gave`); kantar's letter rejected: "A letter is a thing for a task: such do not give".
- Complete pytest on Ryzen: 891 passed 3 missed.

Not included: the question of a fast model at the fork.

### Live Testing of the Second Wave

2026-10-16, Mac, `LLM=chatgpt` (`gpt-6.1-sol`), lines of their models:
- `lead` — 5 from 5. To "Malet, take me to the mill," he replies, To "the mill.? Let me remember where she is. She's not far from Lobart Farm. I can do it if you follow me,"and offers a deal with the way. The hero calls out, Hey, "you're going to the mill or not? I'm here, come closer, and let's move on". At the mill: "Here we go, this is Lobart's mill. I gotta get back to the sheep". Speed 3,4 m/s, the hero runs.
  - Found and corrected: a live remark "Follow me..." sounds seconds, and the game begins to move after it. The guide’s guard considered this standing a stuck place, and Malet did not stop waiting for the straggled hero. Now, while the line is heard, the watchman's watch is standing.
- `meet` — 5 from 5.
  - At dawn I must watch for the "sheep, and I am not going to go to the city gates for the sake of other people's secrets".
  - To "I know where the bandits hide" agrees: If it’s "about bandits, I will come: they do not give our sheep rest. I suggest we meet tomorrow at six in the morning at the field in front of the city gate; I'll wait an hour, then I'll go back to the herd".
  - At the meeting: "I came as promised. Tell me where these bastards are hiding and how many are there?"
  - In one run, the model first specified the hour ("Six o’clock will do?"), and the deal offered only after the hero’s response. The script in live mode now responds.
- `errand`: "lobart's character is not" going anywhere: I'm not going "to, but I don't promise to cover for you. Bring all twenty raps". He had a `plan` instrument. The script with a live model no longer decides for Lobart: whom and when to tell, he decides himself, and the script goes for his instruction.

## Plan: A Conversation of Several and a Picture of the World

Collected 2026-10-13 after the author's game with Cavalorne and bandits at the Xardas Tower. The companion already holds the hero's step, fights for him without orders and walks first (`go_to`): [npc-agent.md](npc-agent.md#companions-in-combat-and-the-go-there-command). Two big holes are visible from the same game.

**What's wrong now**
- **They say it all at once.** The phrase of the hero goes to one addressee, the rest in 10 m is written a "note You heard the hero say…". But the free NPC has a quick contour: the phrase next to it is an event `player_speech`. If his score is ≥ 2,5, the conversational model speaks for him, in parallel with the addressee. In 20:57:43, the "Bandit replied to Boys," listen... and immediately overhead Brago shouted, That's "him, that's right.! Hold him!".
- **NPC they don't hear each other.** The words of the hero are in the memory of those present, but not the lines of other NPC (except for rumor scenes). Brago didn't know what his partner had answered.
- **Model doesn't see the world.**
  - The "See:..." list goes without id, direction, or hostility.
  -  `set_intent` targets are taken from the engine snapshot: everything is in 15 m, visible or not.
  - There is no memory of what you saw except the hero and friends.
  - Map – only names of places around, without type and connections.
  - Inside Cavalorn Cave "'saw no one'" in 7–9 m from the bandits.
  - The model "was fighting" with the `NW_XARDAS_BANDITS_01` point and did not "understand"there,"forward, there".

**The author's decisions (2026-10-13)**
- Anyone present can wedge into the conversation - by nature, not only the one who was named or touched.
- No more 3 votes per phrase of the hero: the addressee and two more.
- Group response with one model call (mini-scene, as rumors) is not yet done, even for the crowd.
- The world picture collects code, no pictures. It's read by both models.

### A few conversations

B1. **General transcript.** The protocol doesn't change. ✅ 2026-10-14, [group.py](../server/src/gothic_ai/group.py).
   - A line from anyone NPC it is written in memory of all who stand in 15 m from him (`story_nearby`), as well as the words of "the hero: You heard the Bandit "say"to "the hero: …". You can hear only what is said: the hero’s severed answer is to the place of the cliff. No model challenge.
   - **The conversation becomes a group.** Participants – who the hero addressed and who spoke in it while they are 15 m from the hero. The conversation ends after 60 s no one said anything. In the atmosphere of the participant, the "line In conversation with the hero more: Brago, Cavalorne. Now he says Brago.".  NPC does not see itself in it, and it exists only if there are two or more participants.
   - Witnesses still remember what they heard. The support of the "deception" does not change: he lied at three – all three know.

   Ready when tests: the addressee's line in memory; setting; smacking away from the conversation. Done: 3 test in `test_group.py`.

B2. **One word at a time.** The protocol is unchanged 2026-10-14, [group.py](../server/src/gothic_ai/group.py),outcomes [below](#done-b2one-word-at-a-time).
   - We're talking one time. The first to the phrase of the hero answers the addressee. The course of the wedged begins as soon as the text of the previous one is ready (not its sound), and sounds after it. So each subsequent vote adds not 3–5 s but 1–2.
   - The participants’ urgent quick-circuit cues (the `player_speech` escalation of free NPC, like "Keep it!") don’t sound overhead, but stand in the same queue. The short sound-reaction ("Hmm", "What?!") is as it is now.
   - **Addressing several** ("Boys,"you "guys, all"of "you,"hey,"you "two is the"phrase) of the whole conversation. The first responds to the one who is looking at the hero, otherwise the main card (Brago is the leader), otherwise the closest one is to the hero.
   - Limit – 3 voices for the hero phrase. The hero's voice cuts off everyone, as it is now. The quota budget is taken for every vote.

   Ready when:
   - tests: Two people don’t speak at the same time; queue-waiting; "the boys" are leaving the group; no fourth vote; hero's voice cuts the line;
   - e2e `SCENARIO=group`: hero, Cavalorne and two bandits, model on the script. The lines are not superimposed, the second responds with a line of the first in history.

B3. **Who will wedge - by character.** ✅ 2026-10-14, [interject.py](../server/src/gothic_ai/interject.py), result [below](#done-b3who-will-wedge-on-character).
   - A new question of the fast `interject` model: the entrance card, attitude to the hero and to the speaker, what is said now; the answer is to be silent, say a word, or intervene seriously.
   - We ask each participant, except the addressee, when the text of the addressee is ready. One or two of the most confident people get the word.
   - Code only insures: voting limit, budget, no one wedges twice in a row.
   - All new all new (is included by default). Answers are written on the track; if the measurement in the test environment shows that the model does not distinguish characters, - additional training (teacher `gpt-6.1-sol`, as in the step 7 of the second wave).

   Ready when:
   - fake decider tests: confident, no more than two;
   - brago (sharp leader) wedged more often than the shy Bandit;
   - live run of the scene with bandits: not a bazaar, each has its own character.

B4. **NPC they talk to each other in conversation.** ✅ 2026-10-14,  v27, [group.py](../server/src/gothic_ai/group.py) protocol, results [below](#done-b4-npc-turn-to-each-other).
   - A line addressed to the participant by name ("Only touch him, Brago") is sent to him with the addressee (`say.to`, is with the person who is the recipient of the message v15). Talking people look at each other.
   - The one who is called upon to answer the question is the first to answer. It's also a voice, and it's considered to be at the limit 3.
   - Companion can be the first to pull out strangers, protecting the hero, bandits - to answer the companion.

   When e2e `group`: Cavalorn addresses Brago, he responds to him, not the hero; they both look at each other.

### The worldview

Continuation of [perception NPC](#perception-npc) of the first wave. Four layers, one structure for both models. In the situation there is a short summary, details - tools on request, changes - events.

M1. **I see it now.** Protocol v18. ✅ 2026-10-14: [perception.py](../server/src/gothic_ai/perception.py), [npcview.cpp](../Jivat/ai_bridge/npcview.cpp),outcomes [below](#done-m1i-see-now).
   - The bridge adds to `npc_view`:
     - each person is seen with his or her attitude and attitude (`Npc_GetAttitude`) toward this NPC and the hero;
     - where the hero looks and who is in focus.
   - The server writes "See" with id for purposes and direction from the hero’s gaze ("ahead of the"hero, "left of you,"behind "the hero’s back"). Writes the place where the visible stands ("at the entrance to the cave of")bandits, and the "label hostile".
   - ** `set_intent` goals are only visible and recently seen**, instead of all in 15 m in the picture.
   - Discover in the test environment why in the cave Cavalorn "saw no one" in 7–9 m: field of view of the head, beam, light.
   - Fast model gets 3–5 top points in English.

   Ready when:
   - rendering;
   - test bench: Cavalorn in cave sees both bandits;
   - e2e: "that bandit goes" to the target of the man the hero is looking at; "There" is allowed according to the view of the hero.

M2. **I saw it.** ✅ 2026-10-14, [sightings.py](../server/src/gothic_ai/sightings.py), result [below](#done-m2i-saw-it-recently).
   - The memory of what you see (`sightings.py`) expands from the hero and acquaintances to everything noticeable: armed, hostile, monsters, bodies. For each person, it is stored where, when and what he did.
   - In the situation: "Recently I saw: Brago and the bandit - in the cave of bandits, 2 minutes ago, sitting by the fire". Memory fades with time.
   - Recently seen goals: "go and deal with them" turns into `go_to` of their places and fight.

   Ready when:
   - test;
   - e2e: Cavalorn saw the bandits in the cave, came out, the hero says "the bandits, figure it out" – he goes there and beats them.

M3. **Place map.** ✅ 2026-10-15,  v32, [places.py](../server/src/gothic_ai/places.py), [whereabouts.py](../server/src/gothic_ai/whereabouts.py) protocol, results [below](#done-m3-map). Relyses on the 2 version of the 4 step of the second wave (backpoints) if it is by then; otherwise, we'll build it here.
   - Point unloading (`waypoints`, -devmode) gives and communication of the engine path network.
   - From connections, dots "under the roof" and names are collected:
     - type of place (cave, house, courtyard, road, camp, field, forest);
     - neighbourhood;
     - entrances - points on the border "under the roof / outside".
   - Type confirms the large model when marking up, we are viewing.
   - "Places near" with type and direction from the hero.  `where{место или кто}`: What NPC Knows and Sees.

   Ready when:
   - build-and-render;
   - book re-marked: the cave of bandits - "cave", the entrance to the stairs;
   - e2e "go into the cave" without a name of place.

M4. **I know.** ✅ 2026-10-15, the protocol has not changed, [lore.py](../server/src/gothic_ai/lore.py), results [below](#done-m4i-know).
   -  NPC from the story ([knowledge.py](../server/src/gothic_ai/knowledge.py)) is tied to places and people. A one-time offline passage of a large model on the topics of each NPC highlights "who – where – what". For example, Cavalorn knows from his dialogues that Brago's bandits are in a cave by the stairs.
   - In the situation get knowledge about the places nearby and about those who are visible.

   Ready when tests and manual checks on the top ten NPC; Cavalorne without a hint of the hero knows about the bandits in the cave.

### Done: M1I see now

2026-10-14, protocol v18.
- **What does he see with id, where and whose enemy.** "See, a stranger (id BDT_1014_BANDIT_L; 10 to the right of the hero, on the)side or behind you, the enemy" is you, standing, crossed hands; left and right are checked with the camera, as on the screen. Enemy - in relation to scripts (`Npc_GetAttitude`): "enemy to"you, "angry at you,"enemy with the hero". The fast model is the same in English "…10 m away, left of the hero, hostile to you".
- **The hero's look.** "The hero looks at: a stranger, in appearance a bandit (id BDT_1013_BANDIT_L)" .The one he looks at is the target, even if NPC does not see him: the hero points at him.
- **The goals of intention are only visible, just seen (60 s) and the one the hero is looking at**, not all in 15 m in the picture, the wall is not a wall. The point is no longer a target for a fight.
- **Notices near and out of sight:** closer to 15 m if there is nothing between them.
- **Why I didn’t see anyone "in Cavalorn Cave":** sight. He has a range of 20 m, bandits in 10–12 m. But from the middle of the cave (`NW_XARDAS_BANDITS_03`) they are covered by a bend: the beam does not pass even without taking into account the field of view (checked by script `NPC_CANSEENPC` and the rays are not visible `NPC_CANSEENPCFREELOS`). Therefore:
  - `go_to` now, "go in and look around": when it gets to the middle of the place, the companion goes around to four points until it sees someone, and only then says that there is a companion;
  - the person who comes does not turn to the hero: he stands face to face in place;
  - the bridge leads the next bypass: if he goes straight to the hero, but 2 with almost no shift (rested on a bend or wall), he goes along the network of paths to the nearest point, which is visible from the hero, and then again straight. So Cavalorn comes out of the cave to "follow me.".
- **Verified:** 3 new perception test and look "at test". e2e `SCENARIO=companion` — 11  11: Cavalorne, looking in the cave, sees Brago from his id; the bandit the hero looks at is his focus and goal. `SCENARIO=orders` — 7  8: "To me" by the tower, as with the bridge from the main.

### Done: B2one word at a time

2026-10-14, protocol unchanged.
- **One turn** ([group.py](../server/src/gothic_ai/group.py), `Floor` in [dialogue.py](../server/src/gothic_ai/dialogue.py)). The hero's phrase opens the round, the addressee in it is the first. Any other move of NPC in 15 m from the hero (escalation of the fast circuit, event that came) takes the next place.
  - He begins to think when those in front of him have a text. They are written in their hearts, and they are not written in their hearts `story_nearby`.
  - Each line of the book waits until the former are heard. Line length is taken from real TTS sound, not from text.
  - NPC  15 m from the hero in line does not stand up.
- **3 heroic.** The fourth move does not cause the model at all. The round ends with the following phrase of the hero or 5 from silence: shouting in a long fight does not rest on the limit.
- **The hero's voice cuts off everyone.** Press T or send a line: Speakers shut up, those who wait silent. The moves that ask for words while he speaks are waiting for his phrases (up to 15 s, after releasing the key - up to 3 s), and its addressee is still the first one.
- **Addressing several** — addressee 1a ([npc-agent.md](npc-agent.md)): "boys,"boys, "everyone, "you "all,"hey, "you two". The first responds the one who is looking at the hero, otherwise the main card (courage + annoyance: Brago 8, the rest of the bandits on 6), otherwise the closest. Companion - only if there is no one else besides companions. In a fight, the rule doesn't work: "Stop, guys!" - still the words to the attacker, not the order "Stop" Cavalorn.
- **Orders to companions** places in the queue does not hold: it does not respond to the course of the model.
- **Address next to the companion** (2026-10-18): "beat/kill/attack/urine/rubi..." receives a companion, the phrase is not transmitted to the beast and the tone is not evaluated. The target is a sight, otherwise the animal of the named kind closest to the hero from the fresh vision of the ("companion"wolves, "fly"); without a look, the beast that you would choose `beasts.py`. Without sight, name or current conversation, the companion hears normal speech within 10 m; the closest person to the hero retains priority. "Dogs", "boys", "boys", "men", "all" in front of people nearby leave the conversation of several, even if the hero has already spoken to the companion. If the hero calls NPC with him and he clearly agreed to go, the forgotten `set_intent follow_hero` is restored by both lines; A refusal, a condition, a promise for later and a conversation about a case without an invitation do not do this.
- **Verified:**
  - tests: two do not speak at the same time, the second thinks with the line of the first; screaming; there is no fourth voice, and long-range NPC is not waiting for the; hero's voice takes off queue; "the boys" are leaving the main; addressing a few in a fight and politely "you";
  - e2e `SCENARIO=group` — 4 from 4 (twice), with voiceover (TTS=fake). At the staircase to the tower, there's a hero, Cavalorne behind him, Brago and two bandits. "Boys, great!" without looking at anyone: Brago answers first. Three people ask for a word at once: the Bandit sounds, then the Cavalorne, each after the end of the previous voice. The bandit answers, already knowing Brago's words. The fourth is silent. Three votes for ~5 with "thinking" model on 0,5 s;
  - `companion` 11 from 11, `calm` 5 from 5.

### Done: B3who will wedge on character

2026-10-14, protocol unchanged.
- ** `interject` Question of the Fast Model** ([brain/reflex.py](../server/src/gothic_ai/brain/reflex.py)). Options: keep silent, insert a word, intervene seriously.
  - It is asked as soon as the addressee answered the hero.
  - Ask the 4 of the nearest 15 m from the hero: except for the answerer, except for those who fight and already speak.
  - At the entrance is a character line from the card, what NPC sees (hostility, acquaintances), his intention and what is said: the hero's phrase and the answer.
- **Who's talking** ([interject.py](../server/src/gothic_ai/interject.py)). P() = P (word) + P (intervene), from 0,75 - says (2026-10-18:  0,79 score from live game previously cut off by threshold 0,8). The word is given to one or two of the most willing, as many as three votes remain. "Word" is a short line without tools, "intervene" is a full swing from the top of the line `set_intent`.
- **Code only insures:** limit of votes (queue B2), budget, no one wedges in two rounds in a row, after a new phrase the hero of the old is not asked.
- **One Way to the Voice.** Free NPC no longer speaks itself next to the conversation because of the hero’s phrase alone ( `player_speech` escalation): it is now a matter of conversation. Danger, wolf, fight - still its fast contour.
- **Included by default**, `--no-interject` switch off. Answers - on the track (`question: interject`, with probabilities of all variants).
- **The wording of the question decides.** On "Others are talking right next to you. Do you join " g9e model allowed almost everyone to talk (P 0,90–0,98). It helped to say bluntly that the conversation was not with him and that they usually remain "silent hero is talking with someone else, not with you. Most people let others talk. Do you cut in?". For the phrase "all of you" - my question "…another answered him first… Do you add anything of your own?".
- **Measurement** ([interject_probe.py](../evals/npc-decisions/interject_probe.py), [final](../evals/npc-decisions/preds/interject-g9e.md)): 8 staircase scenes, model g9e.

  | | P(to speak, a)phrase to another | would have spoken | P, phrase |
  |---|---|---|---|
  | Brago (sharp leader) | 0,86 | 4 from 4 | 0,93 |
  | Cave Bandit (Suspicious) | 0,74 | 0 from 3 | 0,88 |
  | cavalorn | 0,64 | 0 from 4 | 0,94 |
  | Bandit by the stairs (fearful) | 0,55 | 0 from 4 | 0,88 |

  Brago is wedged much more often than shy (+0,31). How to intervene, the model also distinguishes: Brago often takes the conversation on himself, the rest insert the word. No further training is needed yet.
- **Address: A call is more important than a mention.** In the live run "Brago, I am looking for the one who robbed Cavalorne." went Cavalorna: both names are heard accurately, and the closest one won. Now the name that is called (in a separate word between commas) goes before the name inside the phrase, and "Boys, ..." – before the mentioned name.
- **Verified:**
  - fake decider tests: the most willing, no more than two, are wedged; silent; twice; budget-free, no words; the escalation of free NPC to one phrase of the hero is silent, and the wolf screams; A call is more important than a mention;
  - live run of `SCENARIO=interject` (chatgpt + g9e)"! How life is?":
    - Brago: "Why are you coming here? You need trouble?";
    - Cavalorne (0,92): "Keep your tongue, Brago - he's not alone, I'm with him.";
    - (0,83): "Brago, I wouldn't have to pick on that one - look at his armor!";
    - cave Bandit (0,74) Has Been Silent.

    One person answered the sentence, the others were silent.  3, 1, 1, none overlapped. In one of the runs Brago recognized Cavalorne and himself rushed at him - also on the card;
  - `group` 4 from 4.

### Done: M2I saw it recently

2026-10-14, protocol unchanged.
- **What's remembered** ([sightings.py](../server/src/gothic_ai/sightings.py)). Previously, the memory of the seen was kept only by the hero and friends by name. Now she's got some noticeable strangers in her:
  - body;
  - hostile to NPC or hero;
  - gun-wielding;
  - beast that attacks someone.

  Sheep on pasture and passers-by do not count. Each of them is a book of (what they have)done, and when they have done ("it, and when they") have done it NPC. The recording is stored in the memory of the save branch, as before: the download returns exactly what NPC saw before saving.
- **In the environment:** "Recently seen, now you can not see: - stranger (id BDT_1014_BANDIT_L) - today 08:19, 5 minutes ago - in a gangster cave under the stairs to the tower of Xardas; foe; gasnet" through 3 game hours (~12 minutes), in the line no more 5. Recall and they say, Where are "the bandits??".
- **Recently Seen - Purposes of Intent** ([perception.py](../server/src/gothic_ai/perception.py)), dead.
- **"There's bandits, figure it out".** A companion that was set on someone he can't see now goes where he last saw it ([orders.py](../server/src/gothic_ai/orders.py)). He walks around the spot until he sees the target, and only then does he attack.
- **`go_to` — any place in 80 m**, not just the six closest ones on the list. At the stairs, the bandits’ cave was the seventh, and "go to the cave first" was deviated.
- **Verified:**
  - tests: remembering a hostile stranger, not a sheep or passer-by; line situationally; destination; recall look-alike; loads and goes out; the companion goes where it saw and attacks; `go_to` seventh-place;
  - e2e `SCENARIO=remembers` — 4 from 4. Cavalorne enters the cave first and sees Brago, goes to the hero. He doesn’t see Brago there, but he remembers him id. On "Cavalorn, there's a gangster cave, deal with them." (screenplay model) he goes into the cave, goes around it, finds Brago and kills Brago;
  - `companion` 11 from 11.

### Done: M3, map

2026-10-15, protocol v32.
- **What the engine gives** ( `waypoints`, [protocol.md](protocol.md#place-map-v32))unloading: the network connections at each point and the engine sector below it.
  - Sectors are near caves and premises: a point in the sector is under the roof. Bandit cave - sector `S:BANCAVE01_…`.
  - Rays upwards are also unloaded, but they are not suitable for the roof: there are trees above the Cavalorne fire, and all five rays rest against the roof.
- **Reference book 2** ([places.py](../server/src/gothic_ai/places.py)).  388 places are the same names: they have been viewed before, and `--names` takes them from an old book. New:
  - **inside** — place where more than half of the points in the sector;
  - **entrances** — where the network of paths goes from a point in a sector to a point in the outside. The entrance belongs to the place inside, and if the sector comes to the points of the neighboring place – to the one who has this sector most. Side of entrance - place outside; if it still has its place, the network of paths goes further, to 8 steps. Cave of bandits: the "entrance is on the steps on the road from the tower of Xardas". The entrances were found at 68 places "inside" from the 100. The rest of the network of paths does not go inside, there are only free points;
  - **neighbourhood** — places that connect the network of paths;
  - **species** — cave, house, courtyard, street, road, camp, field, forest, shore or terrain. Code guesses it by sector and point names, `gpt-6.1-sol` confirms: 10 calls, fixed around 150 guesses. Garada forge - house, Cavalorna fire - camp, sewerage - cave, forest along the paths - forest. The invented model of the genus is not taken, there is a guess;
  - **cave-busting.** A small place entirely in a sector of a cave, where no one lives and which is not a cave by the names of the dots, becomes part of this cave. `WP_XXX_ADD_*` — passage in the cave of bandits, and used to be a "platform by the road under the stairs to the tower". So merged 4 places: places now 384.
- **"Companion" locations** ([orders.py](../server/src/gothic_ai/orders.py)): genus, distance, side from the hero and entrance. "XARDAS_BANDITS – the cave of bandits under the stairs to the tower of Xardas: cave, 16 m, behind the hero’s back; entrance - on the steps on the road from the tower of Xardas".
  - The party is considered to be `player.ahead` and `right` from the photo (v32): as in the visible people in M1, corrected for camera. To the place inside it is counted from its entrance.
  - Distance: to the nearest entrance or to the middle of the place.
  - In addition to the six nearest places, the list includes the nearest place of each other kind. At the campfire of Cavalorne, the bandits’ cave is now visible (44 m), although it is closer to six places.
- **`where{что}`** ([whereabouts.py](../server/src/gothic_ai/whereabouts.py)) — all NPCif there is a book. What NPC knows about a place or person.
  - The location is searched by id, by name ("cave by the waterfall") or by genus ("cave" - the nearest cave in 200 m). Answer: the genus, how much is before it and in which direction from the hero, where is the entrance, what places are nearby, who NPC saw there.
  - A person is in sight or where NPC last saw him (memory of what he saw), and this is the place.
- **Verified:**
  - build tests (sector, input and side thereof, neighbors, merger, birth from model) and render tests (nearest of each kind, sides, location string, `where` by genus, name, id and person); book: the cave of bandits - a cave with an entrance on the steps, the fire of Cavalorne - a camp outside the sector;
  - e2e `SCENARIO=cave`, the model of the script - 4 from 4. Cavalorn walks with a hero to the steps; in his "Places near" the cave of bandits with a family, side and entrance; `where{пещера}` finds her; "Go into the cave" he enters it;
  - it is also a live model (`LLM=chatgpt`) — 4 from the 4. No one tells the name of the place. On "Cavalorne, go into the cave." `gpt-6.1-sol` itself called `go_to XARDAS_BANDITS`: "I'll go in. If there is any other of these scoundrels hiding there," let him blame himself.

### Done: M4I know

2026-10-15, protocol unchanged.
- **Book of Facts** ([lore.py](../server/src/gothic_ai/lore.py), [gamedata/lore.json](../server/src/gothic_ai/gamedata/lore.json)) once assembled, offline: `gothic-ai lore <выгрузка мира>`.
  - `gpt-6.1-sol` read the dialogues of each NPC Khorinis. The answers of the hero are inside the dialogue.
  - The model also receives a reference: the places around the house NPC in 150 m and the places that call it the words. A word that fits more than five places ("road") does not name a place.
  - People also take a directory: who lives next to and who is called by name. Common names ("Bandit", "Peasant") do not name anyone.
  - The model writes up to six facts of "who – where – what" from the NPC, to the place and people by their name id. The code leaves only facts from its NPC dialogues, with places and people from the directory.
  - Bottom line: 193 NPC, 496 facts, 464 has a place. 4 call simultaneously, about 6 minutes. Interrupted run continues from the stoppage; `--who` counting NPC.
  - Example, Cavalorn: "The bandits who robbed you are hiding in a cave under the stairs to the tower of Xardas - down the road from your" fire. (XARDAS_BANDITSBrago and the bandit). Down this road "is one of those dirty holes where bandits hide".
- **He knows, as long as he knows his dialogue.** A fact is visible to NPC if it has already told the character the dialogue, or if the plot accurately allows it to be told (the kind of knowledge [knowledge.py](../server/src/gothic_ai/knowledge.py), `told` and `open` with the help of the character `sure`). Not visible:
  - A dialogue that expects the hero to bring something;
  - dialogue of the future chapter;
  - dialogue, the condition of which the plot closed: Cavalorn does not know about the ornament of the Paladins, until the hero took it from Hagen.

  `knowledge.py` it doesn’t change, its appearance is just read. NPC without facts (the director’s NPC, other worlds) know nothing.
- **In the environment** — "What You Know About Places and People: Up"to Five Facts About Places in 100 m and What NPC Sees. The visible come first.
- **`recall`** finds facts by the question and the name of the place.
- **`where`** ([whereabouts.py](../server/src/gothic_ai/whereabouts.py)):
  - and then he adds, You "know, you know.: …";
  - the man NPC has not seen is said to know, "Where is Vatras?" "You haven't seen him recently, but you know...," and his place.
- **Verified:**
  - tests: what the model reads, a directory of places and people, fact-finding, model response, and repeating when the answer is broken; NPC know only the facts of the dialogues that the plot allows; environment, recall and `where`;
  - manually on 26 NPC: Lobart, Hilda, Cavalorn, Watras, Xardas, Garad, Bosper, Matteo, Onar, Leicester, Kantar, Andre, Coragon, Bennett Bodo, Fenia, Nagur, Pirocar, Li, Constantino, Hodges, Martin, Bengar, Hakon, Gaan, Brago (he has no facts: in dialogues only threats). Facts in the case and in their places; some of them will have future leaders’ affairs, they will open with their dialogue;
  - e2e `SCENARIO=knows`, the model of the script - 3 from 3. Cavalorne has a fact about the cave of bandits. He gets into the situation of his move, although the hero did not talk about the bandits, and `where{пещера}` calls him;
  - it is a live model, 4 from the 4. To "Cavalorn, what's dangerous around here?" Cavalorn replied, Down "the road, in a cave under the stairs to the Xardas Tower, bandits settled in. These pigs robbed me, so I don't recommend going in there without a gun."

### Done: B4, NPC turn to each other

2026-10-14,  v27 (protocol for gaze check only).
- **Who's told.** The line of the line that calls out someone’s name next to the hero ("Brago, ...", "..., Brago!", "Keep your tongue, Brago – he’s with me") goes to him (`say.to`, there’s v15), and the rest of the move – too. Occlix is searched for by the same rule as the hero (`talk.calls`): a name by a separate word between punctuation marks. The mention ("tell the bandit...") is not a call. The two of ("them") are the last to be named.
- **Models told how to handle.** In the line of participants: "You don't speak to a hero, but to one of them - call him by his name.".
- **Right to answer.** The clapper answers first after the speaker, ahead of those who are still waiting: his place is put just behind the speaker's place. It's a voice of three. If there is no vote, the last of those who wait gives his own, and if there is no waiting, the one who shouts is silent, but he has heard. The course of the caller begins with "[ Cavalorn addresses you. Answer the person who addresses you, not the hero, in short, as you would say]", with `set_intent`. His lines go to the one who appeals to him, unless he calls out another.
- **Who heard what.** To the one who "was cast: You heard Cavalorn say to you: ... and "to"the others: ... "says to the other person (Bragaux.): "…".
- **Looking at each other.** This makes the engine on `say.to`: the line through the queue (`AI_Output`) and the line on the move put the interlocutor to both. This can be checked with the new `npc.gaze` (v27, which NPC is looking at).
- **Two mistakes in line B2**, the one who opened the "exchange Cavalorne - Brago - Cavalorne":
  - the line waited its *last* place NPC in the round. While "Brago, Give Back..." waited for the voiceover, Cavalorne had a place behind Brago, and the line waited for an answer to itself. Now the line remembers the place of the move that said it;
  - "Are you hearing a" place was considered on all lines of NPC: Brago’s answer was waiting for Cavalorne’s next move, and he was waiting for Brago. Both stood until Brago's lines were considered lost (20 s the Quotes). Now, just the lines of this place. The missing lines of the last move are no longer lost when the next one begins.
- **Verified:**
  - tests: the caller by name goes to the caller, he answers the following and to him; the voice of the last one who waits; who is called by the line (two names of the same name, mentioning himself, far from the hero); line waiting at its place of turn; the place waits for the lines of the previous moves, not their next ones;
  - e2e `SCENARIO=group` (model of the scenario) - 7 from 7. Cavalorn: "They are the most... Brago, give back what you took from me!". Brago replies, Cavalorne, "you would bite your tongue while you're still alive.". Cavalorne will shout out - third voice: "Let's see who else will bite here what.". Lines go in turn, without overlays and pauses. During each `gaze` line, Cavalorne is Brago and Brago is Cavalorne;
  -  `SCENARIO=interject` (chatgpt + g9e) — 3 from 3, referrals themselves: "Guys, great! How life is?"
    - Brago: "Who are you? Tell me what you need and get out of here.";
    - Cavalorne (0,93): "Brago, hold your tongue - he's with me.";
    - Brago: "Cavalorne, you are not my order. Take your buddy and get out both of you!";
    - Cavalorna Brago also called, but there are no more votes - he was silent.

### Procedure

B1 M1 B2 B3 M2 B4 M3 M4.

- B1 Small and immediately relieves blindness NPC each other.
- B2 b3 lean on1: Participants need to see who is next to them and how they treat them.
- M3 and4 The largest and most offline, they can be conducted parallel to the rest.
- Every step ends with a scene in the game. New fast model questions are included immediately, their answers go on track for further training.

## Chests

✅ 2026-10-14, protocol v28, [chests.py](../server/src/gothic_ai/chests.py), [npcchests.cpp](../Jivat/ai_bridge/npcchests.cpp). The author's request: "Brago must remember what is in his chest, and if necessary, come and take it".

**Chest identity.** A named chest keeps its world name. An anonymous chest keeps the `MOB_x_y_z` address of its original placement when it moves. If two anonymous chests share that address, each gets a distinct world name based on its saved entity ID. The bridge still sends the current position in `pos`.

**Whose chest.** In the world data, the -NPC host is recorded from three chests from 159: Lobart, Lee, Ruhar. Six more owners have a guild. So the bridge decides that:
- `owner` — NPC master-written;
- `key` —  NPC has the key to the chest with it. Brago has a "chest key" (`ItKe_Bandit`) in his inventory from a chest in a cave;
- `home` — there is no owner, and the chest is in 15 m from the point of order NPC.

**Truth and faith** (the basis of "deception": the truth knows the code, NPC – representations).
- What is in the chest, the game knows (`npc_chests`).
- NPC he knows what was there the last time he looked. These are the memory records of the save branch ( `chest` form), so downloading them returns them.
- For the first time, NPC knows its chest as the world filled it (`start`: content from ZEN, the world is read anew every time it is downloaded). If the hero cleaned the chest before the conversation, the owner will notice the loss when he opens it.

**During the model.**
- The chest, the "key to which you have - in the cave of bandits under the stairs to the tower of Xardas, 4 m from here, locked. In it, as far as you know: Short bow (ITRW_BOW_L_01), Gold (ITMI_GOLD) ×29, Arrow (ITRW_ARROW) ×15.".
-  `chest{take, put, chest}` Tool: Take Out or Put Down. You can only take what NPC remembers there.
- After the line, the body goes to the chest (`use_chest`):
  - he walks through the network of paths and opens the chest as `AI_UseMob`;
  - he moves things around and closes it;
  - the lock does not interfere with the owner, for the hero the chest remains locked.
- If NPC has left the hero, he returns to him: first, through the network of paths to the point closest to the hero, then to him himself. While NPC is walking, the conversation is not over - it's an errand, like checking words.
-  NPC then continues the conversation itself: "[ You’re back from the chest...]," with all the tools—for example, offering a deal on what you brought.
- A note in history: "You went to your chest and opened it; I got it: Short onion. Gold × 29 - someone was rummaging through it.".
- The deal for what is in the chest is rejected with the hint: "... lying in your chest: first get out (the chest tool), then offer.".

**Verified:**
- tests: Knows from the beginning; without a chest, there is no tool; went and got; the stolen without it notices when it opens; what's not is not; knowledge is experiencing a server restart; deal points to a chest;
- e2e `SCENARIO=chests` (model from the script) - 5 from 5. Brago in the cave; the hero steals 29 gold invisibly. Brago is asked for a bow: he goes to the chest, takes out the bow, notices the loss and continues the conversation;
- e2e `SCENARIO=chests_lobart` — 5 from 5 and with a scripted model, and live (chatgpt + g9e). Lobart's chest in the house, in 18 m; back and forth, about a minute and a half. Living Lobart:
  - "Eighty gold and your clothes.The deal" was rejected: clothes in a chest;
  - "Clothes in my trunk in my house. I'll get it first, then we'll settle it.";
  - "I'll go to the" house "and get clothes.", `chest`;
  - I came back and "said, Someone was climbing in my chest, two gold ones are missing. Here are the clothes as agreed: eighty gold.".

  In that run, he gave away his clothes for nothing (`give_item`): the move "returned from the chest" was an event, and the event is given only its own tools of dialogue, without the need for a dialogue `propose_deal`. Now in this course, all the tools are as in the hero's response, and a "hint: Got for the thing for the deal - offer a deal now.". Next live run: Here are "the clothes. As agreed: you will be 80 gold. – and" the window of the deal "Farmer’s Clothes for 80 gold".
- Brago did not sell live onions: "I came here not to sell here. Hey, hold him, don't let him go!". He's a thug, so it's character, not a mistake.

**Then:** the owner, having found the hero at his chest, reacts (in the original so only in chests with a recorded owner); suspicion of someone you saw when you noticed missing; others' chests - to know what they are, but not what is in them.

## Then

**Second wave** — NPC each other and in time ([plan](#second-wave-plan)):
- ** NPC conversations with each other** (`talk_to`):
  - two meet in `TA_SMALLTALK`, theme is a fact from the chronicle;
  - when a hero calls a conversational model writes the entire exchange of 2–4 lines on the go;
  - the only thing that is being passed on is the rumors now;
- **initiative:** `start_talk` — to come and speak first, about and about the character;
- **meeting-man:** `meet{где, когда}`, `lead{куда}` (`TA_GUIDE_PLAYER`);
- **step-by-step** (the 2) principle and `plan{когда, где, что}`;
- **care and life:**
  -  `do{занятие, где, сколько}` menu of cares, roles and time;
  - dead options to revive or remove;
- **`ask_witness`:** testing the words of a hero by questioning a witness.

**Third wave** — after-crime, [plan](npc-wave3.md):
- collusion;
- NPC, cheater bargaining;
- harming one another's NPC.

## Risks

- **Quota.** Words spend quotas, so they only sound when the hero and with a budget ([budget.py](../server/src/gothic_ai/budget.py)). Everything else is done by fast model and code.
- **Plot.** New actions are being checked by the director;  NPC and objects are not touched.
- **Accuracy of the fast model** on new states and menus. We need to measure on eval and further training (M5d).
- **Window of a deal in battle and during someone else's conversation.** Check that it does not interfere with or take by accident.
- **Length of condition.** Perception is easy to inflate. The fast model has a rigid limit of tokens, the conversational model has a short summary and `look` for details.

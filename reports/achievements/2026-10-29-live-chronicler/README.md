# The live chronicler in play, 2026-10-29

First test of achievement with the real model (`--llm chatgpt`) and with the real artist (`codex exec` `image_gen`). Game on Mac, new game, frames shot by the engine itself test bench [`live.bench`](live.bench) (`ui on`, frame every 3 s a snippet of the game).

The server started like this: `gothic-ai serve --llm chatgpt --no-tts --no-voice --no-quick --no-brain --no-showrunner --no-director`. The server console reads commands from fifo. The actions of the hero were caused by the team `debug kill instance=<npc> by=PLAYER`play-- `GOTHIC_AI_URL`, `JIVAT_BENCH` and `-window -devmode -nomenu -nointro`.

## Runs

| # | Acts of action | What the chronicler decided | Picture and toast |
|---|---|---|---|
| 1 | Brago (bandit), then Lobart | Brago – Refusal: "Ordinary fight with one bandit". The murder of Lobart code to the chronicler did not allow: this is the second murder in the branch | — |
| 2 | Lobart first, new game | "The Murder of Lobart" – "Killed Lobart in the Tower. He's not gonna get up"again, blood; `emblem` "Stone tower interior" | 56 c. one attempt; toasting through 84 with after murder — [frame](toast-tower.jpg), [print](engraving-tower.jpg) |
| 3 | Brago, then Lobart;  1 edits and 2 | Brago - rejection; Lobart admitted, but the chronicler refused: there "is no visible object without fiction" | — |
| 4 | Brago, then Lobart;  2 editing softened | Brago - rejection; "Death of Lobart" – "Killed Lobart,"Blood; `emblem` "A plain extinguished candle" | 50 s. one attempt; toasting through 73 s — [frame](toast-candle.jpg), [print](engraving-candle.jpg) |

"In the" tower in the run 2 is not fiction: `debug kill` puts the case where the hero stands, and he stood in the tower of Xardas.

## What's fixed

1. **Selection without model.** Theft and murder were only a sample of the type (`murder`). Therefore, the murder of a bandit in a permitted battle made the first murder of a civilian "a second". Now the sample is in and `lawful_fight`.
2. **Picture plot.** The chronicler proposed the "interior of the tower" – a general view.  96 px has a staircase that can barely be read.  `emblem` 's hint now asks for one object-symbol of the act: the gun, the abandoned thing, the booty, the sign of the deal, but not the place. The first edition demanded an object in "which the action is seen,"and the model began to refuse if there is no such object in the facts (run-through 3). In the second edition, the subject can be conditional, so as not to add events. Candle from 4 run reads in icon at first sight.

## Remaining work

- **Poor line** (corrected 2026-10-30Killed)Lobart. "- Frankly," but flatly: in the chronicler's window, death has only a name, no occupation of the victim, no place. The chronicler does not know that Lobart is a peaceful farmer, although the hero sees it. The next step is to give in the form of a hero who (the victim was) and where it happened.
- **Refusal to rank-and-file murder of bandit** — the correct behavior, it was repeated in all four runs.

## Repeat Ryzen, 2026-10-30

After editing "who and where" (the chronicler sees the victim's guild and the place with words) - live script mode: `SCENARIO=feats LLM=chatgpt scripts/ryzen.sh e2e`, 14/14 `done`, 106 s the following.

- Brago – refusal: "Usual fight with a bandit: facts do not give reason for a separate record."
- Lobart – "Murder of Lobart:"Killed "Lobart, a resident of the neighborhood, in the tower of Xardas.,"Blood, `emblem` "An extinguished candle", evidence - case and death.
- Picture drawn, toasted via 31 with after recording achievement; after downloading the save, there is no `feat` or `feat_image`, the files remain.

The line now says who was killed and where. "Neighborhood resident" is the script's name for Lobart's guild (`GIL_OUT`)rather "than peasanter.".

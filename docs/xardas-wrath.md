# The necromancer's response

The ending: If you bring Xardas, he kills the hero and raises him with a skeleton, and the game ends
picture. With 2026-10-13 enabled by default; `gothic-ai serve --no-wrath` switch it off.

## How it works

**The scale bowl is on the server** ([wrath.py](../server/src/gothic_ai/wrath.py)). The model-interlocutor decides, hits
whether he is a player line, and marks it with the `take_offense`: `severity` 1 - impudence, 2 - insult,
3 —  `unforgivable` is something that NPC does not forgive anyone. Code counts: how much NPC
he has patience and how much patience he has. NPC he sees it in his environment, and at the limit and warning.
When the bowl is full, the model learns that it is the end and says the last word. Then the code sends out
play `raise_dead`.

The moral is in the table `TEMPERS`. Now only Xardas has it: patience 5, does not forgive insults to mother
(the bowl is overflowing)immediately, `SPL_SKULL` hits, picture — [xardas-end.jpg](../server/src/gothic_ai/assets/xardas-end.jpg).
NPC without the character of the instrument do not get.

**Finals in play** ([necromancy.cpp](../Jivat/ai_bridge/necromancy.cpp), protocol v13,
[protocol.md](protocol.md#necromancers-response-v13)): caste, death, challenge, skeletal rise, blackout, picture,
on the key - the main menu. As in a spell of transformation, the player becomes a skeleton. Play for him
next is the next step, if we want: the camera and control already it.

## Checks

- `uv run pytest tests/test_wrath.py` — the unforgivable account is an instrument only for those who have a temper.
- `SCENARIO=wrath scripts/ryzen.sh e2e` —  2, `auto` selects `LLM=off`: given that Xardas
  offended with 1, 2, 3 levels and unforgiveable on the third line; last word silenced.
  Testing the hero's death, skeletal rise and hostility; model selection and content of lines are not checked.
- `scripts/bench.sh necro` — it's just the final, no server (`ai necro`).

The roller tool lives in a private repository `kaifaty/gothic-shorts`.

## Plan and log

1  2026: `wrath` is now available for the next few days `LLM=off`; live-line `GOTHIC_WRATH_LINES`
deleted from script. Live cases will be collected separately.

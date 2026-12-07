"""Timing, prompts and limits shared by the dialogue modules."""

import json
from functools import cache
from pathlib import Path
from typing import Any

CHAT_TEXT_EVERY = 0.06  # seconds between chat_text updates while a reply streams in
TTS_PAUSE = 30.0  # after a failure, lines go out silent for a while instead of each waiting to fail
PREPARE_S = 3.0  # what an extension asks the game before a turn
KILLERS = frozenset({9})  # GIL_BDT: bandits attack the hero to kill, as their scripts do
# an intent's attitude -> the scripts' attitude to the hero of one that called off its fight (effect calm)
CALM_ATTITUDES = {
    "devoted": "ATT_FRIENDLY",
    "friendly": "ATT_FRIENDLY",
    "neutral": "ATT_NEUTRAL",
    "wary": "ATT_NEUTRAL",
}
FIGHTS_HERO = """You are fighting the hero. To stop, set_intent to none or keep_routine with a
non-hostile attitude. To continue, keep your intent. Decide from your character and the hero's words."""
# the hero's phrase: the behavioral model's gesture in the pause is waited for no longer than this (~50 ms)
FIRST_REACTION_S = 0.25
# ...and the quick model's first words (~0.3 s warm, ~1 s cold): the answer starts after them and goes on
# from them, so a late one is not waited for
REACTION_S = 1.2
# first words longer than this are an answer of their own (Gemma does it now and then): not said, else the
# conversational model's answer would follow a second one
REACTION_WORDS_MAX = 8
# a model call that goes quiet: no answer this long after the request, or no more of it this long; such a
# step is asked again once per turn if the npc has said nothing of it yet (a stalled stream would otherwise
# leave the npc "thinking" for the 10 minutes of the HTTP read timeout)
LLM_FIRST_S, LLM_IDLE_S, STEP_RETRIES = 15.0, 15.0, 1
# the quick model of a fight: a line not started this long after the request (~1.2 s with a cold cache)
# is the conversational model's after all
QUICK_FIRST_S, QUICK_IDLE_S = 3.0, 2.0
QUICK_HINT = """Answer immediately in one or two short sentences."""
SURRENDER_CLASSIFIER = """Classify the player's words during combat. Return да if the player surrenders,
admits defeat or begs for mercy. Return нет for threats, demands for surrender,
questions or other speech."""
# the quick model's first words to the hero's phrase; "—": nothing (the answer is quick itself)
REACT_HINT = """React immediately to what the hero just said, in at most eight words. Take the main point and
question it, judge it or show how you feel. Your full answer comes next. Do not start it or promise anything.
For a greeting, a farewell or when you have no immediate reaction, return only —."""
ACK_HINT = """You are already carrying out the hero's order. Acknowledge it in one or two spoken words."""
SOUND_SAID = """\nYou already said aloud: «{}». Continue without repeating it."""
PARALLEL_ACT_HINT = """Your line is already being spoken. Call a tool immediately if an action is needed.
Otherwise return an empty message. Produce no more speech."""
PREWARM_DELAY_S = 0.1  # notes come in bursts: the quick model's cache is filled once they are in
TALK_WARM_S = 300.0  # an npc the hero spoke to this recently is kept warm in the quick model's cache
PREWARM_CM = 800.0  # a new npc the hero looks at this close is warmed before he speaks
PREWARM_SLOTS = 3  # the quick model's concurrent prompt-cache slots
# a server slot past those, when the quick server has one, holds only the surrender classifier's prompt:
# switching a slot from an npc's prompt makes llama.cpp copy its state to RAM first, up to 2 s
CLASSIFIER_SLOT = PREWARM_SLOTS
SVM_REPLY_S = 2.0  # from svm_line arrival to the first complete sentence; late lines stay silent
SVM_WORDS_MAX = 12
SVM_QUIET_S = 3.0
SVM_RECOVER_S = 30.0
SVM_HINT = (
    "[Сейчас: {event}. В этот момент обычно говорят: «{text}» — эти слова не повторяй. "
    "Скажи то же по смыслу по-своему, одной короткой фразой — как сказал бы ты, {to}.]"
)
@cache
def default_svm_events() -> dict[str, Any]:
    """Default Gothic SVM event table loaded lazily when no WorldPack is provided."""
    return json.loads((Path(__file__).parent / "gamedata" / "svm_events.json").read_text(encoding="utf-8"))
SUMMARY_FIRST_S = 60.0  # the summary is not waited for by anyone: more patience
MAX_HISTORY = 40  # messages in the prompt; older ones are folded into a summary
KEEP_RECENT = 16  # messages left verbatim after folding
# two npc's talking to each other (play_scene): the gap between their voices (the bridge breathes 250 ms
# after a line itself), and how long a sent line may take to start (a turn, a walk, a dialog; the game
# never starts one far from the hero) before the scene ends
LINE_LOST_S = 20.0  # a line sent this long ago that has not started is not coming
SCENE_GAP_S = 0.35
SCENE_START_S = 8.0
QUIET_STYLE = "say quietly, in a low hushed voice, as if not to be overheard"

SUMMARY_INSTRUCTIONS = """Maintain {name}'s memory from the prior summary, dialogue and reports.
Write in English in the second person (you means {name}), up to 1200 characters. Include who the hero is,
what they claimed or requested, what you promised or gave, your attitude, and significant events and their
timing. Use only recorded facts. Return only the updated summary."""

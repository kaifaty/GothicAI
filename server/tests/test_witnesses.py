import asyncio
import gc
import warnings
from contextlib import asynccontextmanager
from dataclasses import dataclass, field, replace
from types import SimpleNamespace
from typing import Any

import pytest

import gothic_ai.dialogue
import gothic_ai.witnesses
from gothic_ai.amends import Lie as AmendsLie
from gothic_ai.budget import Budget
from gothic_ai.chronicle import Chronicle
from gothic_ai.concerns import Concerns
from gothic_ai.crime_law import CrimeLaw
from gothic_ai.crime_memory import memory_value
from gothic_ai.crime_react import CrimeReact
from gothic_ai.crimes import Crimes
from gothic_ai.deals import Deals, LieRef
from gothic_ai.dialogue import DialogueManager
from gothic_ai.face_cues import choose_leak
from gothic_ai.fear import knows_violence
from gothic_ai.game import GameError
from gothic_ai.group import ANSWER_CUE, GroupTalk
from gothic_ai.journal import Journal
from gothic_ai.llm import Message, ToolCall
from gothic_ai.llm.fake import FakeBackend, FakeStep
from gothic_ai.memory import MemoryStore
from gothic_ai.perception import PerceptionDesk
from gothic_ai.persona import PersonaProvider
from gothic_ai.protocol import Hello, Loading, NpcView, Session, WorldLoaded
from gothic_ai.questbook import Goal, Progress, Quest, Stage, Talk
from gothic_ai.sightings import Sightings
from gothic_ai.social import Tie
from gothic_ai.storyguard import StoryGuard
from gothic_ai.talk import TalkDesk
from gothic_ai.trust import Trust
from gothic_ai.witnesses import ASK_TOOL, HERO, Candidate, Inquiry, Witnesses, _named
from gothic_ai.witnesses import Testimony as WitnessTestimony
from tests.fake_game import ClaimScript, FakeGame, connected
from tests.test_crimes import deed
from tests.test_dialogue import _until
from tests.test_perception import HILDA, LOBART, MALETH, look
from tests.test_sightings import BOOK, record_theft
from tests.test_talk import person

ANDRE, STRANGER = "MIL_311_ANDRE", "VLK_999_STRANGER"
DAY = 1440
AT_8 = DAY + 8 * 60 + 10  # the second day, 08:10
LIE = "Я всё утро был в городе, только что оттуда."


@dataclass
class Social:
    """Who knows whom: Lobart meets Hilda and Maleth on the farm, Andre in the evening (a dealing)."""

    ties: dict[str, dict[str, Tie]] = field(
        default_factory=lambda: {
            LOBART: {
                HILDA: Tie([(6 * 60, 22 * 60)]),
                MALETH: Tie([(6 * 60, 22 * 60)]),
                ANDRE: Tie([(18 * 60, 19 * 60)]),
            }
        }
    )
    names: dict[str, str] = field(
        default_factory=lambda: {HILDA: "Хильда", MALETH: "Малет", ANDRE: "Андре", LOBART: "Лобарт"}
    )
    guilds: dict[str, int] = field(default_factory=dict)


def hero_seen_by(npc: str, name: str, t: int, waypoint: str = "NW_FARM1_PATH_01") -> NpcView:
    """The npc's view at game minute `t`: the hero in sight (on the pasture, by default)."""
    return NpcView.model_validate(
        {"npc": npc, "name": name, "time": t, "hero": look("PLAYER", "Я", 8, seen=True, waypoint=waypoint)}
    )


def lobarts_view(state: str = "ZS_STAND") -> dict:
    return {
        "npc": LOBART,
        "name": "Лобарт",
        "waypoint": "NW_FARM1_OUT_01",
        "state": state,
        "time": DAY + 9 * 60 + 35,
        "hero": look("PLAYER", "Я", 3, seen=True, waypoint="NW_FARM1_OUT_01"),
        "sees": [look(HILDA, "Хильда", 9, state="ZS_COOK_CAULDRON", waypoint="NW_FARM1_OUT_02")],
    }


def hildas_view(state: str = "ZS_COOK_CAULDRON") -> dict:
    return {
        "npc": HILDA,
        "name": "Хильда",
        "waypoint": "NW_FARM1_OUT_02",
        "state": state,
        "time": DAY + 9 * 60 + 35,
    }


class World:
    """Lobart's farm at 09:35 of the second day: Hilda 9 m off, Maleth 40 m, Andre in the city."""

    def __init__(self, link, fake: FakeGame, llm, *, budget: Budget | None = None) -> None:
        fake.day, fake.hour, fake.minute = 1, 9, 35
        fake.npc_states = {
            HILDA: {"state": "alive", "name": "Хильда", "distance": 900},
            MALETH: {"state": "alive", "name": "Малет", "distance": 4000},
            ANDRE: {"state": "alive", "name": "Андре", "distance": 90000},
        }
        fake.views = {LOBART: lobarts_view(), HILDA: hildas_view()}
        self.store = MemoryStore(":memory:")
        self.dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=self.store)
        self.chronicle = Chronicle(link, self.store)
        social = Social()
        self.desk = PerceptionDesk(link, social=lambda: social, places=BOOK)  # type: ignore[arg-type,return-value]
        self.seen = Sightings(link, self.store, self.desk, self.chronicle)
        self.held: list[tuple[str, str]] = []

        async def take(npc: str, why: str) -> bool:
            await link.attach(npc)
            self.held.append((npc, why))
            return True

        self.dialogue.take_body = take
        self.dialogue.free_body = lambda npc, why: None
        self.witnesses = Witnesses(
            link,
            self.dialogue,
            self.seen,
            self.desk,
            self.chronicle,
            StoryGuard(None),
            social=lambda: social,  # type: ignore[arg-type,return-value]
            budget=budget,
            hero_cm=lambda npc: 500.0,
        )
        self.trust = Trust(self.chronicle)
        self.dialogue.extensions += [self.desk, self.seen, self.witnesses, self.trust]
        self.dialogue.sight = self.desk.sight


def lobart(*rules: tuple[str, FakeStep], hilda: list[tuple[str, FakeStep]] | None = None) -> ClaimScript:
    others = ClaimScript(hilda or [], [], "Ну.", only="Хильда")
    return ClaimScript(list(rules), [], "Ну?", only="Лобарт", others=others)


ASK_HILDA = FakeStep(
    "Хильда! Ты его утром не видала?",
    [ToolCall("ask_witness", {"who": "Хильду", "said": "всё утро был в городе"}, "a1")],
)
CATCH = FakeStep(
    "Так ты врёшь!", [ToolCall("catch_lie", {"said": "всё утро был в городе", "seen": "C1"}, "c1")]
)


@pytest.mark.parametrize(("cover", "crime_saw", "vouch", "probability"), [
    ("fear", ["C1"], "", 0.42),
    ("cover-deal", [], "Он был со мной.", 0.28),
])
async def test_felt_leaks_only_for_known_cover_with_seeded_probability(
    cover, crime_saw, vouch, probability,
):
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        assert all(choose_leak(w.dialogue, HILDA, str(i), "afraid", 2) is None for i in range(1000))
        w.chronicle.record({
            "fact": "testimony", "id": "cover", "npc": LOBART, "witness": HILDA,
            "cover": cover, "crime_saw": crime_saw, "vouch": vouch,
        })
        leaks = [choose_leak(w.dialogue, HILDA, str(i), "afraid", 2) for i in range(1000)]
        assert abs(sum(leak is not None for leak in leaks) / 1000 - probability) <= 0.05
        assert leaks == [choose_leak(w.dialogue, HILDA, str(i), "afraid", 2) for i in range(1000)]
        shown = [leak for leak in leaks if leak is not None]
        assert all(leak.felt == "afraid" and leak.word == 2 for leak in shown)
        assert abs(sum(leak.half == "upper" for leak in shown) / len(shown) - 0.5) <= 0.1
        card = w.dialogue.personas.cards[HILDA]
        w.dialogue.personas.cards = {HILDA: replace(card, lie_skill=1)}
        assert all(choose_leak(w.dialogue, HILDA, str(i), "afraid", 2) is None for i in range(1000))


async def test_ask_witness_reports_its_actual_crime_seen_and_catches_a_denial_by_that_testimony():
    fake = FakeGame(branch="A")
    denial = "я ничего не брал"
    llm = lobart(
        ("Witness report:", FakeStep("Хильда видела, а ты врёшь.", [
            ToolCall("catch_lie", {"said": denial, "seen": "С1"}, "catch"),
        ])),
        ("ничего", FakeStep("Хильда, ты видела, что он взял?", [
            ToolCall("ask_witness", {"who": "Хильду", "said": denial}, "ask"),
        ])),
        hilda=[("asks you", FakeStep("Я своими глазами видела, как он взял вещь."))],
    )
    async with connected(fake) as link:
        w = World(link, fake, llm)
        crimes = Crimes(link, w.chronicle)
        w.seen.crimes = w.witnesses.crimes = crimes
        record_theft(w.chronicle)
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, "Я ничего не брал.")
        await _until(lambda: bool(w.chronicle.facts("caught")), 10)

    testimony = w.chronicle.facts("testimony")[0]
    assert testimony["saw"] == [] and testimony["told"] == []
    assert testimony["crime_saw"] == testimony["crime_told"] == ["C1"]
    caught = w.chronicle.facts("caught")[0]
    assert (caught["crime"], caught["witness"], caught["testimony"]) == ("C1", HILDA, testimony["id"])
    assert caught["how"].startswith("узнал со слов: Хильда")
    reaction = next(c for c in llm.calls if "Witness report:" in str(c[1][-1].content))
    assert "С1: Хильда" in str(reaction[1][-2].content)
    assert "witnessed firsthand" in str(reaction[1][-2].content)
    assert "catch_lie" in [tool.name for tool in reaction[2]]
    assert w.dialogue.conversations[LOBART].intent.attitude == "wary"


async def test_crime_testimony_uses_only_what_witness_saw_before_the_claim_with_exact_evidence_rows():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        crimes = Crimes(link, w.chronicle)
        w.seen.crimes = w.witnesses.crimes = crimes
        record_theft(w.chronicle, id="before", hour=8)
        record_theft(w.chronicle, id="earlier", hour=7)
        record_theft(w.chronicle, id="after", hour=10)
        record_theft(w.chronicle, id="rumor", witness=MALETH, hour=6)
        w.chronicle.record({
            "fact": "rumor", "crime": "rumor", "kind": "theft", "from": MALETH, "to": HILDA,
            "hops": 1,
        })
        t = await w.witnesses._testify(None, LOBART, "Лобарт", HILDA, "Хильда", "ничего не брал", "far", 0)
        assert t is not None
        assert set(t.crime_told) == {"before", "earlier"}
        assert t.crime_told == t.crime_saw
        situation = w.witnesses.situation(LOBART) or ""
        assert "С1: Хильда" in situation and "С2: Хильда" in situation
        first, second = w.witnesses.told(LOBART, "С1"), w.witnesses.told(LOBART, "С2")
        assert first is not None and second is not None
        assert {first.crime, second.crime} == {"before", "earlier"}
        assert len(w.witnesses.concerns(LOBART)) == 1  # even without an ordinary hero sighting


@pytest.mark.parametrize("why", ["hostile", "quest"])
@pytest.mark.parametrize("asker,guild", [(LOBART, 8), (ANDRE, 2)])
async def test_testimony_records_askers_own_side_before_knowledge_and_guard_reporting(why, asker, guild):
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        crimes = Crimes(link, w.chronicle)
        w.witnesses.crimes = crimes
        crimes.people.update({
            asker: {"guild": guild, "npctype": 0},
            HILDA: {"guild": 12, "npctype": 0},
            MALETH: {"guild": 3, "npctype": 0},
        })
        if why == "hostile":
            crimes.sides.hostile_guilds = {(guild, 3)}
        else:
            quest = Quest("DIR_Q1", asker, "Убить врага", Talk("Возьмусь", []), [
                Stage("Убить", [Goal(kind="kill", npcs=[MALETH])]),
            ], "Готово")
            crimes.sides.book = SimpleNamespace(
                all=lambda: {quest.id: quest}, progress=lambda _: Progress("given", 1),
            )
        case = crimes.record(deed(
            kind="murder", victim=MALETH, victim_guild=3, day=1, hour=8,
            witnesses=[HILDA], witnesses_metadata=[{"npc": HILDA, "guild": 12}],
        ))
        assert case is not None and crimes.side(HILDA, case["id"]) is None
        law = CrimeLaw(crimes)
        react = CrimeReact(link, crimes, law)
        observed = []
        w.chronicle.on_fact.append(lambda f: observed.append((
            f["fact"], crimes.side(asker, case["id"]), crimes.attitude(asker),
        )))
        t = await w.witnesses._testify(
            None, asker, asker, HILDA, "Хильда", "никого не убивал", "far", 0,
        )
        assert t is not None and t.crime_told == [case["id"]]
        assert [kind for kind, _, _ in observed] == ["crime_side", "testimony"]
        assert all(side is not None and side["why"] == why for _, side, _ in observed)
        assert all(attitude is None for _, _, attitude in observed)
        assert react.role(asker, case) == "ally"
        assert not knows_violence(asker, crimes)
        assert memory_value(crimes, asker) == (0, 0)
        assert law.deliveries() == []
        assert law.tick(DAY + 12 * 60) == []
        assert w.chronicle.facts("crime_known") == []
        assert w.chronicle.facts("crime_attitude") == []
        await react.close()


async def test_testimony_preserves_witness_justification_for_only_its_exact_crime():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        crimes = Crimes(link, w.chronicle)
        w.witnesses.crimes = crimes
        crimes.people.update({
            LOBART: {"guild": 8, "npctype": 0},
            HILDA: {"guild": 12, "npctype": 0},
            MALETH: {"guild": 3, "npctype": 0},
            STRANGER: {"guild": 9, "npctype": 0},
        })
        crimes.sides.note_fight(MALETH, HILDA)
        justified = crimes.record(deed(
            id="justified", kind="murder", victim=MALETH, victim_guild=3, day=1, hour=8,
            witnesses=[HILDA], witnesses_metadata=[{"npc": HILDA, "guild": 12}],
        ))
        ordinary = crimes.record(deed(
            id="ordinary", kind="murder", victim=STRANGER, victim_guild=9, day=1, hour=8,
            witnesses=[HILDA], witnesses_metadata=[{"npc": HILDA, "guild": 12}],
        ))
        assert justified is not None and ordinary is not None
        t = await w.witnesses._testify(
            None, LOBART, "Лобарт", HILDA, "Хильда", "никого не убивал", "far", 0,
        )
        assert t is not None and set(t.crime_told) == {"justified", "ordinary"}
        (fact,) = w.chronicle.facts("testimony")
        assert fact["crime_excuses"] == {"justified": {
            "excuse": "fought", "excuse_by": HILDA, "excuse_by_name": "Хильда",
        }}
        known = {k.crime["id"]: k for k in crimes.known(LOBART)}
        assert known["justified"].degree == "heard"
        assert known["justified"].excuse == "fought"
        assert known["justified"].excuse_by == HILDA
        assert not known["ordinary"].excuse
        assert crimes.side(LOBART, "justified") is None


async def test_a_witness_called_over_tells_what_it_saw_and_the_lie_is_caught_by_its_word():
    fake = FakeGame(branch="A")
    llm = lobart(
        ("Witness report:", CATCH),
        ("город", ASK_HILDA),
        hilda=[("asks you", FakeStep("Видела его утром на пастбище."))],
    )
    async with connected(fake) as link:
        w = World(link, fake, llm)
        for t in range(AT_8, AT_8 + 21, 5):  # this morning Hilda saw him on the pasture; Lobart did not
            w.seen.saw(hero_seen_by(HILDA, "Хильда", t))
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: w.chronicle.facts("caught") != [], 10)

    first = llm.calls[0]
    assert "ask_witness" in [t.name for t in first[2]]
    situation = str(first[1][-2].content)
    assert (
        "Acquaintances you can ask about the hero (ask_witness):\n- Хильда — nearby, 9 m away: call them over"
        in situation
    )
    assert "- Малет — 40 m away: walk over to ask" in situation
    assert "- Андре — far away: ask at your next meeting (today around 18:00)" in situation

    t = w.chronicle.facts("testimony")[0]
    assert (t["npc"], t["witness"], t["said"], t["tier"]) == (LOBART, HILDA, "всё утро был в городе", "near")
    assert t["told"] and t["told"][0]["places"] == ["на пастбище у входа на ферму Лобарта"]
    assert t["told"][0]["place_ids"] == ["FARM1_PASTURE"]
    # Hilda was held, came up to Lobart and turned to him; then she answered aloud with what she saw
    acts = [
        (m["npc"], m["action"], m.get("args", {}).get("npc")) for m in fake.received if m["type"] == "action"
    ]
    assert (HILDA, "go_to_npc", LOBART) in acts and (LOBART, "play_ani", None) in acts
    hilda = llm.others.calls[0]  # type: ignore[union-attr]
    cue = str(hilda[1][-1].content)
    assert "Лобарт asks you about the hero. The hero said «всё утро был в городе»" in cue
    assert "What you saw: today 08:10–08:30" in cue and hilda[2] == []
    assert "unarmored" not in cue  # he wore none: nothing for her to tell
    assert "Видела его утром на пастбище." in fake.said

    # Lobart's reaction: the answer is С1, catch_lie is offered for it
    reaction = next(c for c in llm.calls if "Witness report:" in str(c[1][-1].content))
    assert "catch_lie" in [x.name for x in reaction[2]]
    assert (
        "С1: Хильда, today at 09:35, on the claim «всё утро был в городе»: saw the hero today 08:10–08:30"
        in str(reaction[1][-2].content)
    )
    c = w.chronicle.facts("caught")[0]
    assert (c["npc"], c["said"], c["witness"], c["witness_name"]) == (LOBART, True, HILDA, "Хильда")
    assert c["how"].startswith("узнал со слов: Хильда, today at 09:35") and c["testimony"]
    assert "He has lied to you before: «всё утро был в городе» — узнал со слов: Хильда" in (
        w.trust.situation(LOBART) or ""
    )
    assert w.dialogue.conversations[LOBART].intent.attitude == "wary"
    # Hilda remembers she was asked and what the hero claims
    assert any(
        "The hero said «всё утро был в городе»" in e.content
        for e in w.dialogue.conversations[HILDA].memory.entries
    )


@pytest.mark.parametrize("wired", [True, False])
async def test_the_witness_called_aloud_speaks_only_from_its_testimony(wired, monkeypatch):
    # 2026-10-31 live: Lobart's «Хильда, ты видела его утром?» with ask_witness gave Hilda an answer turn of
    # the floor's before her testimony came: «Утром его здесь не было…», then «я прежде ошиблась»
    monkeypatch.setattr(gothic_ai.dialogue, "line_duration", lambda text: 0.2)
    fake = FakeGame(branch="A")
    llm = lobart(
        ("Witness report:", CATCH),
        ("город", ASK_HILDA),
        hilda=[("asks you", FakeStep("Видела его утром на пастбище."))],
    )
    async with connected(fake) as link:
        w = World(link, fake, llm)
        talk = TalkDesk(link, w.dialogue, end_silence_s=30)
        group = GroupTalk(link, w.dialogue, talk)
        w.dialogue.extensions.append(group)
        group.asks = w.witnesses.asking
        if wired:
            group.witness = w.witnesses.called
        await fake.roster(person(LOBART, "Лобарт", 3, True), person(HILDA, "Хильда", 4, True))
        await _until(lambda: HILDA in talk.people and LOBART in talk.people, 5)
        for t in range(AT_8, AT_8 + 21, 5):
            w.seen.saw(hero_seen_by(HILDA, "Хильда", t))
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: w.chronicle.facts("caught") != [], 10)
        await asyncio.sleep(0.2)

    assert any(m["npc"] == LOBART and m.get("to") == HILDA for m, _ in fake.says)  # he called her aloud
    cues = [str(c[1][-1].content) for c in llm.others.calls]  # type: ignore[union-attr]
    answered = [c for c in cues if c == ANSWER_CUE.format(name="Лобарт")]
    if not wired:  # the floor alone gives her a turn to his question: what went wrong live
        assert answered
        return
    assert not answered and len(cues) == 1 and "Лобарт asks you about the hero" in cues[0]
    assert not w.witnesses.called(HILDA)  # the answer is in: she may answer him again


async def test_a_witness_that_did_not_see_him_can_not_catch_him():
    fake = FakeGame(branch="A")
    llm = lobart(
        ("Witness report:", CATCH), ("город", ASK_HILDA), hilda=[("asks you", FakeStep("Не видала я его."))]
    )
    async with connected(fake) as link:
        w = World(link, fake, llm)
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: any("Witness report:" in str(c[1][-1].content) for c in llm.calls), 10)
        await _until(lambda: not w.dialogue.speaking(LOBART), 5)

    t = w.chronicle.facts("testimony")[0]
    assert t["witness"] == HILDA and t["told"] == []
    reaction = next(c for c in llm.calls if "Witness report:" in str(c[1][-1].content))
    assert "did not see the hero in the preceding day" in str(reaction[1][-1].content)
    # it saw nothing: nothing to catch him with, the lie stands
    assert any(
        o.startswith("Отклонено: со слов: Хильда — героя не видели, уличить нечем.")
        and (
            " Ты уже сказал вслух: «Так ты врёшь!». "
            "Если отказ этого не меняет — ничего не говори. "
            "Если меняет — поправься одной короткой фразой, не повторяя сказанного."
        ) in o
        for o in llm.outputs
    )
    assert w.chronicle.facts("caught") == []


@pytest.mark.parametrize(("language", "said", "answer"), [
    ("ru", "Хильда ждёт меня", "Подтверждаю: у героя есть поручение от меня."),
    ("pl", "Hilda na mnie czeka", "Nie. Bohater mnie okłamał."),
])
async def test_gate_claim_answer_uses_code_truth_and_survives_the_testimony_fact(
    monkeypatch, language, said, answer,
):
    monkeypatch.setenv("GAME_LANG", language)
    fake = FakeGame(branch="A")
    llm = lobart(hilda=[("asks you", FakeStep(answer))])
    heard = []

    async def gate_claim(witness, asker, said):
        heard.append((witness, asker, said))
        return answer

    async with connected(fake) as link:
        w = World(link, fake, llm)
        w.witnesses.gate_claim = gate_claim
        w.chronicle.record({
            "fact": "covered", "npc": HILDA, "deal": "cover-gate", "day": 1,
            "vouch": "Герой был со мной.",
        })
        t = await w.witnesses._testify(None, LOBART, "Лобарт", HILDA, "Хильда", said, "near", 0)
        assert t is not None
        assert heard == [(HILDA, LOBART, said)]
        assert t.gate_claim == answer and not t.cover and not t.vouch
        fact = w.chronicle.facts("testimony")[0]
        assert WitnessTestimony.of(fact).gate_claim == answer
        assert answer in (w.witnesses.situation(LOBART) or "")
        assert "did not see the hero in the preceding day" not in w.witnesses._told(t)
        await w.witnesses._speak(w.dialogue.open(HILDA, "Хильда"), t)
        instructions, messages, _ = llm.others.calls[-1]
        spoken_language = {"ru": "Russian", "pl": "Polish"}[language]
        assert f"Write every spoken line in {spoken_language}" in instructions
        cue = str(messages[-1].content)
        assert said in cue and answer in cue and "deny false claims" in cue
        assert answer in fake.said


async def test_gate_claim_is_checked_when_a_far_inquiry_reaches_the_named_witness():
    fake = FakeGame(branch="A")
    heard = []

    async def gate_claim(witness, asker, said):
        heard.append((witness, asker, said))
        return "Отрицаю: у героя нет связи со мной."

    async with connected(fake) as link:
        w = World(link, fake, lobart())
        w.witnesses.gate_claim = gate_claim
        q = Inquiry("gate-question", LOBART, "Лобарт", ANDRE, "Андре", "Андре ждёт меня", AT_8, DAY + 18 * 60)
        w.witnesses._inquire(q)
        await w.witnesses.tick()
        assert not heard
        fake.hour = 18
        await w.witnesses.tick()
        assert heard == [(ANDRE, LOBART, q.said)]
        assert w.chronicle.facts("testimony")[0]["gate_claim"].startswith("Отрицаю")


@pytest.mark.parametrize("error", [GameError, TimeoutError])
async def test_gate_claim_error_keeps_far_inquiry_until_an_answer(error):
    fake = FakeGame(branch="A")
    attempts = 0

    async def gate_claim(witness, asker, said):
        nonlocal attempts
        attempts += 1
        if attempts == 1:
            raise error("Game unavailable")
        return "Отрицаю: у героя нет связи со мной."

    async with connected(fake) as link:
        w = World(link, fake, lobart())
        w.witnesses.gate_claim = gate_claim
        q = Inquiry("gate-question", LOBART, "Лобарт", ANDRE, "Андре", "Андре ждёт меня", AT_8, DAY + 18 * 60)
        w.witnesses._inquire(q)
        fake.hour = 18
        await w.witnesses.tick()
        assert q.id in w.witnesses.inquiries
        assert not w.chronicle.facts("testimony")
        assert not w.chronicle.facts("inquiry_lapsed")

        await w.witnesses.tick()
        assert attempts == 2 and not w.witnesses.inquiries
        assert len(w.chronicle.facts("testimony")) == 1
        assert w.chronicle.facts("testimony")[0]["id"] == q.id


@pytest.mark.parametrize("error", [GameError, TimeoutError])
async def test_failed_far_inquiry_does_not_block_next_question_and_lapses_after_three_attempts(error):
    fake = FakeGame(branch="A")
    attempts = []

    async def gate_claim(witness, asker, said):
        attempts.append(said)
        if said == "Андре ждёт меня":
            raise error("Game unavailable")
        return "Подтверждаю: у героя есть связь со мной."

    async with connected(fake) as link:
        w = World(link, fake, lobart())
        w.witnesses.gate_claim = gate_claim
        failed = Inquiry(
            "failed-question", LOBART, "Лобарт", ANDRE, "Андре", "Андре ждёт меня", AT_8,
            DAY + 18 * 60,
        )
        next_question = Inquiry(
            "next-question", LOBART, "Лобарт", ANDRE, "Андре", "Андре меня послал", AT_8,
            DAY + 18 * 60 + 1,
        )
        w.witnesses._inquire(failed)
        w.witnesses._inquire(next_question)
        fake.hour, fake.minute = 18, 5

        await w.witnesses.tick()
        assert failed.id in w.witnesses.inquiries
        assert next_question.id not in w.witnesses.inquiries
        [testimony] = w.chronicle.facts("testimony")
        assert testimony["id"] == next_question.id
        assert testimony["gate_claim"].startswith("Подтверждаю")
        assert not w.chronicle.facts("inquiry_lapsed")

        await w.witnesses.tick()
        assert failed.id in w.witnesses.inquiries
        await w.witnesses.tick()
        assert not w.witnesses.inquiries
        assert w.chronicle.facts("inquiry_lapsed") == [
            {"fact": "inquiry_lapsed", "id": failed.id, "why": "error"}
        ]
        await w.witnesses.tick()
        assert attempts == [failed.said, next_question.said, failed.said, failed.said]
        assert len(w.chronicle.facts("testimony")) == 1


async def test_far_inquiry_with_no_answer_is_removed_when_branch_does_not_change():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        w.witnesses.npc_crimes_enabled = False
        q = Inquiry(
            "disabled-npc-question", LOBART, "Лобарт", ANDRE, "Андре", "Хильда взяла кошелёк", AT_8,
            DAY + 18 * 60, about=HILDA, about_name="Хильда",
        )
        w.witnesses._inquire(q)
        fake.hour = 18

        await w.witnesses.tick()
        assert not w.witnesses.inquiries
        assert not w.chronicle.facts("testimony")
        assert not w.chronicle.facts("inquiry_lapsed")


@pytest.mark.parametrize("error", [GameError, TimeoutError])
@pytest.mark.parametrize("tier", ["near", "walk"])
async def test_gate_claim_error_reports_unanswered_near_question(error, tier):
    fake = FakeGame(branch="A")

    async def gate_claim(witness, asker, said):
        raise error("Game unavailable")

    async with connected(fake) as link:
        w = World(link, fake, lobart())
        w.witnesses.gate_claim = gate_claim
        if tier == "walk":
            fake.npc_states[HILDA]["distance"] = 3000
        conv = w.dialogue.open(LOBART, "Лобарт")
        await w.witnesses.prepare(LOBART)
        c = next(c for c in w.witnesses._near[LOBART] if c.npc == HILDA)
        assert c.tier == tier

        text, success = await w.witnesses._ask(conv, c, "Хильда ждёт меня", AT_8)
        assert not success and "Хильда" in text and "пока не проверены" in text
        assert not w.chronicle.facts("testimony")
        if tier == "walk":
            assert any(
                m["type"] == "action" and m["npc"] == LOBART
                and m["action"] == "go_to_npc" and m.get("args", {}).get("npc") == "PLAYER"
                for m in fake.received
            )


async def test_whom_the_hero_names_to_ask_is_pointed_out_with_the_call_it_takes():
    # 2026-10-29 live: on «спроси Ватраса» Lobart said «Встречу Ватраса — спрошу» and called nothing
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        conv = w.dialogue.open(LOBART, "Лобарт")
        await w.witnesses.prepare(LOBART)

        def offered(phrase: str, role: str = "user") -> str:
            conv.trigger = Message(role, phrase)
            situation = w.witnesses.situation(LOBART) or ""
            line = next((x for x in situation.splitlines() if x.startswith("The hero suggests asking")), "")
            return line

        assert offered("Не веришь — спроси Андре, он подтвердит.") == (
            "The hero suggests asking: Андре. If you decide to ask, call ask_witness "
            "to carry it out."
        )
        assert offered("Спроси Малета или Хильду.").startswith("The hero suggests asking: Хильда, Малет.")
        vino = Candidate("BAU_952_VINO", "Вино", "near", 900.0, True)
        assert _named([vino], "Налей мне вино, хозяин.") == []  # the drink, not Вино
        assert _named([vino], "Спроси у Вино.") == [vino]
        assert offered("[Андре asks you about the hero]", "developer") == ""  # not the hero's words
        w.witnesses._inquire(
            Inquiry("q", LOBART, "Лобарт", ANDRE, "Андре", "всё утро был в городе", AT_8, DAY + 18 * 60)
        )
        assert offered("Спроси Андре.") == ""  # already going to


async def test_who_may_be_asked_and_when_not():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        conv = w.dialogue.open(LOBART, "Лобарт")
        conv.trigger = Message("user", LIE)
        await w.witnesses.prepare(LOBART)
        assert [c.name for c in w.witnesses._near[LOBART]] == ["Хильда", "Малет", "Андре"]

        async def ask(who: str, said: str = "всё утро был в городе") -> tuple[str, str]:
            out = await w.witnesses.handle(
                w.dialogue, conv, ToolCall("ask_witness", {"who": who, "said": said}, "x"), None
            )
            assert out is not None
            return out.status, out.output

        status, text = await ask("Бенгар")
        assert status == "rejected" and "Хильда, Малет, Андре" in text
        status, text = await ask("Хильда", "убил волка")
        assert status == "rejected" and "он этого не говорил" in text
        fake.views[HILDA] = hildas_view("ZS_SLEEP")
        status, text = await ask("Хильда")
        assert (status, text) == ("rejected", "Отклонено: Хильда спит.")
        # the same question to her within the hour: the old answer, no new one
        w.chronicle.record(
            {"fact": "testimony", "id": "T1", "npc": LOBART, "name": "Лобарт", "witness": HILDA,
             "witness_name": "Хильда", "said": "всё утро был в городе", "tier": "near", "saw": [], "told": [],
             "minute": DAY + 9 * 60 + 20}
        )  # fmt: skip
        status, text = await ask("Хильду")
        assert status == "read" and "Ты уже спрашивал: Хильда" in text
        # nobody it knows: no tool
        fake.npc_states = {}
        w.desk._views.clear()
        await w.witnesses.prepare(LOBART)
        assert w.witnesses.tools(LOBART) == []
    params = ASK_TOOL.parameters
    assert params["additionalProperties"] is False
    assert set(params["required"]) == set(params["properties"]) == {"who", "said", "about"}
    assert params["properties"]["about"]["type"] == ["string", "null"]


async def test_a_far_witness_is_asked_at_their_meeting_and_the_answer_is_on_its_mind():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        concerns = Concerns(link, w.chronicle, Deals(link, w.dialogue, w.chronicle))
        concerns.extra.append(w.witnesses.concerns)
        for t in (AT_8, AT_8 + 15):  # Andre saw the hero on the pasture this morning too
            w.seen.saw(hero_seen_by(ANDRE, "Андре", t))
        conv = w.dialogue.open(LOBART, "Лобарт")
        conv.trigger = Message("user", LIE)
        await w.witnesses.prepare(LOBART)
        out = await w.witnesses.handle(
            w.dialogue,
            conv,
            ToolCall("ask_witness", {"who": "Андре", "said": "всё утро был в городе"}, "x"),
            None,
        )
        assert (
            out is not None and out.status == "accepted" and "при встрече (today around 18:00)" in out.output
        )
        assert "Pending questions for your next meeting:\n- Андре" in (w.witnesses.situation(LOBART) or "")
        # a load keeps the question
        again = Witnesses(link, w.dialogue, w.seen, w.desk, w.chronicle, StoryGuard(None))
        assert [q.witness for q in again.inquiries.values()] == [ANDRE]
        w.seen.hearsay = w.witnesses

        fake.hour = 17
        await w.witnesses.tick()
        assert w.chronicle.facts("testimony") == []
        fake.hour, fake.minute = 18, 5
        await w.witnesses.tick()
        t = w.chronicle.facts("testimony")[0]
        assert (t["witness"], t["tier"], t["id"]) == (ANDRE, "far", w.chronicle.facts("inquiry")[0]["id"])
        assert t["told"] and not w.witnesses.inquiries
        notes = [e.content for e in w.dialogue.conversations[LOBART].memory.entries]
        assert any("You asked at your meeting: Андре" in n for n in notes)
        # on its mind: it may come up to the hero about it, until it has spoken of it
        top = concerns.top(LOBART)
        assert (
            top is not None
            and top.key == f"witness:{t['id']}"
            and "а он говорил тебе «всё утро был в городе»" in top.ru
        )
        w.chronicle.record(
            {"fact": "initiative", "npc": LOBART, "occasion": top.key, "day": 1, "hour": 18, "minute": 20}
        )
        assert concerns.top(LOBART) is None
        assert w.seen.tools(LOBART) != []  # catch_lie: a witness saw him


async def test_without_budget_the_witness_is_silent_and_the_answer_is_a_remark():
    fake = FakeGame(branch="A")
    llm = lobart(("город", ASK_HILDA), hilda=[("asks you", FakeStep("Видела."))])
    async with connected(fake) as link:
        w = World(link, fake, llm, budget=Budget(per_npc_per_min=0, total_per_min=0))
        w.seen.saw(hero_seen_by(HILDA, "Хильда", AT_8))
        w.seen.saw(hero_seen_by(HILDA, "Хильда", AT_8 + 5))
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: w.chronicle.facts("testimony") != [], 10)
        memory = w.dialogue.conversations[LOBART].memory
        await _until(
            lambda: any("Witness report:" in e.content for e in memory.entries),
            5,
        )

    assert llm.others.calls == []  # type: ignore[union-attr]
    assert not any("Witness report:" in str(c[1][-1].content) for c in llm.calls)  # a remark, not a turn
    assert w.chronicle.facts("testimony")[0]["told"]


def test_a_lie_told_by_a_witness_is_retold_so():
    lie = AmendsLie(
        "SAID_X_1", "caught", LOBART, "Лобарт", "всё утро был в городе", said=True, witness_name="Хильда"
    )
    assert (
        "сказал ему «всё утро был в городе», а тот узнал от человека по имени Хильда, что это неправда"
        in lie.words()
    )
    ref = LieRef(f"caught:{LOBART}:SAID_X_1", "всё утро был в городе", LOBART, "Лобарт", said=True)
    assert ref.words(LOBART) == "lied to you by saying “всё утро был в городе”"
    assert ref.words(HILDA) == (
        "lied to Лобарт by saying “всё утро был в городе”"
    )


async def test_the_asker_walks_to_a_witness_and_back():
    fake = FakeGame(branch="A")
    llm = lobart(("Witness report:", CATCH), ("город", ASK_HILDA), hilda=[("asks you", FakeStep("Видела."))])
    async with connected(fake) as link:
        w = World(link, fake, llm)
        fake.npc_states[HILDA]["distance"] = 3000  # 30 m: a walk away
        for t in range(AT_8, AT_8 + 11, 5):
            w.seen.saw(hero_seen_by(HILDA, "Хильда", t))
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: w.chronicle.facts("caught") != [], 10)

    acts = [
        (m["npc"], m["action"], m.get("args", {}).get("npc")) for m in fake.received if m["type"] == "action"
    ]
    there, back = acts.index((LOBART, "go_to_npc", HILDA)), acts.index((LOBART, "go_to_npc", "PLAYER"))
    assert there < back and not any(a[0] == HILDA and a[1] == "go_to_npc" for a in acts)  # she stays put
    assert w.chronicle.facts("testimony")[0]["tier"] == "walk"
    assert (LOBART, "witness") in w.held


async def test_a_witness_cut_off_by_the_hero_still_gets_its_answer_to_the_asker():
    fake = FakeGame(branch="A")
    slow = FakeStep("Видела его утром на пастбище, у самых ворот, с утра пораньше, а потом ещё раз у реки.")
    llm = lobart(("Witness report:", CATCH), ("город", ASK_HILDA), hilda=[("asks you", slow)])
    async with connected(fake) as link:
        w = World(link, fake, llm)
        for t in range(AT_8, AT_8 + 11, 5):
            w.seen.saw(hero_seen_by(HILDA, "Хильда", t))
        w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(
            lambda: (c := w.dialogue.conversations.get(HILDA)) is not None and c.reply is not None, 10
        )
        w.dialogue.conversations[HILDA].reply.cancel()  # the hero spoke to her meanwhile
        await _until(lambda: w.chronicle.facts("caught") != [], 10)
    assert w.chronicle.facts("caught")[0]["witness"] == HILDA  # Lobart still heard the answer and reacted


async def test_the_answer_waits_for_the_askers_turn_under_way_and_keeps_catch_lie(monkeypatch):
    # 2026-10-29 live: Lobart was in another turn when Hilda's answer came; the reaction cue went to `pending`
    # of that turn (set_intent only) and the turn with catch_lie never came
    monkeypatch.setattr(gothic_ai.dialogue, "line_duration", lambda text: 0.2)

    class Thinks(ClaimScript):
        """Lobart thinks a second over Maleth's shout: his turn is under way when Hilda answers."""

        async def stream(self, **kw):
            if "You are Лобарт," in kw["instructions"] and "Малет кричит" in str(kw["messages"][-1].content):
                await asyncio.sleep(1.0)
            async for event in super().stream(**kw):
                yield event

    fake = FakeGame(branch="A")
    saw = FakeStep("Видела его утром на пастбище.")
    hilda = ClaimScript([("asks you", saw)], [], "Ну.", only="Хильда")
    llm = Thinks(
        [("Witness report:", CATCH), ("Малет кричит", FakeStep("Погоди, Малет.")),
         ("город", FakeStep("Хм."))],
        [], "Ну?", only="Лобарт", others=hilda,
    )
    async with connected(fake) as link:
        w = World(link, fake, llm)
        for t in range(AT_8, AT_8 + 21, 5):
            w.seen.saw(hero_seen_by(HILDA, "Хильда", t))
        turns: list[dict] = []
        event_turn = w.dialogue.event_turn

        def recorded(npc, cue, *args, **kw):
            turns.append({"npc": npc, **kw})
            return event_turn(npc, cue, *args, **kw)

        w.dialogue.event_turn = recorded  # type: ignore[method-assign]
        conv = w.dialogue.open(LOBART, "Лобарт")
        await w.dialogue.say_as_player(LOBART, LIE)
        await _until(lambda: conv.reply is None or conv.reply.done(), 5)
        await w.witnesses.prepare(LOBART)
        c = next(c for c in w.witnesses._near[LOBART] if c.npc == HILDA)
        assert w.dialogue.event_turn(LOBART, "[Малет кричит тебе с поля.]") is not None
        text, success = await w.witnesses._ask(conv, c, "всё утро был в городе", AT_8 + 90)
        await _until(lambda: w.chronicle.facts("caught") != [], 10)

    assert success and not text
    cues = [str(call[1][-1].content) for call in llm.calls]
    reaction = next(i for i, cue in enumerate(cues) if "Witness report:" in cue)
    assert reaction > next(i for i, cue in enumerate(cues) if "Малет кричит" in cue)
    assert "catch_lie" in [x.name for x in llm.calls[reaction][2]]
    assert "use catch_lie" in cues[reaction]
    # it must decide by a call: catch_lie, or set_intent if it believes him
    assert {"npc": LOBART, "tools": ("catch_lie", "set_intent"), "kind": "witness", "act": True} in turns
    assert not w.witnesses.asking(LOBART)  # the answer is in: group.py may give him answer turns again
    assert w.chronicle.facts("caught")[0]["witness"] == HILDA


async def test_a_meeting_going_on_now_is_no_meeting_to_ask_at():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        fake.hour, fake.minute = 18, 30  # Lobart and Andre meet 18:00–19:00: they are far apart all the same
        await w.witnesses.prepare(LOBART)
        andre = next(c for c in w.witnesses._near[LOBART] if c.npc == ANDRE)
        assert andre.tier == "far" and andre.meets == 2 * DAY + 18 * 60  # tomorrow's


async def test_a_far_answer_leaves_the_mind_with_time_or_once_he_is_caught_for_it():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        w = World(link, fake, lobart())
        concerns = Concerns(link, w.chronicle, Deals(link, w.dialogue, w.chronicle))
        concerns.extra.append(w.witnesses.concerns)
        w.witnesses.on_change.append(concerns.changed)
        w.seen.saw(hero_seen_by(ANDRE, "Андре", AT_8))
        w.seen.saw(hero_seen_by(ANDRE, "Андре", AT_8 + 5))
        for i, said in enumerate(("всё утро был в городе", "с утра сидел в таверне")):
            w.witnesses._inquire(
                Inquiry(f"Q{i}", LOBART, "Лобарт", ANDRE, "Андре", said, DAY + 9 * 60 + 30, DAY + 18 * 60)
            )
        fake.hour, fake.minute = 18, 5
        await w.witnesses.tick()

        def witness() -> list[str]:
            return [c.key for c in concerns.of(LOBART) if c.key.startswith("witness:")]

        assert witness() == ["witness:Q0", "witness:Q1"]
        # caught by С1 in other words: that answer is settled
        w.chronicle.record(
            {"fact": "caught", "npc": LOBART, "title": "был в городе", "said": True, "testimony": "Q1"}
        )
        assert witness() == ["witness:Q0"]  # (and a caught lie of its own now: concerns.lied)
        # half a day later the other one is off its mind too
        fake.day, fake.hour = 2, 7
        await w.witnesses.tick()
        assert witness() == []


class _SlowWitnessGame(FakeGame):
    def __init__(self, *, hold_msg: str | None = None, **kwargs: Any) -> None:
        super().__init__(**kwargs)
        self.hold_msg = hold_msg
        self.hold_action: str | None = None
        self.hold_nth = 1
        self.held_seen = asyncio.Event()
        self.release_held: asyncio.Future[None] | None = None
        self.story_state_calls = 0

    async def handle(self, msg: dict[str, Any]) -> None:
        msg_type = msg["type"]
        if msg_type == "story_state":
            self.story_state_calls += 1
        matches = self.hold_msg == msg_type and (
            self.hold_action is None or msg.get("action") == self.hold_action
        )
        if matches:
            if self.hold_nth > 1:
                self.hold_nth -= 1
            else:
                self.hold_msg = None
                self.hold_action = None
                self.hold_nth = 1
                self.held_seen.set()
                release = self.release_held
                assert release is not None

                async def finish() -> None:
                    await release
                    await FakeGame.handle(self, msg)

                self._spawn(finish())
                return
        await super().handle(msg)


@asynccontextmanager
async def _witness_env(fake: FakeGame, *, llm: Any = None, gate_claim: Any = None):
    async with connected(fake) as link:
        w = World(link, fake, llm or lobart())
        w.witnesses.gate_claim = gate_claim
        if fake.branch is not None:
            await _until(lambda: w.chronicle.branch == fake.branch)
        try:
            yield link, w
        finally:
            rel = getattr(fake, "release_held", None)
            if rel is not None and not rel.done():
                rel.set_result(None)
            await w.witnesses.close()
            if w.chronicle._background or w.dialogue._background:
                await asyncio.gather(
                    *w.chronicle._background, *w.dialogue._background, return_exceptions=True
                )
            w.store.close()


async def _invalidate_witnesses(
    fake: FakeGame,
    link: Any,
    w: World,
    transition: str,
    *,
    branch: str = "B",
    parent_seq: int = 0,
) -> None:
    if transition == "loading":
        await fake.send(type="loading")
        await _until(lambda: w.witnesses._loading)
    elif transition == "loading_world_loaded":
        await fake.send(type="loading")
        await _until(lambda: w.witnesses._loading)
        await fake.send(type="world_loaded", world="OLDWORLD.ZEN")
        await _until(lambda: not w.witnesses._loading and link.world == "OLDWORLD.ZEN")
    elif transition == "direct_world_loaded":
        before_world = w.witnesses._world
        await fake.send(type="world_loaded", world="OLDWORLD.ZEN")
        await _until(lambda: link.world == "OLDWORLD.ZEN" and w.witnesses._world > before_world)
    elif transition == "hello":
        before_world = w.witnesses._world
        await fake.send(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8")
        await _until(lambda: w.witnesses._world > before_world)
    elif transition == "same_branch_session":
        before_world = w.witnesses._world
        await fake.send(type="session", branch=w.chronicle.branch, reason="load")
        await _until(lambda: w.witnesses._world > before_world)
    elif transition == "session_switch":
        await fake.send(type="loading")
        await _until(lambda: w.witnesses._loading)
        await fake.send(type="session", branch=branch, parent="A", parent_seq=parent_seq, reason="load")
        await fake.send(type="world_loaded", world="NEWWORLD.ZEN")
        await _until(lambda: w.chronicle.branch == branch and not w.witnesses._loading)
    elif transition in {"close", "closed"}:
        await w.witnesses.close()
    elif transition in {"disconnect", "disconnected"}:
        assert fake.ws is not None
        await fake.ws.close()
        await _until(lambda: link.closed.is_set())
    else:
        raise AssertionError(f"unknown transition: {transition}")


async def test_close_clears_detaches_preserves_other_hearsay_and_is_idempotent():
    fake = FakeGame(branch="A")
    async with _witness_env(fake) as (link, w):
        wit = w.witnesses
        await wit.prepare(LOBART)
        wit._inquire(
            Inquiry("q1", LOBART, "Лобарт", ANDRE, "Андре", "был в городе", AT_8, DAY + 18 * 60)
        )
        wit._shown[LOBART] = {}
        wit._npc_rows.add((LOBART, "С1"))
        wit._asking.add(LOBART)
        wit._called.add(HILDA)
        wit._expired.add("t1")
        wit.on_change.append(lambda _npc: None)
        assert wit.now > 0
        assert wit._on_message in link.listeners
        assert wit._on_fact in w.chronicle.on_fact
        assert wit in w.dialogue.extensions
        assert w.seen.hearsay is wit

        # Close when sightings.hearsay was already reassigned: preserves the newer owner.
        other_hearsay = SimpleNamespace()
        w.seen.hearsay = other_hearsay  # type: ignore[assignment]
        await wit.close()
        assert wit._closed is True
        assert w.seen.hearsay is other_hearsay
        assert wit.now == 0
        assert wit.inquiries == {} and wit._near == {} and wit._shown == {}
        assert wit._npc_rows == set() and wit._asking == set() and wit._called == set()
        assert wit._expired == set() and wit.on_change == []
        assert wit._on_message not in link.listeners
        assert wit._on_fact not in w.chronicle.on_fact
        assert wit not in w.dialogue.extensions

        # Idempotent second close and ignored post-close messages/facts.
        await wit.close()
        with warnings.catch_warnings(record=True) as caught_warnings:
            warnings.simplefilter("always", RuntimeWarning)
            wit._on_message(Hello(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8"))
            wit._on_message(Loading(type="loading"))
            wit._on_message(Session(type="session", branch="B", reason="load"))
            wit._on_message(WorldLoaded(type="world_loaded", world="OLDWORLD.ZEN"))
            wit._on_fact({"fact": "caught", "npc": LOBART, "title": "был в городе", "said": True})
            gc.collect()
        assert not [item for item in caught_warnings if "was never awaited" in str(item.message)]
        assert wit._closed is True and w.chronicle.facts("exposed") == []

    # When sightings.hearsay still points to self, close() detaches it to None.
    fake2 = FakeGame(branch="A")
    async with _witness_env(fake2) as (_, w2):
        assert w2.seen.hearsay is w2.witnesses
        await w2.witnesses.close()
        assert w2.seen.hearsay is None


async def test_run_exits_on_close_and_disconnect_and_skips_while_loading(monkeypatch):
    monkeypatch.setattr(gothic_ai.witnesses, "TICK_S", 0.02)

    fake = _SlowWitnessGame(branch="A")
    async with _witness_env(fake) as (_, w):
        w.witnesses._inquire(
            Inquiry("q1", LOBART, "Лобарт", ANDRE, "Андре", "был в городе", AT_8, DAY + 8 * 60)
        )
        await fake.send(type="loading")
        await _until(lambda: w.witnesses._loading)
        states_before = fake.story_state_calls
        run_task = asyncio.create_task(w.witnesses.run())
        try:
            await asyncio.sleep(0.06)
            assert fake.story_state_calls == states_before
            assert w.chronicle.facts("testimony") == []

            await fake.send(type="world_loaded", world="OLDWORLD.ZEN")
            await _until(lambda: w.chronicle.facts("testimony") != [])

            await w.witnesses.close()
            await asyncio.wait_for(run_task, timeout=1.0)
        finally:
            if not run_task.done():
                run_task.cancel()
                await asyncio.gather(run_task, return_exceptions=True)

    fake2 = FakeGame(branch="A")
    async with _witness_env(fake2) as (link2, w2):
        run_task2 = asyncio.create_task(w2.witnesses.run())
        try:
            await asyncio.sleep(0.02)
            assert fake2.ws is not None
            await fake2.ws.close()
            await _until(lambda: link2.closed.is_set())
            await asyncio.wait_for(run_task2, timeout=1.0)
        finally:
            if not run_task2.done():
                run_task2.cancel()
                await asyncio.gather(run_task2, return_exceptions=True)


async def test_messages_portal_vs_session_vs_direct_world_loaded():
    fake = FakeGame(branch="A")
    async with _witness_env(fake) as (link, w):
        wit = w.witnesses
        await wit.prepare(LOBART)
        wit._inquire(
            Inquiry("q1", LOBART, "Лобарт", ANDRE, "Андре", "был в городе", AT_8, DAY + 18 * 60)
        )
        wit._expired.add("t-old")
        wit._asking.add(LOBART)
        wit._called.add(HILDA)
        wit._shown[LOBART] = {}
        wit._npc_rows.add((LOBART, "С1"))
        token_before = wit._token()

        # Portal transition: Loading -> WorldLoaded preserves inquiries & _expired and invalidates token.
        await fake.send(type="loading")
        await _until(lambda: wit._loading)
        assert wit._valid(token_before) is False
        assert wit.now == 0 and wit._near == {} and wit._shown == {}
        assert wit._npc_rows == set() and wit._asking == set() and wit._called == set()
        assert "q1" in wit.inquiries and wit._expired == {"t-old"}

        await fake.send(type="world_loaded", world="OLDWORLD.ZEN")
        await _until(lambda: not wit._loading and link.world == "OLDWORLD.ZEN")
        assert wit._valid(token_before) is False
        assert "q1" in wit.inquiries and wit._expired == {"t-old"}

        # Session() clears _asking/_called even without prior Loading(); subsequent WorldLoaded is a no-op.
        wit._asking.add(LOBART)
        wit._called.add(HILDA)
        seq = w.store.head("A")
        await fake.send(type="session", branch="B", parent="A", parent_seq=seq, reason="load")
        await _until(lambda: w.chronicle.branch == "B" and not wit._asking and not wit._called)
        world_after_session = wit._world
        token_after_session = wit._token()
        assert wit._valid(token_after_session) is True

        await fake.send(type="world_loaded", world="OLDWORLD.ZEN")
        await link.story_state()
        assert link.world == "OLDWORLD.ZEN"
        assert wit._world == world_after_session
        assert wit._valid(token_after_session) is True

        # Direct WorldLoaded (world changed without Loading -> bumps world_generation) invalidates token.
        await fake.send(type="world_loaded", world="NEWWORLD.ZEN")
        await _until(lambda: link.world == "NEWWORLD.ZEN" and wit._world > world_after_session)
        assert wit._valid(token_after_session) is False


@pytest.mark.parametrize("reason", ["loading", "closed", "disconnected", "no_branch"])
async def test_prepare_and_candidates_skip_when_inactive(reason: str):
    fake = _SlowWitnessGame(branch=None if reason == "no_branch" else "A")
    async with _witness_env(fake) as (link, w):
        wit = w.witnesses
        if reason != "no_branch":
            await _invalidate_witnesses(fake, link, w, reason)
        states_before = fake.story_state_calls
        await wit.prepare(LOBART)
        assert await wit.candidates(LOBART) == []
        assert LOBART not in wit._near
        assert fake.story_state_calls == states_before


@pytest.mark.parametrize(
    "transition",
    ["loading_world_loaded", "direct_world_loaded", "hello", "session_switch", "close", "disconnect"],
)
async def test_prepare_and_candidates_do_not_overwrite_near_or_clock_when_invalidated(transition: str):
    fake = _SlowWitnessGame(branch="A")
    async with _witness_env(fake) as (link, w):
        wit = w.witnesses
        fake.hold_msg = "story_state"
        fake.release_held = asyncio.get_running_loop().create_future()
        task = asyncio.create_task(wit.prepare(LOBART))
        await fake.held_seen.wait()

        seq_before = w.store.head("A")
        await _invalidate_witnesses(fake, link, w, transition, parent_seq=seq_before)
        fake.release_held.set_result(None)
        await task

        if transition == "disconnect":
            assert wit._near.get(LOBART, []) == []
        else:
            assert LOBART not in wit._near
        assert wit.now == 0


async def test_handle_rejects_inactive_and_inflight_fresh_and_preserves_new_world_in_finally(monkeypatch):
    # 1) Pre-call rejection when loading/closed/disconnected/no_branch.
    for reason in ("loading", "closed", "disconnected", "no_branch"):
        fake = FakeGame(branch=None if reason == "no_branch" else "A")
        async with _witness_env(fake) as (link, w):
            conv = w.dialogue.open(LOBART, "Лобарт")
            conv.trigger = Message("user", LIE)
            if reason != "no_branch":
                await w.witnesses.prepare(LOBART)
                await _invalidate_witnesses(fake, link, w, reason)
            out = await w.witnesses.handle(
                w.dialogue, conv, ToolCall("ask_witness", {"who": "Хильду", "said": LIE}, "a1"), None,
            )
            assert out is not None and out.status == "rejected"

    # 2) Invalidation while desk.fresh() is in flight rejects without mutating state or scheduling job.
    for transition in ("loading_world_loaded", "session_switch", "close", "disconnect"):
        fake = _SlowWitnessGame(branch="A")
        async with _witness_env(fake) as (link, w):
            conv = w.dialogue.open(LOBART, "Лобарт")
            conv.trigger = Message("user", LIE)
            await w.witnesses.prepare(LOBART)
            journal_entries: list[dict[str, Any]] = []
            w.witnesses.journal = Journal(journal_entries.append)
            scheduled: list[Any] = []
            monkeypatch.setattr(
                w.dialogue, "after_speech", lambda _c, job, scheduled=scheduled: scheduled.append(job),
            )

            fake.hold_msg = "npc_view"
            fake.release_held = asyncio.get_running_loop().create_future()
            task = asyncio.create_task(
                w.witnesses.handle(
                    w.dialogue,
                    conv,
                    ToolCall("ask_witness", {"who": "Хильду", "said": "всё утро был в городе"}, "a1"),
                    None,
                )
            )
            await fake.held_seen.wait()
            await _invalidate_witnesses(fake, link, w, transition, parent_seq=w.store.head("A"))
            fake.release_held.set_result(None)
            out = await task
            assert out is not None and out.status == "rejected"
            assert scheduled == [] and journal_entries == []
            assert LOBART not in w.witnesses._asking and HILDA not in w.witnesses._called

    # 3) job() finally: does not clear a newer world's _asking/_called, while disconnect still cleans up.
    for transition in ("loading_world_loaded", "disconnect"):
        fake = FakeGame(branch="A")
        async with _witness_env(fake) as (link, w):
            conv = w.dialogue.open(LOBART, "Лобарт")
            conv.trigger = Message("user", LIE)
            await w.witnesses.prepare(LOBART)
            jobs: list[Any] = []
            monkeypatch.setattr(w.dialogue, "after_speech", lambda _c, job, jobs=jobs: jobs.append(job))
            entered = asyncio.Event()
            release = asyncio.get_running_loop().create_future()

            async def slow_borrow(
                _conv: Any,
                _why: str,
                *,
                _entered: asyncio.Event = entered,
                _release: asyncio.Future[Any] = release,
            ) -> bool:
                _entered.set()
                await _release
                return False

            monkeypatch.setattr(w.dialogue, "borrow_body", slow_borrow)
            out = await w.witnesses.handle(
                w.dialogue,
                conv,
                ToolCall("ask_witness", {"who": "Хильду", "said": "всё утро был в городе"}, "a1"),
                None,
            )
            assert out is not None and out.status == "accepted" and len(jobs) == 1

            job_task = asyncio.create_task(jobs[0]())
            await entered.wait()
            await _invalidate_witnesses(fake, link, w, transition)
            if transition == "loading_world_loaded":
                w.witnesses._asking.add(LOBART)
                w.witnesses._called.add(HILDA)
            release.set_result(None)
            assert await job_task == ("", False)
            if transition == "loading_world_loaded":
                assert LOBART in w.witnesses._asking and HILDA in w.witnesses._called
            else:
                assert LOBART not in w.witnesses._asking and HILDA not in w.witnesses._called


@pytest.mark.parametrize(
    "stage",
    ["borrow_conv", "go_to_npc", "borrow_wconv", "testify", "return_walk", "reply_wait"],
)
@pytest.mark.parametrize("transition", ["loading_world_loaded", "session_switch", "close", "disconnect"])
async def test_ask_invalidated_mid_flight_cleans_bodies_and_skips_stale_rpcs_and_react(
    monkeypatch, stage: str, transition: str,
):
    fake = _SlowWitnessGame(branch="A")
    async with _witness_env(fake) as (link, w):
        conv = w.dialogue.open(LOBART, "Лобарт")
        if stage in ("go_to_npc", "return_walk"):
            fake.npc_states[HILDA]["distance"] = 3000
        await w.witnesses.prepare(LOBART)
        c = next(cand for cand in w.witnesses._near[LOBART] if cand.npc == HILDA)

        returned: list[tuple[str, str]] = []
        orig_return = w.dialogue.return_body
        monkeypatch.setattr(
            w.dialogue,
            "return_body",
            lambda cv, why: (returned.append((cv.npc, why)), orig_return(cv, why))[1],
        )
        talking_calls: list[tuple[str, bool]] = []
        w.witnesses.talking = lambda npc, on: talking_calls.append((npc, on))
        reacted: list[str] = []
        monkeypatch.setattr(w.witnesses, "_react", lambda npc, _t: reacted.append(npc))

        borrow_reasons: list[tuple[str, str]] = []
        orig_borrow = w.dialogue.borrow_body
        gate_entered = asyncio.Event()
        fake.release_held = asyncio.get_running_loop().create_future()

        async def tracked_borrow(cv: Any, why: str) -> bool:
            borrow_reasons.append((cv.npc, why))
            if (stage == "borrow_conv" and cv.npc == LOBART and why == "witness") or (
                stage == "borrow_wconv" and cv.npc == HILDA and why == "witness"
            ):
                gate_entered.set()
                assert fake.release_held is not None
                await fake.release_held
                return True
            return await orig_borrow(cv, why)

        monkeypatch.setattr(w.dialogue, "borrow_body", tracked_borrow)

        reply_release = asyncio.Event()
        if stage == "go_to_npc":
            fake.hold_msg, fake.hold_action = "action", "go_to_npc"
        elif stage == "testify":
            fake.hold_msg = "story_state"
        elif stage == "return_walk":
            fake.hold_msg, fake.hold_action, fake.hold_nth = "action", "go_to_npc", 2
        elif stage == "reply_wait":
            monkeypatch.setattr(gothic_ai.witnesses, "WAIT_S", 10.0)
            conv.reply = asyncio.create_task(reply_release.wait())

            async def wait_reply_hook(awaitable: Any, *args: Any, **kwargs: Any) -> bool:
                if awaitable is conv.reply:
                    gate_entered.set()
                return await orig_await_valid(awaitable, *args, **kwargs)

            orig_await_valid = w.witnesses._await_while_valid
            monkeypatch.setattr(w.witnesses, "_await_while_valid", wait_reply_hook)

        task = asyncio.create_task(w.witnesses._ask(conv, c, "всё утро был в городе", AT_8))
        if stage in ("borrow_conv", "borrow_wconv", "reply_wait"):
            await gate_entered.wait()
        else:
            await fake.held_seen.wait()

        received_at_invalidation = len(fake.received)
        await _invalidate_witnesses(fake, link, w, transition, parent_seq=w.store.head("A"))
        fake.release_held.set_result(None)

        try:
            text, ok = await asyncio.wait_for(task, timeout=1.0)
        finally:
            reply_release.set()
            if conv.reply is not None:
                await asyncio.gather(conv.reply, return_exceptions=True)

        assert (text, ok) == ("", False)
        assert reacted == []
        assert not any(why == "listen" for _, why in borrow_reasons)
        assert (LOBART, "witness") in returned
        if stage == "borrow_conv":
            assert talking_calls == []
        else:
            assert (HILDA, True) in talking_calls and (HILDA, False) in talking_calls
        if stage in ("borrow_wconv", "testify", "reply_wait"):
            assert (HILDA, "witness") in returned
        if stage == "reply_wait":
            assert conv.reply is not None
            if transition == "session_switch":
                assert conv.reply.cancelled()
            else:
                assert not conv.reply.cancelled()
        post_actions = [
            m for m in fake.received[received_at_invalidation:] if m.get("type") == "action"
        ]
        assert post_actions == []


@pytest.mark.parametrize("exc_type", [asyncio.CancelledError, RuntimeError])
@pytest.mark.parametrize("spoken_to", [True, False])
async def test_ask_finally_cleans_bodies_and_talking_on_error(
    monkeypatch, exc_type: type[BaseException], spoken_to: bool,
):
    fake = FakeGame(branch="A")
    async with _witness_env(fake) as (_, w):
        conv = w.dialogue.open(LOBART, "Лобарт")
        await w.witnesses.prepare(LOBART)
        c = next(cand for cand in w.witnesses._near[LOBART] if cand.npc == HILDA)
        w.witnesses.partner = (lambda: HILDA) if spoken_to else (lambda: None)
        talking_calls: list[tuple[str, bool]] = []
        w.witnesses.talking = lambda npc, on: talking_calls.append((npc, on))
        returned: list[tuple[str, str]] = []
        orig_return = w.dialogue.return_body
        monkeypatch.setattr(
            w.dialogue,
            "return_body",
            lambda cv, why: (returned.append((cv.npc, why)), orig_return(cv, why))[1],
        )
        orig_borrow = w.dialogue.borrow_body

        async def failing_listen(cv: Any, why: str) -> bool:
            if cv.npc == HILDA and why == "listen":
                raise exc_type("boom")
            return await orig_borrow(cv, why)

        async def failing_speak(*_a: Any, **_kw: Any) -> None:
            raise exc_type("boom")

        if spoken_to:
            monkeypatch.setattr(w.dialogue, "borrow_body", failing_listen)
        else:
            monkeypatch.setattr(w.witnesses, "_speak", failing_speak)

        with pytest.raises(exc_type):
            await w.witnesses._ask(conv, c, "всё утро был в городе", AT_8)

        assert (HILDA, "witness") in returned and (LOBART, "witness") in returned
        assert (HILDA, True) in talking_calls
        if spoken_to:
            assert (HILDA, False) not in talking_calls
        else:
            assert (HILDA, False) in talking_calls


async def test_ask_finally_rechecks_valid_before_turn_to(monkeypatch):
    # Invalidation during talking(False) before turn_to skips turn_to while still returning conv.
    fake = FakeGame(branch="A")
    async with _witness_env(fake) as (_, w):
        conv = w.dialogue.open(LOBART, "Лобарт")
        await w.witnesses.prepare(LOBART)
        c = next(cand for cand in w.witnesses._near[LOBART] if cand.npc == HILDA)
        returned: list[tuple[str, str]] = []
        orig_return = w.dialogue.return_body
        monkeypatch.setattr(
            w.dialogue,
            "return_body",
            lambda cv, why: (returned.append((cv.npc, why)), orig_return(cv, why))[1],
        )

        def invalidate_on_untalk(_npc: str, on: bool) -> None:
            if not on:
                w.witnesses._reset_world(loading=True)

        w.witnesses.talking = invalidate_on_untalk
        monkeypatch.setattr(w.witnesses, "_react", lambda _npc, _t: None)
        await w.witnesses._ask(conv, c, "всё утро был в городе", AT_8)
        assert (LOBART, "witness") in returned
        assert not any(
            m["type"] == "action" and m["npc"] == LOBART
            and m["action"] == "turn_to" and m.get("args", {}).get("npc") == HERO
            for m in fake.received
        )


@pytest.mark.parametrize("stage", ["event_turn", "voice_join", "until_speaking"])
@pytest.mark.parametrize("transition", ["loading_world_loaded", "close", "disconnect"])
async def test_speak_unblocks_immediately_on_invalidation_without_cancelling_event_turn(
    monkeypatch, stage: str, transition: str,
):
    monkeypatch.setattr(gothic_ai.witnesses, "WAIT_S", 10.0)
    fake = FakeGame(branch="A")
    async with _witness_env(fake) as (link, w):
        wconv = w.dialogue.open(HILDA, "Хильда")
        t = WitnessTestimony("t1", LOBART, "Лобарт", HILDA, "Хильда", "всё утро", "near", AT_8, AT_8)
        entered = asyncio.Event()
        release = asyncio.Event()
        join_cancelled = False
        event_task: asyncio.Task[None] | None = None

        if stage == "event_turn":
            async def slow_turn() -> None:
                entered.set()
                await release.wait()

            event_task = asyncio.create_task(slow_turn())
            monkeypatch.setattr(w.dialogue, "event_turn", lambda *_a, **_kw: event_task)
        else:
            turn_started = False
            done_task: asyncio.Task[None] = asyncio.create_task(asyncio.sleep(0))
            await done_task

            def fake_event_turn(*_a: Any, **_kw: Any) -> asyncio.Task[None]:
                nonlocal turn_started
                turn_started = True
                return done_task

            monkeypatch.setattr(w.dialogue, "event_turn", fake_event_turn)
            if stage == "voice_join":
                async def slow_join() -> None:
                    nonlocal join_cancelled
                    entered.set()
                    try:
                        await release.wait()
                    except asyncio.CancelledError:
                        join_cancelled = True
                        raise

                wconv.voice = SimpleNamespace(join=slow_join)  # type: ignore[assignment]
            else:
                wconv.voice = None

                def still_speaking(npc: str) -> bool:
                    if npc == HILDA and turn_started:
                        entered.set()
                        return True
                    return False

                monkeypatch.setattr(w.dialogue, "speaking", still_speaking)

        speak_task = asyncio.create_task(w.witnesses._speak(wconv, t))
        await entered.wait()
        await _invalidate_witnesses(fake, link, w, transition)
        try:
            await asyncio.wait_for(speak_task, timeout=1.0)
        finally:
            release.set()
            if event_task is not None:
                await asyncio.gather(event_task, return_exceptions=True)

        if stage == "event_turn":
            assert event_task is not None and not event_task.cancelled()
        elif stage == "voice_join":
            assert join_cancelled is True


@pytest.mark.parametrize("stage", ["_state", "gate_claim", "gate_claim_error"])
@pytest.mark.parametrize(
    "transition",
    ["same_branch_session", "loading_world_loaded", "close", "disconnect"],
)
async def test_tick_and_testify_abort_on_invalidation_without_dropping_or_lapsing_inquiry(
    stage: str, transition: str,
):
    fake = _SlowWitnessGame(branch="A")
    gate_entered = asyncio.Event()
    gate_release = asyncio.get_running_loop().create_future()

    async def gate_claim(_w: str, _a: str, _s: str) -> str:
        gate_entered.set()
        await gate_release
        if stage == "gate_claim_error":
            raise GameError("transient")
        return "Подтверждаю."

    async with _witness_env(fake, gate_claim=None if stage == "_state" else gate_claim) as (link, w):
        crimes = Crimes(link, w.chronicle)
        w.witnesses.crimes = crimes
        crimes.people.update({LOBART: {"guild": 8, "npctype": 0}, ANDRE: {"guild": 2, "npctype": 0}})
        record_theft(w.chronicle, witness=ANDRE)
        w.seen.saw(hero_seen_by(ANDRE, "Андре", AT_8))
        q = Inquiry("q-far", LOBART, "Лобарт", ANDRE, "Андре", "всё утро был в городе", AT_8, DAY + 8 * 60)
        w.witnesses._inquire(q)
        changes: list[str] = []
        w.witnesses.on_change.append(changes.append)

        if stage == "_state":
            fake.hold_msg = "story_state"
            fake.release_held = asyncio.get_running_loop().create_future()
        tick_task = asyncio.create_task(w.witnesses.tick())
        if stage == "_state":
            await fake.held_seen.wait()
        else:
            await gate_entered.wait()

        await _invalidate_witnesses(fake, link, w, transition)
        if stage == "_state":
            assert fake.release_held is not None
            fake.release_held.set_result(None)
        else:
            gate_release.set_result(None)
        await tick_task

        assert w.chronicle.facts("testimony") == []
        assert w.chronicle.facts("inquiry_lapsed") == []
        assert w.chronicle.facts("crime_side") == []
        assert changes == []
        assert q.attempts == 0
        assert w.witnesses.inquiries[q.id].attempts == 0 if transition != "close" else True
        if stage == "_state":
            assert w.witnesses.now == 0
        if transition != "close":
            assert q.id in w.witnesses.inquiries


@pytest.mark.parametrize("reason", ["loading", "closed", "disconnected", "no_branch"])
async def test_sync_entrypoints_and_on_fact_guarded_when_inactive(reason: str):
    fake = FakeGame(branch=None if reason == "no_branch" else "A")
    async with _witness_env(fake) as (link, w):
        wit = w.witnesses
        wit.now = DAY + 18 * 60
        wit._near[LOBART] = [Candidate(HILDA, "Хильда", "near", 500.0, True)]
        wit._asking.add(LOBART)
        wit._called.add(HILDA)
        if reason != "no_branch":
            w.seen.saw(hero_seen_by(ANDRE, "Андре", AT_8))
            await wit._testify(
                "far-t1", LOBART, "Лобарт", ANDRE, "Андре", "был в городе", "far", AT_8
            )
            w.chronicle.record({
                "fact": "testimony", "id": "cov-t1", "npc": LOBART, "name": "Лобарт",
                "witness": HILDA, "witness_name": "Хильда", "said": "был в городе",
                "tier": "near", "at": AT_8, "minute": DAY + 9 * 60,
                "saw": [], "told": [], "cover": "deal-1", "vouch": "Был со мной.",
            })
            wit.situation(LOBART)
            assert wit.tools(LOBART) != []
            assert wit.told(LOBART, "С1") is not None
            await _invalidate_witnesses(fake, link, w, reason)

        assert wit.situation(LOBART) is None
        assert wit.tools(LOBART) == []
        assert wit.concerns(LOBART) == []
        assert wit.recall(LOBART, "геро") is None
        assert wit.told(LOBART, "С1") is None
        assert wit.asking(LOBART) is False
        assert wit.called(HILDA) is False
        assert wit.any(LOBART) is False
        assert wit.testimonies(LOBART) == []

        before_entries = (
            len(w.dialogue.conversations[LOBART].memory.entries)
            if LOBART in w.dialogue.conversations
            else 0
        )
        exposed_before = len(w.chronicle.facts("exposed")) if w.chronicle.branch else 0
        wit._on_fact({
            "fact": "caught", "npc": LOBART, "title": "был в городе",
            "said": True, "quest": "q1",
        })
        if w.chronicle.branch is not None:
            assert len(w.chronicle.facts("exposed")) == exposed_before
        if LOBART in w.dialogue.conversations:
            assert len(w.dialogue.conversations[LOBART].memory.entries) == before_entries


async def test_minimal_stub_link_and_witnesses_new_resilience(monkeypatch):
    monkeypatch.setattr(gothic_ai.witnesses, "TICK_S", 0.02)

    class _StubLink:
        def __init__(self, *, with_closed: bool) -> None:
            self.listeners: list[Any] = []
            self.session: Any = None
            self.snapshots: dict[str, Any] = {}
            if with_closed:
                self.closed = asyncio.Event()

    for with_closed in (False, True):
        store = MemoryStore(":memory:")
        try:
            stub: Any = _StubLink(with_closed=with_closed)
            chronicle = Chronicle(stub, store)
            chronicle._on_session(Session(type="session", branch="kp-1", reason="new_game"))
            dialogue = DialogueManager(stub, FakeBackend(delay=0), PersonaProvider(None), memory=store)
            social = Social()
            desk = PerceptionDesk(
                stub, social=lambda _social=social: _social, places=BOOK,  # type: ignore[arg-type,return-value]
            )
            sightings = Sightings(stub, store, desk, chronicle)
            wit = Witnesses(stub, dialogue, sightings, desk, chronicle, StoryGuard(None))
            dialogue.extensions.append(wit)

            assert wit._seen_world_gen == 0
            assert wit._valid(wit._token()) is True
            assert wit._active_sync() is True
            wit._on_message(WorldLoaded(type="world_loaded", world="OLDWORLD.ZEN"))
            assert wit._valid(wit._token()) is True

            run_task = asyncio.create_task(wit.run())
            await asyncio.sleep(0.02)
            await wit.close()
            await asyncio.wait_for(run_task, timeout=1.0)
            await wit.close()
            assert wit._on_message not in stub.listeners
            assert wit._on_fact not in chronicle.on_fact
            assert wit not in dialogue.extensions
            await asyncio.gather(*chronicle._background, *dialogue._background, return_exceptions=True)
        finally:
            store.close()

    bare = Witnesses.__new__(Witnesses)
    bare.chronicle = SimpleNamespace(branch=None)  # type: ignore[assignment]
    assert bare._active_sync() is False
    assert bare.situation(LOBART) is None
    assert bare.tools(LOBART) == []
    assert bare.concerns(LOBART) == []
    assert bare.recall(LOBART, "геро") is None
    assert bare.told(LOBART, "С1") is None
    assert bare.asking(LOBART) is False
    assert bare.called(HILDA) is False
    assert bare.any(LOBART) is False
    assert bare.testimonies(LOBART) == []
    await bare.close()

    minimal = Witnesses.__new__(Witnesses)
    minimal.chronicle = SimpleNamespace(branch="A", facts=lambda _kind=None: [])  # type: ignore[assignment]
    minimal.dialogue = SimpleNamespace(conversations={})  # type: ignore[assignment]
    minimal.sightings = SimpleNamespace(now=0)  # type: ignore[assignment]
    minimal.npc_crimes_enabled = True
    minimal.cover_enabled = True
    minimal.inquiries = {}
    minimal._near = {}
    minimal._shown = {}
    minimal._npc_rows = set()
    minimal._asking = set()
    minimal._called = set()
    minimal._expired = set()
    minimal.now = 0
    assert minimal.situation(LOBART) is None
    assert minimal.tools(LOBART) == []
    assert minimal.concerns(LOBART) == []
    assert minimal.recall(LOBART, "геро") is None
    assert minimal.told(LOBART, "С1") is None
    assert minimal.asking(LOBART) is False
    assert minimal.called(HILDA) is False
    assert minimal.any(LOBART) is False
    assert minimal.testimonies(LOBART) == []
    minimal._on_message(Loading(type="loading"))
    assert minimal._loading is True and minimal.situation(LOBART) is None
    await minimal.close()

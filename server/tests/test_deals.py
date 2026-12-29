import asyncio
import gc
import warnings
from types import SimpleNamespace
from typing import Any
from unittest.mock import AsyncMock, Mock

import pytest

import gothic_ai.deals
from gothic_ai.bounty import Bounty
from gothic_ai.characters import Card
from gothic_ai.chronicle import Chronicle
from gothic_ai.contracts import Give, Kill, Reward, Task, gold_text
from gothic_ai.crimes import Crimes
from gothic_ai.deals import Deal, Deals, LieRef
from gothic_ai.dialogue import DialogueManager
from gothic_ai.face_cues import choose_leak
from gothic_ai.game import GameDisconnected
from gothic_ai.gates import GateResultUnknown
from gothic_ai.guide import Way
from gothic_ai.llm import ToolCall
from gothic_ai.llm.fake import FakeBackend, FakeStep
from gothic_ai.meetings import Meetings, MeetTerm
from gothic_ai.memory import MemoryStore
from gothic_ai.parley import Parley
from gothic_ai.persona import PersonaProvider
from gothic_ai.protocol import (
    DealAccept,
    DealDecline,
    DealHideCmd,
    Hello,
    Loading,
    SayLeak,
    Session,
    WorldLoaded,
)
from gothic_ai.talk import Talk, TalkDesk
from gothic_ai.trust import Trust
from tests.fake_game import FakeGame, connected
from tests.test_dialogue import XARDAS, _until

POTION, GOLD = "ITPO_HEALTH_01", "ITMI_GOLD"
BRAGO = "BDT_1014_BANDIT_L"


def _offer(npc_gives: int, gold: int, call_id: str = "c1") -> ToolCall:
    args = {
        "npc_gives": [{"item": POTION, "count": npc_gives}],
        "hero_gives": [{"item": GOLD, "count": gold}],
    }
    return ToolCall("propose_deal", args, call_id)


async def _setup(fake: FakeGame, llm: FakeBackend, store: MemoryStore, *, gates=None):
    fake.symbols = {GOLD: "item", POTION: "item"}
    fake.item_names = {GOLD: "Золото", POTION: "Эликсир лечения"}
    fake.npc_items = {XARDAS: {POTION: 3}}
    link_cm = connected(fake)
    link = await link_cm.__aenter__()
    dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
    chronicle = Chronicle(link, store)
    deals = Deals(link, dialogue, chronicle, gates=gates)
    dialogue.extensions.append(deals)
    await link.snapshot(XARDAS)
    dialogue.open(XARDAS, "Ксардас")
    return link_cm, dialogue, chronicle, deals


def _shown(fake: FakeGame) -> list[dict]:
    return [m for m in fake.deals if m["type"] == "deal_show"]


async def test_felt_leaks_need_a_dishonest_deal_intent_and_enabled_cheating():
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend(delay=0), MemoryStore(":memory:"))
    try:
        chronicle.record({"fact": "npc_intent", "npc": XARDAS, "deal": "honest", "keeps": True})
        assert all(choose_leak(dialogue, XARDAS, str(i), "afraid", 0) is None for i in range(1000))
        chronicle.record({"fact": "npc_intent", "npc": XARDAS, "deal": "lie", "keeps": False})
        leaks = [choose_leak(dialogue, XARDAS, str(i), "afraid", 0) for i in range(1000)]
        assert abs(sum(leak is not None for leak in leaks) / 1000 - 0.28) <= 0.05
        deals.cheat = False
        assert all(choose_leak(dialogue, XARDAS, str(i), "afraid", 0) is None for i in range(1000))
        dialogue.debug_leak = "lower"  # --debug-leak: every felt tag leaks, without a known lie
        assert all(
            choose_leak(dialogue, XARDAS, str(i), "afraid", 2) == SayLeak(felt="afraid", half="lower", word=2)
            for i in range(100)
        )
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_haggle_then_accept_what_he_saw():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    llm = FakeBackend(
        script=[
            FakeStep("Эликсир — за пятьдесят золотых.", [_offer(1, 50)]),
            FakeStep("Ладно, тридцать.", [_offer(1, 30, "c2")]),
            FakeStep("По рукам."),
        ],
        delay=0,
    )
    link_cm, dialogue, chronicle, deals = await _setup(fake, llm, store)
    try:
        assert "propose_deal" in [t.name for t in dialogue._offered(XARDAS)]
        assert "withdraw_deal" not in [t.name for t in dialogue._offered(XARDAS)]
        await dialogue.say_as_player(XARDAS, "Продай эликсир.")
        await _until(lambda: len(_shown(fake)) == 1)
        v1 = _shown(fake)[0]
        assert (v1["version"], v1["npc"]) == (1, XARDAS)
        assert v1["npc_gives"] == [{"item": POTION, "count": 1, "text": "Эликсир лечения"}]
        assert v1["hero_gives"] == [{"item": GOLD, "count": 50, "text": "50 золотых"}]
        assert "withdraw_deal" in [t.name for t in dialogue._offered(XARDAS)]

        # haggling changes the terms in the same window
        await dialogue.say_as_player(XARDAS, "Дорого.")
        await _until(lambda: len(_shown(fake)) == 2)
        v2 = _shown(fake)[1]
        assert (v2["deal"], v2["version"], v2["hero_gives"][0]["count"]) == (v1["deal"], 2, 30)
        situation = llm.calls[1][1][-2].content
        assert (
            "The hero has yet to accept your offer: From you: Эликсир лечения. From the hero: 50"
            in (situation)
        )

        # he has too little: nothing changes hands, the offer stays
        fake.hero_items = {GOLD: 10}
        await fake.send(type="deal_accept", deal=v1["deal"], version=2)
        await _until(lambda: fake.statuses.count("notice") == 1)
        await _until(lambda: len(_shown(fake)) == 3)
        assert deals.open[XARDAS].state == "open"
        assert fake.hero_items == {GOLD: 10} and chronicle.facts("deal") == []

        # what he saw a moment ago is not what is shown now: not carried out, the window shows v2 again
        fake.hero_items = {GOLD: 40}
        await fake.send(type="deal_accept", deal=v1["deal"], version=1)
        await _until(lambda: len(_shown(fake)) == 4)
        assert _shown(fake)[3]["version"] == 2 and fake.hero_items == {GOLD: 40}

        # he accepts v2: everything changes hands at once, the npc answers
        await fake.send(type="deal_accept", deal=v1["deal"], version=2)
        await _until(lambda: chronicle.facts("deal") != [])
        assert fake.hero_items == {GOLD: 10, POTION: 1} and fake.npc_items[XARDAS] == {POTION: 2, GOLD: 30}
        effects = [m for m in fake.story if m["type"] == "story_effect"][-1]
        assert effects["check"] is True
        assert {"type": "deal_hide", "deal": v1["deal"]} in fake.deals
        fact = chronicle.facts("deal")[0]
        assert (fact["npc"], fact["version"], fact["hero_gives"][0]["count"]) == (XARDAS, 2, 30)
        await _until(lambda: len(llm.calls) == 3)
        assert "the deal is complete" in llm.calls[2][1][-1].content
        assert [t.name for t in llm.calls[2][2]] == ["set_intent"]  # a wish fulfilled may be dropped
        notes = [e.content for e in dialogue.conversations[XARDAS].memory.entries]
        assert any("The hero accepted your deal" in n and "30 gold" in n for n in notes)
        assert XARDAS not in deals.open and deals.situation(XARDAS) is None
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_declined_the_npc_offers_otherwise():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    llm = FakeBackend(
        script=[
            FakeStep("Эликсир — за пятьдесят.", [_offer(1, 50)]),
            FakeStep("Ну, тогда сорок.", [_offer(1, 40, "c2")]),
        ],
        delay=0,
    )
    link_cm, dialogue, chronicle, deals = await _setup(fake, llm, store)
    try:
        await dialogue.say_as_player(XARDAS, "Продай эликсир.")
        await _until(lambda: len(_shown(fake)) == 1)
        # N: the window is gone in the game already; the npc hears of it and may offer again
        await fake.send(type="deal_decline", deal="D1", version=1)
        await _until(lambda: len(llm.calls) == 2)
        assert "The hero declined the deal" in llm.calls[1][1][-1].content
        assert [t.name for t in llm.calls[1][2]] == ["propose_deal"]
        # offered less, the request's tools are the same: the start of the npc's requests does not change
        every = [t.name for t in llm.sent_tools[0]]
        assert "propose_deal" in every and "withdraw_deal" in every and "set_intent" in every
        assert [[t.name for t in tools] for tools in llm.sent_tools] == [every, every]
        assert llm.cache_keys == [XARDAS, XARDAS]
        await _until(lambda: len(_shown(fake)) == 2)
        again = _shown(fake)[1]
        assert (again["deal"], again["version"], again["hero_gives"][0]["count"]) == ("D2", 1, 40)
        assert {"type": "deal_hide", "deal": "D1"} in fake.deals
        notes = [e.content for e in dialogue.conversations[XARDAS].memory.entries]
        assert any("The hero declined your offer" in n and "50 gold" in n for n in notes)
        assert chronicle.facts("deal") == []
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_what_cannot_be_offered():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        snap = dialogue.link.snapshots[XARDAS]

        async def offer(npc_gives, hero_gives):
            return await deals.propose(
                XARDAS, "Ксардас", {"npc_gives": npc_gives, "hero_gives": hero_gives}, snap
            )

        o = await offer([{"item": "ITAR_PAL_H", "count": 1}], [])
        assert (
            o.status == "rejected" and "you have no ITAR_PAL_H" in o.output and "Эликсир лечения" in o.output
        )
        o = await offer([{"item": POTION, "count": 5}], [])
        assert o.status == "rejected" and "you have only 3" in o.output
        o = await offer([{"item": "ITMW_ZWEIHAENDER1", "count": 1}], [])  # in its hands
        assert o.status == "rejected"
        o = await offer([], [{"item": "ITMI_NOTHING", "count": 1}])
        assert o.status == "rejected" and "unknown items: ITMI_NOTHING" in o.output
        o = await offer([], [])
        assert o.status == "rejected" and "no terms" in o.output
        o = await offer([{"item": POTION, "count": 0}], [])
        assert o.status == "rejected"
        assert _shown(fake) == []

        # the same item twice is added up; the same terms again change nothing
        o = await offer(
            [{"item": POTION, "count": 1}, {"item": POTION, "count": 1}], [{"item": GOLD, "count": 5}]
        )
        assert o.status == "accepted"
        await _until(lambda: _shown(fake) != [])
        assert _shown(fake)[-1]["npc_gives"][0]["count"] == 2
        o = await offer([{"item": POTION, "count": 2}], [{"item": GOLD, "count": 5}])
        assert "already sees" in o.output and len(_shown(fake)) == 1

        # withdrawn: the window goes
        call = ToolCall("withdraw_deal", {}, "w1")
        conv = dialogue.conversations[XARDAS]
        o = await deals.handle(dialogue, conv, call, snap)
        assert o is not None and o.status == "accepted" and XARDAS not in deals.open
        await _until(lambda: fake.deals[-1] == {"type": "deal_hide", "deal": "D1"})
        o = await deals.handle(dialogue, conv, call, snap)
        assert o is not None and o.status == "rejected"
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_a_thing_of_its_story_by_a_guessed_id():
    # 2026-10-14: Cavalorn asked for his letter as ITWR_CAVALORNLETTER twice, and no window came
    sealed, opened, map_ = (
        "ITWR_SATURASFIRSTMESSAGE_ADDON_SEALED",
        "ITWR_SATURASFIRSTMESSAGE_ADDON",
        "ITWR_MAP_NEWWORLD_ORNAMENTS_ADDON",
    )
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    fake.symbols.update({sealed: "item", opened: "item", map_: "item", "DIA_X": "dialog"})
    fake.item_names.update({sealed: "Запечатанное послание", opened: "Вскрытое послание", map_: "Карта"})
    deals.things = lambda npc: {sealed, opened, map_, GOLD, "ITMI_NOT_IN_THE_GAME", "DIA_X"}
    try:
        snap = dialogue.link.snapshots[XARDAS]

        async def offer(hero_gives, bring=()):
            args = {
                "npc_gives": [{"item": POTION, "count": 1}],
                "hero_gives": hero_gives,
                "task": {"kill": [], "bring": list(bring), "days": 0},
            }
            return await deals.propose(XARDAS, "Ксардас", args, snap)

        letter = {"item": "ITWR_CAVALORNLETTER", "count": 1}
        fake.hero_items = {map_: 1, sealed: 1, GOLD: 30}  # the map is a letter too, but not his: one of his
        deals.things = lambda npc: {sealed, opened, GOLD}
        o = await offer([letter, {"item": GOLD, "count": 5}])
        assert o.status == "accepted"
        assert "Unknown item ITWR_CAVALORNLETTER" in o.output
        assert f"Запечатанное послание ({sealed})" in o.output
        await _until(lambda: _shown(fake) != [])
        assert [t["item"] for t in _shown(fake)[-1]["hero_gives"]] == [sealed, GOLD]

        # he has none of its letters, or two: it is told the things of its story, of the kind it asked first
        deals.things = lambda npc: {sealed, opened, map_, GOLD, "ITMI_NOT_IN_THE_GAME", "DIA_X"}
        for items in ({GOLD: 30}, {sealed: 1, map_: 1}):
            fake.hero_items = items
            o = await offer([letter])
            assert o.status == "rejected" and o.output == (
                "Rejected: unknown items: ITWR_CAVALORNLETTER. Items from your quests: "
                f"Карта ({map_}); Вскрытое послание ({opened}); Запечатанное послание ({sealed}); "
                f"Золото ({GOLD})."
            )
        # what it wants brought some day is not looked for on him
        fake.hero_items = {sealed: 1}
        o = await offer([], bring=[letter])
        assert o.status == "rejected" and "unknown items: ITWR_CAVALORNLETTER." in o.output
        # with no story graph it is just told there is no such thing
        deals.things = None
        o = await offer([letter])
        assert o.output == "Rejected: unknown items: ITWR_CAVALORNLETTER."
        assert len(_shown(fake)) == 1
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_an_offer_not_taken_goes_with_the_conversation():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        snap = dialogue.link.snapshots[XARDAS]
        args = {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 20}]}
        await deals.propose(XARDAS, "Ксардас", args, snap)
        deals.end(XARDAS, "walked_away")
        await _until(lambda: [m["type"] for m in fake.deals] == ["deal_show", "deal_hide"])
        notes = [e.content for e in dialogue.conversations[XARDAS].memory.entries]
        assert any("The hero walked away without accepting. Your offer was withdrawn" in n for n in notes)
        # accepting it now does nothing
        fake.hero_items = {GOLD: 50}
        await fake.send(type="deal_accept", deal="D1", version=1)
        await asyncio.sleep(0.2)
        assert not any(m["type"] == "story_effect" for m in fake.story)
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_any_end_of_the_conversation_takes_the_offer():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        talk = TalkDesk(dialogue.link, dialogue)
        talk.on_talk_end.append(deals.end)
        snap = dialogue.link.snapshots[XARDAS]
        args = {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 20}]}
        await deals.propose(XARDAS, "Ксардас", args, snap)
        talk.partner = Talk(XARDAS, "Ксардас", 0.0, 0.0)
        talk._end("switched", "Диего")  # the hero turned to someone else
        await _until(lambda: XARDAS not in deals.open)
        await _until(lambda: fake.deals[-1] == {"type": "deal_hide", "deal": "D1"})
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_the_npc_no_longer_has_it():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    llm = FakeBackend("Ох, а эликсира-то уже нет.", delay=0)
    link_cm, dialogue, chronicle, deals = await _setup(fake, llm, store)
    try:
        snap = dialogue.link.snapshots[XARDAS]
        args = {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 20}]}
        await deals.propose(XARDAS, "Ксардас", args, snap)
        fake.npc_items[XARDAS] = {}  # sold it to someone else meanwhile
        fake.hero_items = {GOLD: 50}
        await fake.send(type="deal_accept", deal="D1", version=1)
        await _until(lambda: XARDAS not in deals.open)
        assert fake.hero_items == {GOLD: 50} and chronicle.facts("deal") == []
        assert fake.deals[-1] == {"type": "deal_hide", "deal": "D1"}
        await _until(lambda: len(llm.calls) == 1)
        assert "The deal failed" in llm.calls[0][1][-1].content
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "lang, expected",
    [
        (
            None,
            (
                "Эликсир лечения",
                "За поручение: опыт +50",
                "Поручение: убить: волки ×2",
                "Срок: до конца дня 3",
            ),
        ),
        (
            "pl",
            (
                "Mikstura leczenia",
                "Nagroda za zadanie: doświadczenie +50",
                "Zadanie: cel do zabicia — wilki ×2",
                "Termin: do końca dnia 3",
            ),
        ),
    ],
)
def test_offer_uses_game_language_while_the_model_reads_english(monkeypatch, lang, expected):
    monkeypatch.delenv("GAME_LANG", raising=False)
    monkeypatch.delenv("GOTHIC_DUB_LANG", raising=False)
    if lang:
        monkeypatch.setenv("GAME_LANG", lang)
    offer = Deal(
        "D1",
        XARDAS,
        "Xardas",
        1,
        (Give(POTION, 1, expected[0]),),
        (),
        task=Task((Kill("GIL_WOLF", 1, "волки", 2),), due=2),
        reward=Reward(xp=50),
        item_labels={POTION: "Healing potion"},
    )
    window = offer.show()
    assert [row.text for row in (*window.npc_gives, *window.hero_gives)] == list(expected)
    assert (window.npc_gives[0].item, window.npc_gives[0].count) == (POTION, 1)
    assert offer.terms() == (
        "From you: Healing potion, Quest reward: experience +50. "
        "From the hero: Task: kill: wolves ×2, Deadline: by the end of day 3"
    )


def test_gold_reads_right():
    assert [gold_text(n) for n in (1, 2, 11, 21, 30)] == [
        "1 золотой",
        "2 золотых",
        "11 золотых",
        "21 золотой",
        "30 золотых",
    ]


BOOK = f"caught:{XARDAS}:MIS_BOOK"


async def test_he_forgives_a_lie_and_keeps_quiet_about_it():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        snap = dialogue.link.snapshots[XARDAS]
        caught = {
            "fact": "caught",
            "quest": "MIS_BOOK",
            "npc": XARDAS,
            "name": "Ксардас",
            "title": "Принести книгу",
        }
        chronicle.record({**caught, "how": "видел сам", "day": 1})
        assert "He has lied to you before" in Trust(chronicle).situation(XARDAS)
        situation = deals.situation(XARDAS) or ""
        assert f"- {BOOK}: the hero lied to you about completing “Принести книгу”" in situation

        async def offer(**terms):
            args = {
                "npc_gives": [],
                "hero_gives": [],
                "forgive": [],
                "silence": [],
                "hero_later": [],
                "repay": [],
            }
            return await deals.propose(XARDAS, "Ксардас", {**args, **terms}, snap)

        o = await offer(forgive=["caught:NOBODY:MIS_X"])
        assert o.status == "rejected" and "unknown lie" in o.output and BOOK in o.output
        o = await offer(forgive=[BOOK], silence=[BOOK], hero_gives=[{"item": GOLD, "count": 30}])
        assert o.status == "accepted" and "Forgives the lie about “Принести книгу”" in o.output
        await _until(lambda: _shown(fake) != [])
        shown = _shown(fake)[-1]
        assert [t["text"] for t in shown["npc_gives"]] == [
            "Прощает ложь про «Принести книгу»",
            "Молчит о лжи про «Принести книгу»",
        ]
        assert shown["npc_gives"][0]["item"] == ""  # nothing to check in his purse

        fake.hero_items = {GOLD: 30}
        await deals.accept(shown["deal"], 1)
        fact = chronicle.facts("deal")[0]
        assert (fact["forgive"], fact["silence"], fact["gold"]) == ([BOOK], [BOOK], 30)
        line = Trust(chronicle).situation(XARDAS) or ""
        assert (
            "He has lied to you before" not in line
            and "He made amends for lying: «Принести книгу» — paid 30" in line
        )
        # forgiven: no longer among what he can forgive
        assert BOOK not in (deals.situation(XARDAS) or "")
        o = await offer(forgive=[BOOK])
        assert o.status == "rejected" and "already forgiven" in o.output
    finally:
        await link_cm.__aexit__(None, None, None)


def _theft(chronicle: Chronicle, *, witness: str, victim: str = XARDAS, crime_id: str = "C1"):
    chronicle.record(
        {
            "fact": "crime", "id": crime_id, "kind": "theft", "victim": victim, "owner": victim,
            "item": POTION, "count": 2, "day": 1, "hour": 14, "minute": 20,
            "place": {"x": 0, "y": 0, "z": 0}, "waypoint": "FARM", "community": "farm",
        }
    )
    chronicle.record({"fact": "crime_seen", "npc": witness, "crime": crime_id})


async def test_crime_deals_require_the_victim_or_an_actual_witness():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        _theft(chronicle, witness=XARDAS, victim="LESTER")
        snap = dialogue.link.snapshots[XARDAS]
        result = await deals.propose(XARDAS, "Ксардас", {"forgive": ["crime:C1"]}, snap)
        assert result.status == "rejected" and "only the victim" in result.output
        result = await deals.propose(XARDAS, "Ксардас", {"silence": ["crime:invented"]}, snap)
        assert result.status == "rejected"
        assert not chronicle.facts("forgiven") and not chronicle.facts("silenced")

        # Knowing a rumor does not make him a witness who can sell his silence.
        chronicle.record({
            "fact": "rumor", "kind": "theft", "crime": "C1", "to": "LOBART", "from": XARDAS, "hops": 1,
        })
        result = await deals.propose("LOBART", "Лобарт", {"silence": ["crime:C1"]}, None)
        assert result.status == "rejected" and "only a witness" in result.output

        result = await deals.propose(XARDAS, "Ксардас", {"silence": ["crime:C1"]}, snap)
        assert result.status == "accepted" and "crime:C1" in (deals.situation(XARDAS) or "")
        assert not chronicle.facts("silenced")  # the offer alone changes nothing
        offer = deals.open[XARDAS]
        await deals.accept(offer.id, offer.version)
        assert chronicle.facts("silenced")[0]["crime"] == "C1"
        assert deals.crimes.known(XARDAS)[0].silenced
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "cover,expected",
    [
        ({"crime": "crime:C1"}, {"crime": "C1"}),
        ({"day": 2}, {"day": 1}),
        ({"day": 1}, {"day": 0}),
        ({"vouch": "Всё утро был со мной."}, {"day": 1, "vouch": "Всё утро был со мной."}),
        ({"vouch": ""}, {"day": 1, "vouch": ""}),
        (
            {"crime": "C1", "day": 2, "vouch": "Он был в поле."},
            {"crime": "C1", "day": 1, "vouch": "Он был в поле."},
        ),
    ],
)
async def test_cover_terms_are_shown_and_recorded_only_on_acceptance(cover, expected):
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        if "crime" in cover:
            _theft(chronicle, witness=XARDAS)
        outcome = await deals.propose(XARDAS, "Ксардас", {"cover": cover}, None)
        assert outcome.status == "accepted"
        assert not chronicle.facts("covered") and not chronicle.facts("silenced")
        offer = deals.open[XARDAS]
        assert "прикрыть тебя:" in offer.show().npc_gives[0].text
        assert "Cover for you" in offer.terms()
        await deals.accept(offer.id, offer.version)
        assert chronicle.facts("covered") == [
            {"fact": "covered", "npc": XARDAS, "deal": offer.id, **expected}
        ]
        assert chronicle.facts("deal")[0]["cover"] == expected
        if "crime" in cover:
            [silenced] = chronicle.facts("silenced")
            assert (silenced["crime"], silenced["cover"]) == ("C1", offer.id)
            assert deals.crimes.known(XARDAS)[0].silenced
        else:
            assert not chronicle.facts("silenced")
        deals.reload()
        result = await deals.propose(XARDAS, "Ксардас", {"cover": {"vouch": ""}}, None)
        assert result.status == "accepted" and deals.open[XARDAS].id != offer.id
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "cover,why",
    [
        ({}, "at least one"),
        ({"crime": None, "day": None, "vouch": None}, "at least one"),
        ({"crime": "invented"}, "only a witness"),
        ({"day": 4}, "today"),
        ({"day": 0}, "today"),
        ({"day": True}, "today"),
        ({"vouch": "я" * 201}, "200"),
    ],
)
async def test_cover_rejects_unknown_crime_remote_day_and_empty_terms(cover, why):
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        result = await deals.propose(XARDAS, "Ксардас", {"cover": cover}, None)
        assert result.status == "rejected" and why in result.output
        assert not deals.open and not chronicle.facts("covered")
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_cover_requires_seen_crime_and_can_follow_a_silence_deal():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        _theft(chronicle, witness="LESTER")
        chronicle.record(
            {
                "fact": "rumor",
                "kind": "theft",
                "crime": "C1",
                "to": XARDAS,
                "from": "LESTER",
            }
        )
        result = await deals.propose(XARDAS, "Ксардас", {"cover": {"crime": "C1"}}, None)
        assert result.status == "rejected" and "only a witness" in result.output
        chronicle.record({"fact": "crime_seen", "npc": XARDAS, "crime": "C1"})
        chronicle.record({"fact": "silenced", "npc": XARDAS, "crime": "C1", "deal": "old"})
        result = await deals.propose(XARDAS, "Ксардас", {"cover": {"crime": "C1"}}, None)
        assert result.status == "accepted"
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("crimes,cover", [(True, False), (False, True)])
async def test_cover_is_unavailable_without_cover_or_crimes(crimes, cover):
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle) if crimes else None
    deals.cover = cover
    try:
        tool = next(t for t in deals.tools(XARDAS) if t.name == "propose_deal")
        assert "cover" not in tool.parameters["properties"] and "(cover)" not in tool.description
        assert "cover" not in deals.all_tools[0].parameters["properties"]
        result = await deals.propose(XARDAS, "Ксардас", {"cover": {"vouch": ""}}, None)
        assert result.status == "rejected" and "disabled" in result.output
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_a_victim_can_forgive_a_crime_he_heard_of():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        _theft(chronicle, witness="LESTER")
        snap = dialogue.link.snapshots[XARDAS]
        result = await deals.propose(XARDAS, "Ксардас", {"forgive": ["crime:C1"]}, snap)
        assert result.status == "rejected"  # being the owner is not knowledge
        chronicle.record({
            "fact": "rumor", "kind": "theft", "crime": "C1", "to": XARDAS, "from": "LESTER", "hops": 1,
        })
        assert "crime:C1" in (deals.situation(XARDAS) or "")
        result = await deals.propose(XARDAS, "Ксардас", {"forgive": ["crime:C1"]}, snap)
        assert result.status == "accepted"
        offer = deals.open[XARDAS]
        await deals.accept(offer.id, offer.version)
        forgiven = chronicle.facts("forgiven")[0]
        assert (forgiven["crime"], forgiven["npc"], forgiven["paid"]) == ("C1", XARDAS, False)
        assert deals.crimes.known(XARDAS)[0].forgiven
        assert "crime:C1" not in (deals.situation(XARDAS) or "")
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_repay_a_theft_returns_the_whole_item_quantity_once():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        _theft(chronicle, witness=XARDAS)
        snap = dialogue.link.snapshots[XARDAS]
        for wanted in ([], [{"item": POTION, "count": 1}]):
            result = await deals.propose(
                XARDAS, "Ксардас", {"repay": ["crime:C1"], "hero_gives": wanted}, snap
            )
            assert result.status == "rejected" and "all stolen goods" in result.output
        result = await deals.propose(XARDAS, "Ксардас", {
            "repay": ["crime:C1"], "hero_gives": [{"item": POTION, "count": 2}],
        }, snap)
        assert result.status == "accepted"
        fake.hero_items = {POTION: 2}
        offer = deals.open[XARDAS]
        await deals.accept(offer.id, offer.version)
        assert fake.hero_items[POTION] == 0 and fake.npc_items[XARDAS][POTION] == 5
        forgiven = chronicle.facts("forgiven")[0]
        assert forgiven["paid"] and forgiven["hero_gives"][0]["count"] == 2
        assert chronicle.facts("deal")[0]["repay"] == ["crime:C1"]
        assert not chronicle.facts("debt_paid")
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_repay_a_theft_by_agreed_price_only_forgives_after_transfer():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        _theft(chronicle, witness=XARDAS)
        snap = dialogue.link.snapshots[XARDAS]
        result = await deals.propose(XARDAS, "Ксардас", {
            "repay": ["crime:C1"], "hero_gives": [{"item": GOLD, "count": 30}],
        }, snap)
        assert result.status == "accepted"
        offer = deals.open[XARDAS]
        fake.hero_items = {GOLD: 29}
        await deals.accept(offer.id, offer.version)
        assert not chronicle.facts("forgiven") and fake.hero_items[GOLD] == 29
        assert not deals.crimes.known(XARDAS)[0].forgiven
        fake.hero_items[GOLD] = 30
        await deals.accept(offer.id, offer.version)
        assert fake.hero_items[GOLD] == 0 and fake.npc_items[XARDAS][GOLD] == 30
        assert chronicle.facts("forgiven")[0]["paid"]
    finally:
        await link_cm.__aexit__(None, None, None)


def test_a_lie_in_his_own_words():
    said = LieRef(f"caught:{XARDAS}:", "всё утро был в городе", XARDAS, "Ксардас", said=True)
    assert said.words(XARDAS) == "lied to you by saying “всё утро был в городе”"
    assert said.words("LESTER") == (
        "lied to Ксардас by saying “всё утро был в городе”"
    )
    quest = LieRef(BOOK, "Принести книгу", XARDAS, "Ксардас")
    assert quest.words(XARDAS) == "lied to you about completing “Принести книгу”"
    # a reward taken for nothing reads the same with or without it
    found = LieRef(f"found_out:{XARDAS}:MIS_BOOK", "Принести книгу", XARDAS, "Ксардас", said=True)
    assert "taking the reward for “Принести книгу”" in found.words(XARDAS)


async def test_lies_of_keeps_his_own_words():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, _dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        lie = {"quest": "", "title": "всё утро был в городе", "said": True, "day": 1}
        chronicle.record({"fact": "caught", "npc": XARDAS, "name": "Ксардас", "how": "видел сам", **lie})
        chronicle.record({"fact": "caught", "npc": XARDAS, "name": "Ксардас", "quest": "MIS_BOOK"})
        heard = {"kind": "caught", "about": XARDAS, "about_name": "Ксардас", "from": XARDAS, "hops": 1}
        chronicle.record({"fact": "rumor", "to": "LESTER", **heard, **lie})
        known, _, _ = deals.lies_of(XARDAS)
        assert known[f"caught:{XARDAS}:"].said and not known[BOOK].said
        heard_of = deals.lies_of("LESTER")[0][f"caught:{XARDAS}:"]
        assert heard_of.said and heard_of.words("LESTER").endswith(
            "by saying “всё утро был в городе”"
        )
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_a_debt_by_its_day_or_a_broken_word():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        snap = dialogue.link.snapshots[XARDAS]
        args = {
            "npc_gives": [],
            "hero_gives": [],
            "forgive": [],
            "silence": [],
            "hero_later": [],
            "repay": [],
        }
        o = await deals.propose(
            XARDAS,
            "Ксардас",
            {
                **args,
                "npc_gives": [{"item": POTION, "count": 1}],
                "hero_later": [{"item": GOLD, "count": 25, "days": 1}],
            },
            snap,
        )
        assert o.status == "accepted" and "Later: 25 gold — by the end of day 3" in o.output  # today: day 2
        await _until(lambda: _shown(fake) != [])
        shown = _shown(fake)[-1]
        assert shown["hero_gives"] == [{"item": "", "count": 0, "text": "Позже: 25 золотых — до конца дня 3"}]
        await deals.accept(shown["deal"], 1)
        assert fake.hero_items == {POTION: 1}  # the potion now, the gold later
        (debt,) = deals.debts.values()
        assert (debt.due, debt.give.count, debt.paid) == (2, 25, False)
        assert f"- {debt.id}: 25 gold by the end of day 3" in (deals.situation(XARDAS) or "")

        # the day is over: a broken word, to him and in his memory
        assert deals.overdue(2) == []
        assert deals.overdue(3) == [debt] and deals.overdue(4) == []
        assert chronicle.facts("broken")[0]["what"] == "25 gold by the end of day 3"
        line = Trust(chronicle).situation(XARDAS) or ""
        assert "He broke his word: promised to return 25 gold by the end of day 3 but did not." in line
        assert "You no longer take the hero at his word" in line and Trust(chronicle).broken(XARDAS)
        assert "overdue, the hero broke his word" in (deals.situation(XARDAS) or "")
        notes = [e.content for e in dialogue.conversations[XARDAS].memory.entries]
        assert any("The hero missed the debt deadline" in n for n in notes)

        # late, he pays it back
        o = await deals.propose(XARDAS, "Ксардас", {**args, "repay": ["nope"]}, snap)
        assert o.status == "rejected" and debt.id in o.output
        # the debt again in his gold as well (a live model did that): told what it comes to
        twice = {**args, "repay": [debt.id], "hero_gives": [{"item": GOLD, "count": 25}]}
        o = await deals.propose(XARDAS, "Ксардас", twice, snap)
        assert (
            o.status == "accepted"
            and ("debt is included automatically") in o.output
            and "50 gold in total" in o.output
        )
        await deals.propose(XARDAS, "Ксардас", {**args, "repay": [debt.id]}, snap)
        await _until(lambda: len(_shown(fake)) == 3)
        shown = _shown(fake)[-1]
        assert shown["hero_gives"] == [{"item": GOLD, "count": 25, "text": "Долг: 25 золотых"}]
        fake.hero_items = {GOLD: 25}
        await deals.accept(shown["deal"], shown["version"])
        assert debt.paid and chronicle.facts("debt_paid")[0]["id"] == debt.id and fake.hero_items[GOLD] == 0
        assert "The hero's debts to you" not in (deals.situation(XARDAS) or "")
        # a load brings the debts back as they stand
        deals._load()
        assert deals.debts[debt.id].paid and deals.debts[debt.id].broken
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_day_is_told_when_it_changes(monkeypatch):
    monkeypatch.setattr(gothic_ai.deals, "DEBTS_EVERY_S", 0.01)
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    watch = None
    try:
        days: list[int] = []
        deals.on_day.append(days.append)
        assert deals.day is None
        # a deal with a debt reads the day
        later = [{"item": GOLD, "count": 25, "days": 2}]
        o = await deals.propose(XARDAS, "Ксардас", {"hero_later": later}, None)
        assert o.status == "accepted"
        await _until(lambda: _shown(fake) != [])
        await deals.accept(_shown(fake)[-1]["deal"], 1)
        assert days == [1] and deals.day == 1

        # the debts' watch reads it again: the same day is not told twice, a new one is
        watch = asyncio.create_task(deals.run())
        await asyncio.sleep(0.1)
        assert days == [1]
        fake.day = 2
        await _until(lambda: days == [1, 2])
        assert deals.day == 2 and chronicle.facts("broken") == []
        fake.day = 4
        await _until(lambda: chronicle.facts("broken") != [])
        assert days == [1, 2, 4]

        # another world may be of another day
        await fake.send(type="loading")
        await _until(lambda: deals.day is None)

        # a debt written past the deals is theirs once they reload
        chronicle.record({"fact": "debt", "id": "e2e", "npc": XARDAS, "item": GOLD, "count": 5, "due": 3})
        assert "e2e" not in deals.debts
        deals.reload()
        assert deals.debts["e2e"].give.count == 5 and len(deals.debts) == 2
    finally:
        if watch is not None:
            watch.cancel()
        await link_cm.__aexit__(None, None, None)


class _IgnoresAllowed(FakeBackend):
    """A model that calls what it sees in the request, whether it is offered or not."""

    async def stream(
        self, *, instructions, messages, tools=None, tool_choice=None, allowed=None, cache_key=None
    ):
        async for event in super().stream(
            instructions=instructions, messages=messages, tools=tools, tool_choice=tool_choice
        ):
            yield event


async def test_a_tool_not_offered_in_the_turn_is_rejected():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    llm = _IgnoresAllowed(
        script=[FakeStep("Эликсир — за пятьдесят.", [_offer(1, 50)]), FakeStep("Ладно.")], delay=0
    )
    link_cm, dialogue, _, deals = await _setup(fake, llm, store)
    try:
        dialogue.event_turn(XARDAS, "[Герой кивнул.]", tools=("set_intent",))
        await _until(lambda: len(llm.calls) == 2)
        assert "propose_deal" in [t.name for t in llm.calls[0][2]]  # in the request
        assert "сейчас propose_deal тебе недоступен" in llm.calls[1][1][-1].output
        assert XARDAS not in deals.open and _shown(fake) == []
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("hours", [1, 24])
async def test_bandit_truce_is_a_real_deal_accepted_with_y(hours):
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    dialogue.guild_of = lambda npc: 9 if npc == BRAGO else 0
    parley = Parley(dialogue.link, dialogue, chronicle)
    deals.parley = parley
    try:
        snap = await dialogue.link.snapshot(BRAGO)
        conv = dialogue.open(BRAGO, "Браго")
        outcome = await parley.handle(
            dialogue,
            conv,
            ToolCall("ultimatum", {"demand": "Заплати сто золотых", "seconds": 30}, "u1"),
            snap,
        )
        assert outcome is not None and outcome.status == "accepted"
        fake.hero_items = {GOLD: 200}
        result = await deals.propose(
            BRAGO,
            "Браго",
            {"hero_gives": [{"item": GOLD, "count": 100}], "truce": {"hours": hours}},
            snap,
        )
        assert result.status == "accepted" and parley.truce(BRAGO) is None
        assert parley.ultimatum(BRAGO) is not None
        offer = deals.open[BRAGO]
        await _until(lambda: _shown(fake) != [])
        assert any("Перемирие" in t["text"] for t in _shown(fake)[-1]["npc_gives"])
        await fake.send(type="deal_accept", deal=offer.id, version=offer.version)
        await _until(lambda: bool(chronicle.facts("deal")))
        assert fake.hero_items[GOLD] == 100 and fake.npc_items[BRAGO][GOLD] == 100
        assert chronicle.facts("deal")[0]["truce"] == {"hours": hours}
        assert parley.ultimatum(BRAGO) is None and parley.truce(BRAGO) is not None
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_truce_without_a_clock_fails_before_any_exchange():
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:")
    )
    dialogue.guild_of = lambda npc: 9
    deals.parley = Parley(dialogue.link, dialogue, chronicle)
    try:
        snap = await dialogue.link.snapshot(BRAGO, fresh=True)
        result = await deals.propose(
            BRAGO,
            "Браго",
            {"hero_gives": [{"item": GOLD, "count": 100}], "truce": {"hours": 1}},
            snap,
        )
        assert result.status == "accepted"
        offer = deals.open[BRAGO]
        dialogue.link.snapshots.clear()
        deals.parley._minute = None
        assert deals.parley.now() is None
        with pytest.raises(ValueError, match="truce needs the game clock"):
            await deals.accept(offer.id, offer.version)
        assert offer.state == "open"
        assert fake.hero_items[GOLD] == 200 and fake.npc_items.get(BRAGO, {}).get(GOLD, 0) == 0
        assert not chronicle.facts("deal") and not chronicle.facts("truce")
        assert not any(msg["type"] == "story_effect" for msg in fake.story)
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("truce", [False, True])
async def test_deal_clears_ultimatum_and_keeps_truce_before_any_post_payment_request(monkeypatch, truce):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:")
    )
    dialogue.guild_of = lambda npc: 9 if npc == BRAGO else 0
    parley = Parley(dialogue.link, dialogue, chronicle)
    deals.parley = parley
    try:
        snap = await dialogue.link.snapshot(BRAGO)
        await parley.handle(
            dialogue,
            dialogue.open(BRAGO, "Браго"),
            ToolCall("ultimatum", {"demand": "Заплати сто золотых", "seconds": 30}, "u1"),
            snap,
        )
        outcome = await deals.propose(
            BRAGO,
            "Браго",
            {
                "hero_gives": [{"item": GOLD, "count": 100}],
                **({"truce": {"hours": 1}} if truce else {}),
            },
            snap,
        )
        assert outcome.status == "accepted"
        offer = deals.open[BRAGO]
        now = parley.now()
        exchange = dialogue.link.story_effect
        send = deals._send

        async def exchange_then_lose_clock(*args, **kwargs):
            await exchange(*args, **kwargs)
            assert fake.hero_items[GOLD] == 100
            dialogue.link.snapshots.clear()
            parley._minute = None
            assert parley.now() is None

        async def send_after_peace(msg):
            assert parley.ultimatum(BRAGO) is None
            assert bool(parley.truce(BRAGO)) is truce
            await send(msg)

        async def day_before_exchange(_):
            assert fake.hero_items[GOLD] == 200
            assert parley.ultimatum(BRAGO) is not None
            return {}

        monkeypatch.setattr(dialogue.link, "story_effect", exchange_then_lose_clock)
        monkeypatch.setattr(deals, "_send", send_after_peace)
        monkeypatch.setattr(gothic_ai.deals, "_day", day_before_exchange)
        await deals.accept(offer.id, offer.version)
        assert offer.state == "done" and len(chronicle.facts("deal")) == 1
        if truce:
            assert chronicle.facts("truce")[0]["until"] == now + 60
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("truce", [{"hours": 0}, {"hours": 25}, {"hours": True}, {"hours": 1.5}, {}])
async def test_invalid_truce_term_is_rejected(truce):
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    dialogue.guild_of = lambda npc: 9
    deals.parley = Parley(dialogue.link, dialogue, chronicle)
    try:
        result = await deals.propose(XARDAS, "Ксардас", {"truce": truce}, None)
        assert result.status == "rejected" and "truce" in result.output
        assert not deals.open and not chronicle.facts("deal")
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_truce_requires_bandit_and_enabled_parley():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    try:
        assert "truce" not in deals.all_tools[0].parameters["properties"]
        result = await deals.propose(XARDAS, "Ксардас", {"truce": {"hours": 1}}, None)
        assert result.status == "rejected" and "disabled" in result.output
        deals.parley = Parley(dialogue.link, dialogue, chronicle)
        assert "truce" in deals.all_tools[0].parameters["properties"]
        result = await deals.propose(XARDAS, "Ксардас", {"truce": {"hours": 1}}, None)
        assert result.status == "rejected" and "only a bandit" in result.output
        assert not deals.open
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_accepting_any_deal_clears_bandit_ultimatum():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    link_cm, dialogue, chronicle, deals = await _setup(fake, FakeBackend("…", delay=0), store)
    dialogue.guild_of = lambda npc: 9 if npc == BRAGO else 0
    parley = Parley(dialogue.link, dialogue, chronicle)
    deals.parley = parley
    try:
        snap = await dialogue.link.snapshot(BRAGO)
        conv = dialogue.open(BRAGO, "Браго")
        await parley.handle(
            dialogue,
            conv,
            ToolCall("ultimatum", {"demand": "Дай мне пять золотых", "seconds": 30}, "u1"),
            snap,
        )
        assert parley.ultimatum(BRAGO) is not None
        fake.hero_items = {GOLD: 5}
        outcome = await deals.propose(
            BRAGO, "Браго", {"hero_gives": [{"item": GOLD, "count": 5}]}, snap
        )
        assert outcome.status == "accepted" and parley.ultimatum(BRAGO) is not None
        offer = deals.open[BRAGO]
        await deals.accept(offer.id, offer.version)
        assert parley.ultimatum(BRAGO) is None and parley.truce(BRAGO) is None
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("npc,minimum", [("BDT_1013_BANDIT_L", 10), (BRAGO, 150)])
@pytest.mark.parametrize("secret", ["client_name", "client_place"])
async def test_bandit_secret_sale_requires_its_real_price_and_records_the_paid_secret(npc, minimum, secret):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 300}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:")
    )
    dialogue.guild_of = lambda _: 9
    deals.bounty = Bounty(dialogue.link, dialogue, chronicle)
    try:
        snap = await dialogue.link.snapshot(npc)
        terms = {"secret": secret, "hero_gives": [{"item": GOLD, "count": minimum - 1}]}
        result = await deals.propose(npc, "Бандит", terms, snap)
        assert result.status == "rejected" and str(minimum) in result.output
        assert not deals.open and not chronicle.facts("deal")
        assert fake.hero_items[GOLD] == 300

        terms["hero_gives"][0]["count"] = minimum
        result = await deals.propose(npc, "Бандит", terms, snap)
        assert result.status == "accepted"
        offer = deals.open[npc]
        assert offer.secret == secret and "Reveals" in offer.terms()
        await _until(lambda: bool(_shown(fake)))
        assert any("Раскроет:" in term["text"] for term in _shown(fake)[-1]["npc_gives"])
        await deals.accept(offer.id, offer.version)
        assert fake.hero_items[GOLD] == 300 - minimum
        assert chronicle.facts("deal")[0]["secret"] == secret
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_paid_secret_is_available_before_post_payment_game_requests(monkeypatch):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 300}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:")
    )
    dialogue.guild_of = lambda _: 9
    bounty = deals.bounty = Bounty(dialogue.link, dialogue, chronicle)
    waiting, resume = asyncio.Event(), asyncio.Event()
    accepting = None
    try:
        snap = await dialogue.link.snapshot(BRAGO)
        result = await deals.propose(
            BRAGO, "Браго",
            {"secret": "client_name", "hero_gives": [{"item": GOLD, "count": 150}]}, snap,
        )
        assert result.status == "accepted"
        offer = deals.open[BRAGO]
        await _until(lambda: bool(_shown(fake)))
        send = deals._send

        async def delayed_hide(command):
            if command.type == "deal_hide":
                waiting.set()
                await resume.wait()
            await send(command)

        monkeypatch.setattr(deals, "_send", delayed_hide)
        accepting = asyncio.create_task(deals.accept(offer.id, offer.version))
        await asyncio.wait_for(waiting.wait(), timeout=2)
        assert fake.hero_items[GOLD] == 150
        outcome = await bounty.handle(
            dialogue, dialogue.open(BRAGO, "Браго", warm=False),
            ToolCall("tell_secret", {"secret": "client_name"}), snap,
        )
        assert outcome.status == "accepted" and "paid" in outcome.output
        assert chronicle.facts("deal")[0]["secret"] == "client_name"
        assert len(chronicle.facts("bounty_secret")) == 1
    finally:
        resume.set()
        if accepting is not None:
            await accepting
        await link_cm.__aexit__(None, None, None)


async def test_secret_sale_schema_and_requests_require_enabled_bounty():
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:")
    )
    try:
        assert "secret" not in deals.all_tools[0].parameters["properties"]
        result = await deals.propose(BRAGO, "Браго", {"secret": "client_name"}, None)
        assert result.status == "rejected" and "disabled" in result.output
        deals.bounty = Bounty(dialogue.link, dialogue, chronicle)
        for tool in (deals.all_tools[0], deals.tools(BRAGO)[0]):
            assert tool.parameters["properties"]["secret"]["enum"] == ["", "client_name", "client_place"]
            assert "secret" in tool.parameters["required"] and "tell_secret" in tool.description
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("cover", [False, True])
@pytest.mark.parametrize("parley_enabled", [False, True])
@pytest.mark.parametrize(
    "enabled,npc,on_post",
    [
        (False, "MIL_310_STADTWACHE", True),
        (True, "MIL_310_STADTWACHE", True),
        (True, "MIL_310_STADTWACHE", False),
        (True, XARDAS, False),
    ],
)
async def test_gate_deal_request_schema_is_available_only_on_post(
    enabled, npc, on_post, cover, parley_enabled
):
    fake = FakeGame(branch="A")
    gates = SimpleNamespace(on_post=lambda _: on_post) if enabled else None
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates
    )
    deals.crimes = Crimes(dialogue.link, chronicle) if cover else None
    deals.parley = Parley(dialogue.link, dialogue, chronicle) if parley_enabled else None
    try:
        [tool] = [
            tool for tool in dialogue._request_tools(dialogue._offered(npc))
            if tool.name == "propose_deal"
        ]
        assert ("let_pass" in tool.parameters["properties"]) is (enabled and on_post)
        assert ("let_pass" in tool.parameters["required"]) is (enabled and on_post)
        assert ("grant passage (let_pass: true)" in tool.description) is (enabled and on_post)
        assert ("cover" in tool.parameters["properties"]) is cover
        assert ("truce" in tool.parameters["properties"]) is parley_enabled
        assert ("truce" in tool.parameters["required"]) is parley_enabled
        assert ("Bandits can offer a truce" in tool.description) is parley_enabled
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_gate_deal_is_shown_and_paid_only_with_the_passage(monkeypatch):
    guard = "MIL_310_STADTWACHE"
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 100}
    gates = SimpleNamespace(
        on_post=lambda npc: npc == guard,
        bribe_error=AsyncMock(return_value=""),
        bribe=AsyncMock(),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates
    )
    monkeypatch.setattr(dialogue, "event_turn", lambda *args, **kwargs: None)

    async def transfer(npc, effects=None):
        await dialogue.link.story_effect(npc, effects, check=True)

    gates.bribe.side_effect = transfer
    try:
        tool = next(t for t in deals.tools(guard) if t.name == "propose_deal")
        assert "let_pass" in tool.parameters["properties"]
        assert "let_pass" in tool.parameters["required"]
        tool = next(t for t in deals.tools(XARDAS) if t.name == "propose_deal")
        assert "let_pass" not in tool.parameters["properties"] and "let_pass" not in tool.description
        dialogue.open(guard, "Стражник")
        result = await deals.propose(
            guard, "Стражник", {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 100}]}, None
        )
        assert result.status == "accepted" and "Grants passage through the gate" in result.output
        await _until(lambda: len(_shown(fake)) == 1)
        shown = _shown(fake)[0]
        assert shown["npc_gives"] == [{"item": "", "count": 0, "text": "Пропускает через ворота"}]
        assert fake.hero_items[GOLD] == 100
        gates.bribe.assert_not_awaited()
        await deals.accept(shown["deal"], shown["version"])
        effects = [{"do": "give", "item": GOLD, "count": 100, "to": "self"}]
        gates.bribe.assert_awaited_once_with(guard, effects=effects)
        assert gates.bribe_error.await_count == 2
        assert fake.hero_items[GOLD] == 0 and fake.npc_items[guard][GOLD] == 100
        assert chronicle.facts("deal")[0]["let_pass"] is True
        assert len([m for m in fake.story if m["type"] == "story_effect"]) == 1
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "guard,amount,reason",
    [
        ("MIL_310_STADTWACHE", 40, "за проход нужно не меньше 60 золотых"),
        ("MIL_305_TORWACHE", 100, "ты не берёшь взяток"),
        ("MIL_333_STADTWACHE", 100, "ты сейчас не на посту"),
        ("MIL_310_STADTWACHE", 100, "у героя известная неоплаченная кража"),
    ],
)
async def test_gate_deal_rejected_by_live_permission(guard, amount, reason):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 100}
    gates = SimpleNamespace(
        on_post=lambda npc: True, bribe_error=AsyncMock(return_value=reason), bribe=AsyncMock()
    )
    link_cm, _, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates
    )
    try:
        result = await deals.propose(
            guard, "Стражник", {"let_pass": True, "hero_gives": [{"item": GOLD, "count": amount}]}, None
        )
        assert result.status == "rejected" and reason in result.output
        gates.bribe_error.assert_awaited_once_with(guard, amount)
        gates.bribe.assert_not_awaited()
        assert _shown(fake) == [] and chronicle.facts("deal") == [] and fake.hero_items[GOLD] == 100
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("reason", ["ты уже не на посту", "у героя известная неоплаченная кража"])
async def test_gate_deal_rechecked_on_y_without_losing_gold(monkeypatch, reason):
    guard = "MIL_310_STADTWACHE"
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 100}
    gates = SimpleNamespace(
        on_post=lambda npc: True,
        bribe_error=AsyncMock(side_effect=["", reason]),
        bribe=AsyncMock(),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates
    )
    monkeypatch.setattr(dialogue, "event_turn", lambda *args, **kwargs: None)
    try:
        dialogue.open(guard, "Стражник")
        result = await deals.propose(
            guard, "Стражник", {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 100}]}, None
        )
        assert result.status == "accepted"
        deal = deals.open[guard]
        await deals.accept(deal.id, deal.version)
        gates.bribe.assert_not_awaited()
        assert gates.bribe_error.await_count == 2
        assert deal.state == "withdrawn" and guard not in deals.open
        assert fake.hero_items[GOLD] == 100 and chronicle.facts("deal") == []
        assert not any(m["type"] == "story_effect" for m in fake.story)
        assert any(reason in entry.content for entry in dialogue.conversations[guard].memory.entries)
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "terms",
    [
        {"hero_gives": [{"item": POTION, "count": 1}]},
        {"hero_later": [{"item": GOLD, "count": 100, "days": 1}]},
        {"hero_gives": [{"item": GOLD, "count": 100}], "npc_gives": [{"item": POTION, "count": 1}]},
    ],
)
async def test_gate_deal_requires_only_gold_now(terms):
    fake = FakeGame(branch="A")
    gates = SimpleNamespace(
        on_post=lambda npc: True, bribe_error=AsyncMock(return_value=""), bribe=AsyncMock()
    )
    link_cm, dialogue, _, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates
    )
    try:
        result = await deals.propose(
            XARDAS, "Ксардас", {"let_pass": True, **terms}, dialogue.link.snapshots[XARDAS]
        )
        assert result.status == "rejected" and "gold" in result.output
        gates.bribe_error.assert_not_awaited()
        assert _shown(fake) == []
    finally:
        await link_cm.__aexit__(None, None, None)


async def _invalidate_deals(
    fake: FakeGame,
    link,
    chronicle: Chronicle,
    deals: Deals,
    transition: str,
    *,
    branch: str = "B",
) -> None:
    if transition == "hello":
        link._dispatch(Hello(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8"))
    elif transition == "loading":
        link._dispatch(Loading(type="loading"))
    elif transition == "session_switch":
        parent = chronicle.branch or "A"
        parent_seq = chronicle.memory.head(parent) if chronicle.branch is not None else 0
        link._dispatch(
            Session(type="session", branch=branch, parent=parent, parent_seq=parent_seq, reason="load")
        )
    elif transition == "same_branch_load":
        link._dispatch(Session(type="session", branch="A", reason="load"))
    elif transition == "session_connect":
        link._dispatch(Session(type="session", branch="A", reason="connect"))
    elif transition == "loading_world_loaded":
        link._dispatch(Loading(type="loading"))
        link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
    elif transition == "direct_world_loaded":
        link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
    elif transition == "close":
        await deals.close()
    elif transition == "disconnect":
        assert fake.ws is not None
        await fake.ws.close()
        await _until(lambda: link.closed.is_set())
    else:
        raise ValueError(f"unknown transition: {transition}")


async def _drain_deals(deals: Deals) -> None:
    while deals._background or deals._accept_tasks or deals._paying:
        tasks = [*deals._background, *deals._accept_tasks, *deals._paying.values()]
        await asyncio.gather(*tasks, return_exceptions=True)


def _place_way() -> Way:
    place = SimpleNamespace(
        id="NW_FARM1", ru="ферма Лобарта", en="Lobart's farm",
        where_ru="на ферме Лобарта", where_en="at Lobart's farm", center=(0.0, 0.0, 0.0),
    )
    return Way(place, ("NW_FARM1",), (0.0, 0.0, 0.0))  # type: ignore[arg-type]


@pytest.mark.parametrize(
    ("stage", "transition"),
    [
        *(
            (stage, transition)
            for stage in ("_day", "bribe_error")
            for transition in (
                "loading",
                "session_switch",
                "hello",
                "direct_world_loaded",
                "close",
                "disconnect",
            )
        ),
        *(
            (stage, transition)
            for stage in ("story_effect", "bribe")
            for transition in ("session_switch", "same_branch_load", "close", "disconnect")
        ),
    ],
)
async def test_accept_invalidated_before_commit_does_not_mutate_or_leak_to_new_branch(
    monkeypatch, stage: str, transition: str,
):
    is_gate = stage in ("bribe_error", "bribe")
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    gates = SimpleNamespace(
        on_post=lambda _: True,
        bribe_error=AsyncMock(return_value=""),
        bribe=AsyncMock(),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates if is_gate else None,
    )
    deals.crimes = Crimes(dialogue.link, chronicle)
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    entered, release = asyncio.Event(), asyncio.Event()
    notes: list[tuple[str, str]] = []
    turns: list[tuple[Any, ...]] = []
    monkeypatch.setattr(dialogue, "note", lambda npc, text: notes.append((npc, text)))
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: turns.append(a))

    try:
        _theft(chronicle, witness=XARDAS)
        chronicle.record({
            "fact": "caught", "quest": "MIS_BOOK", "npc": XARDAS, "name": "Ксардас",
            "title": "Принести книгу", "how": "видел сам", "day": 1,
        })
        snap = dialogue.link.snapshots[XARDAS]
        if is_gate:
            args = {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 100}]}
        else:
            args = {
                "npc_gives": [{"item": POTION, "count": 1}],
                "hero_gives": [{"item": GOLD, "count": 20}],
                "forgive": ["crime:C1", BOOK],
                "silence": ["crime:C1"],
                "cover": {"crime": "C1"},
                "hero_later": [{"item": GOLD, "count": 15, "days": 2}],
                "npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3},
            }
        outcome = await deals.propose(XARDAS, "Ксардас", args, snap)
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        if stage == "_day":
            async def slow_day(_link):
                entered.set()
                await release.wait()
                return {"day": 1}

            monkeypatch.setattr(gothic_ai.deals, "_day", slow_day)
        elif stage == "bribe_error":
            async def slow_bribe_error(_npc, _amount):
                entered.set()
                await release.wait()
                return ""

            gates.bribe_error.side_effect = slow_bribe_error
        elif stage == "story_effect":
            async def slow_effect(*_a, **_kw):
                entered.set()
                await release.wait()
                if transition == "disconnect":
                    raise GameDisconnected("disconnected")

            monkeypatch.setattr(dialogue.link, "story_effect", slow_effect)
        else:
            async def slow_bribe(*_a, **_kw):
                entered.set()
                await release.wait()
                if transition == "disconnect":
                    raise GameDisconnected("disconnected")

            gates.bribe.side_effect = slow_bribe

        accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        await asyncio.wait_for(entered.wait(), timeout=2.0)
        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        expected_day = (
            1
            if stage in ("bribe_error", "story_effect", "bribe") and transition == "disconnect"
            else None
        )
        assert deals.day == expected_day
        assert deals._active_sync() is (
            transition in ("hello", "session_switch", "same_branch_load", "direct_world_loaded")
        )
        assert deal.state == "open"
        assert notes == []
        assert turns == []
        assert not any(m["type"] == "deal_hide" for m in fake.deals)
        if stage in ("_day", "bribe_error"):
            assert not any(m["type"] == "story_effect" for m in fake.story)
            gates.bribe.assert_not_awaited()

        branches = ("A", "B") if transition == "session_switch" else ("A",)
        for branch in branches:
            for kind in ("deal", "debt", "forgiven", "silenced", "covered", "npc_intent"):
                assert [
                    f for f in chronicle.memory.facts_since(branch, 0)
                    if f'"fact": "{kind}"' in f[1]
                ] == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("via", ["direct", "message"])
@pytest.mark.parametrize(
    "transition",
    ["loading", "hello", "direct_world_loaded", "session_connect", "disconnect"],
)
async def test_accept_settled_exchange_preserved_across_same_branch_transitions(
    monkeypatch, via: str, transition: str,
):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.crimes = Crimes(dialogue.link, chronicle)
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    way = _place_way()
    meet_term = MeetTerm(way, 24 * 60 + 18 * 60, 24 * 60 + 20 * 60)
    deals.meetings = SimpleNamespace(term=AsyncMock(return_value=(meet_term, "")), add=Mock())
    deals.guide = SimpleNamespace(way=AsyncMock(return_value=(way, "")), start=Mock())
    parley = SimpleNamespace(now=lambda: 8 * 60, accept_deal=AsyncMock())
    deals.parley = parley  # type: ignore[assignment]

    entered, release = asyncio.Event(), asyncio.Event()
    notes: list[tuple[str, str]] = []
    turns: list[tuple[Any, ...]] = []
    sent_notices: list[str] = []
    journal_events: list[tuple[str, dict[str, Any]]] = []
    orig_note = dialogue.note
    orig_journal_add = deals.journal.add
    monkeypatch.setattr(
        dialogue, "note", lambda npc, text: (notes.append((npc, text)), orig_note(npc, text))[1],
    )
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: turns.append(a))
    monkeypatch.setattr(
        deals.journal,
        "add",
        lambda kind, **kw: (journal_events.append((kind, kw)), orig_journal_add(kind, **kw))[1],
    )
    monkeypatch.setattr(deals, "_notice", AsyncMock(side_effect=sent_notices.append))

    try:
        _theft(chronicle, witness=XARDAS)
        chronicle.record({
            "fact": "debt", "id": "D_OLD", "npc": XARDAS, "item": GOLD, "count": 10, "due": 5,
        })
        deals.reload()
        snap = dialogue.link.snapshots[XARDAS]
        dialogue.guild_of = lambda _npc: 9
        args = {
            "npc_gives": [{"item": POTION, "count": 1}],
            "hero_gives": [{"item": GOLD, "count": 20}],
            "forgive": ["crime:C1"],
            "silence": ["crime:C1"],
            "cover": {"crime": "C1"},
            "hero_later": [{"item": GOLD, "count": 15, "days": 2}],
            "npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3},
            "repay": ["D_OLD"],
            "task": {"kill": [], "bring": [{"item": GOLD, "count": 5}], "days": 2},
            "reward": {"npc_gives": [{"item": POTION, "count": 1}], "xp": 50, "teach": []},
            "meet": {"where": "ферма", "day": 2, "hour": 18, "minute": 0, "hours": 2},
            "lead": "ферма",
            "truce": {"hours": 2},
        }
        outcome = await deals.propose(XARDAS, "Ксардас", args, snap)
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        orig_effect = dialogue.link.story_effect

        async def settled_effect(*a, **kw):
            await orig_effect(*a, **kw)
            entered.set()
            await release.wait()

        monkeypatch.setattr(dialogue.link, "story_effect", settled_effect)

        if via == "direct":
            accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        else:
            await fake.send(type="deal_accept", deal=deal.id, version=deal.version)
            accept_task = None

        await asyncio.wait_for(entered.wait(), timeout=2.0)
        if via == "message":
            assert len(deals._accept_tasks) == 1
            accept_task = next(iter(deals._accept_tasks))

        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        assert accept_task is not None
        if via == "message":
            assert not accept_task.cancelling()

        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        assert deal.state == "done"
        assert XARDAS not in deals.open
        assert len(chronicle.facts("deal")) == 1
        assert len(chronicle.facts("forgiven")) == 1
        assert len(chronicle.facts("silenced")) == 2
        assert len(chronicle.facts("covered")) == 1
        assert len(chronicle.facts("contract")) == 1
        assert len(chronicle.facts("debt")) == 2
        assert len(chronicle.facts("debt_paid")) == 1
        assert len(chronicle.facts("npc_intent")) == 1
        assert any(kind == "deal" for kind, _ in journal_events)
        assert any("The hero accepted your deal" in text for _, text in notes)

        parley.accept_deal.assert_not_awaited()
        deals.meetings.add.assert_not_called()
        assert not any(m["type"] == "deal_hide" for m in fake.deals)
        assert sent_notices == []
        deals.guide.start.assert_not_called()
        assert turns == []

        if transition == "loading":
            dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        assert deals.debts["D_OLD"].paid is True
        assert len(deals.debts) == 2
        assert any(not d.paid for d in deals.debts.values())
        assert deal.id in deals.npc_later
        assert any(c.deal == deal.id for c in deals.contracts.contracts.values())
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("transition", ["loading", "disconnect"])
async def test_accept_settled_gate_bribe_preserved_across_same_branch_transitions(
    monkeypatch, transition: str,
):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    entered, release = asyncio.Event(), asyncio.Event()
    gates = SimpleNamespace(
        on_post=lambda _: True,
        bribe_error=AsyncMock(return_value=""),
        bribe=AsyncMock(),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates,
    )
    notes: list[str] = []
    turns: list[Any] = []
    sent_notices: list[str] = []
    monkeypatch.setattr(dialogue, "note", lambda _npc, text: notes.append(text))
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: turns.append(a))
    monkeypatch.setattr(deals, "_notice", AsyncMock(side_effect=sent_notices.append))

    async def settled_bribe(npc, effects=None):
        await dialogue.link.story_effect(npc, effects, check=True)
        entered.set()
        await release.wait()

    gates.bribe.side_effect = settled_bribe
    try:
        outcome = await deals.propose(
            XARDAS, "Ксардас", {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 100}]}, None,
        )
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        await asyncio.wait_for(entered.wait(), timeout=2.0)
        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        assert deal.state == "done" and XARDAS not in deals.open
        assert chronicle.facts("deal")[0]["let_pass"] is True
        assert fake.hero_items[GOLD] == 100
        assert any("The hero accepted your deal" in t for t in notes)
        assert not any(m["type"] == "deal_hide" for m in fake.deals)
        assert sent_notices == [] and turns == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("transition", ["portal", "reconnect"])
async def test_pending_accept_reserves_deal_id_across_same_branch_portal_and_reconnect(
    monkeypatch, transition: str,
):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    entered, release = asyncio.Event(), asyncio.Event()
    orig_effect = dialogue.link.story_effect

    async def settled_effect(*a, **kw):
        await orig_effect(*a, **kw)
        entered.set()
        await release.wait()

    try:
        outcome1 = await deals.propose(
            XARDAS,
            "Ксардас",
            {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 20}]},
            dialogue.link.snapshots[XARDAS],
        )
        assert outcome1.status == "accepted" and deals.open[XARDAS].id == "D1"

        monkeypatch.setattr(dialogue.link, "story_effect", settled_effect)
        accept1 = asyncio.create_task(deals.accept("D1", 1))
        await asyncio.wait_for(entered.wait(), timeout=2.0)
        assert deals._pending_accept_ids.get("D1") == "A"

        if transition == "portal":
            dialogue.link._dispatch(Loading(type="loading"))
            dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        else:
            dialogue.link._dispatch(
                Hello(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8")
            )
            dialogue.link._dispatch(Session(type="session", branch="A", reason="connect"))
            dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))

        monkeypatch.setattr(dialogue.link, "story_effect", orig_effect)
        fake.npc_items[BRAGO] = {POTION: 2}
        brago_snap = await dialogue.link.snapshot(BRAGO, fresh=True)
        dialogue.open(BRAGO, "Браго")
        outcome2 = await deals.propose(
            BRAGO,
            "Браго",
            {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 10}]},
            brago_snap,
        )
        assert outcome2.status == "accepted"
        assert deals.open[BRAGO].id == "D2"

        release.set()
        await asyncio.wait_for(accept1, timeout=2.0)
        assert "D1" not in deals._pending_accept_ids

        await deals.accept("D2", 1)
        assert [f["deal"] for f in chronicle.facts("deal")] == ["D1", "D2"]
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


async def test_accept_settled_commits_truce_ultimatum_and_meet_across_same_branch_portal(monkeypatch):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    dialogue.guild_of = lambda npc: 9 if npc == BRAGO else 0
    parley = Parley(dialogue.link, dialogue, chronicle)
    deals.parley = parley
    way = _place_way()
    meet_term = MeetTerm(way, 24 * 60 + 18 * 60, 24 * 60 + 20 * 60)
    meetings = Meetings.__new__(Meetings)
    meetings.meetings = {}
    meetings.guide = SimpleNamespace(book={way.place.id: way.place})  # type: ignore[assignment]
    add_spy = Mock()
    monkeypatch.setattr(meetings, "term", AsyncMock(return_value=(meet_term, "")))
    monkeypatch.setattr(meetings, "add", add_spy)
    deals.meetings = meetings

    calm_spy = AsyncMock()
    monkeypatch.setattr(dialogue, "_calm", calm_spy)
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    entered, release = asyncio.Event(), asyncio.Event()
    orig_effect = dialogue.link.story_effect

    async def settled_effect(*a, **kw):
        await orig_effect(*a, **kw)
        entered.set()
        await release.wait()

    try:
        snap = await dialogue.link.snapshot(BRAGO, fresh=True)
        dialogue.link.snapshots[BRAGO] = snap.model_copy(
            update={"npc": snap.npc.model_copy(update={"pos": (30000.0, 0.0, 0.0)})},
        )
        conv = dialogue.open(BRAGO, "Браго")
        ult_outcome = await parley.handle(
            dialogue,
            conv,
            ToolCall("ultimatum", {"demand": "Заплати пятьдесят золотых", "seconds": 30}, "u1"),
            snap,
        )
        assert ult_outcome is not None and ult_outcome.status == "accepted"
        assert parley.ultimatum(BRAGO) is not None

        args = {
            "hero_gives": [{"item": GOLD, "count": 50}],
            "truce": {"hours": 3},
            "meet": {"where": "ферма", "day": 2, "hour": 18, "minute": 0, "hours": 2},
        }
        outcome = await deals.propose(BRAGO, "Браго", args, snap)
        assert outcome.status == "accepted"
        deal = deals.open[BRAGO]
        await _until(lambda: len(_shown(fake)) == 1)

        monkeypatch.setattr(dialogue.link, "story_effect", settled_effect)
        accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        await asyncio.wait_for(entered.wait(), timeout=2.0)

        dialogue.link._dispatch(Loading(type="loading"))
        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        assert deal.state == "done"
        assert len(chronicle.facts("truce")) == 1
        assert chronicle.facts("truce")[0]["hours"] == 3
        assert chronicle.facts("parley_ultimatum")[-1]["status"] == "cleared"
        assert len(chronicle.facts("meet")) == 1
        assert chronicle.facts("meet")[0]["lead_min"] == 150
        assert any(m.deal == deal.id and m.lead_min == 150 for m in meetings.meetings.values())
        calm_spy.assert_not_awaited()
        add_spy.assert_not_called()
        assert not any(m["type"] == "deal_hide" for m in fake.deals)

        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        assert parley.ultimatum(BRAGO) is None
        assert parley.truce(BRAGO) is not None
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


async def test_pay_later_cancelled_by_same_branch_portal_marks_unsure_and_rollback_clears(monkeypatch):
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    entered = asyncio.Event()
    orig_effect = dialogue.link.story_effect

    async def hung_effect(*_a, **_kw):
        entered.set()
        await asyncio.Event().wait()

    try:
        res = await deals.propose(
            XARDAS,
            "Ксардас",
            {"npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3}},
            dialogue.link.snapshots[XARDAS],
        )
        assert res.status == "accepted"
        deal = deals.open[XARDAS]
        await deals.accept(deal.id, deal.version)
        fake.day = 2

        monkeypatch.setattr(dialogue.link, "story_effect", hung_effect)
        prep = asyncio.create_task(deals.prepare(XARDAS))
        await asyncio.wait_for(entered.wait(), timeout=2.0)

        dialogue.link._dispatch(Loading(type="loading"))
        await asyncio.wait_for(prep, timeout=1.0)
        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))

        assert deals.npc_later[deal.id].unsure is True
        assert deals.npc_later[deal.id].paid is False
        assert deals.npc_later[deal.id].missing

        monkeypatch.setattr(dialogue.link, "story_effect", orig_effect)
        effects_before = len([m for m in fake.story if m["type"] == "story_effect"])
        await deals.prepare(XARDAS)
        assert len([m for m in fake.story if m["type"] == "story_effect"]) == effects_before
        assert POTION not in fake.hero_items and chronicle.facts("npc_later_paid") == []

        dialogue.link._dispatch(Session(type="session", branch="A", reason="load"))
        assert deals.npc_later[deal.id].unsure is False
        assert deals.npc_later[deal.id].missing == ""

        await dialogue.link.snapshot(XARDAS)
        await deals.prepare(XARDAS)
        assert fake.hero_items[POTION] == 1 and len(chronicle.facts("npc_later_paid")) == 1
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_pay_later_settled_before_same_branch_portal_commits_paid_and_skips_notice(monkeypatch):
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    sent_notices: list[str] = []
    monkeypatch.setattr(deals, "_notice", AsyncMock(side_effect=sent_notices.append))
    entered, release = asyncio.Event(), asyncio.Event()
    orig_effect = dialogue.link.story_effect

    async def settled_effect(*a, **kw):
        await orig_effect(*a, **kw)
        entered.set()
        try:
            await release.wait()
        except asyncio.CancelledError:
            await release.wait()

    try:
        res = await deals.propose(
            XARDAS,
            "Ксардас",
            {"npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3}},
            dialogue.link.snapshots[XARDAS],
        )
        assert res.status == "accepted"
        deal = deals.open[XARDAS]
        await deals.accept(deal.id, deal.version)
        sent_notices.clear()
        fake.day = 2

        monkeypatch.setattr(dialogue.link, "story_effect", settled_effect)
        prep = asyncio.create_task(deals.prepare(XARDAS))
        await asyncio.wait_for(entered.wait(), timeout=2.0)

        dialogue.link._dispatch(Loading(type="loading"))
        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        release.set()
        await asyncio.wait_for(prep, timeout=1.0)

        assert len(chronicle.facts("npc_later_paid")) == 1
        assert deals.npc_later[deal.id].paid is True
        assert deals.npc_later[deal.id].unsure is False
        assert sent_notices == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


async def test_pay_later_cancelled_before_story_effect_stays_retryable(monkeypatch):
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    try:
        res = await deals.propose(
            XARDAS,
            "Ксардас",
            {"npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3}},
            dialogue.link.snapshots[XARDAS],
        )
        assert res.status == "accepted"
        deal = deals.open[XARDAS]
        await deals.accept(deal.id, deal.version)
        fake.day = 2

        later = deals.npc_later[deal.id]
        scheduled = asyncio.create_task(deals.pay_later(later, {"day": 2}))
        deals._paying[deal.id] = scheduled
        assert deal.id not in deals._paying_in_flight

        dialogue.link._dispatch(Loading(type="loading"))
        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        await asyncio.gather(scheduled, return_exceptions=True)

        assert scheduled.cancelled()
        assert deals.npc_later[deal.id].unsure is False
        assert deals.npc_later[deal.id].paid is False
        assert POTION not in fake.hero_items and chronicle.facts("npc_later_paid") == []

        await dialogue.link.snapshot(XARDAS)
        await deals.prepare(XARDAS)
        assert fake.hero_items[POTION] == 1 and len(chronicle.facts("npc_later_paid")) == 1
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("stage", ["parley_accept_deal", "deal_hide", "notice"])
@pytest.mark.parametrize("transition", ["session_switch", "loading", "close", "disconnect"])
async def test_accept_invalidated_post_commit_commits_atomically_and_skips_post_commit_side_effects(
    monkeypatch, stage: str, transition: str,
):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.crimes = Crimes(dialogue.link, chronicle)
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    way = _place_way()
    meet_term = MeetTerm(way, 24 * 60 + 18 * 60, 24 * 60 + 20 * 60)
    deals.meetings = SimpleNamespace(term=AsyncMock(return_value=(meet_term, "")), add=Mock())
    deals.guide = SimpleNamespace(way=AsyncMock(return_value=(way, "")), start=Mock())
    parley = SimpleNamespace(now=lambda: 8 * 60, accept_deal=AsyncMock())
    deals.parley = parley  # type: ignore[assignment]

    entered, release = asyncio.Event(), asyncio.Event()
    notes: list[tuple[str, str]] = []
    turns: list[tuple[Any, ...]] = []
    sent_notices: list[str] = []
    sent_hides: list[DealHideCmd] = []
    journal_events: list[tuple[str, dict[str, Any]]] = []
    orig_note = dialogue.note
    orig_journal_add = deals.journal.add
    monkeypatch.setattr(
        dialogue, "note", lambda npc, text: (notes.append((npc, text)), orig_note(npc, text))[1],
    )
    monkeypatch.setattr(
        deals.journal,
        "add",
        lambda kind, **kw: (journal_events.append((kind, kw)), orig_journal_add(kind, **kw))[1],
    )
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: turns.append(a))

    try:
        _theft(chronicle, witness=XARDAS)
        chronicle.record({
            "fact": "debt", "id": "D_OLD", "npc": XARDAS, "item": GOLD, "count": 10, "due": 5,
        })
        deals.reload()
        snap = dialogue.link.snapshots[XARDAS]
        args = {
            "npc_gives": [{"item": POTION, "count": 1}],
            "hero_gives": [{"item": GOLD, "count": 20}],
            "forgive": ["crime:C1"],
            "silence": ["crime:C1"],
            "cover": {"crime": "C1"},
            "hero_later": [{"item": GOLD, "count": 15, "days": 2}],
            "npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3},
            "repay": ["D_OLD"],
            "task": {"kill": [], "bring": [{"item": GOLD, "count": 5}], "days": 2},
            "reward": {"npc_gives": [{"item": POTION, "count": 1}], "xp": 50, "teach": []},
            "meet": {"where": "ферма", "day": 2, "hour": 18, "minute": 0, "hours": 2},
            **({"lead": "ферма"} if stage == "parley_accept_deal" else {}),
            "truce": {"hours": 2},
        }
        # Only bandits offer truces; allow Xardas to propose truce here.
        dialogue.guild_of = lambda _npc: 9
        outcome = await deals.propose(XARDAS, "Ксардас", args, snap)
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        orig_send = deals._send
        orig_notice = deals._notice

        if stage == "parley_accept_deal":
            async def slow_parley(*_a, **_kw):
                entered.set()
                await release.wait()

            parley.accept_deal.side_effect = slow_parley
        elif stage == "deal_hide":
            async def spy_hide(cmd):
                if isinstance(cmd, DealHideCmd):
                    entered.set()
                    await release.wait()
                    sent_hides.append(cmd)
                await orig_send(cmd)

            monkeypatch.setattr(deals, "_send", spy_hide)
        else:
            async def spy_notice(text):
                sent_notices.append(text)
                entered.set()
                await release.wait()
                await orig_notice(text)

            monkeypatch.setattr(deals, "_notice", spy_notice)

        accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        await asyncio.wait_for(entered.wait(), timeout=2.0)

        # Before post-commit await resolves, all synchronous commit state is already recorded on branch A.
        assert deal.state == "done"
        assert XARDAS not in deals.open
        assert len(chronicle.facts("deal")) == 1
        assert len(chronicle.facts("forgiven")) == 1
        assert len(chronicle.facts("silenced")) == 2
        assert len(chronicle.facts("covered")) == 1
        assert len(chronicle.facts("debt")) == 2
        assert len(chronicle.facts("debt_paid")) == 1
        assert deals.debts["D_OLD"].paid is True
        assert deal.id in deals.npc_later
        assert any(c.deal == deal.id for c in deals.contracts.contracts.values())
        assert any("The hero accepted your deal" in text for _, text in notes)
        assert any(kind == "deal" for kind, _ in journal_events)
        branch_a_seq = chronicle.memory.head("A")

        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition, branch="B")
        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        if stage == "parley_accept_deal":
            deals.meetings.add.assert_not_called()
            assert sent_hides == []
            assert not any(m["type"] == "deal_hide" for m in fake.deals)
            assert sent_notices == []
            deals.guide.start.assert_not_called()
            assert turns == []
        elif stage == "deal_hide":
            deals.meetings.add.assert_called_once()
            assert sent_notices == []
            deals.guide.start.assert_not_called()
            assert turns == []
        else:
            deals.meetings.add.assert_called_once()
            deals.guide.start.assert_not_called()
            assert turns == []

        assert chronicle.memory.head("A") == branch_a_seq
        if transition == "session_switch":
            assert chronicle.branch == "B"
            assert chronicle.memory.facts_since("B", branch_a_seq) == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("transition", ["disconnect", "loading", "session_switch"])
async def test_accept_gate_result_unknown_invalidated_skips_hide_notice_and_note(
    monkeypatch, transition: str,
):
    fake = FakeGame(branch="A")
    fake.hero_items = {GOLD: 200}
    entered, release = asyncio.Event(), asyncio.Event()

    async def slow_unknown_bribe(*_a, **_kw):
        entered.set()
        await release.wait()
        raise GateResultUnknown("unknown")

    gates = SimpleNamespace(
        on_post=lambda _: True,
        bribe_error=AsyncMock(return_value=""),
        bribe=AsyncMock(side_effect=slow_unknown_bribe),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"), gates=gates,
    )
    notes: list[str] = []
    notices: list[str] = []
    monkeypatch.setattr(dialogue, "note", lambda _npc, text: notes.append(text))
    monkeypatch.setattr(deals, "_notice", AsyncMock(side_effect=notices.append))
    try:
        outcome = await deals.propose(
            XARDAS, "Ксардас", {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 100}]}, None,
        )
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        accept_task = asyncio.create_task(deals.accept(deal.id, deal.version))
        await asyncio.wait_for(entered.wait(), timeout=2.0)
        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        release.set()
        await asyncio.wait_for(accept_task, timeout=2.0)

        assert deal.state == "unknown"
        assert XARDAS not in deals.open
        assert not any(m["type"] == "deal_hide" for m in fake.deals)
        assert notices == []
        assert notes == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize(
    "stage",
    ["_items_state", "_items_eval", "_lead", "_meet", "bribe_error", "deal_show"],
)
@pytest.mark.parametrize("transition", ["loading", "session_switch", "close"])
async def test_propose_invalidated_mid_flight_rejects_without_mutating_open_or_journal(
    monkeypatch, stage: str, transition: str,
):
    fake = FakeGame(branch="A")
    gates = SimpleNamespace(
        on_post=lambda _: True,
        bribe_error=AsyncMock(return_value=""),
        bribe=AsyncMock(),
    )
    link_cm, dialogue, chronicle, deals = await _setup(
        fake,
        FakeBackend("…", delay=0),
        MemoryStore(":memory:"),
        gates=gates if stage == "bribe_error" else None,
    )
    way = _place_way()
    meet_term = MeetTerm(way, 24 * 60 + 18 * 60, 24 * 60 + 20 * 60)
    deals.guide = SimpleNamespace(way=AsyncMock(return_value=(way, "")), start=Mock())
    deals.meetings = SimpleNamespace(term=AsyncMock(return_value=(meet_term, "")), add=Mock())

    sealed = "ITWR_SATURASFIRSTMESSAGE_ADDON_SEALED"
    fake.symbols[sealed] = "item"
    fake.item_names[sealed] = "Запечатанное послание"
    fake.hero_items = {sealed: 1, GOLD: 100}
    deals.things = lambda _npc: {sealed, GOLD}

    entered, release = asyncio.Event(), asyncio.Event()
    journal_calls: list[str] = []
    orig_journal_add = deals.journal.add
    monkeypatch.setattr(
        deals.journal,
        "add",
        lambda kind, **kw: (journal_calls.append(kind), orig_journal_add(kind, **kw))[1],
    )

    try:
        snap = dialogue.link.snapshots[XARDAS]
        if stage == "_items_state":
            orig_state = dialogue.link.story_state

            async def slow_state(*a, **kw):
                entered.set()
                await release.wait()
                return await orig_state(*a, **kw)

            monkeypatch.setattr(dialogue.link, "story_state", slow_state)
            args = {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 10}]}
        elif stage == "_items_eval":
            orig_eval = dialogue.link.story_eval

            async def slow_eval(*a, **kw):
                entered.set()
                await release.wait()
                return await orig_eval(*a, **kw)

            monkeypatch.setattr(dialogue.link, "story_eval", slow_eval)
            args = {
                "npc_gives": [{"item": POTION, "count": 1}],
                "hero_gives": [{"item": "ITWR_CAVALORNLETTER", "count": 1}],
            }
        elif stage == "_lead":
            async def slow_way(*_a, **_kw):
                entered.set()
                await release.wait()
                return way, ""

            deals.guide.way.side_effect = slow_way
            args = {"lead": "ферма"}
        elif stage == "_meet":
            async def slow_term(*_a, **_kw):
                entered.set()
                await release.wait()
                return meet_term, ""

            deals.meetings.term.side_effect = slow_term
            args = {"meet": {"where": "ферма", "day": 2, "hour": 18, "minute": 0, "hours": 2}}
        elif stage == "bribe_error":
            async def slow_bribe_err(*_a, **_kw):
                entered.set()
                await release.wait()
                return ""

            gates.bribe_error.side_effect = slow_bribe_err
            args = {"let_pass": True, "hero_gives": [{"item": GOLD, "count": 50}]}
        else:
            orig_send = dialogue.link.send

            async def slow_show(cmd):
                if getattr(cmd, "type", None) == "deal_show":
                    entered.set()
                    await release.wait()
                await orig_send(cmd)

            monkeypatch.setattr(dialogue.link, "send", slow_show)
            args = {"npc_gives": [{"item": POTION, "count": 1}], "hero_gives": [{"item": GOLD, "count": 10}]}

        propose_task = asyncio.create_task(deals.propose(XARDAS, "Ксардас", args, snap))
        await asyncio.wait_for(entered.wait(), timeout=2.0)
        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        release.set()
        outcome = await asyncio.wait_for(propose_task, timeout=2.0)

        assert outcome.status == "rejected"
        assert XARDAS not in deals.open
        assert "deal_offer" not in journal_calls
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("method", ["decline", "end"])
@pytest.mark.parametrize("transition", ["loading", "session_switch", "close"])
async def test_decline_and_end_invalidated_mid_flight_skip_note_and_event_turn(
    monkeypatch, method: str, transition: str,
):
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    entered, release = asyncio.Event(), asyncio.Event()
    notes: list[str] = []
    turns: list[Any] = []
    journal_calls: list[str] = []
    monkeypatch.setattr(dialogue, "note", lambda _npc, text: notes.append(text))
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: turns.append(a))

    try:
        outcome = await deals.propose(
            XARDAS, "Ксардас", {"npc_gives": [{"item": POTION, "count": 1}]}, dialogue.link.snapshots[XARDAS],
        )
        assert outcome.status == "accepted"
        deal = deals.open[XARDAS]
        await _until(lambda: len(_shown(fake)) == 1)

        orig_journal_add = deals.journal.add
        monkeypatch.setattr(
            deals.journal, "add",
            lambda kind, **kw: (journal_calls.append(kind), orig_journal_add(kind, **kw))[1],
        )
        orig_send = deals._send

        async def slow_hide(cmd):
            if isinstance(cmd, DealHideCmd):
                entered.set()
                await release.wait()
            await orig_send(cmd)

        monkeypatch.setattr(deals, "_send", slow_hide)

        if method == "decline":
            task = asyncio.create_task(deals.decline(deal.id, deal.version))
        else:
            deals.end(XARDAS, "walked_away")
            task = next(iter(deals._background))

        await asyncio.wait_for(entered.wait(), timeout=2.0)
        await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)
        release.set()
        await asyncio.wait_for(asyncio.gather(task, return_exceptions=True), timeout=2.0)
        await _drain_deals(deals)

        assert journal_calls == []
        assert notes == []
        assert turns == []
    finally:
        release.set()
        await link_cm.__aexit__(None, None, None)


async def test_world_transitions_and_preserve_uncertain(monkeypatch):
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    try:
        # Commit an npc_later deal + a debt, then trigger TimeoutError so later.unsure is True.
        snap = dialogue.link.snapshots[XARDAS]
        res = await deals.propose(
            XARDAS,
            "Ксардас",
            {
                "npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3},
                "hero_later": [{"item": GOLD, "count": 10, "days": 2}],
            },
            snap,
        )
        assert res.status == "accepted"
        deal = deals.open[XARDAS]
        await deals.accept(deal.id, deal.version)
        assert deals.day == 1

        fake.day = 2
        orig_effect = dialogue.link.story_effect

        async def timeout_effect(*_a, **_kw):
            raise TimeoutError("paused")

        monkeypatch.setattr(dialogue.link, "story_effect", timeout_effect)
        await deals.prepare(XARDAS)
        assert deals.npc_later[deal.id].unsure is True
        saved_missing = deals.npc_later[deal.id].missing
        assert saved_missing

        # Open a second offer and attach a pending _paying task to verify reset cancels & clears them.
        monkeypatch.setattr(dialogue.link, "story_effect", orig_effect)
        await deals.propose(XARDAS, "Ксардас", {"npc_gives": [{"item": POTION, "count": 1}]}, snap)
        assert XARDAS in deals.open
        hung_paying = asyncio.create_task(asyncio.Event().wait())
        deals._paying["pending-pay"] = hung_paying

        # 1. Hello -> Session(reason="connect") -> WorldLoaded on same branch: preserves unsure & missing.
        dialogue.link._dispatch(Hello(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8"))
        await asyncio.gather(hung_paying, return_exceptions=True)
        assert deals.open == {} and deals.day is None
        assert hung_paying.cancelled()
        assert deal.id in deals.npc_later

        dialogue.link._dispatch(Session(type="session", branch="A", reason="connect"))
        assert deals.npc_later[deal.id].unsure is True
        assert deals.npc_later[deal.id].missing == saved_missing

        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))
        assert deals.npc_later[deal.id].unsure is True
        assert deals.npc_later[deal.id].missing == saved_missing
        assert deals._loading is False

        # 2. Loading -> Loading -> WorldLoaded (same-branch portal): clears open/day/loading,
        #    reloads debts, preserves unsure & missing, and does not pay twice on next prepare().
        await deals.propose(XARDAS, "Ксардас", {"npc_gives": [{"item": POTION, "count": 1}]}, snap)
        assert XARDAS in deals.open
        deals._set_day(2)
        assert deals.day == 2
        dialogue.link._dispatch(Loading(type="loading"))
        assert deals._loading is True and deals.open == {} and deals.day is None and deals.npc_later == {}
        dialogue.link._dispatch(Loading(type="loading"))

        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
        assert deals._loading is False
        assert deal.id in deals.npc_later
        assert deals.npc_later[deal.id].unsure is True
        assert deals.npc_later[deal.id].missing == saved_missing
        assert len(deals.debts) == 1
        effects_before = len([m for m in fake.story if m["type"] == "story_effect"])
        await deals.prepare(XARDAS)
        assert len([m for m in fake.story if m["type"] == "story_effect"]) == effects_before

        # 3. Direct WorldLoaded with bumped link.world_generation resets transient state.
        await deals.propose(XARDAS, "Ксардас", {"npc_gives": [{"item": POTION, "count": 1}]}, snap)
        deals._set_day(3)
        hung_paying2 = asyncio.create_task(asyncio.Event().wait())
        deals._paying["pending-pay-2"] = hung_paying2
        gen_before = dialogue.link.world_generation
        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))
        await asyncio.gather(hung_paying2, return_exceptions=True)
        assert dialogue.link.world_generation == gen_before + 1
        assert deals._seen_world_gen == dialogue.link.world_generation
        assert deals.open == {} and deals.day is None and deals._paying == {}
        assert hung_paying2.cancelled()

        # 4. Save rollback (Loading -> Session(reason="load") on same or new branch) discards unsure.
        dialogue.link._dispatch(Loading(type="loading"))
        dialogue.link._dispatch(Session(type="session", branch="A", reason="load"))
        assert deals.npc_later[deal.id].unsure is False and deals.npc_later[deal.id].missing == ""

        deals.npc_later[deal.id].unsure = True
        deals.npc_later[deal.id].missing = saved_missing
        dialogue.link._dispatch(
            Session(
                type="session",
                branch="B",
                parent="A",
                parent_seq=chronicle.memory.head("A"),
                reason="load",
            )
        )
        assert deals.npc_later[deal.id].unsure is False and deals.npc_later[deal.id].missing == ""
    finally:
        await link_cm.__aexit__(None, None, None)


@pytest.mark.parametrize("reason", ["loading", "closed", "disconnected", "no_branch"])
async def test_inactive_guards_and_static_all_tools_and_reload_during_loading(monkeypatch, reason: str):
    fake = FakeGame(branch=None if reason == "no_branch" else "A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.crimes = Crimes(dialogue.link, chronicle)
    try:
        snap = dialogue.link.snapshots[XARDAS]
        conv = dialogue.conversations[XARDAS]
        if reason != "no_branch":
            chronicle.record({
                "fact": "caught", "quest": "MIS_BOOK", "npc": XARDAS, "name": "Ксардас",
                "title": "Принести книгу", "how": "видел сам", "day": 1,
            })
            _theft(chronicle, witness=XARDAS)
            chronicle.record({
                "fact": "debt", "id": "D_EXT", "npc": XARDAS, "item": GOLD, "count": 5, "due": 0,
            })
            deals.reload()
            assert deals.situation(XARDAS) is not None
            assert deals.tools(XARDAS) != []
            assert deals.lies_of(XARDAS)[0]
            assert deals.crimes_of(XARDAS)[0]
            transition = {"closed": "close", "disconnected": "disconnect"}.get(reason, reason)
            await _invalidate_deals(fake, dialogue.link, chronicle, deals, transition)

        # Static all_tools stays available regardless of _loading / _closed / disconnect / branch=None.
        assert len(deals.all_tools) == 3

        assert deals.situation(XARDAS) is None
        assert deals.tools(XARDAS) == []
        assert deals.lies_of(XARDAS) == ({}, set(), set())
        assert deals.crimes_of(XARDAS) == ({}, set(), set())
        assert deals.overdue(99) == []
        deals.end(XARDAS, "gone")
        await deals.prepare(XARDAS)
        assert (
            await deals.propose(XARDAS, "Ксардас", {"npc_gives": [{"item": POTION, "count": 1}]}, snap)
        ).status == "rejected"
        for call in (
            ToolCall("propose_deal", {"npc_gives": [{"item": POTION, "count": 1}]}, "c1"),
            ToolCall("appraise_deal", {"items": []}, "c2"),
            ToolCall("withdraw_deal", {}, "c3"),
        ):
            out = await deals.handle(dialogue, conv, call, snap)
            assert out is not None and out.status == "rejected"
        assert await deals.handle(dialogue, conv, ToolCall("set_intent", {}, "c4"), snap) is None
        await deals.accept("D1", 1)
        await deals.decline("D1", 1)

        if reason == "loading":
            chronicle.record({
                "fact": "debt", "id": "D_RELOAD", "npc": XARDAS, "item": GOLD, "count": 7, "due": 2,
            })
            assert "D_RELOAD" not in deals.debts
            deals.reload()
            assert "D_RELOAD" in deals.debts and deals._loading is True

        spawned: list[Any] = []
        orig_spawn = deals._spawn

        def spy_spawn(coro):
            spawned.append(coro)
            return orig_spawn(coro)

        monkeypatch.setattr(deals, "_spawn", spy_spawn)
        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always", RuntimeWarning)
            deals._on_message(DealAccept(type="deal_accept", deal="D1", version=1))
            deals._on_message(DealDecline(type="deal_decline", deal="D1", version=1))
            gc.collect()
        assert not [w for w in caught if "was never awaited" in str(w.message)]
        assert spawned == []
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_run_loop_skips_inactive_discards_stale_day_and_exits_on_close_or_disconnect(monkeypatch):
    monkeypatch.setattr(gothic_ai.deals, "DEBTS_EVERY_S", 0.01)

    # 1. Skips during _loading, discards stale story_state day on invalidation, and exits on close()
    #    both while waiting in story_state() and while waiting in wait_world().
    fake = FakeGame(branch="A")
    link_cm, dialogue, chronicle, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    state_calls = 0
    state_entered = asyncio.Event()
    state_release = asyncio.Event()

    async def tracked_state(*_a, **_kw):
        nonlocal state_calls
        state_calls += 1
        state_entered.set()
        await state_release.wait()
        return {"day": 99}

    run_task = None
    try:
        chronicle.record({"fact": "debt", "id": "D1", "npc": XARDAS, "item": GOLD, "count": 5, "due": 0})
        deals.reload()
        monkeypatch.setattr(dialogue.link, "story_state", tracked_state)

        dialogue.link._dispatch(Loading(type="loading"))
        run_task = asyncio.create_task(deals.run())
        await asyncio.sleep(0.05)
        assert state_calls == 0

        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))
        await asyncio.wait_for(state_entered.wait(), timeout=1.0)
        dialogue.link._dispatch(Loading(type="loading"))
        state_release.set()
        await asyncio.sleep(0.05)
        assert deals.day is None
        assert chronicle.facts("broken") == []

        # Now block in wait_world() and close deals -> exits promptly and cancels wait_world().
        wait_entered = asyncio.Event()
        wait_cancelled = False

        async def slow_wait_world(_timeout=None):
            nonlocal wait_cancelled
            wait_entered.set()
            try:
                await asyncio.Event().wait()
            except asyncio.CancelledError:
                wait_cancelled = True
                raise
            return "NEWWORLD.ZEN"

        monkeypatch.setattr(dialogue.link, "wait_world", slow_wait_world)
        dialogue.link._dispatch(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))
        await asyncio.wait_for(wait_entered.wait(), timeout=1.0)
        await deals.close()
        await asyncio.wait_for(run_task, timeout=1.0)
        assert wait_cancelled is True
    finally:
        state_release.set()
        if run_task is not None and not run_task.done():
            run_task.cancel()
            await asyncio.gather(run_task, return_exceptions=True)
        await link_cm.__aexit__(None, None, None)

    # 2. Exits promptly on link.closed even while story_state() is in flight.
    fake2 = FakeGame(branch="A")
    link_cm2, dialogue2, chronicle2, deals2 = await _setup(
        fake2, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    in_state = asyncio.Event()
    state_cancelled = False

    async def hung_state(*_a, **_kw):
        nonlocal state_cancelled
        in_state.set()
        try:
            await asyncio.Event().wait()
        except asyncio.CancelledError:
            state_cancelled = True
            raise
        return {"day": 1}

    run_task2 = None
    try:
        chronicle2.record({"fact": "debt", "id": "D2", "npc": XARDAS, "item": GOLD, "count": 5, "due": 0})
        deals2.reload()
        monkeypatch.setattr(dialogue2.link, "story_state", hung_state)
        run_task2 = asyncio.create_task(deals2.run())
        await asyncio.wait_for(in_state.wait(), timeout=1.0)
        assert fake2.ws is not None
        await fake2.ws.close()
        await _until(lambda: dialogue2.link.closed.is_set())
        await asyncio.wait_for(run_task2, timeout=1.0)
        assert state_cancelled is True
    finally:
        if run_task2 is not None and not run_task2.done():
            run_task2.cancel()
            await asyncio.gather(run_task2, return_exceptions=True)
        await link_cm2.__aexit__(None, None, None)

    # 3. Skips work when branch is None and exits on close().
    fake3 = FakeGame(branch=None)
    link_cm3, dialogue3, _, deals3 = await _setup(fake3, FakeBackend("…", delay=0), MemoryStore(":memory:"))
    state_calls3 = 0

    async def counted_state3(*_a, **_kw):
        nonlocal state_calls3
        state_calls3 += 1
        return {"day": 1}

    monkeypatch.setattr(dialogue3.link, "story_state", counted_state3)
    run_task3 = None
    try:
        deals3.debts["D3"] = SimpleNamespace(paid=False, broken=False)  # type: ignore[assignment]
        run_task3 = asyncio.create_task(deals3.run())
        await asyncio.sleep(0.05)
        assert state_calls3 == 0
        await deals3.close()
        await asyncio.wait_for(run_task3, timeout=1.0)
    finally:
        if run_task3 is not None and not run_task3.done():
            run_task3.cancel()
            await asyncio.gather(run_task3, return_exceptions=True)
        await link_cm3.__aexit__(None, None, None)


@pytest.mark.parametrize("kind", ["inner_paying_cancel", "outer_task_cancel"])
async def test_prepare_cancellation_inner_vs_outer(monkeypatch, kind: str):
    fake = FakeGame(branch="A")
    link_cm, dialogue, _, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    deals.cards = {XARDAS: Card(XARDAS, "Ксардас", "", "", 3, 4, 4, 3, 3, 3)}
    monkeypatch.setattr(dialogue, "event_turn", lambda *a, **kw: None)
    entered = asyncio.Event()

    async def slow_effect(*_a, **_kw):
        entered.set()
        await asyncio.Event().wait()

    try:
        res = await deals.propose(
            XARDAS,
            "Ксардас",
            {"npc_later": {"items": [{"item": POTION, "count": 1}], "day": 3}},
            dialogue.link.snapshots[XARDAS],
        )
        assert res.status == "accepted"
        deal = deals.open[XARDAS]
        await deals.accept(deal.id, deal.version)
        fake.day = 2
        monkeypatch.setattr(dialogue.link, "story_effect", slow_effect)

        prep = asyncio.create_task(deals.prepare(XARDAS))
        await asyncio.wait_for(entered.wait(), timeout=2.0)

        if kind == "inner_paying_cancel":
            # Cancelling only the inner _paying task via _reset_world returns cleanly from prepare().
            dialogue.link._dispatch(Loading(type="loading"))
            await asyncio.wait_for(prep, timeout=1.0)
        else:
            # Outer task cancellation must re-raise CancelledError even if world was also invalidated.
            dialogue.link._dispatch(Loading(type="loading"))
            prep.cancel()
            with pytest.raises(asyncio.CancelledError):
                await prep
    finally:
        await link_cm.__aexit__(None, None, None)


async def test_close_idempotency_stub_link_and_deals_new_resilience():
    fake = FakeGame(branch="A")
    link_cm, dialogue, _, deals = await _setup(
        fake, FakeBackend("…", delay=0), MemoryStore(":memory:"),
    )
    try:
        bg_entered = asyncio.Event()
        bg_cancelled = False
        pay_entered = asyncio.Event()
        pay_cancelled = False

        async def bg_job() -> None:
            nonlocal bg_cancelled
            bg_entered.set()
            try:
                await asyncio.Event().wait()
            except asyncio.CancelledError:
                bg_cancelled = True
                raise

        async def pay_job() -> bool:
            nonlocal pay_cancelled
            pay_entered.set()
            try:
                await asyncio.Event().wait()
            except asyncio.CancelledError:
                pay_cancelled = True
                raise
            return False

        bg_task = deals._spawn(bg_job())
        assert bg_task is not None
        pay_task = asyncio.create_task(pay_job())
        deals._paying["D_PAY"] = pay_task
        await asyncio.wait_for(bg_entered.wait(), timeout=1.0)
        await asyncio.wait_for(pay_entered.wait(), timeout=1.0)

        deals.open[XARDAS] = Deal("D1", XARDAS, "Ксардас", 1, (), ())
        deals.debts["D_DEBT"] = SimpleNamespace(paid=False, broken=False)  # type: ignore[assignment]
        deals.npc_later["D_LATER"] = SimpleNamespace(paid=False)  # type: ignore[assignment]
        deals.on_day.append(lambda _d: None)
        deals.on_reload.append(lambda: None)
        deals.day = 4

        assert deals._on_message in dialogue.link.listeners
        assert deals in dialogue.extensions

        await deals.close()
        assert deals._closed is True
        assert bg_cancelled is True and bg_task.done()
        assert pay_cancelled is True and pay_task.done()
        assert deals._background == set() and deals._paying == {}
        assert deals.open == {} and deals.debts == {} and deals.npc_later == {}
        assert deals.on_day == [] and deals.on_reload == []
        assert deals.day is None and deals._loaded_branch is None
        assert deals._on_message not in dialogue.link.listeners
        assert deals not in dialogue.extensions

        await deals.close()
        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always", RuntimeWarning)
            deals._on_message(Hello(type="hello", protocol=fake.protocol, client="fake", codepage="utf-8"))
            deals._on_message(Loading(type="loading"))
            deals._on_message(Session(type="session", branch="B", reason="load"))
            deals._on_message(WorldLoaded(type="world_loaded", world="NEWWORLD.ZEN"))
            deals._on_message(DealAccept(type="deal_accept", deal="D1", version=1))
            deals._on_message(DealDecline(type="deal_decline", deal="D1", version=1))

            async def never_started() -> None:
                return None

            assert deals._spawn(never_started()) is None
            gc.collect()
        assert not [w for w in caught if "was never awaited" in str(w.message)]
    finally:
        await link_cm.__aexit__(None, None, None)

    class _StubLink:
        def __init__(self, *, with_extras: bool) -> None:
            self.listeners: list = []
            if with_extras:
                self.closed = asyncio.Event()
                self.session = None
                self.world_generation = 0
                self.snapshots: dict = {}

    for with_extras in (False, True):
        stub = _StubLink(with_extras=with_extras)
        stub_dialogue = SimpleNamespace(
            journal=SimpleNamespace(add=lambda *_a, **_kw: None),
            personas=SimpleNamespace(cards={}),
            extensions=[],
            conversations={},
        )
        stub_chronicle = SimpleNamespace(branch="A", facts=lambda _k=None: [], record=lambda _f: None)
        d = Deals(stub, stub_dialogue, stub_chronicle)  # type: ignore[arg-type]
        stub_dialogue.extensions.append(d)

        assert d._seen_world_gen == 0
        tok0 = d._token()
        assert d._valid(tok0) is True
        assert d._active_sync() is True

        d._on_message(WorldLoaded(type="world_loaded", world="OLDWORLD.ZEN"))
        assert d._valid(tok0) is True

        if with_extras:
            stub.world_generation = 1
            d._on_message(WorldLoaded(type="world_loaded", world="ADDONWORLD.ZEN"))
            assert d._valid(tok0) is False
            assert d._valid(d._token()) is True

        run_task = asyncio.create_task(d.run())
        try:
            await asyncio.sleep(0.02)
            if with_extras:
                stub.closed.set()
            else:
                await d.close()
            await asyncio.wait_for(run_task, timeout=1.0)
            await d.close()
            await d.close()
        finally:
            if not run_task.done():
                run_task.cancel()
                await asyncio.gather(run_task, return_exceptions=True)

        assert d._on_message not in stub.listeners
        assert d not in stub_dialogue.extensions

    # Bare Deals.__new__(Deals) with chronicle=None and chronicle.branch=None
    for with_branch_none in (False, True):
        bare = Deals.__new__(Deals)
        if with_branch_none:
            bare.chronicle = SimpleNamespace(branch=None)  # type: ignore[assignment]
        assert bare._active_sync() is False
        assert bare.situation(XARDAS) is None
        assert bare.tools(XARDAS) == []
        assert bare.lies_of(XARDAS) == ({}, set(), set())
        assert bare.crimes_of(XARDAS) == ({}, set(), set())
        assert bare.overdue(10) == []
        bare.end(XARDAS, "gone")
        await bare.prepare(XARDAS)
        await bare.accept("D1", 1)
        await bare.decline("D1", 1)
        call = ToolCall("propose_deal", {})
        out = await bare.handle(None, SimpleNamespace(npc=XARDAS), call, None)  # type: ignore[arg-type]
        assert out is not None and out.status == "rejected"
        await bare.close()

    # Chronicle stub with .facts() only and no .branch (test_social.py compatibility)
    facts_only = Deals.__new__(Deals)
    facts_only.chronicle = SimpleNamespace(facts=lambda _k=None: [])  # type: ignore[assignment]
    assert facts_only._active_sync() is True
    assert facts_only.lies_of(XARDAS) == ({}, set(), set())
    await facts_only.close()
    assert facts_only._active_sync() is False

import asyncio
import json
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.chronicle import Chronicle
from gothic_ai.crimes import Crimes
from gothic_ai.dialogue import DialogueManager
from gothic_ai.llm import ToolCall, ToolResult
from gothic_ai.llm.fake import FakeBackend, FakeStep
from gothic_ai.memory import MemoryStore
from gothic_ai.perception import PerceptionDesk
from gothic_ai.persona import PersonaProvider
from gothic_ai.places import PlaceBook
from gothic_ai.protocol import (
    BROKEN_TRACE_PROTOCOL,
    NOISE_PROTOCOL,
    TRACE_PROTOCOL,
    Loading,
    NpcEvent,
    NpcView,
    NpcViews,
)
from gothic_ai.sightings import Sightings, when
from gothic_ai.social import Rumors
from gothic_ai.trust import Trust
from tests.fake_game import FakeGame, connected
from tests.fakes import Clock
from tests.test_dialogue import _until
from tests.test_perception import HILDA, LOBART, Social, armor, look, physical_trace

DAY = 1440
AT_8 = DAY + 8 * 60 + 10  # the second day, 08:10

BOOK = PlaceBook(
    {
        "world": "NEWWORLD.ZEN",
        "places": [
            {"id": "FARM1_PASTURE", "ru": "пастбище", "where_ru": "на пастбище у входа на ферму Лобарта",
             "en": "the pasture", "where_en": "on the pasture"},
            {"id": "FARM1_OUT", "ru": "двор", "where_ru": "во дворе фермы Лобарта",
             "en": "the yard", "where_en": "in Lobart's farmyard"},
        ],
        "points": {"NW_FARM1_PATH_01": 0, "NW_FARM1_OUT_01": 1, "NW_FARM1_OUT_02": 1},
    }
)  # fmt: skip


def view(t: int, hero: dict | None = None, *sees: dict) -> NpcView:
    """Lobart's view at game minute `t`: the hero on the pasture, Hilda in the yard, a stranger."""
    hero = hero or look("PLAYER", "Я", 8, seen=True, waypoint="NW_FARM1_PATH_01")
    return NpcView.model_validate(
        {
            "npc": LOBART,
            "name": "Лобарт",
            "waypoint": "NW_FARM1_OUT_01",
            "time": t,
            "hero": hero,
            "sees": list(sees)
            or [
                look(HILDA, "Хильда", 6, state="ZS_COOK_CAULDRON", waypoint="NW_FARM1_OUT_02"),
                look("SLD_800_X", "Наёмник", 12, guild=7, armor=armor("ITAR_SLD_L", "Доспех")),
            ],
        }
    )


class Link:
    def __init__(self) -> None:
        self.listeners: list[Any] = []
        self.session = SimpleNamespace(branch="A", parent=None, parent_seq=0)
        self.sent: list[Any] = []

    async def send(self, msg: Any) -> None:
        self.sent.append(msg)


def push(seen: Sightings, *views: NpcView) -> None:
    """The game's once-a-second push of the views (npc_views), as the link hands it out."""
    for listener in seen.link.listeners:
        listener(NpcViews(type="npc_views", t=0, views=list(views)))


def sightings(store: MemoryStore, link: Link | None = None, clock: Clock | None = None) -> Sightings:
    link = link or Link()
    desk = PerceptionDesk(link, social=Social, places=BOOK, clock=clock or Clock())  # type: ignore[arg-type]
    return Sightings(link, store, desk, Chronicle(link, store))  # type: ignore[arg-type]


def record_theft(chronicle: Chronicle, *, id: str = "C1", witness: str = HILDA, hour: int = 8) -> None:
    chronicle.record({
        "fact": "crime", "id": id, "kind": "theft", "victim": LOBART, "owner": LOBART,
        "community": "farm", "item": "ITFO_CHEESE", "count": 1, "waypoint": "NW_FARM1_OUT_01",
        "day": 1, "hour": hour, "minute": 10, "witnesses": [witness],
    })
    chronicle.record({"fact": "crime_seen", "npc": witness, "crime": id})


async def test_a_crime_seen_is_evidence_for_the_same_caught_memory_trust_and_rumor_path():
    fake = FakeGame(branch="A")
    fake.people_near = [{"npc": HILDA, "name": "Хильда", "distance": 400, "guild": 0}]
    llm = FakeBackend(script=[
        FakeStep("Хм.", [ToolCall("catch_lie", {"said": "убил волка", "seen": "Д1"}, "wrong")]),
        FakeStep("Я сам видел!", [ToolCall("catch_lie", {"said": "я ничего не брал", "seen": "D1"}, "c")]),
        FakeStep("Больше на слово не поверю."),
    ], delay=0)
    store = MemoryStore(":memory:")
    async with connected(fake) as link:
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        chronicle = Chronicle(link, store)
        crimes = Crimes(link, chronicle)
        rumors = Rumors(link, dialogue, chronicle, crimes=crimes)
        desk = PerceptionDesk(link, social=Social, places=BOOK)
        seen = Sightings(link, store, desk, chronicle, crimes=crimes)
        dialogue.extensions += [seen, Trust(chronicle)]
        record_theft(chronicle, witness=LOBART)
        dialogue.open(LOBART, "Лобарт")
        await dialogue.say_as_player(LOBART, "Я ничего не брал.")
        await _until(lambda: chronicle.facts("caught") != [], 5)

    assert "Д1:" in str(llm.calls[0][1][-2].content)
    outputs = [i.output for c in llm.calls for i in c[1] if isinstance(i, ToolResult)]
    assert outputs[0].startswith("Отклонено: он этого не говорил")
    caught = chronicle.facts("caught")
    assert len(caught) == 1 and caught[0]["crime"] == "C1" and caught[0]["said"]
    assert caught[0]["how"].startswith("saw firsthand:")
    assert chronicle.facts("belief") == []  # ordinary denials are not quest completion beliefs
    assert any(
        r.kind == "caught" and r.crime == "C1" and r.known[LOBART] == 0 for r in rumors.rumors.values()
    )
    assert dialogue.conversations[LOBART].intent.attitude == "wary"
    memory = dialogue.conversations[LOBART].memory
    assert any("You caught the hero lying" in entry.content for entry in memory.entries)
    assert "He has lied to you before" in (Trust(chronicle).situation(LOBART) or "")


async def test_crime_rumors_and_suspicions_do_not_become_own_seen_evidence():
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    seen = sightings(store)
    seen.crimes = Crimes(seen.link, seen.chronicle)
    record_theft(seen.chronicle)
    seen.chronicle.record({
        "fact": "rumor", "crime": "C1", "kind": "theft", "from": HILDA, "to": LOBART, "hops": 1,
    })
    seen.chronicle.record({"fact": "crime_suspected", "npc": LOBART, "crime": "C1", "suspect": "PLAYER"})
    assert seen.situation(LOBART) is None
    assert seen.tools(LOBART) == []
    assert "Д1:" in (seen.situation(HILDA) or "")
    assert [tool.name for tool in seen.tools(HILDA)] == ["catch_lie"]
    await asyncio.gather(*seen._background, *seen.chronicle._background)


async def test_what_it_saw_stays_where_and_how_and_follows_the_save():
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    seen = sightings(store)
    for t in (AT_8, AT_8 + 2, AT_8 + 4):  # the hero on the pasture for four minutes
        push(seen, view(t))
    seen._sweep(AT_8 + 64)  # an hour later: he has long gone
    militia = armor("ITAR_MIL_L", "Лёгкий доспех ополчения")
    hero = look("PLAYER", "Я", 3, seen=True, waypoint="NW_FARM1_OUT_01", armor=militia, weapon="melee")
    push(seen, view(AT_8 + 64, hero, look(HILDA, "Хильда", 30, waypoint="NW_FARM1_OUT_02")))

    assert seen.situation(LOBART) == (
        "What you saw firsthand:\n"
        "The hero (you recognize his face but do not know his name):\n"
        "- В1: now — in Lobart's farmyard; wearing: Лёгкий доспех ополчения (looks like a militiaman); "
        "weapon drawn.\n"
        "- В2: today 08:10–08:14, about an hour ago — on the pasture; unarmored."
    )  # Hilda is before its eyes now: not a memory; the stranger is not kept
    assert [t.name for t in seen.tools(LOBART)] == ["catch_lie"]

    # in the memory of the save branch: written when it starts and when it ends, not every second
    # (the hero and Hilda: the first sightings, started and ended; the second ones, started)
    assert len(store.seen("A", LOBART)) == 2 + 2 + 1 + 1
    again = sightings(store)
    trail = again.hero_trail(LOBART)
    assert [(s.start, s.end, s.places) for s in trail] == [
        (AT_8 + 64, AT_8 + 64, ["во дворе фермы Лобарта"]),
        (AT_8, AT_8 + 4, ["на пастбище у входа на ферму Лобарта"]),
    ]
    # a load to before it: it never saw him
    store.ensure_branch("B", "A", 0)
    link = Link()
    link.session.branch = "B"
    assert sightings(store, link).situation(LOBART) is None


async def test_the_people_it_knows_last_seen_and_a_body():
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    clock = Clock()
    seen = sightings(store, clock=clock)
    hero = look("PLAYER", "Я", 9, seen=False)
    push(seen, view(AT_8, hero, look(HILDA, "Хильда", 6, waypoint="NW_FARM1_OUT_02")))
    push(
        seen,
        view(AT_8 + 30, hero, look(HILDA, "Хильда", 6, kind="body", body="dead", waypoint="NW_FARM1_OUT_02")),
    )
    seen._sweep(AT_8 + DAY)
    clock.t += 60  # its view of then is long gone
    assert seen.situation(LOBART) == (
        "What you saw firsthand:\n"
        "When you last saw acquaintances:\n"
        "- body: Хильда — yesterday 08:40, morning — in Lobart's farmyard."
    )
    assert "Хильда — yesterday 08:10, morning" in (seen.recall(LOBART, "где Хильда?") or "")
    assert seen.recall(LOBART, "волк") is None
    assert seen.tools(LOBART) == []  # never saw the hero: nothing to catch him with


async def test_strangers_and_beasts_worth_remembering():
    # step M2: Cavalorn saw the bandits in their cave, came out, and «там бандиты, разберись»
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    clock = Clock()
    seen = sightings(store, clock=clock)
    bdt = armor("ITAR_BDT_M", "Доспех бандита")
    hero = look("PLAYER", "Я", 9, seen=False)
    brago = look(
        "BDT_1014_BANDIT_L",
        "Браго",
        10,
        guild=9,
        att="hostile",
        armor=bdt,
        state="ZS_SIT_CAMPFIRE",
        waypoint="NW_FARM1_PATH_01",
    )
    sheep = look("SHEEP", "Овца", 7, kind="monster", guild=40, state="ZS_MM_ALLSCHEDULER")
    passer = look("VLK_400_X", "Горожанин", 8, guild=3)  # nobody to remember
    push(seen, view(AT_8, hero, brago, sheep, passer))
    push(seen, view(AT_8 + 2, hero, brago, sheep, passer))
    push(seen, view(AT_8 + 20, hero, look(HILDA, "Хильда", 6, waypoint="NW_FARM1_OUT_02")))
    clock.t += 1

    assert seen.situation(LOBART) == (
        "What you saw firsthand:\n"
        "Recently seen, now out of sight:\n"
        "- a stranger who looks like a bandit (id BDT_1014_BANDIT_L) — today 08:10–08:12, 20 minutes ago — "
        "on the pasture; hostile to you; activity: sit at the campfire."
    )  # fmt: skip
    # its intent may point to him; a companion set on him goes there first (orders.py)
    assert seen.targets(LOBART) == {
        "BDT_1014_BANDIT_L": "a stranger who looks like a bandit, seen 20 minutes ago — "
        "on the pasture"
    }
    assert seen.where_seen(LOBART, "bdt_1014_bandit_l") == "FARM1_PASTURE"
    assert "a stranger who looks like a bandit" in (seen.recall(LOBART, "где бандиты?") or "")
    # it is kept across a load, and fades
    again = sightings(store)
    again._sweep(AT_8 + 20)
    assert again.where_seen(LOBART, "BDT_1014_BANDIT_L") == "FARM1_PASTURE"
    seen._sweep(AT_8 + 4 * 60)
    assert seen.targets(LOBART) == {} and seen.where_seen(LOBART, "BDT_1014_BANDIT_L") is None
    assert "Recently seen" not in (seen.situation(LOBART) or "")


def test_time_in_words():
    assert when(AT_8, AT_8 + 4, AT_8 + 6) == "today 08:10–08:14, just now"
    assert when(AT_8, AT_8, AT_8 + 25) == "today 08:10, 25 minutes ago"
    assert when(AT_8, AT_8 + 20, AT_8 + 200) == "today 08:10–08:30, 3 hours ago"
    assert when(AT_8, AT_8 + 3, AT_8 + 3) == "now, since 08:10"
    assert when(AT_8 + 11 * 60, AT_8 + 11 * 60, AT_8 + DAY) == "yesterday 19:10, evening"
    assert when(AT_8, AT_8, AT_8 + 5 * DAY) == "5 days ago 08:10, morning"


def trace_view(time: int, kind: str = "moved", **extra) -> NpcView:
    return NpcView.model_validate({
        "npc": LOBART, "name": "Лобарт", "time": time, "waypoint": "NW_FARM1_OUT_01",
        "traces": [physical_trace(kind=kind)], **extra,
    })


async def test_trace_memory_keeps_first_seen_time_place_and_save_branch(tmp_path):
    path = str(tmp_path / "memory.sqlite3")
    store = MemoryStore(path)
    store.ensure_branch("A")
    seen = sightings(store)
    push(seen, trace_view(AT_8))
    push(seen, trace_view(AT_8 + 30))
    assert len(store.seen("A", LOBART)) == 1
    assert seen.situation(LOBART) == (
        "What you saw firsthand:\n"
        "Traces you saw:\n"
        "- В1: today 08:10, 30 minutes ago — displaced object: Стол; in Lobart's farmyard."
    )
    assert seen.situation(HILDA) is None  # no view: nobody told Hilda what Lobart saw
    push(seen, trace_view(
        AT_8 + 31, "tilted",
        traces=[physical_trace(kind="tilted", waypoint="NW_FARM1_PATH_01")],
    ))
    await asyncio.gather(*seen._background)
    head = store.head("A")
    assert head == 2  # a different visible state has its own first observation
    store.close()

    # A new store and observer process read only what the saved memory head contains.
    store = MemoryStore(path)
    store.ensure_branch("loaded", "A", head)
    link = Link()
    link.session.branch = "loaded"
    again = sightings(store, link)
    again._sweep(AT_8 + 60)
    situation = again.situation(LOBART) or ""
    assert (
        "В1: today 08:41, 30 minutes ago — tilted object: Стол; "
        "on the pasture"
    ) in situation
    assert (
        "В2: today 08:10, about an hour ago — displaced object: Стол; in Lobart's farmyard"
    ) in situation
    assert "08:10, about an hour ago — tilted object" not in situation
    push(again, trace_view(AT_8 + 61, "tilted"))
    assert store.head("loaded") == head
    assert "Стол" in (again.recall(LOBART, "где стол?") or "")
    assert set(again.targets(LOBART)) == set()  # no trace becomes a companion or combat target
    store.ensure_branch("before", "A", 0)
    before = Link()
    before.session.branch = "before"
    assert sightings(store, before).situation(LOBART) is None
    records = [json.loads(raw) for raw in store.seen("loaded", LOBART)]
    assert all("other" not in record and "culprit" not in record for record in records)
    assert {(record["trace_kind"], record["start"], tuple(record["place_ids"])) for record in records} == {
        ("moved", AT_8, ("FARM1_OUT",)), ("tilted", AT_8 + 31, ("FARM1_PASTURE",)),
    }
    store.close()


@pytest.mark.parametrize("protocol", [TRACE_PROTOCOL - 1, TRACE_PROTOCOL])
async def test_trace_memory_obeys_hello_even_when_given_a_view_directly(protocol):
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = Link()
    link.hello = SimpleNamespace(protocol=protocol)
    seen = sightings(store, link)
    seen.saw(trace_view(AT_8))
    assert bool(seen.situation(LOBART)) == (protocol >= TRACE_PROTOCOL)
    assert bool(seen.tools(LOBART)) == (protocol >= TRACE_PROTOCOL)


@pytest.mark.parametrize("protocol", [TRACE_PROTOCOL - 1, TRACE_PROTOCOL, BROKEN_TRACE_PROTOCOL])
async def test_broken_memory_obeys_hello_without_disabling_old_traces(protocol):
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = Link()
    link.hello = SimpleNamespace(protocol=protocol)
    seen = sightings(store, link)
    seen.saw(trace_view(AT_8, traces=[
        physical_trace(), physical_trace("broken:7", "broken", "сломанный забор"),
    ]))
    situation = seen.situation(LOBART) or ""
    assert ("Стол" in situation) == (protocol >= TRACE_PROTOCOL)
    assert ("сломанный забор" in situation) == (protocol >= BROKEN_TRACE_PROTOCOL)
    await asyncio.gather(*seen._background)


@pytest.mark.parametrize("age", [2, None])
async def test_broken_memory_keeps_observed_age_after_a_load(tmp_path, age):
    path = str(tmp_path / "memory.sqlite3")
    store = MemoryStore(path)
    store.ensure_branch("A")
    seen = sightings(store)
    first = trace_view(AT_8, traces=[physical_trace("broken:7", "broken", "обломки ящика", age=age)])
    seen.saw(first)
    seen.saw(first.model_copy(update={"time": AT_8 + 20}))
    await asyncio.gather(*seen._background)
    head = store.head("A")
    assert head == 1
    record = json.loads(store.seen("A", LOBART)[0])
    assert record["trace_age"] == age
    assert record["trace_kind"] == "broken"
    assert "culprit" not in record and "other" not in record
    store.close()

    store = MemoryStore(path)
    store.ensure_branch("loaded", "A", head)
    link = Link()
    link.session.branch = "loaded"
    again = sightings(store, link)
    again._sweep(AT_8 + 60)
    age_words = f"{age} min" if age is not None else "unknown"
    assert (
        "В1: today 08:10, about an hour ago — обломки ящика; in Lobart's farmyard; "
        f"age when seen: {age_words}."
    ) in (again.situation(LOBART) or "")
    assert again.targets(LOBART) == {}
    store.close()


@pytest.mark.parametrize("protocol", [NOISE_PROTOCOL - 1, NOISE_PROTOCOL, TRACE_PROTOCOL])
async def test_noise_is_heard_memory_with_time_and_place_never_visual_evidence(protocol):
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = Link()
    link.hello = SimpleNamespace(protocol=protocol)
    seen = sightings(store, link)
    # v36 has no event time: use the last game's clock. v37 can arrive before any npc_view.
    if protocol < TRACE_PROTOCOL:
        push(seen, NpcView(npc=LOBART, name="Лобарт", time=AT_8))
    noise = NpcEvent(
        type="npc_event", npc=LOBART, kind="noise", place="NW_FARM1_OUT_02",
        time=AT_8 if protocol >= TRACE_PROTOCOL else None,
    )
    for listener in link.listeners:
        listener(noise)
    if protocol < NOISE_PROTOCOL:
        assert seen.situation(LOBART) is None and store.seen("A", LOBART) == []
        return
    assert seen.situation(LOBART) == (
        "What you heard (you cannot tell who caused it):\n"
        "- today 08:10, just now — heard a crash in Lobart's farmyard."
    )
    assert seen.tools(LOBART) == [] and seen._shown[LOBART] == {}
    assert "PLAYER" not in store.seen("A", LOBART)[0]
    assert seen.situation(HILDA) is None
    again = sightings(store)
    again._sweep(AT_8 + 20)
    assert "today 08:10, 20 minutes ago — heard a crash in Lobart's farmyard" in (
        again.situation(LOBART) or ""
    )
    # Loading clears in-process observation state; the active branch restores the saved record.
    again._on_message(Loading(type="loading"))
    assert len(again.mind(LOBART).heard) == 1


@pytest.mark.parametrize("kind,name,lie,description", [
    ("moved", "Стол", "я не трогал стол", "displaced object: Стол"),
    ("broken", "сломанный забор", "этот забор давно сломан, ещё с весны", "сломанный забор"),
])
async def test_a_seen_trace_is_a_catch_lie_evidence_line_in_the_model_prompt(kind, name, lie, description):
    observed = trace_view(AT_8, traces=[physical_trace(kind=kind, name=name, age=2)])
    fake = FakeGame(branch="A")
    fake.views = {LOBART: observed.model_copy(update={"time": AT_8 + 20}).model_dump()}
    llm = FakeBackend(script=[
        FakeStep(
            "Я видел свежий след.", [ToolCall("catch_lie", {"said": lie, "seen": "В1"}, "c1")]
        ),
        FakeStep("Я запомню твои слова."),
    ], delay=0)
    store = MemoryStore(":memory:")
    async with connected(fake) as link:
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        chronicle = Chronicle(link, store)
        desk = PerceptionDesk(link, social=Social, places=BOOK)
        seen = Sightings(link, store, desk, chronicle)
        dialogue.extensions += [desk, seen]
        dialogue.sight = desk.sight
        seen.saw(observed)
        dialogue.open(LOBART, "Лобарт")
        await dialogue.say_as_player(LOBART, lie)
        await _until(lambda: chronicle.facts("caught") != [], 5)
    prompt = str(llm.calls[0][1][-2].content)
    assert "What you saw firsthand" in prompt
    assert f"В1: today 08:10, 20 minutes ago — {description}; in Lobart's farmyard" in prompt
    assert f"Physical traces: {description}" in prompt
    if kind == "broken":
        assert "age when seen: 2 min" in prompt
    catch = next(tool for tool in llm.calls[0][2] if tool.name == "catch_lie")
    assert "Traces you saw" in catch.description
    caught = chronicle.facts("caught")
    assert len(caught) == 1
    assert caught[0]["title"] == lie
    assert f"{description}; in Lobart's farmyard" in caught[0]["how"]
    assert caught[0]["how"].startswith("saw firsthand: ")  # saw the trace, not its maker


async def test_a_lie_about_where_he_was_is_caught_by_what_it_saw():
    fake = FakeGame(branch="A")
    store = MemoryStore(":memory:")
    wrong = FakeStep("Хм.", [ToolCall("catch_lie", {"said": "убил волка", "seen": "В2"}, "c1")])
    catch = FakeStep(
        "Врёшь! Я тебя час назад на пастбище видел.",
        [ToolCall("catch_lie", {"said": "всё утро был в городе", "seen": "B2"}, "c2")],
    )
    llm = FakeBackend(script=[wrong, catch, FakeStep("Пошёл вон.")], delay=0)
    async with connected(fake) as link:
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        chronicle = Chronicle(link, store)
        desk = PerceptionDesk(link, social=Social, places=BOOK)
        seen = Sightings(link, store, desk, chronicle)
        dialogue.extensions += [desk, seen, Trust(chronicle)]
        dialogue.sight = desk.sight
        fake.people_near = [{"npc": HILDA, "name": "Хильда", "distance": 400, "guild": 0}]
        for t in (AT_8, AT_8 + 4):  # this morning, on the pasture
            seen.saw(view(t))
        # an hour later he comes back and talks to Lobart (the view asked before the turn)
        now = view(AT_8 + 64, look("PLAYER", "Я", 3, seen=True, waypoint="NW_FARM1_OUT_01"))
        fake.views = {LOBART: now.model_dump()}
        dialogue.open(LOBART, "Лобарт")
        await dialogue.say_as_player(LOBART, "Я всё утро был в городе, только что оттуда.")
        await _until(lambda: chronicle.facts("rumor") != [], 5)

    situation = str(llm.calls[0][1][-2].content)
    assert "В2: today 08:10–08:14, about an hour ago — on the pasture" in situation
    assert "catch_lie" in [t.name for t in llm.calls[0][2]]
    outputs = [i.output for c in llm.calls for i in c[1] if isinstance(i, ToolResult)]
    assert outputs[0].startswith("Отклонено: он этого не говорил")  # words he did not say
    c = chronicle.facts("caught")[0]
    assert (c["npc"], c["title"], c["said"]) == (LOBART, "всё утро был в городе", True)
    assert c["how"].startswith("saw him today 08:10–08:14, about an hour ago — on the pasture")
    assert dialogue.conversations[LOBART].intent.attitude == "wary"
    trust = Trust(chronicle)
    assert "He has lied to you before: «всё утро был в городе» — saw him" in (trust.situation(LOBART) or "")
    heard = [e.content for e in dialogue.conversations[HILDA].memory.entries]
    assert any("he said “всё утро был в городе”" in t for t in heard)


def test_a_lie_in_words_is_retold_as_words():
    from gothic_ai.amends import Lie as AmendsLie
    from gothic_ai.social import Rumor

    rumor = Rumor("SAID_X_1", "caught", LOBART, "Лобарт", "всё утро был в городе", said=True)
    assert rumor.told("Хильда") == (
        "Слух (со слов: Хильда): герой обманул человека по имени Лобарт — "
        "сказал ему «всё утро был в городе», а это неправда"
    )
    lie = AmendsLie("SAID_X_1", "caught", LOBART, "Лобарт", "всё утро был в городе", said=True)
    assert "сказал ему «всё утро был в городе», а тот своими глазами видел" in lie.words()

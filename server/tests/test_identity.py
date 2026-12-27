"""One person under several script names, and people who only look alike (identity.py, issue #2418)."""

import asyncio
import json
from types import SimpleNamespace

import numpy as np
import pytest

from gothic_ai import dialogue as dialogue_mod
from gothic_ai.dialogue import DialogueManager
from gothic_ai.identity import Identities
from gothic_ai.llm.fake import FakeBackend
from gothic_ai.memory import PERSON, MemoryStore
from gothic_ai.persona import PersonaProvider
from gothic_ai.session import known_people
from gothic_ai.talk import TalkDesk, addressee
from gothic_ai.worldpack import WorldPack
from tests.fake_game import FakeGame, connected
from tests.test_dialogue import _until
from tests.test_people_knowledge import _desk
from tests.test_sightings import AT_8, HILDA, push, sightings, view
from tests.test_talk import person, roster

VALLEY, CITY, ISLAND = "PC_THIEFOW", "PC_THIEF_NW", "PC_THIEF_DI"
PEOPLE = {"DIEGO": [VALLEY, CITY, ISLAND]}
EAST, WEST = "WATCH:GUARD_EAST", "WATCH:GUARD_WEST"


def _store(people=PEOPLE) -> MemoryStore:
    return MemoryStore(":memory:", identities=Identities(people))


def _contents(memory) -> list[str]:
    return [e.content for e in memory.entries]


def test_names_are_joined_only_by_the_list():
    ids = Identities({
        "A": ["one", "TWO", "one"], "B": ["THREE"], "C": ["FOUR", "FIVE", "SIX"], "D": ["six", "SEVEN"],
    })
    assert ids.names("Two") == ids.names("ONE") == ("ONE", "TWO")
    assert ids.names("three") == ("THREE",) and ids.names("stranger") == ("STRANGER",)
    assert ids.names("FOUR") == ("FOUR", "FIVE")  # SIX is claimed by two people: it stays by itself
    assert ids.names("SIX") == ("SIX",) and ids.names("SEVEN") == ("SEVEN",)


def test_the_built_in_people_hold_together():
    pack = WorldPack.default()
    ids = Identities(pack.people)
    assert set(ids.names(CITY)) == {VALLEY, CITY, ISLAND}
    names = [n for group in pack.people.values() for n in group]
    assert len(names) == len(set(names)) and all(len(ids.names(n)) > 1 for n in names)
    assert pack.with_overlays([]).people == pack.people


def test_a_base_imported_earlier_has_the_people_too(tmp_path):
    (tmp_path / "ai").mkdir()
    (tmp_path / "ai" / "world.json").write_text("{}")
    assert WorldPack.from_dir(tmp_path / "ai", game_id="base_gothic").people == WorldPack.default().people
    assert WorldPack.from_dir(tmp_path / "ai", game_id="another").people == {}
    (tmp_path / "ai" / "people.json").write_text('{"people": {}}')
    assert WorldPack.from_dir(tmp_path / "ai", game_id="base_gothic").people == {}


def test_an_overlay_adds_changes_and_drops_people(tmp_path):
    (tmp_path / "people.json").write_text(json.dumps(
        {"people": {"RANGER": ["M:RANGER_WOODS", "M:RANGER_TOWN"], "DIEGO": None, "BAD": "M:ONE"}}
    ))
    people = WorldPack.default().with_overlays([tmp_path]).people
    ids = Identities(people)
    assert ids.names("M:RANGER_TOWN") == ("M:RANGER_WOODS", "M:RANGER_TOWN")
    assert ids.names(CITY) == (CITY,) and "BAD" not in people
    (tmp_path / "own").mkdir()
    (tmp_path / "own" / "people.json").write_text(json.dumps({"people": {"X": ["M:A", "M:B"]}}))
    assert WorldPack.from_dir(tmp_path / "own", game_id="own").people == {"X": ["M:A", "M:B"]}


async def test_an_acquaintance_goes_on_in_another_region_and_after_a_reconnect():
    store = _store()
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        llm = FakeBackend("Запомню.", delay=0)
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        dialogue.open(VALLEY, "Диего")
        await dialogue.say_as_player(VALLEY, "Меня зовут Тестер")
        city = dialogue.open(CITY, "Диего")
        assert [m.content for m in city.history] == ["Меня зовут Тестер", "Запомню."]
        await dialogue.say_as_player(CITY, "Вот и город")
        # back in the valley he knows of the city, each thing once
        valley = dialogue.open(VALLEY, "Диего")
        said = ["Меня зовут Тестер", "Запомню.", "[You meet the hero again]", "Вот и город", "Запомню."]
        assert [m.content for m in valley.history] == said
    async with connected(FakeGame(branch="A")) as link:
        again = DialogueManager(link, FakeBackend(delay=0), PersonaProvider(None), memory=store)
        assert [m.content for m in again.open(ISLAND, "Диего").history] == said


async def test_a_load_before_the_acquaintance_forgets_it_under_every_name():
    store = _store()
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        llm = FakeBackend("Запомню.", delay=0)
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        dialogue.open(VALLEY, "Диего")
        await dialogue.say_as_player(VALLEY, "Меня зовут Тестер")
        await dialogue.say_as_player(dialogue.open(CITY, "Диего").npc, "Вот и город")
        await fake.send(type="session", branch="B", parent="A", parent_seq=2, reason="load")
        await _until(lambda: dialogue.branch == "B")
        assert [m.content for m in dialogue.open(CITY, "Диего").history] == ["Меня зовут Тестер", "Запомню."]
        await fake.send(type="session", branch="C", parent="A", parent_seq=0, reason="load")
        await _until(lambda: dialogue.branch == "C")
        assert dialogue.open(CITY, "Диего").history == []
        assert dialogue.open(VALLEY, "Диего").history == []


def test_what_he_wants_and_his_chests_stay_with_the_world():
    store = _store()
    store.ensure_branch("A")
    store.set_intent("A", VALLEY, '{"goal": "follow"}')
    store.add_chest("A", VALLEY, "{}")
    assert store.load("A", VALLEY).intent and store.chests("A", VALLEY) == ["{}"]
    assert store.load("A", CITY).intent is None and store.chests("A", CITY) == []


async def test_an_intent_is_not_carried_over_with_an_open_conversation():
    store = _store()
    async with connected(FakeGame(branch="A")) as link:
        dialogue = DialogueManager(link, FakeBackend(delay=0), PersonaProvider(None), memory=store)
        store.set_intent("A", VALLEY, '{"goal": "follow_player", "agenda": "x"}')
        assert dialogue.open(VALLEY, "Диего").intent.agenda == "x"
        assert dialogue.open(CITY, "Диего").intent.agenda != "x"


async def test_talks_in_two_regions_are_folded_into_one_summary(monkeypatch):
    monkeypatch.setattr(dialogue_mod, "MAX_HISTORY", 6)
    monkeypatch.setattr(dialogue_mod, "KEEP_RECENT", 2)
    store = _store()
    llm = FakeBackend("Сводка.", delay=0)
    async with connected(FakeGame(branch="A")) as link:
        dialogue = DialogueManager(link, llm, PersonaProvider(None), memory=store)
        valley, city = dialogue.open(VALLEY, "Диего"), dialogue.open(CITY, "Диего")
        for i in range(2):
            await dialogue.say_as_player(VALLEY, f"долина {i}")
        for i in range(2):
            await dialogue.say_as_player(CITY, f"город {i}")
        await _until(lambda: valley.memory.summary == city.memory.summary == "Сводка.")
        left = _contents(city.memory)
    loaded = store.load("A", ISLAND)
    assert loaded.summary == "Сводка." and _contents(loaded) == left
    assert left and not any("долина" in line for line in left)  # both regions are in the summary


def test_summaries_made_before_the_names_were_joined_stand_side_by_side():
    old = MemoryStore(":memory:")
    old.ensure_branch("A")
    a = old.append("A", VALLEY, "user", "в долине")
    old.append("A", CITY, "user", "в городе до сводки")
    old.append("A", VALLEY, "user", "в долине потом")
    old.add_summary("A", VALLEY, "Долина.", a)
    b = old.append("A", CITY, "user", "в городе")
    old.add_summary("A", CITY, "Город.", b)
    old.append("A", CITY, "user", "в городе потом")
    old.identities = Identities(PEOPLE)
    mem = old.load("A", CITY)
    assert mem.summary == "Долина.\n\nГород."
    assert _contents(mem) == ["в долине потом", "в городе потом"]
    # the same after a load: the other name's talks lie in the parent branch, below the newer summary
    old.ensure_branch("B", "A", old.head("A"))
    c = old.append("B", CITY, "user", "после загрузки")
    old.identities = Identities()
    old.add_summary("B", CITY, "Город и загрузка.", c)
    old.identities = Identities(PEOPLE)
    assert _contents(old.load("B", CITY)) == ["в долине потом"]
    last = mem.entries[-1].seq
    old.add_summary("A", CITY, "Всё.", last)
    old.append("A", VALLEY, "user", "новое")
    joined = old.load("A", VALLEY)
    assert joined.summary == "Всё." and _contents(joined) == ["новое"]
    assert old._db.execute("SELECT role FROM events WHERE content='Всё.'").fetchone() == (PERSON,)


class _Embeddings:
    model, dim = "test", 2

    def check_backoff(self):
        pass

    async def embed(self, texts, kind):
        return np.array([[1.0, 0.0] if "дракон" in t else [0.0, 1.0] for t in texts], dtype=np.float32)


async def test_recall_finds_what_was_said_elsewhere():
    store = MemoryStore(":memory:", embeddings=_Embeddings(), identities=Identities(PEOPLE))
    store.ensure_branch("A")
    store.append("A", VALLEY, "user", "Я видел дракона")
    last = store.append("A", CITY, "user", "Где купить хлеба")
    assert [r.content for r in store.search("A", ISLAND, "дракон", last, limit=1)] == ["Я видел дракона"]
    found = await store.semantic_search("A", ISLAND, "дракон", last, limit=1)
    assert [r.content for r in found] == ["Я видел дракона"]
    # a line said under one name is not hidden by what was read under another
    last = store.append("A", CITY, "user", "Ещё о драконе")
    found = await store.semantic_search("A", ISLAND, "дракон", last, limit=2)
    assert [r.content for r in found] == ["Я видел дракона", "Ещё о драконе"]
    assert store.search("A", HILDA, "дракон", last) == []


def test_sightings_follow_the_person():
    store = _store({"LOBART": [view(AT_8).npc, "LOBART_ELSEWHERE"]})
    seen = sightings(store)
    push(seen, view(AT_8))
    mind = seen.mind(view(AT_8).npc)
    assert mind.sightings and seen.mind("LOBART_ELSEWHERE") is mind
    seen._forget()
    assert [s.who for s in seen.mind("LOBART_ELSEWHERE").sightings] == [s.who for s in mind.sightings]
    assert seen.mind("SOMEBODY").sightings == []


def _crime(npc: str) -> list[dict]:
    return [
        {"fact": "npc_crime", "id": "C1", "kind": "theft", "culprit": HILDA, "culprit_name": "Хильда",
         "victim": "VINO", "victim_name": "Вино"},
        {"fact": "npc_crime_seen", "npc": npc, "name": "Стражник", "crime": "C1"},
    ]


def _heard(to: str, frm: str) -> dict:
    return {
        "fact": "rumor", "kind": "npc_theft", "subject": HILDA, "subject_name": "Хильда",
        "quest": "npc_crime_seen:C1", "about": "VINO", "about_name": "Вино", "title": "украла",
        "from": frm, "from_name": "Стражник", "to": to, "day": 1, "hops": 1,
    }


def test_one_guard_saw_it_and_his_namesake_knows_it_only_by_rumour():
    facts = _crime(EAST)
    assert _desk(facts).of(WEST) == [] and _desk(facts).context(WEST) is None
    desk = _desk([*facts, _heard(WEST, EAST)])
    [saw], [heard] = desk.of(EAST), desk.of(WEST)
    assert saw.direct and saw.source == EAST
    assert not heard.direct and heard.source == EAST
    assert "ты видел это сам" in desk.context(EAST) and "со слов: Стражник" in desk.context(WEST)


def test_what_the_person_learned_elsewhere_is_his_knowledge():
    desk = _desk([*_crime(VALLEY), _heard(CITY, HILDA)], PEOPLE)
    [entry] = desk.of(ISLAND)
    assert entry.direct  # he saw it himself: the later rumour in the city does not make it hearsay
    assert _desk(_crime(VALLEY)).of(CITY) == []
    [told] = _desk([*_crime(HILDA), {**_heard(CITY, HILDA), "subject": "VINO"}], PEOPLE).of(VALLEY)
    assert not told.direct and told.source == HILDA
    # nobody is told about himself, and the dead under any name are left out of nothing else
    culprit = [{**f, "culprit": VALLEY} if f["fact"] == "npc_crime" else f for f in _crime(CITY)]
    assert _desk(culprit, PEOPLE).of(CITY) == []
    known = [{**f, "culprit": VALLEY} if f["fact"] == "npc_crime" else f for f in _crime(HILDA)]
    assert _desk(known, PEOPLE).warning(HILDA, CITY)


async def test_namesakes_keep_their_own_memories_and_are_told_apart():
    store = _store()
    fake = FakeGame(branch="A")
    near = {"id": EAST, "name": "Стражник", "distance": 200.0, "in_view": True}
    far = {"id": WEST, "name": "Стражник", "distance": 300.0, "in_view": True}
    async with connected(fake) as link:
        dialogue = DialogueManager(link, FakeBackend("Ясно.", delay=0), PersonaProvider(None), memory=store)
        TalkDesk(link, dialogue, end_silence_s=0)
        await fake.roster(near, far)
        await fake.send(type="player_text", text="Я видел вора", focus=WEST)
        await _until(lambda: WEST in dialogue.conversations)
        await _until(lambda: len(dialogue.conversations[WEST].history) >= 2)
    told, stood_by = store.load("A", WEST).entries, store.load("A", EAST).entries
    assert [e.role for e in told if e.content == "Я видел вора"] == ["user"]
    # the namesake beside them was not spoken to: he only has a note that he overheard it
    assert [e.role for e in stood_by] == ["developer"] and "Ты слышал" in stood_by[0].content


def test_the_guard_in_focus_is_the_one_spoken_to():
    people = roster(person(EAST, "Стражник", 2), person(WEST, "Стражник", 3))
    assert addressee("Что ты видел?", WEST, people, None).id == WEST
    assert addressee("Что ты видел?", EAST, people, WEST).id == EAST
    assert addressee("Что ты видел?", None, people, WEST).id == WEST


def _shared_mod(tmp_path):
    (tmp_path / "data").mkdir()
    (tmp_path / "ai").mkdir()
    files = ["data/items.json", "data/people/guards.json"]
    (tmp_path / "mod.json").write_text(json.dumps({"id": "watch", "data": files}))
    (tmp_path / "data" / "people").mkdir()
    (tmp_path / "data" / "people" / "guards.json").write_text(json.dumps({"npcs": [
        {"id": "watch:guard_east", "ai_persona": "WATCHMAN"},
        {"id": "watch:guard_west", "ai_persona": "Watchman"},
        {"id": "watch:captain", "ai_persona": "CAPTAIN"},
        {"id": "watch:cook"},
        {"id": "watch:retired", "ai_persona": "CAPTAIN", "disabled": True},
    ]}))
    card = dict(name="Стражник", ru="Ты — стражник.", en="A guard.", greed=1, honesty=5, courage=4, talk=2,
                pushy=2, strangers=2)
    (tmp_path / "ai" / "characters.json").write_text(json.dumps({"version": 1, "cards": {
        "WATCHMAN": {"npc": "WATCHMAN", **card}, "CAPTAIN": {"npc": "CAPTAIN", **card},
        "WATCH:GUARD_WEST": {"npc": "WATCH:GUARD_WEST", **card, "en": "His own card."},
    }}))
    (tmp_path / "ai" / "voices.json").write_text(json.dumps({"npc_profiles": {"WATCHMAN": "A hoarse guard"}}))
    (tmp_path / "ai" / "communities.json").write_text(json.dumps(
        {"communities": {"town": {"members": ["CAPTAIN"], "lawkeepers": ["WATCHMAN"]}}}
    ))
    return tmp_path


def test_residents_of_one_persona_share_the_card_but_not_the_memory(tmp_path):
    root = _shared_mod(tmp_path)
    for pack in (WorldPack.from_dir(root / "ai", game_id="watch"), WorldPack.default().with_overlays([root])):
        assert pack.cards[EAST].en == "A guard." and pack.cards[EAST].npc == EAST
        assert pack.cards[WEST].en == "His own card."
        assert pack.voices[EAST] == pack.voices[WEST] == "A hoarse guard"
        assert pack.law.match_community(0, npc=EAST) == pack.law.match_community(0, npc="CAPTAIN") == "town"
        assert "WATCH:CAPTAIN" not in pack.cards  # a persona of one keeps its name
        ids = Identities(pack.people)
        assert ids.names(EAST) == (EAST,)  # never one person by a common persona
        store = MemoryStore(":memory:", identities=ids)
        store.ensure_branch("A")
        store.append("A", "WATCHMAN", "user", "кому это сказано, уже не узнать")
        assert store.load("A", EAST).entries == store.load("A", WEST).entries == []


def test_an_overlay_changes_the_persona_for_all_its_residents(tmp_path):
    (tmp_path / "game").mkdir()
    game = _shared_mod(tmp_path / "game")
    pack = WorldPack.from_dir(game / "ai", game_id="watch")
    for number, (voice, community) in enumerate((("Bass", "port"), ("Tenor", "camp"))):
        mod = tmp_path / f"mod{number}" / "ai"
        mod.mkdir(parents=True)
        (mod / "voices.json").write_text(json.dumps({"npc_profiles": {"WATCHMAN": voice}}))
        gone = {"_op": "remove"}
        (mod / "communities.json").write_text(json.dumps(
            {"communities": {"town": gone, "port": gone, community: {"lawkeepers": ["WATCHMAN"]}}}
        ))
        pack = pack.with_overlays([mod])  # one after another, as a session adds them to a pack of its own
        assert pack.voices[EAST] == pack.voices[WEST] == voice
        assert pack.law.match_community(0, npc=EAST) == community
    assert pack.cards[EAST].en == "A guard." and pack.cards[WEST].en == "His own card."
    # another mod gives one of the two a persona of his own: the other has his to himself again
    (tmp_path / "mod0" / "mod.json").write_text(json.dumps({"id": "more", "data": ["npcs.json"]}))
    spy = {"id": "watch:guard_west", "ai_persona": "SPY"}
    (tmp_path / "mod0" / "npcs.json").write_text(json.dumps({"npcs": [spy]}))
    alone = WorldPack.from_dir(game / "ai", game_id="watch", overlays=[tmp_path / "mod0" / "ai"])
    assert EAST not in alone.cards and "WATCHMAN" in alone.cards


@pytest.mark.parametrize("semantic", [False, True])
async def test_recall_reaches_a_summarized_talk_newer_than_one_still_in_mind(semantic, monkeypatch):
    monkeypatch.setattr(dialogue_mod, "KEEP_RECENT", 1)
    old = MemoryStore(":memory:", embeddings=_Embeddings() if semantic else None)
    old.ensure_branch("A")
    old.append("A", VALLEY, "user", "привет, дракон")
    old.add_summary("A", CITY, "Город.", old.append("A", CITY, "user", "дракон живёт в горах"))
    old.identities = Identities(PEOPLE)
    async with connected(FakeGame(branch="A")) as link:
        dialogue = DialogueManager(link, FakeBackend("Ясно.", delay=0), PersonaProvider(None), memory=old)
        conv = dialogue.open(CITY, "Диего")
        assert _contents(conv.memory)[0] == "привет, дракон"
        found = await dialogue._recall(conv, "дракон")
        dialogue._remember(conv, "user", "ещё вопрос")
        await dialogue._compact(conv)  # folds the older talk only: the newer one stays within reach
        assert conv.memory.summary == "Ясно." and "привет, дракон" not in _contents(conv.memory)
        later = await dialogue._recall(conv, "дракон")
    assert "дракон живёт в горах" in found and "привет" not in found
    assert "дракон живёт в горах" in later and "привет, дракон" in later
    # what the city's own summary holds does not come back as a fresh message, here or after a load
    old.ensure_branch("B", "A", old.head("A"))
    for branch in "AB":
        loaded = old.load(branch, VALLEY)
        assert (loaded.summary, loaded.summary_seq, _contents(loaded)) == (
            "Ясно.", conv.memory.summary_seq, _contents(conv.memory))
    # a load from before the city was summarized knows nothing of that summary
    old.ensure_branch("C", "A", 2)
    assert _contents(old.load("C", VALLEY)) == ["привет, дракон", "дракон живёт в горах"]


def test_fame_seen_or_heard_elsewhere_is_known():
    feat = {"feat": "F1", "title": "Гроза волков", "text": "перебил стаю"}
    fame = {**feat, "fact": "feat_fame", "witnesses": [VALLEY]}
    heard = {
        **feat, "fact": "rumor", "kind": "fame",
        "from": HILDA, "from_name": "Хильда", "to": VALLEY,
    }
    assert "ты видел это сам" in _desk([fame], PEOPLE).context(CITY)
    assert "со слов: Хильда" in _desk([heard], PEOPLE).context(CITY)
    assert _desk([fame, heard]).context(CITY) is None


async def test_one_summary_at_a_time_for_the_person(monkeypatch):
    monkeypatch.setattr(dialogue_mod, "MAX_HISTORY", 2)
    monkeypatch.setattr(dialogue_mod, "KEEP_RECENT", 1)
    store = _store()
    async with connected(FakeGame(branch="A")) as link:
        dialogue = DialogueManager(link, FakeBackend("Ясно.", delay=0), PersonaProvider(None), memory=store)
        valley, city = dialogue.open(VALLEY, "Диего"), dialogue.open(CITY, "Диего")
        started, finish = [], asyncio.Event()

        async def compact(conv):
            started.append(conv.npc)
            await finish.wait()

        monkeypatch.setattr(dialogue, "_compact", compact)
        for text in ("раз", "два", "три"):
            dialogue._remember(valley, "user", text)
        dialogue._maybe_compact(valley)
        dialogue._maybe_compact(city)
        await asyncio.sleep(0)
        assert started == [VALLEY]
        finish.set()


def test_only_the_switch_leaves_people_apart():
    pack = SimpleNamespace(people=PEOPLE)
    assert known_people(SimpleNamespace(no_identity=False), pack).names(CITY) == (VALLEY, CITY, ISLAND)
    assert known_people(SimpleNamespace(no_identity=True), pack).names(CITY) == (CITY,)


def test_the_switch_leaves_a_memory_per_name():
    store = _store({})
    store.ensure_branch("A")
    store.append("A", VALLEY, "user", "привет")
    assert store.load("A", CITY).entries == []

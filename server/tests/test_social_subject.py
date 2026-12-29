from collections import defaultdict
from dataclasses import replace
from types import SimpleNamespace

from gothic_ai.chronicle import Chronicle
from gothic_ai.identity import Identities
from gothic_ai.memory import MemoryStore
from gothic_ai.people_knowledge import SOURCES, PeopleKnowledge, participant_deed
from gothic_ai.protocol import ModFactEntry, Session
from gothic_ai.social import DAY, Rumor, Rumors, Social
from tests.fake_game import FakeGame, connected
from tests.test_chronicle import Link
from tests.test_cover import SAID, VOUCH, CoverWorld
from tests.test_people_knowledge import HILDA, LOBART, VINO, _exposed

ANDRE, VATRAS = "MIL_311_ANDRE", "VLK_439_VATRAS"


def _rumors(facts):
    names = {LOBART: "Лобарт", HILDA: "Хильда", VINO: "Вино", ANDRE: "Андре", VATRAS: "Ватрас"}
    social = Social([{"npc": npc, "name": name} for npc, name in names.items()])
    for a, b in [(LOBART, HILDA), (LOBART, VINO), (VINO, ANDRE), (ANDRE, VATRAS)]:
        social.tie(a, b).meets = [(0, DAY)]
    r = Rumors.__new__(Rumors)
    r.social, r.dead, r.rumors, r.tells = social, set(), {}, defaultdict(int)
    r.chronicle = SimpleNamespace(
        record=facts.append, facts=lambda kind=None: [f for f in facts if kind is None or f["fact"] == kind],
        memory=SimpleNamespace(identities=Identities()),
    )
    r.remembered = []
    r.dialogue = SimpleNamespace(remember=lambda *args: r.remembered.append(args))
    r.gate = lambda *args: True
    r.clock = DAY + 600
    r._load()
    return r


def test_exposure_seeds_cover_and_spreads_two_hops_subject_cannot_retell():
    facts = _exposed()
    desk = _rumors(facts)
    [r] = desk.rumors.values()
    assert r.kind == "cover" and r.subject == HILDA and r.subject_name == "Хильда"
    assert r.known == {LOBART: 0} and r.hops == 2
    assert r.told("Лобарт") == (
        "Слух (со слов: Лобарт): Хильда покрывал(а) героя и лгал(а) человеку по имени Лобарт"
    )
    assert desk.spread(DAY + 600, DAY + 601) == 3
    assert r.known == {LOBART: 0, HILDA: 1, VINO: 1, ANDRE: 2}
    assert VATRAS not in r.known
    assert not r.tells(HILDA, 1)
    assert not desk.can_tell(r, HILDA, VATRAS)
    assert desk.tell(r, HILDA, VATRAS) == "no"
    rumors = [f for f in facts if f["fact"] == "rumor"]
    assert {f["subject"] for f in rumors} == {HILDA}
    assert {f["subject_name"] for f in rumors} == {"Хильда"}
    assert all(f["from"] != HILDA for f in rumors)
    assert all("Хильда" in args[-1] for args in desk.remembered)


def test_keys_separate_hero_and_npc_and_old_rumor_defaults_to_hero():
    hero = Rumor("Q1", "caught", LOBART, "Лобарт", "не брал")
    npc = Rumor("Q1", "caught", LOBART, "Лобарт", "не брал", subject=HILDA, subject_name="Хильда")
    assert hero.key == f"caught:{LOBART}:Q1" and hero.key != npc.key
    desk = _rumors([])
    desk.rumors = {hero.key: hero, npc.key: npc}
    old = {"fact": "rumor", "quest": "Q1", "kind": "caught", "about": LOBART, "to": VINO, "hops": 1}
    desk._on_fact(old)
    assert hero.known == {VINO: 1} and npc.known == {}
    desk._on_fact({**old, "subject": HILDA, "to": ANDRE})
    assert hero.known == {VINO: 1} and npc.known == {ANDRE: 1}
    assert "Хильда обманул" in npc.description()


def test_load_reconstructs_cover_knowledge_and_counts_without_duplicate_facts():
    facts = _exposed()
    desk = _rumors(facts)
    desk.spread(DAY + 600, DAY + 601)
    [r] = desk.rumors.values()
    before = (dict(r.known), dict(r.since), dict(desk.tells), len(facts))
    knowledge = PeopleKnowledge(desk.chronicle).of(VINO)
    for _ in range(2):
        desk._load()
        [r] = desk.rumors.values()
        assert (r.known, r.since, dict(desk.tells), len(facts)) == before
        assert PeopleKnowledge(desk.chronicle).of(VINO) == knowledge
        assert desk.spread(DAY + 601, DAY + 602) == 0
    facts.clear()
    desk._load()
    assert not desk.rumors and PeopleKnowledge(desk.chronicle).of(VINO) == []


def test_source_registry_also_drives_rumor_seed_and_words(monkeypatch):
    monkeypatch.setitem(
        SOURCES, "another_discovery",
        replace(SOURCES["exposed"], kind="another_kind", text="{subject_name}: новое знание"),
    )
    facts = _exposed()
    facts[-1]["fact"] = "another_discovery"
    [rumor] = _rumors(facts).rumors.values()
    assert rumor.kind == "another_kind" and rumor.subject == HILDA
    assert rumor.told("Лобарт") == "Слух (со слов: Лобарт): Хильда: новое знание"


def test_unpaid_seeds_one_rumor_from_all_hearers_and_restores_without_duplicates():
    facts = [{
        "fact": "npc_broken", "npc": HILDA, "npc_name": "Хильда", "deal": "D1",
        "how": "unpaid", "witnesses": [LOBART, VINO, HILDA], "day": 1,
    }]
    desk = _rumors(facts)
    [rumor] = desk.rumors.values()
    assert (rumor.kind, rumor.subject, rumor.subject_name) == ("npc_broken", HILDA, "Хильда")
    assert rumor.known == {LOBART: 0, VINO: 0}
    assert "Хильда не отдал(а) герою обещанное" in rumor.description()
    assert desk.tell(rumor, VINO, ANDRE) == "told"
    [learned] = PeopleKnowledge(desk.chronicle).of(ANDRE)
    assert learned.subject == HILDA and learned.source == VINO and not learned.direct
    before = (dict(rumor.known), dict(rumor.since), len(facts))
    for _ in range(2):
        desk._load()
        [rumor] = desk.rumors.values()
        assert (rumor.known, rumor.since, len(facts)) == before
        assert PeopleKnowledge(desk.chronicle).of(ANDRE) == [learned]


def test_no_show_and_unheard_refusal_start_neither_people_knowledge_nor_rumor():
    facts = [
        {"fact": "npc_broken", "npc": HILDA, "deal": "D1", "how": "no_show"},
        {"fact": "npc_broken", "npc": HILDA, "deal": "D2", "how": "unpaid", "witnesses": []},
    ]
    desk = _rumors(facts)
    assert desk.rumors == {}
    assert PeopleKnowledge(desk.chronicle).of(LOBART) == []


def test_npc_unpaid_source_does_not_change_hero_broken_promise_words():
    rumor = Rumor("D1", "broken", LOBART, "Лобарт", "10 золотых")
    assert "герой задолжал" in rumor.description()
    rumor = Rumor("meet-1", "broken", LOBART, "Лобарт", "у башни")
    assert "герой обещал" in rumor.description() and "не пришёл" in rumor.description()


async def test_no_cover_has_neither_exposure_nor_cover_rumor():
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        world = CoverWorld(link, fake, cover=False)
        rumors = Rumors(link, world.dialogue, world.chronicle, crimes=world.crimes)
        world.saw()
        world.covered(day=1, vouch=VOUCH)
        await world.testify()
        world.chronicle.record({
            "fact": "caught", "quest": "proof", "npc": LOBART, "title": SAID,
            "said": True, "day": 1,
        })
        assert world.chronicle.facts("exposed") == []
        assert all(r.kind != "cover" for r in rumors.rumors.values())
        assert PeopleKnowledge(world.chronicle).context(LOBART) is None


async def test_participant_deeds_require_a_source_and_follow_the_save_branch():
    store = MemoryStore(":memory:")
    journal = Chronicle(Link(), store)
    people = PeopleKnowledge(journal)
    merchant = {"target": LOBART, "target_name": "Лобарт", "day": 1}
    journal.record(participant_deed("delivery", 11, "Иво", "помог торговцу",
                                    witnesses={LOBART: "Лобарт"}, **merchant))
    saved = store.head("A")
    journal.record(participant_deed("ring", 22, "Ян", "украл кольцо", witnesses={}, **merchant))
    journal.record(participant_deed("cup", 22, "Ян", "украл кубок", witnesses={VINO: "Вино"}, **merchant))
    assert [f["actor"] for f in journal.facts("participant_deed")] == [
        "PARTICIPANT:11", "PARTICIPANT:22", "PARTICIPANT:22",
    ]
    help_line = people.context(LOBART, participant=11)
    assert help_line and "помог торговцу" in help_line and "ты видел это сам" in help_line
    assert people.context(LOBART, participant=22) is None
    desk = _rumors(journal.facts())
    desk.chronicle = journal
    [theft] = [r for r in desk.rumors.values() if r.subject == "PARTICIPANT:22"]
    assert theft.known == {VINO: 0}
    assert desk.tell(theft, HILDA, LOBART) == "no"
    assert desk.tell(theft, VINO, LOBART) == "told"
    journal._on_message(Session(type="session", branch="A", reason="connect"))
    heard = people.context(LOBART, participant=22)
    assert heard and "украл кубок" in heard and "со слов: Вино" in heard
    assert "кольцо" not in heard and "Иво" not in heard
    assert people.context(LOBART, participant=11) == help_line
    journal._on_message(Session(type="session", branch="B", parent="A", parent_seq=saved, reason="load"))
    assert people.context(LOBART, participant=11) == help_line
    assert people.context(LOBART, participant=22) is None
    assert people.context(VINO, participant=22) is None
    assert len(journal.facts("participant_deed")) == 1


def test_participant_snapshot_respects_identity_and_requires_a_real_reporter():
    merchant = "3"
    shared = ModFactEntry(fact_id="market", text="Market open")
    theft = ModFactEntry(
        fact_id="cup", scope="npc", subject="PARTICIPANT:22", text="took a cup",
        tags=["actor:Jan", "target:3", "attitude:negative", "witness:4:GUARD", "report:5:3"],
    )
    project = PeopleKnowledge.participant_context
    assert project(merchant, 22, (shared, theft)) == "Disposition: neutral\nShared fact: Market open"
    assert "ты видел это сам" in project("4", 22, (theft,))
    reported = theft.model_copy(update={"tags": [*theft.tags, "report:4:3"]})
    heard = project(merchant, 22, (reported,))
    assert "Disposition: negative" in heard and "took a cup" in heard and "со слов: GUARD" in heard
    assert project("5", 22, (reported,)) == "Disposition: neutral"
    assert project(merchant, 11, (reported,)) == "Disposition: neutral"
    assert project(merchant, 22, ()) == "Disposition: neutral"

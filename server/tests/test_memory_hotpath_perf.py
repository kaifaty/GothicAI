"""Hot-path SQLite caching, multi-writer WAL, CoW, identity and caller parity tests for #3135."""

from __future__ import annotations

import json
import time
from types import SimpleNamespace
from typing import Any

import numpy as np

from gothic_ai.executor import Intent
from gothic_ai.identity import Identities
from gothic_ai.memory import PATCHES, SEARCH_NOTES, MemoryStore, NpcMemory
from gothic_ai.session import _knows_hero
from gothic_ai.subsystems.world import WorldSubsystem, _intent_agenda

VALLEY, CITY, ISLAND = "PC_THIEFOW", "PC_THIEF_NW", "PC_THIEF_DI"
PEOPLE = {"DIEGO": [VALLEY, CITY, ISLAND]}


def _plan_text(store: MemoryStore, sql: str, params: tuple[Any, ...]) -> str:
    rows = store._db.execute(f"EXPLAIN QUERY PLAN {sql}", params).fetchall()
    return " | ".join(str(row[-1]) for row in rows)


def test_events_by_npc_kind_index_and_zero_sql_on_warm_memory_hits():
    store = MemoryStore(":memory:")
    try:
        store.ensure_branch("A")
        # Seed 2,000+ seen noise rows so any scan without kind-index would do substantial work.
        with store._tx():
            now = time.time()
            store._db.executemany(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES (?,?,?,?,?,?,?,?,?)",
                [("A", i + 1, "NOISY", "seen", None, "{}", None, None, now) for i in range(2000)],
            )
        store._sync_db_state()
        msg_seq = store.append("A", "NOISY", "user", "Привет!")
        intent_json = Intent(goal="keep_routine", agenda="проверить ферму").to_json()
        store.set_intent("A", "NOISY", intent_json)
        fact_seq = store.add_fact("A", json.dumps({"fact": "died", "npc": "WOLF"}))
        assert msg_seq == 2001 and fact_seq == 2003

        # Verify EXPLAIN QUERY PLAN uses events_by_npc_kind (including covering index for has_history).
        plan_hist = _plan_text(
            store,
            "SELECT kind FROM events WHERE branch=? AND npc IN (?) AND kind IN ('message', 'summary') "
            "AND seq>? AND seq<=? LIMIT 1",
            ("A", "NOISY", 0, 10_000),
        )
        assert "events_by_npc_kind" in plan_hist
        assert "COVERING INDEX" in plan_hist
        plan_intent = _plan_text(
            store,
            "SELECT content FROM events WHERE branch=? AND npc=? AND kind='intent' "
            "AND seq>? AND seq<=? ORDER BY seq DESC LIMIT 1",
            ("A", "NOISY", 0, 10_000),
        )
        assert "events_by_npc_kind" in plan_intent
        plan_facts = _plan_text(
            store,
            "SELECT seq, content FROM events WHERE branch=? AND npc=? AND kind='fact' "
            "AND seq>? AND seq<=? ORDER BY seq",
            ("A", PATCHES, 0, 10_000),
        )
        assert "events_by_npc_kind" in plan_facts

        # Warm all caches.
        assert store.has_history("A", "NOISY") is True
        assert store.has_history("A", "STRANGER") is False
        assert store.intent("A", "NOISY") == intent_json
        assert store.intent("A", "STRANGER") is None
        assert store.head("A") == fact_seq
        assert len(store.facts_since("A", 0)) == 1
        assert store.facts_since("A", fact_seq) == []

        # Background vector storage must NOT spuriously wipe event caches.
        store._store_vectors([("h1", np.ones(4, dtype=np.float32))], "test-model")

        # Warm :memory: cache hits execute ZERO SQL statements.
        queries: list[str] = []
        store._db.set_trace_callback(queries.append)
        try:
            for _ in range(5):
                assert store.has_history("A", "NOISY") is True
                assert store.has_history("A", "STRANGER") is False
                assert store.intent("A", "NOISY") == intent_json
                assert store.intent("A", "STRANGER") is None
                assert store.head("A") == fact_seq
                assert store.facts_since("A", fact_seq) == []
            assert queries == []
        finally:
            store._db.set_trace_callback(None)
    finally:
        store.close()


def test_file_db_multi_writer_wal_coherence_and_zero_events_scans(tmp_path):
    path = tmp_path / "wal_memory.sqlite3"
    reader = MemoryStore(path)
    writer = MemoryStore(path)
    try:
        reader.ensure_branch("A")
        first_fact = reader.add_fact("A", json.dumps({"fact": "chapter", "value": 1}))
        assert reader.has_history("A", "X") is False
        assert reader.intent("A", "X") is None
        assert reader.head("A") == first_fact
        assert len(reader.facts_since("A", 0)) == 1
        assert reader.facts_since("A", first_fact) == []

        # Reader's own non-fact writes keep _no_facts_after armed on file-backed DBs.
        reader_msg = reader.append("A", "OWN_NPC", "user", "Своё сообщение")
        assert reader.has_history("A", "OWN_NPC") is True

        # Warm file-backed hits execute ONLY PRAGMA data_version (0 events/branches table queries).
        queries: list[str] = []
        reader._db.set_trace_callback(queries.append)
        try:
            assert reader.has_history("A", "X") is False
            assert reader.has_history("A", "OWN_NPC") is True
            assert reader.intent("A", "X") is None
            assert reader.head("A") == reader_msg
            assert reader.facts_since("A", first_fact) == []
            assert queries
            assert all(q.strip().upper() == "PRAGMA DATA_VERSION" for q in queries)
        finally:
            reader._db.set_trace_callback(None)

        # Second WAL writer appends message, sets intent, adds fact -> reader sees all immediately.
        s_msg = writer.append("A", "X", "user", "От второго процесса")
        assert s_msg == reader_msg + 1
        assert reader.has_history("A", "X") is True
        assert reader.head("A") == s_msg

        new_intent = Intent(goal="follow_hero", agenda="проводить героя").to_json()
        s_int = writer.set_intent("A", "X", new_intent)
        assert reader.intent("A", "X") == new_intent
        assert reader.head("A") == s_int

        s_fact = writer.add_fact("A", json.dumps({"fact": "died", "npc": "GOBBO"}))
        got = reader.facts_since("A", first_fact)
        assert len(got) == 1 and got[0][0] == s_fact
        assert reader.facts_since("A", s_fact) == []

        # Writer advances head; reader's next append allocates writer_seq + 1 without PK collision.
        s_w = writer.append("A", "Y", "assistant", "Запись 2")
        s_r = reader.append("A", "Z", "assistant", "Запись 3")
        assert s_r == s_w + 1
        assert reader.head("A") == s_r

        # Repeated ensure_branch across two connections never raises IntegrityError.
        assert writer.ensure_branch("B", "A", s_fact) == s_fact
        assert reader.ensure_branch("B", "A", s_fact) == s_fact
        assert reader.head("B") == s_fact
    finally:
        writer.close()
        reader.close()


def test_raw_sql_mutations_invalidate_all_caches():
    store = MemoryStore(":memory:")
    try:
        store.ensure_branch("A")
        s1 = store.append("A", "X", "user", "Привет")
        assert store.has_history("A", "X") is True
        assert store.intent("A", "X") is None
        assert store.head("A") == s1
        assert store.facts_since("A", 0) == []

        # Direct raw SQL INSERT invalidates _intents, _branch_heads, _no_facts_after.
        raw_intent = Intent(goal="keep_routine", agenda="raw").to_json()
        store._db.execute(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            ("A", s1 + 1, "X", "intent", None, raw_intent, None, None, time.time()),
        )
        store._db.execute(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            ("A", s1 + 2, PATCHES, "fact", None, '{"fact":"raw"}', None, None, time.time()),
        )
        assert store.intent("A", "X") == raw_intent
        assert store.head("A") == s1 + 2
        assert store.facts_since("A", 0) == [(s1 + 2, '{"fact":"raw"}')]

        # Direct raw SQL DELETE invalidates _has_history and _branch_heads.
        store._db.execute("DELETE FROM events WHERE branch='A' AND npc='X' AND kind='message'")
        assert store.has_history("A", "X") is False
    finally:
        store.close()


def test_cow_branch_fork_prebranch_negative_cache_and_orphan_events():
    store = MemoryStore(":memory:")
    try:
        store.ensure_branch("A")
        s1 = store.append("A", "X", "user", "До ветвления")
        int_a = Intent(goal="keep_routine", agenda="до ветвления").to_json()
        s2 = store.set_intent("A", "X", int_a)
        s3 = store.add_fact("A", '{"fact":"before"}')
        cut = s3

        # Query branch "B" BEFORE ensure_branch("B", "A", cut) to populate negative cache entries.
        assert store.has_history("B", "X") is False
        assert store.intent("B", "X") is None
        assert store.head("B") == 0
        assert store.facts_since("B", 0) == []

        # Create CoW fork "B" at cut -> negative cache entries must be evicted immediately.
        assert store.ensure_branch("B", "A", cut) == cut
        assert store.has_history("B", "X") is True
        assert store.intent("B", "X") == int_a
        assert store.head("B") == cut
        assert store.facts_since("B", 0) == [(s3, '{"fact":"before"}')]

        # Post-fork writes on parent "A" never leak into "B", and "B" writes never leak into "A".
        store.append("A", "ONLY_A", "user", "Только в A")
        int_a2 = Intent(goal="fight", agenda="после A").to_json()
        store.set_intent("A", "X", int_a2)
        store.add_fact("A", '{"fact":"only_a"}')
        assert store.has_history("B", "ONLY_A") is False
        assert store.intent("B", "X") == int_a
        assert store.facts_since("B", cut) == []

        store.append("B", "ONLY_B", "user", "Только в B")
        assert store.has_history("A", "ONLY_B") is False
        assert store.intent("A", "X") == int_a2
        assert s1 < s2 < s3

        # Pre-existing orphan events on an unregistered branch followed by ensure_branch must not
        # reset _branch_heads to 0 or cause PK collision on the next insert.
        orphan_seq = store.append("ORPHAN", "NPC1", "user", "Сирота")
        assert orphan_seq == 1
        store.ensure_branch("ORPHAN")
        assert store.head("ORPHAN") == 1
        next_seq = store.append("ORPHAN", "NPC1", "assistant", "Продолжение")
        assert next_seq == 2
    finally:
        store.close()


def test_has_history_identity_aliases_reassignment_empty_summary_and_special_roles():
    store = MemoryStore(":memory:", identities=Identities(PEOPLE))
    try:
        store.ensure_branch("A")
        assert store.has_history("A", CITY) is False
        assert store.has_history("A", VALLEY) is False

        # History is shared across aliases (case-folded), while intent stays with the raw script name.
        store.append("A", VALLEY, "user", "Привет в долине")
        diego_intent = Intent(goal="keep_routine", agenda="долина").to_json()
        store.set_intent("A", VALLEY, diego_intent)
        assert store.has_history("A", VALLEY) is True
        assert store.has_history("A", CITY) is True
        assert store.has_history("A", ISLAND.lower()) is True
        assert store.intent("A", VALLEY) == diego_intent
        assert store.intent("A", CITY) is None

        # Runtime reassignment of store.identities invalidates _has_history cleanly.
        store.identities = Identities()
        assert store.has_history("A", CITY) is False
        assert store.has_history("A", VALLEY) is True
        store.append("A", ISLAND, "user", "На острове")
        store.identities = Identities(PEOPLE)
        assert store.has_history("A", CITY) is True

        # Empty summary covering all messages matches bool(load().entries or load().summary) == False.
        m1 = store.append("A", "EMPTY_SUM", "user", "Первое сообщение")
        assert store.has_history("A", "EMPTY_SUM") is True
        store.add_summary("A", "EMPTY_SUM", "", covers=m1)
        mem = store.load("A", "EMPTY_SUM")
        assert not (mem.entries or mem.summary)
        assert store.has_history("A", "EMPTY_SUM") is False
        store.append("A", "EMPTY_SUM", "user", "После пустого summary")
        assert store.has_history("A", "EMPTY_SUM") is True

        # Non-empty summary covering all messages -> has_history is True.
        m2 = store.append("A", "FULL_SUM", "user", "Разговор")
        store.add_summary("A", "FULL_SUM", "Краткий итог", covers=m2)
        mem_full = store.load("A", "FULL_SUM")
        assert bool(mem_full.entries or mem_full.summary) is True
        assert store.has_history("A", "FULL_SUM") is True

        # Special roles (SEARCH_NOTES developer, system) and lowercase npc parity with load().
        store.append("A", "DEV_NPC", "developer", f"{SEARCH_NOTES[0]} тест]")
        store.append("A", "SYS_NPC", "system", "Системная заметка")
        store.append("A", "lower_npc", "user", "В нижнем регистре")
        for npc in ("DEV_NPC", "SYS_NPC", "lower_npc", "LOWER_NPC", "MISSING"):
            loaded = store.load("A", npc)
            assert store.has_history("A", npc) is bool(loaded.entries or loaded.summary)
    finally:
        store.close()


async def test_knows_hero_and_agenda_of_integration_and_stub_fallback(tmp_path):
    # 1. _knows_hero: open conversation fast path, MemoryStore.has_history (never load),
    # stub memory fallback without has_history, branch=None, and knowledge.views told fallback.
    store = MemoryStore(":memory:")
    try:
        store.ensure_branch("A")
        store.append("A", "MET_NPC", "user", "Привет")

        load_calls = 0
        orig_load = store.load

        def spy_load(branch: str, npc: str) -> NpcMemory:
            nonlocal load_calls
            load_calls += 1
            return orig_load(branch, npc)

        store.load = spy_load  # type: ignore[method-assign]
        dlg = SimpleNamespace(
            branch="A",
            memory=store,
            conversations={
                "OPEN_NPC": SimpleNamespace(memory=NpcMemory(summary="Знакомы")),
            },
        )
        knowledge = SimpleNamespace(
            views={"TOLD_NPC": SimpleNamespace(told=["DIA_1"])},
        )
        assert _knows_hero(dlg, knowledge, "OPEN_NPC") is True
        assert _knows_hero(dlg, knowledge, "MET_NPC") is True
        assert _knows_hero(dlg, knowledge, "TOLD_NPC") is True
        assert _knows_hero(dlg, knowledge, "STRANGER") is False
        assert load_calls == 0

        # branch=None skips memory and still uses knowledge.views.
        dlg.branch = None
        assert _knows_hero(dlg, knowledge, "MET_NPC") is False
        assert _knows_hero(dlg, knowledge, "TOLD_NPC") is True

        # Stub memory without has_history falls back cleanly to memory.load().
        stub_loads: list[tuple[str, str]] = []
        stub_mem = SimpleNamespace(
            load=lambda b, n: (stub_loads.append((b, n)), NpcMemory(summary="Да" if n == "S1" else ""))[1]
        )
        stub_dlg = SimpleNamespace(branch="A", memory=stub_mem, conversations={})
        assert _knows_hero(stub_dlg, None, "S1") is True
        assert _knows_hero(stub_dlg, None, "S2") is False
        assert stub_loads == [("A", "S1"), ("A", "S2")]
    finally:
        store.close()

    # 2. WorldSubsystem.init_planner -> agenda_of: cached intent + _intent_agenda + WAL update + concerns.
    path = tmp_path / "agenda_wal.sqlite3"
    reader = MemoryStore(path)
    writer = MemoryStore(path)
    task = None
    try:
        reader.ensure_branch("A")
        facade = WorldSubsystem()
        facade.perception = SimpleNamespace(english=lambda npc: "")  # type: ignore[assignment]
        facade.incidents = SimpleNamespace(follow=lambda p: None)  # type: ignore[assignment]
        facade.day = SimpleNamespace(follow=lambda *a: None)  # type: ignore[assignment]
        captured: dict[str, Any] = {}

        async def _noop_run() -> None:
            return None

        def fake_planner(*args: Any, **kwargs: Any) -> Any:
            captured["agenda_of"] = kwargs["agenda_of"]
            return SimpleNamespace(
                crime_rooms=False,
                on_message=lambda msg: None,
                set_agenda=lambda npc, ag: None,
                clear_body_intent=lambda npc: None,
                run=_noop_run,
            )

        concerns = SimpleNamespace(
            current=lambda npc, agenda: agenda,
            agenda=lambda npc: "фоновая забота" if npc == "CONCERN_NPC" else None,
            on_change=[],
        )
        dialogue = SimpleNamespace(branch="A")
        link = SimpleNamespace(routine=lambda npc: "", listeners=[])
        talk = SimpleNamespace(planner=None)
        personas = SimpleNamespace(habits_of=lambda npc: None, cards={})
        args = SimpleNamespace(apply_day=False)
        task = facade.init_planner(
            args,  # type: ignore[arg-type]
            link,  # type: ignore[arg-type]
            None,
            personas,  # type: ignore[arg-type]
            decider=SimpleNamespace(),  # type: ignore[arg-type]
            memory=reader,
            trace=None,
            budget=SimpleNamespace(),  # type: ignore[arg-type]
            journal=SimpleNamespace(),  # type: ignore[arg-type]
            dialogue=dialogue,  # type: ignore[arg-type]
            talk=talk,  # type: ignore[arg-type]
            concerns=concerns,  # type: ignore[arg-type]
            gossip=SimpleNamespace(follow=lambda *a: None),  # type: ignore[arg-type]
            guard=SimpleNamespace(),  # type: ignore[arg-type]
            chronicle=SimpleNamespace(),  # type: ignore[arg-type]
            crimes=None,
            found_traces=None,
            get_bodypilot=lambda: None,
            set_initiative=lambda _: None,
            planner_cls=fake_planner,  # type: ignore[arg-type]
            builder_cls=lambda **kw: SimpleNamespace(),  # type: ignore[arg-type]
            traits_cls=lambda cards: SimpleNamespace(),  # type: ignore[arg-type]
            initiative_cls=lambda *a, **kw: SimpleNamespace(),  # type: ignore[arg-type]
        )
        agenda_of = captured["agenda_of"]

        assert agenda_of("CONCERN_NPC") == "фоновая забота"
        assert agenda_of("X") is None
        saved_1 = Intent(goal="keep_routine", agenda="узнать новости").to_json()
        reader.set_intent("A", "X", saved_1)
        assert _intent_agenda(saved_1) == "узнать новости"
        assert agenda_of("X") == "узнать новости"

        # External WAL writer updates intent -> agenda_of reflects it immediately.
        saved_2 = Intent(goal="keep_routine", agenda="потребовать долг").to_json()
        writer.set_intent("A", "X", saved_2)
        assert agenda_of("X") == "потребовать долг"

        # Branch None falls back to concerns.agenda.
        dialogue.branch = None
        assert agenda_of("X") is None
        assert agenda_of("CONCERN_NPC") == "фоновая забота"
    finally:
        if task is not None:
            await task
        writer.close()
        reader.close()


def test_raw_sql_begin_write_read_rollback_never_caches_uncommitted_state(tmp_path):
    for db_path in (":memory:", tmp_path / "rollback_wal.sqlite3"):
        store = MemoryStore(db_path)
        try:
            store.ensure_branch("A")
            assert store.has_history("A", "X") is False
            assert store.intent("A", "X") is None
            assert store.head("A") == 0
            assert store.facts_since("A", 0) == []

            # External raw SQL transaction: BEGIN -> INSERT -> read via MemoryStore -> ROLLBACK.
            # SQLite does not decrement total_changes on ROLLBACK, so reads inside BEGIN must never
            # cache uncommitted values.
            raw_intent = Intent(goal="keep_routine", agenda="uncommitted").to_json()
            store._db.execute("BEGIN")
            store._db.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES (?,?,?,?,?,?,?,?,?)",
                ("A", 1, "X", "message", "user", "Откатится", None, None, time.time()),
            )
            store._db.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES (?,?,?,?,?,?,?,?,?)",
                ("A", 2, "X", "intent", None, raw_intent, None, None, time.time()),
            )
            store._db.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES (?,?,?,?,?,?,?,?,?)",
                ("A", 3, PATCHES, "fact", None, '{"fact":"rolled_back"}', None, None, time.time()),
            )
            assert store.has_history("A", "X") is True
            assert store.intent("A", "X") == raw_intent
            assert store.head("A") == 3
            assert store.facts_since("A", 0) == [(3, '{"fact":"rolled_back"}')]

            store._db.execute("ROLLBACK")

            # After ROLLBACK, every cached query must see clean committed state (not rolled-back data).
            assert store.has_history("A", "X") is False
            assert store.intent("A", "X") is None
            assert store.head("A") == 0
            assert store.facts_since("A", 0) == []

            # Rollback inside MemoryStore's own `with store._tx():` must also invalidate caches.
            try:
                with store._tx():
                    store._db.execute(
                        "INSERT INTO events "
                        "(branch, seq, npc, kind, role, content, covers, game_time, created) "
                        "VALUES (?,?,?,?,?,?,?,?,?)",
                        ("A", 1, "X", "message", "user", "Откат _tx", None, None, time.time()),
                    )
                    assert store.has_history("A", "X") is True
                    assert store.head("A") == 1
                    raise RuntimeError("abort own tx")
            except RuntimeError:
                pass
            assert store.has_history("A", "X") is False
            assert store.head("A") == 0
        finally:
            store.close()


def test_wal_race_during_cache_fill_never_caches_stale_result(tmp_path):
    path = tmp_path / "wal_race.sqlite3"
    reader = MemoryStore(path)
    writer = MemoryStore(path)
    try:
        reader.ensure_branch("A")
        orig_can_cache = reader._can_cache

        # Deterministically simulate a second WAL writer committing AFTER reader's SELECT observed
        # the pre-write stale value, right before _can_cache validates data_version.
        def run_with_post_select_write(write_fn: Any, read_fn: Any) -> Any:
            fired = False

            def racing_can_cache(changes_before: int, dv_before: int | None) -> bool:
                nonlocal fired
                if not fired:
                    fired = True
                    write_fn()
                return orig_can_cache(changes_before, dv_before)

            reader._can_cache = racing_can_cache  # type: ignore[method-assign]
            try:
                return read_fn()
            finally:
                reader._can_cache = orig_can_cache  # type: ignore[method-assign]

        # 1. has_history reads stale False, writer commits before cache write -> must NOT cache False.
        stale_hist = run_with_post_select_write(
            lambda: writer.append("A", "RACE_H", "user", "Гонка"),
            lambda: reader.has_history("A", "RACE_H"),
        )
        assert stale_hist is False
        assert ("A", "RACE_H") not in reader._has_history
        assert reader.has_history("A", "RACE_H") is True

        # 2. intent reads stale None, writer commits before cache write -> must NOT cache None.
        race_intent = Intent(goal="keep_routine", agenda="гонка").to_json()
        stale_intent = run_with_post_select_write(
            lambda: writer.set_intent("A", "RACE_I", race_intent),
            lambda: reader.intent("A", "RACE_I"),
        )
        assert stale_intent is None
        assert ("A", "RACE_I") not in reader._intents
        assert reader.intent("A", "RACE_I") == race_intent

        # 3. facts_since reads stale [], writer commits before cache write -> must NOT arm _no_facts_after.
        base_seq = reader.head("A")
        reader._clear_event_caches()
        stale_facts = run_with_post_select_write(
            lambda: writer.add_fact("A", '{"fact":"wal_race"}'),
            lambda: reader.facts_since("A", base_seq),
        )
        assert stale_facts == []
        assert "A" not in reader._no_facts_after
        facts = reader.facts_since("A", base_seq)
        assert len(facts) == 1 and facts[0][1] == '{"fact":"wal_race"}'

        # 4. head reads stale seq, writer commits before cache write -> must NOT cache stale head.
        old_head = reader.head("A")
        reader._clear_event_caches()
        writer_seq: list[int] = []
        stale_head = run_with_post_select_write(
            lambda: writer_seq.append(writer.append("A", "RACE_SEQ", "user", "seq")),
            lambda: reader.head("A"),
        )
        assert stale_head == old_head
        assert "A" not in reader._branch_heads
        assert reader.head("A") == writer_seq[0]
    finally:
        writer.close()
        reader.close()

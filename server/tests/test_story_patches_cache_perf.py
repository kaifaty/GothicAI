import json
from pathlib import Path
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.amends import Amends
from gothic_ai.cast import Cast
from gothic_ai.chronicle import Chronicle
from gothic_ai.consequences import LieConsequences
from gothic_ai.director import Director
from gothic_ai.gamedata import script_symbol
from gothic_ai.gamedata.storygraph import from_dict
from gothic_ai.knowledge import Knowledge
from gothic_ai.llm.fake import FakeBackend
from gothic_ai.memory import PATCHES, MemoryStore
from gothic_ai.protocol import NpcSpec, NpcThing
from gothic_ai.story import NPC, QUEST, StoryPatches, applied_patches
from gothic_ai.validator import Patches, Story, WorldState
from tests.fake_game import FakeGame, connected
from tests.test_cast import GARET, SYMBOLS, _peddler
from tests.test_dialogue import _until
from tests.test_knowledge import GRAPH as KNOWLEDGE_GRAPH

HIDE_WORK = {"op": "disable", "node": "DIA_LOBART_WORKNOW"}
SHOW_WORK = {"op": "enable", "node": "DIA_LOBART_WORKNOW"}
HIDE_MORE = {"op": "disable", "node": "DIA_LOBART_MOREWORK"}
ADD_TALK = {"op": "add_node", "node": {"id": "DIR_AMENDS_TALK_1", "npc": "BAU_950_LOBART"}}
ADD_PAY = {"op": "add_node", "node": {"id": "dir_amends_pay_1", "npc": "bau_950_lobart"}}
REM_TALK = {"op": "remove_node", "node": "DIR_AMENDS_TALK_1"}
PROG_INFO = {
    "op": "program",
    "node": "DIA_LOBART_BUYCLOTHES",
    "part": "information",
    "steps": [{"do": "return"}],
}
PROG_COND = {
    "op": "program",
    "node": "dia_lobart_buyclothes",
    "part": "condition",
    "steps": [{"do": "return", "value": ["int", 1]}],
}
PROG_CLEAR = {
    "op": "program",
    "node": "DIA_LOBART_BUYCLOTHES",
    "part": "information",
    "steps": None,
}
VARS_OP = {"op": "vars", "vars": {"DIR_TEST_VAR": 1}}
TRIGGER_OP = {
    "op": "trigger",
    "id": "DIR_TRIG_1",
    "event": "state",
    "steps": [{"do": "return"}],
}


def _oracle_patches_nodes(ops: list[dict[str, Any]]) -> set[str]:
    nodes: set[str] = set()
    for op in ops:
        kind = op.get("op")
        if kind == "add_node":
            node = op.get("node")
            node_id = node.get("id") if isinstance(node, dict) else None
            if node_id:
                nodes.add(script_symbol(str(node_id)))
        elif kind == "remove_node":
            node_id = op.get("node")
            if node_id:
                nodes.discard(script_symbol(str(node_id)))
    return nodes


def _oracle_current_programs(ops: list[dict[str, Any]]) -> dict[tuple[str, str], Any]:
    out: dict[tuple[str, str], Any] = {}
    for op in ops:
        if op.get("op") == "program":
            node = script_symbol(str(op.get("node", "")))
            out[(node, op.get("part") or "information")] = op.get("steps")
    return out


async def test_story_patches_warm_reads_zero_sqlite_and_non_patch_writes_keep_cache(monkeypatch):
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    fake.npc_states = {"BAU_951_HILDA": {"state": "alive", "name": "Хильда"}}
    async with connected(fake) as link:
        patches = StoryPatches(link, store, static=[HIDE_MORE])
        await _until(lambda: len(fake.graph) == 1)

        await patches.apply(HIDE_WORK)
        await patches.apply(ADD_TALK)
        await patches.apply(PROG_INFO)
        await patches.make({"op": QUEST, "quest": {"id": "DIR_Q1"}}, [VARS_OP, TRIGGER_OP])
        await patches.introduce(_peddler(), GARET.model_dump())

        orig_patches = MemoryStore.patches
        patches_calls = 0

        def spy_patches(self: MemoryStore, branch: str) -> list[str]:
            nonlocal patches_calls
            if self is store:
                patches_calls += 1
            return orig_patches(self, branch)

        monkeypatch.setattr(MemoryStore, "patches", spy_patches)
        sql_log: list[str] = []
        store._db.set_trace_callback(sql_log.append)

        orig_patches_of = Patches.of
        patches_of_calls = 0

        def spy_patches_of(ops_iter: Any) -> Patches:
            nonlocal patches_of_calls
            patches_of_calls += 1
            return orig_patches_of(ops_iter)

        monkeypatch.setattr(Patches, "of", staticmethod(spy_patches_of))

        # Warm all views once (log cache is already warm from _on_session + incremental _record).
        assert patches.ops() == [HIDE_WORK, ADD_TALK, PROG_INFO, VARS_OP, TRIGGER_OP]
        assert patches.records(QUEST) == [{"op": QUEST, "quest": {"id": "DIR_Q1"}}]
        assert len(patches.cast()) == 1
        assert len(patches.characters()) == 1
        snap = patches.applied()
        assert patches_of_calls == 1
        assert snap == orig_patches_of(patches.ops())
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK", "DIA_LOBART_WORKNOW"})
        assert patches.active_nodes() == frozenset({"DIR_AMENDS_TALK_1"})
        assert patches.program_overrides() == {("DIA_LOBART_BUYCLOTHES", "information"): [{"do": "return"}]}
        assert patches_calls == 0
        assert sql_log == []

        v0, cv0 = patches.version, patches.cast_version

        # Repeated warm reads execute zero SQLite queries and reuse the cached applied() base snapshot.
        for _ in range(5):
            assert patches.ops() == [HIDE_WORK, ADD_TALK, PROG_INFO, VARS_OP, TRIGGER_OP]
            assert patches.records(QUEST) == [{"op": QUEST, "quest": {"id": "DIR_Q1"}}]
            assert len(patches.cast()) == 1
            assert len(patches.characters()) == 1
            again = patches.applied()
            assert again == snap and again is not snap
            assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK", "DIA_LOBART_WORKNOW"})
            assert patches.active_nodes() == frozenset({"DIR_AMENDS_TALK_1"})
            assert patches.program_overrides() == {
                ("DIA_LOBART_BUYCLOTHES", "information"): [{"do": "return"}]
            }
        assert patches_calls == 0
        assert patches_of_calls == 1
        assert sql_log == []

        # Non-patch MemoryStore writes must NOT invalidate StoryPatches or bump its versions.
        store.append("A", "BAU_950_LOBART", "user", "Привет")
        store.add_summary("A", "BAU_950_LOBART", "Поговорили", 1)
        store.set_intent("A", "BAU_950_LOBART", json.dumps({"intent": "idle"}))
        store.add_seen("A", "BAU_950_LOBART", json.dumps({"id": "s1"}))
        store.add_chest("A", "BAU_950_LOBART", json.dumps({"chest": "c1"}))
        store.add_fact("A", json.dumps({"fact": "told", "npc": "BAU_950_LOBART"}))

        sql_log.clear()
        patches_calls = 0
        assert patches.version == v0
        assert patches.cast_version == cv0
        assert patches.ops() == [HIDE_WORK, ADD_TALK, PROG_INFO, VARS_OP, TRIGGER_OP]
        assert patches.applied() == snap
        assert patches_of_calls == 1
        assert patches.characters()[0].npc == "DIR_NPC_1"
        assert patches_calls == 0
        assert sql_log == []

        store._db.set_trace_callback(None)
    store.close()


async def test_story_patches_direct_writes_raw_sql_and_tx_rollback():
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    async with connected(fake) as link:
        patches = StoryPatches(link, store)
        cast = Cast(link, patches)
        await _until(lambda: len(fake.graph) == 1)

        await patches.apply(HIDE_WORK)
        await patches.apply(ADD_TALK)
        v1, cv1 = patches.version, patches.cast_version
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW"})

        # 1. Direct MemoryStore.add_patch invalidates cache and advances both version and cast_version.
        direct_seq = store.add_patch("A", json.dumps(HIDE_MORE, ensure_ascii=False))
        assert patches.version > v1
        assert patches.cast_version > cv1
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW", "DIA_LOBART_MOREWORK"})
        assert patches.applied().disabled == {"DIA_LOBART_WORKNOW", "DIA_LOBART_MOREWORK"}

        # 2. Non-tail raw SQL DELETE (head() does NOT change!) and raw SQL UPDATE are immediately visible.
        head_before = store.head("A")
        assert direct_seq == head_before
        store._db.execute("DELETE FROM events WHERE branch='A' AND seq=1")
        assert store.head("A") == head_before
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK"})
        assert patches.ops() == [ADD_TALK, HIDE_MORE]

        updated_op = json.dumps({"op": "disable", "node": "DIA_UPDATED"}, ensure_ascii=False)
        store._db.execute("UPDATE events SET content=? WHERE branch='A' AND seq=?", (updated_op, direct_seq))
        assert patches.disabled_dialogs() == frozenset({"DIA_UPDATED"})

        # 3. External raw SQL BEGIN -> INSERT -> read -> ROLLBACK must never poison cache.
        npc_rec = {"op": NPC, "spec": _peddler().model_dump(exclude_none=True), "person": GARET.model_dump()}
        next_seq = store.head("A") + 1
        store._db.execute("BEGIN")
        store._db.execute(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            ("A", next_seq, PATCHES, "patch", None, json.dumps({"op": "disable", "node": "DIA_TEMP"}),
             None, None, 0.0),
        )
        store._db.execute(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            ("A", next_seq + 1, PATCHES, "patch", None, json.dumps(npc_rec), None, None, 0.0),
        )
        assert "DIA_TEMP" in patches.disabled_dialogs()
        assert "DIA_TEMP" in patches.applied().disabled
        assert "DIR_NPC_1" in cast.people()
        store._db.execute("ROLLBACK")
        assert "DIA_TEMP" not in patches.disabled_dialogs()
        assert "DIA_TEMP" not in patches.applied().disabled
        assert "DIR_NPC_1" not in cast.people()
        assert patches.disabled_dialogs() == frozenset({"DIA_UPDATED"})

        # 4. External BEGIN -> INSERT -> ROLLBACK with NO intermediate read still invalidates cleanly.
        assert patches.ops() == [ADD_TALK, {"op": "disable", "node": "DIA_UPDATED"}]
        store._db.execute("BEGIN")
        store._db.execute(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            ("A", next_seq, PATCHES, "patch", None, json.dumps({"op": "disable", "node": "DIA_GHOST"}),
             None, None, 0.0),
        )
        store._db.execute("ROLLBACK")
        assert "DIA_GHOST" not in patches.disabled_dialogs()
        assert patches.disabled_dialogs() == frozenset({"DIA_UPDATED"})

        # 5. Rollback inside MemoryStore._tx() invalidates _patch_rev cleanly.
        rev_before_tx = store.patch_revision()
        with pytest.raises(RuntimeError, match="boom"):
            with store._tx():
                store._db.execute(
                    "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                    "VALUES (?,?,?,?,?,?,?,?,?)",
                    ("A", next_seq, PATCHES, "patch", None, json.dumps(HIDE_WORK), None, None, 0.0),
                )
                raise RuntimeError("boom")
        rev_after_tx = store.patch_revision()
        assert rev_before_tx is not None and rev_after_tx is not None and rev_after_tx > rev_before_tx
        assert "DIA_LOBART_WORKNOW" not in patches.disabled_dialogs()
    store.close()


async def test_story_patches_file_backed_wal_multi_writer_coherence(tmp_path: Path):
    db_path = tmp_path / "patches_wal.sqlite3"
    store1 = MemoryStore(db_path)
    store2 = MemoryStore(db_path)
    try:
        fake = FakeGame(branch="A")
        fake.symbols = dict(SYMBOLS)
        async with connected(fake) as link:
            patches1 = StoryPatches(link, store1)
            cast1 = Cast(link, patches1)
            await _until(lambda: len(fake.graph) == 1)

            await patches1.apply(HIDE_WORK)
            assert patches1.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW"})
            assert cast1.people() == {}

            # Second SQLite connection commits a graph op and an NPC record in WAL mode.
            store2.add_patch("A", json.dumps(HIDE_MORE, ensure_ascii=False))
            npc_rec = {
                "op": NPC,
                "spec": _peddler().model_dump(exclude_none=True),
                "person": GARET.model_dump(),
            }
            store2.add_patch("A", json.dumps(npc_rec, ensure_ascii=False))

            assert patches1.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW", "DIA_LOBART_MOREWORK"})
            assert patches1.applied().disabled == {"DIA_LOBART_WORKNOW", "DIA_LOBART_MOREWORK"}
            assert "DIR_NPC_1" in cast1.people()
            assert cast1.get("DIR_NPC_1") is not None

            # WAL write racing right before StoryPatches.apply() keeps both ops in exact seq order.
            store2.add_patch("A", json.dumps(ADD_TALK, ensure_ascii=False))
            await patches1.apply(PROG_INFO)
            assert patches1.ops() == [HIDE_WORK, HIDE_MORE, ADD_TALK, PROG_INFO]
            assert patches1.active_nodes() == frozenset({"DIR_AMENDS_TALK_1"})
            assert patches1.program_overrides() == {
                ("DIA_LOBART_BUYCLOTHES", "information"): [{"do": "return"}]
            }
    finally:
        store2.close()
        store1.close()


async def test_story_patches_cow_fork_ancestor_update_branch_none_and_memory_swap():
    store = MemoryStore(":memory:")
    store_other = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    async with connected(fake) as link:
        patches = StoryPatches(link, store, static=[HIDE_MORE])
        cast = Cast(link, patches)
        await _until(lambda: len(fake.graph) == 1)

        await patches.apply(HIDE_WORK)  # seq 1
        await patches.apply(ADD_TALK)  # seq 2
        await patches.introduce(_peddler(), GARET.model_dump())  # seq 3
        assert patches.ops() == [HIDE_WORK, ADD_TALK]
        assert "DIR_NPC_1" in cast.people()

        # CoW fork at seq 1 drops seq 2 and seq 3 cleanly.
        graphs_before = len(fake.graph)
        await fake.send(type="session", branch="B", parent="A", parent_seq=1, reason="load")
        await _until(lambda: len(fake.graph) > graphs_before and patches.branch == "B")
        assert patches.ops() == [HIDE_WORK]
        assert patches.active_nodes() == frozenset()
        assert patches.characters() == []
        assert cast.people() == {}
        assert patches.applied() == Patches.of([HIDE_WORK])

        # Appending on B isolates from A; raw SQL update on ancestor A at seq 1 propagates to B.
        await patches.apply(ADD_PAY)
        assert patches.ops() == [HIDE_WORK, ADD_PAY]
        assert patches.active_nodes() == frozenset({"DIR_AMENDS_PAY_1"})

        renamed = json.dumps({"op": "disable", "node": "DIA_FROM_ANCESTOR"}, ensure_ascii=False)
        store._db.execute("UPDATE events SET content=? WHERE branch='A' AND seq=1", (renamed,))
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK", "DIA_FROM_ANCESTOR"})

        # Clearing branch to None advances version/cast_version and clears branch views while keeping static.
        v_before, cv_before = patches.version, patches.cast_version
        patches.branch = None
        assert patches.version > v_before
        assert patches.cast_version > cv_before
        assert patches.ops() == []
        assert patches.characters() == []
        assert patches.active_nodes() == frozenset()
        assert patches.program_overrides() == {}
        assert patches.applied() == Patches()
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK"})

        # Swapping patches.memory switches backing store cleanly.
        store_other.ensure_branch("C")
        store_other.add_patch("C", json.dumps({"op": "disable", "node": "DIA_OTHER_STORE"}))
        patches.branch = "C"
        patches.memory = store_other
        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_MOREWORK", "DIA_OTHER_STORE"})
        assert patches.ops() == [{"op": "disable", "node": "DIA_OTHER_STORE"}]
    store.close()
    store_other.close()


async def test_static_mutation_matrix_and_knowledge_disabled_parity(monkeypatch):
    graph = from_dict(KNOWLEDGE_GRAPH)
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    async with connected(fake) as link:
        patches = StoryPatches(link, store, static=[dict(HIDE_WORK)])
        knowledge = Knowledge(link, graph, patches)
        await _until(lambda: len(fake.graph) == 1)

        orig_ops = StoryPatches.ops
        ops_calls = 0

        def spy_ops(self: StoryPatches) -> list[dict[str, Any]]:
            nonlocal ops_calls
            if self is patches:
                ops_calls += 1
            return orig_ops(self)

        monkeypatch.setattr(StoryPatches, "ops", spy_ops)

        def check_parity() -> None:
            nonlocal ops_calls
            before = ops_calls
            actual = knowledge._disabled()
            assert ops_calls == before  # fast path uses disabled_dialogs(), never ops()
            expected = Patches.of([*patches.static, *orig_ops(patches)]).disabled
            assert actual == expected

        check_parity()
        patches.static.append(dict(HIDE_MORE))
        check_parity()

        # Non-disable program op extended into static (as in crime_law_runtime.py) preserves parity & cache.
        static_cache_before = patches._static_disabled_cache
        patches.static.extend([dict(PROG_INFO)])
        check_parity()
        assert patches._static_disabled_cache is static_cache_before

        # Branch enable overrides static disable; later branch disable re-disables.
        await patches.apply(SHOW_WORK)
        check_parity()
        assert "DIA_LOBART_WORKNOW" not in knowledge._disabled()

        await patches.apply(HIDE_WORK)
        check_parity()
        assert "DIA_LOBART_WORKNOW" in knowledge._disabled()

        # In-place list replacement (same list id and len) and in-place dict mutation.
        patches.static[0] = {"op": "enable", "node": "DIA_LOBART_WORKNOW"}
        check_parity()
        patches.static[1]["node"] = "DIA_LOBART_ANDRE"
        check_parity()
        patches.static.pop()
        check_parity()
        patches.static.clear()
        check_parity()
        patches.static = [{"op": "disable", "node": "dia_lobart_hallo"}]
        check_parity()
        assert "DIA_LOBART_HALLO" in knowledge._disabled()

        # remove_node does NOT alter Patches.disabled.
        await patches.apply({"op": "remove_node", "node": "DIA_LOBART_HALLO"})
        check_parity()
        assert "DIA_LOBART_HALLO" in knowledge._disabled()

        # branch = None still applies patches.static.
        patches.branch = None
        check_parity()
        assert knowledge._disabled() == {"DIA_LOBART_HALLO"}
    store.close()


async def test_caller_mutation_isolation_and_applied_snapshot_immutability():
    graph = from_dict(KNOWLEDGE_GRAPH)
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    async with connected(fake) as link:
        patches = StoryPatches(link, store)
        cast = Cast(link, patches)
        knowledge = Knowledge(link, graph, patches)
        chronicle = Chronicle(link, store)
        director = Director(link, graph, patches, chronicle, FakeBackend())
        amends = Amends(link, graph, patches, chronicle, director, FakeBackend())
        consequences = LieConsequences(link, graph, patches, chronicle, director)
        await _until(lambda: len(fake.graph) == 1)

        # Input op dict mutation after apply() must not corrupt cached ops or indexes.
        mutable_disable = {"op": "disable", "node": "DIA_LOBART_WORKNOW"}
        mutable_add = {"op": "add_node", "node": {"id": "DIR_MUT_1", "npc": "BAU_950_LOBART"}}
        mutable_prog = {
            "op": "program",
            "node": "DIA_LOBART_HALLO",
            "part": "information",
            "steps": [{"do": "return"}],
        }
        cond_op = {"op": "condition", "node": "DIA_LOBART_WORKNOW", "expr": ["int", 1]}
        told_op = {"op": "told", "node": "DIR_MUT_1"}
        await patches.apply(mutable_disable)
        await patches.apply(mutable_add)
        await patches.apply(mutable_prog)
        await patches.apply(cond_op)
        await patches.apply(told_op)
        await patches.make(
            {"op": QUEST, "quest": {"id": "DIR_Q_MUT", "nested": {"stage": 1}}},
            [VARS_OP, TRIGGER_OP],
        )
        await patches.introduce(_peddler(), GARET.model_dump())

        mutable_disable["node"] = "CORRUPTED"
        mutable_add["node"]["id"] = "CORRUPTED"
        mutable_prog["steps"].append({"do": "bad"})
        mutable_prog["steps"][0]["do"] = "corrupted"

        assert patches.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW"})
        assert patches.active_nodes() == frozenset({"DIR_MUT_1"})
        assert patches.program_overrides() == {("DIA_LOBART_HALLO", "information"): [{"do": "return"}]}

        # Deep mutation of returned ops() (top-level and nested dicts/lists) never leaks into cache.
        ops = patches.ops()
        ops[0]["node"] = "MUTATED"
        ops[1]["node"]["id"] = "MUTATED"
        ops[1]["node"]["npc"] = "MUTATED"
        ops[2]["steps"][0]["do"] = "mutated"
        ops[2]["steps"].append({"do": "extra"})
        ops[3]["expr"][1] = 999
        ops[5]["vars"]["DIR_TEST_VAR"] = 999
        ops[6]["steps"][0]["do"] = "mutated"
        ops.clear()
        fresh_ops = patches.ops()
        assert fresh_ops[0] == {"op": "disable", "node": "DIA_LOBART_WORKNOW"}
        assert fresh_ops[1] == {"op": "add_node", "node": {"id": "DIR_MUT_1", "npc": "BAU_950_LOBART"}}
        assert fresh_ops[2]["steps"] == [{"do": "return"}]
        assert fresh_ops[3]["expr"] == ["int", 1]
        assert fresh_ops[5]["vars"] == {"DIR_TEST_VAR": 1}
        assert fresh_ops[6]["steps"] == [{"do": "return"}]

        # Deep mutation of records() and cast() never leaks into cache.
        recs = patches.records(QUEST)
        recs[0]["quest"]["id"] = "MUTATED"
        recs[0]["quest"]["nested"]["stage"] = 999
        recs.clear()
        assert patches.records(QUEST) == [{"op": QUEST, "quest": {"id": "DIR_Q_MUT", "nested": {"stage": 1}}}]

        cast_recs = patches.cast()
        cast_recs[0]["spec"]["name"] = "MUTATED"
        cast_recs[0]["spec"]["items"][0]["count"] = 999
        cast_recs[0]["person"]["ru"] = "MUTATED"
        cast_recs.clear()
        fresh_cast = patches.cast()
        assert fresh_cast[0]["spec"]["name"] == "Гарет"
        assert fresh_cast[0]["spec"]["items"][0]["count"] == 40
        assert fresh_cast[0]["person"]["ru"] == GARET.ru

        # Deep mutation of characters() and Cast.get() never leaks into cached NpcSpec models.
        chars = patches.characters()
        chars[0].name = "MUTATED"
        assert chars[0].look is not None
        chars[0].look.face = "MUTATED"
        chars[0].items[0].count = 999
        chars[0].items.append(NpcThing(item="ITFO_APPLE", count=1))
        chars[0].routine[0].state = "MUTATED"
        chars.clear()
        fresh_chars = patches.characters()
        assert fresh_chars[0].name == "Гарет"
        assert fresh_chars[0].look is not None and fresh_chars[0].look.face == "FACE_N_NORMAL05"
        assert len(fresh_chars[0].items) == 2 and fresh_chars[0].items[0].count == 40
        assert fresh_chars[0].routine[0].state == "ZS_STAND_ARMSCROSSED"

        got = cast.get("DIR_NPC_1")
        assert got is not None
        got.name = "MUTATED_GET"
        assert got.look is not None
        got.look.face = "MUTATED_GET"
        got.items[0].count = 777
        got.items.append(NpcThing(item="ITFO_APPLE", count=2))
        got_again = cast.get("DIR_NPC_1")
        assert got_again is not None and got_again is not got
        assert got_again.name == "Гарет"
        assert got_again.look is not None and got_again.look.face == "FACE_N_NORMAL05"
        assert len(got_again.items) == 2 and got_again.items[0].count == 40

        # Deep mutation of disabled, active_nodes, and program_overrides / _current() never leaks.
        dis = knowledge._disabled()
        dis.add("FAKE_DISABLED")
        assert "FAKE_DISABLED" not in knowledge._disabled()

        nodes = amends.patches_nodes()
        nodes.add("FAKE_NODE")
        assert "FAKE_NODE" not in amends.patches_nodes()

        progs = consequences._current()
        prog_key = ("DIA_LOBART_HALLO", "information")
        progs[prog_key][0]["do"] = "mutated"
        progs[prog_key].append({"do": "extra"})
        progs[("FAKE", "information")] = [{"do": "return"}]
        assert consequences._current() == {prog_key: [{"do": "return"}]}
        assert patches.program_overrides() == {prog_key: [{"do": "return"}]}

        # Deep mutation of applied() / applied_patches() never leaks into cached snapshot or ops().
        snap_mut = patches.applied()
        snap_mut.disabled.add("FAKE_DISABLED")
        snap_mut.told.add("FAKE_TOLD")
        snap_mut.nodes["DIR_MUT_1"]["npc"] = "MUTATED"
        snap_mut.conditions["DIA_LOBART_WORKNOW"][0][1] = 999
        snap_mut.conditions["DIA_LOBART_WORKNOW"].append(["int", 0])
        snap_mut.programs["DIA_LOBART_HALLO"][0]["do"] = "mutated"
        snap_mut.programs["DIA_LOBART_HALLO"].append({"do": "extra"})
        snap_mut.vars["DIR_TEST_VAR"] = 999
        snap_mut.triggers["DIR_TRIG_1"]["steps"][0]["do"] = "mutated"
        snap_mut.triggers["DIR_TRIG_1"]["steps"].append({"do": "extra"})

        snap_clean = applied_patches(patches)
        assert snap_clean is not snap_mut
        assert snap_clean.disabled == {"DIA_LOBART_WORKNOW"}
        assert snap_clean.told == {"DIR_MUT_1"}
        assert snap_clean.nodes["DIR_MUT_1"]["npc"] == "BAU_950_LOBART"
        assert snap_clean.conditions["DIA_LOBART_WORKNOW"] == [["int", 1]]
        assert snap_clean.programs["DIA_LOBART_HALLO"] == [{"do": "return"}]
        assert snap_clean.vars == {"DIR_TEST_VAR": 1}
        assert snap_clean.triggers["DIR_TRIG_1"]["steps"] == [{"do": "return"}]
        assert patches.ops()[2]["steps"] == [{"do": "return"}]

        # applied() snapshot held by a caller is unaffected by subsequent apply() calls.
        assert "DIA_LOBART_MOREWORK" not in snap_clean.disabled
        await patches.apply(HIDE_MORE)
        assert "DIA_LOBART_MOREWORK" not in snap_clean.disabled
        snap_after = patches.applied()
        assert snap_after is not snap_clean
        assert "DIA_LOBART_MOREWORK" in snap_after.disabled

        # Patches.of matches Patches().then across all op kinds and Patches.then keeps receiver untouched.
        all_ops = [
            HIDE_WORK,
            SHOW_WORK,
            HIDE_MORE,
            ADD_TALK,
            {"op": "told", "node": "DIR_AMENDS_TALK_1"},
            REM_TALK,
            ADD_PAY,
            {"op": "condition", "node": "DIA_LOBART_HALLO", "expr": ["int", 1]},
            {"op": "condition", "node": "DIA_LOBART_HALLO", "expr": None},
            {"op": "condition", "node": "DIA_LOBART_WORKNOW", "expr": ["int", 1]},
            PROG_INFO,
            PROG_COND,
            PROG_CLEAR,
            VARS_OP,
            TRIGGER_OP,
            {"op": "trigger", "id": "DIR_TRIG_1", "steps": None},
        ]
        built_of = Patches.of(all_ops)
        built_then = Patches().then(all_ops)
        assert built_of == built_then
        derived = built_of.then([HIDE_WORK])
        assert "DIA_LOBART_WORKNOW" not in built_of.disabled
        assert "DIA_LOBART_WORKNOW" in derived.disabled

        await amends.close()
        await consequences.close()
    store.close()


async def test_cast_people_cards_get_next_id_cache_and_parity(monkeypatch):
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    fake.npc_states = {"BAU_951_HILDA": {"state": "alive", "name": "Хильда"}}
    async with connected(fake) as link:
        patches = StoryPatches(link, store)
        cast = Cast(link, patches)
        await _until(lambda: len(fake.graph) == 1)

        made, issues = await cast.introduce(_peddler(), GARET)
        assert made is not None and issues == []

        people1 = cast.people()
        cards1 = cast.cards()
        assert cast.get("DIR_NPC_1") is not None and cast.get("DIR_NPC_1").name == "Гарет"
        assert cast.next_id() == "DIR_NPC_2"

        orig_cast = StoryPatches.cast
        cast_calls = 0

        def spy_cast(self: StoryPatches) -> list[dict[str, Any]]:
            nonlocal cast_calls
            if self is patches:
                cast_calls += 1
            return orig_cast(self)

        monkeypatch.setattr(StoryPatches, "cast", spy_cast)
        v_before, cv_before = patches.version, patches.cast_version

        # Non-NPC graph ops and quests must NOT invalidate Cast.people()/cards()/get()/next_id().
        await patches.apply(HIDE_WORK)
        await patches.apply(SHOW_WORK)
        await patches.apply(ADD_TALK)
        await patches.apply(PROG_INFO)
        await patches.make({"op": QUEST, "quest": {"id": "DIR_Q_CAST"}}, [VARS_OP])

        assert patches.version > v_before
        assert patches.cast_version == cv_before
        assert cast.people() is people1
        assert cast.cards() is cards1
        assert cast.get("DIR_NPC_1").npc == "DIR_NPC_1"
        assert cast.next_id() == "DIR_NPC_2"
        assert cast_calls == 0

        # Introducing a second character (without Person) advances cast_version cleanly.
        made2, issues2 = await cast.introduce(_peddler(npc="DIR_NPC_2", name="Борка"))
        assert made2 is not None and issues2 == []
        assert patches.cast_version > cv_before
        assert cast.get("DIR_NPC_2") is not None and cast.get("DIR_NPC_2").name == "Борка"
        assert cast.next_id() == "DIR_NPC_3"

        # Direct MemoryStore.add_patch with an NPC record (plus duplicate id for first-match parity).
        spec3 = _peddler(npc="DIR_NPC_3", name="Рольф")
        dup1 = _peddler(npc="DIR_NPC_1", name="Другой")
        store.add_patch(
            "A",
            json.dumps(
                {"op": NPC, "spec": spec3.model_dump(exclude_none=True), "person": GARET.model_dump()},
                ensure_ascii=False,
            ),
        )
        store.add_patch(
            "A",
            json.dumps({"op": NPC, "spec": dup1.model_dump(exclude_none=True)}, ensure_ascii=False),
        )
        assert "DIR_NPC_3" in cast.people()
        assert "DIR_NPC_3" in cast.cards()
        assert cast.next_id() == "DIR_NPC_4"
        # First-match-wins parity with original `next((c for c in self.characters() if c.npc == npc), None)`.
        assert cast.get("DIR_NPC_1") is not None and cast.get("DIR_NPC_1").name == "Гарет"
    store.close()


async def test_amends_nodes_consequences_current_and_monkeypatch_stub_fallbacks(monkeypatch):
    graph = from_dict(KNOWLEDGE_GRAPH)
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    fake.symbols = dict(SYMBOLS)
    async with connected(fake) as link:
        patches = StoryPatches(link, store)
        knowledge = Knowledge(link, graph, patches)
        cast = Cast(link, patches)
        chronicle = Chronicle(link, store)
        director = Director(link, graph, patches, chronicle, FakeBackend())
        amends = Amends(link, graph, patches, chronicle, director, FakeBackend())
        consequences = LieConsequences(link, graph, patches, chronicle, director)
        await _until(lambda: len(fake.graph) == 1)

        # Parity for Amends.patches_nodes() and LieConsequences._current() across edge cases.
        ops_seq = [
            ADD_TALK,
            ADD_PAY,
            {"op": "add_node", "node": {"id": ""}},
            {"op": "add_node", "node": {"id": None}},
            {"op": "add_node", "node": "not-a-dict"},
            REM_TALK,
            {"op": "remove_node", "node": ""},
            PROG_INFO,
            PROG_COND,
            {"op": "program", "node": "DIA_DEFAULT_PART", "steps": [{"do": "return"}]},
            PROG_CLEAR,
        ]
        for op in ops_seq:
            await patches.apply(op)
        raw_ops = patches.ops()
        assert amends.patches_nodes() == _oracle_patches_nodes(raw_ops) == {"DIR_AMENDS_PAY_1"}
        # _current() preserves None entries when a program was cleared (matching original behavior).
        assert consequences._current() == _oracle_current_programs(raw_ops)
        assert ("DIA_LOBART_BUYCLOTHES", "information") in consequences._current()
        assert consequences._current()[("DIA_LOBART_BUYCLOTHES", "information")] is None

        # applied_patches() matches Patches.of(ops) on valid ops.
        clean_store = MemoryStore(":memory:")
        clean_patches = StoryPatches(link, clean_store)
        clean_patches.branch = "A"
        clean_store.ensure_branch("A")
        clean_store.add_patch("A", json.dumps(ADD_TALK))
        clean_store.add_patch("A", json.dumps(PROG_COND))
        story = Story(graph, WorldState(), applied_patches(clean_patches))
        assert story.patches == Patches.of(clean_patches.ops())

        # Instance-level monkeypatch on patches.ops forces fallback in ALL consumers and StoryPatches methods.
        custom_ops = [
            {"op": "disable", "node": "DIA_CUSTOM"},
            {"op": "add_node", "node": {"id": "DIR_CUSTOM_NODE", "npc": "BAU_950_LOBART"}},
            {"op": "program", "node": "DIA_CUSTOM", "part": "condition", "steps": []},
        ]
        monkeypatch.setattr(patches, "ops", lambda: list(custom_ops))
        assert knowledge._disabled() == {"DIA_CUSTOM"}
        assert amends.patches_nodes() == {"DIR_CUSTOM_NODE"}
        assert consequences._current() == {("DIA_CUSTOM", "condition"): []}
        assert applied_patches(patches) == Patches.of(custom_ops)
        assert patches.applied() == Patches.of(custom_ops)
        assert patches.disabled_dialogs() == frozenset({"DIA_CUSTOM"})
        assert patches.active_nodes() == frozenset({"DIR_CUSTOM_NODE"})
        assert patches.program_overrides() == {("DIA_CUSTOM", "condition"): []}
        monkeypatch.undo()

        # Instance-level monkeypatch on store.patches disables cache and updates Cast.people().
        spec_fake = _peddler(npc="DIR_NPC_9", name="Стен")
        fake_rec = json.dumps(
            {"op": NPC, "spec": spec_fake.model_dump(exclude_none=True), "person": GARET.model_dump()}
        )
        monkeypatch.setattr(store, "patches", lambda _branch: [fake_rec])
        assert [c.npc for c in patches.characters()] == ["DIR_NPC_9"]
        assert "DIR_NPC_9" in cast.people()
        monkeypatch.undo()

        # Instance-level monkeypatch on cast.characters falls back cleanly in get() and next_id().
        monkeypatch.setattr(cast, "characters", lambda: [NpcSpec.model_validate(spec_fake.model_dump())])
        assert cast.get("DIR_NPC_9") is not None and cast.get("DIR_NPC_9").name == "Стен"
        assert cast.next_id() == "DIR_NPC_1"
        monkeypatch.undo()

        # Persisted malformed program op with unhashable `part` must not break StoryPatches readers.
        bad_part_op = {"op": "program", "node": "DIA_BAD_PART", "part": ["unhashable"], "steps": []}
        store.add_patch("A", json.dumps(bad_part_op, ensure_ascii=False))
        assert bad_part_op in patches.ops()
        assert amends.patches_nodes() == {"DIR_AMENDS_PAY_1"}
        assert consequences._current() == {
            ("DIA_LOBART_BUYCLOTHES", "information"): None,
            ("DIA_LOBART_BUYCLOTHES", "condition"): [{"do": "return", "value": ["int", 1]}],
            ("DIA_DEFAULT_PART", "information"): [{"do": "return"}],
        }

        # Instance-level monkeypatch on patches.cast invalidates Cast.people() even when
        # version == cast_version.
        fresh_cast_store = MemoryStore(":memory:")
        fresh_cast_patches = StoryPatches(link, fresh_cast_store)
        fresh_cast = Cast(link, fresh_cast_patches)
        assert fresh_cast.people() == {}
        assert fresh_cast_patches.version == fresh_cast_patches.cast_version
        spec_mp = _peddler(npc="DIR_NPC_8", name="Кай")
        mp_record = {
            "op": NPC,
            "spec": spec_mp.model_dump(exclude_none=True),
            "person": GARET.model_dump(),
        }
        monkeypatch.setattr(fresh_cast_patches, "cast", lambda: [mp_record])
        assert "DIR_NPC_8" in fresh_cast.people()
        fresh_cast_store.close()
        monkeypatch.undo()

        # Plain stub memory and stub patches work cleanly without MemoryStore/StoryPatches fast paths.
        stub_mem = SimpleNamespace(
            patches=lambda _b: [json.dumps(HIDE_WORK)],
            ensure_branch=lambda *_a, **_kw: 0,
            add_patch=lambda *_a, **_kw: 1,
        )
        stub_story = StoryPatches(link, stub_mem)  # type: ignore[arg-type]
        assert stub_story.ops() == [HIDE_WORK]
        assert stub_story.disabled_dialogs() == frozenset({"DIA_LOBART_WORKNOW"})

        stub_patches = SimpleNamespace(
            static=[HIDE_MORE],
            ops=lambda: [HIDE_WORK],
            version=1,
            cast=lambda: [],
            characters=lambda: [],
        )
        stub_knowledge = Knowledge(link, graph, stub_patches)  # type: ignore[arg-type]
        assert stub_knowledge._disabled() == {"DIA_LOBART_MOREWORK", "DIA_LOBART_WORKNOW"}
        assert applied_patches(stub_patches) == Patches.of([HIDE_WORK])

        clean_store.close()
        await amends.close()
        await consequences.close()
    store.close()

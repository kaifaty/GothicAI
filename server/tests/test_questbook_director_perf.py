import json
from types import SimpleNamespace
from typing import Any

from gothic_ai import questbook
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.memory import MemoryStore
from gothic_ai.questbook import (
    BLAME,
    Goal,
    Progress,
    Quest,
    Stage,
    done_node,
    goal_id,
    goal_node,
    stage_var,
)
from gothic_ai.story import (
    QUEST,
    StoryPatches,
    patch_var_names,
    patch_vars,
    told_dialogs,
)
from gothic_ai.validator import LOG_RUNNING, Patches, WorldState
from tests.fake_game import FakeGame, connected
from tests.test_authoring import graph  # noqa: F401 - pytest fixture
from tests.test_dialogue import _until
from tests.test_director import HILDA, LOBART, NAMES
from tests.test_questbook import _book, _quest, _talk


async def test_story_patches_told_dialogs_patch_vars_and_quest_version(monkeypatch):
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    try:
        async with connected(fake) as link:
            patches = StoryPatches(link, store)
            await _until(lambda: len(fake.graph) == 1)

            v0, qv0 = patches.version, patches.quest_version
            assert patches.told_dialogs() == frozenset()
            assert patches.patch_var_names() == frozenset()
            assert patches.patch_vars() == {}

            # Non-QUEST ops advance version, NOT quest_version; told/remove_node/vars match Patches.of.
            await patches.apply({"op": "told", "node": "dir_q1_s1_g1"})
            await patches.apply({"op": "told", "node": "DIR_Q1_DONE"})
            await patches.apply({"op": "vars", "vars": {"dir_q1": 1, "DIR_FLAG": 7}})
            await patches.apply({"op": "vars", "vars": {"DIR_Q1": 99, "DIR_Q2": 0}})
            assert patches.version > v0
            assert patches.quest_version == qv0
            assert patches.told_dialogs() == frozenset(Patches.of(patches.ops()).told)
            assert patches.told_dialogs() == frozenset({"DIR_Q1_S1_G1", "DIR_Q1_DONE"})
            assert patches.patch_var_names() == frozenset({"DIR_Q1", "DIR_FLAG", "DIR_Q2"})

            pv_snap = patches.patch_vars()
            assert pv_snap == Patches.of(patches.ops()).vars == {
                "DIR_Q1": 1,
                "DIR_FLAG": 7,
                "DIR_Q2": 0,
            }
            pv_snap["DIR_HACK"] = 1
            assert "DIR_HACK" not in patches.patch_vars()

            # remove_node discards from told_dialogs (matching Patches._apply_in_place).
            await patches.apply({"op": "remove_node", "node": "DIR_Q1_S1_G1"})
            assert patches.told_dialogs() == frozenset({"DIR_Q1_DONE"})
            assert patches.told_dialogs() == frozenset(Patches.of(patches.ops()).told)

            # Direct add_patch with nested mutable value stays isolated on every patch_vars() call.
            store.add_patch("A", json.dumps({"op": "vars", "vars": {"DIR_NESTED": {"items": [1, 2]}}}))
            nested_copy = patches.patch_vars()
            nested_copy["DIR_NESTED"]["items"].append(999)
            assert patches.patch_vars()["DIR_NESTED"] == {"items": [1, 2]}
            assert "DIR_NESTED" in patches.patch_var_names()

            # QUEST record bumps quest_version.
            qv_before_quest = patches.quest_version
            await patches.make({"op": QUEST, "quest": _quest().to_dict()}, [])
            assert patches.quest_version > qv_before_quest

            # Direct MemoryStore.add_patch updates told_dialogs, patch_vars, and quest_version.
            saved_seq = store.head("A")
            qv_before_direct = patches.quest_version
            store.add_patch("A", json.dumps({"op": "told", "node": "DIR_DIRECT_TOLD"}))
            store.add_patch("A", json.dumps({"op": "vars", "vars": {"DIR_Q4": 2}}))
            assert patches.quest_version > qv_before_direct
            assert "DIR_DIRECT_TOLD" in patches.told_dialogs()
            assert patches.patch_vars()["DIR_Q4"] == 2
            assert "DIR_Q4" in patches.patch_var_names()

            # CoW rollback to saved_seq drops the direct patches cleanly.
            graphs_before = len(fake.graph)
            await fake.send(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load")
            await _until(lambda: len(fake.graph) > graphs_before and patches.branch == "B")
            assert "DIR_DIRECT_TOLD" not in patches.told_dialogs()
            assert "DIR_Q4" not in patches.patch_vars()
            assert "DIR_Q4" not in patches.patch_var_names()

            # branch = None returns empty views without error.
            patches.branch = None
            assert patches.told_dialogs() == frozenset()
            assert patches.patch_var_names() == frozenset()
            assert patches.patch_vars() == {}

            # Instance-monkeypatched patches.ops and stub fallback work cleanly.
            patches.branch = "B"
            custom = [
                {"op": "told", "node": "DIR_MP_TOLD"},
                {"op": "vars", "vars": {"DIR_MP_VAR": 11}},
            ]
            monkeypatch.setattr(patches, "ops", lambda: list(custom))
            assert told_dialogs(patches) == frozenset({"DIR_MP_TOLD"})
            assert patch_var_names(patches) == frozenset({"DIR_MP_VAR"})
            assert patch_vars(patches) == {"DIR_MP_VAR": 11}
            monkeypatch.undo()

            stub = SimpleNamespace(ops=lambda: list(custom))
            assert told_dialogs(stub) == frozenset({"DIR_MP_TOLD"})
            assert patch_var_names(stub) == frozenset({"DIR_MP_VAR"})
            assert patch_vars(stub) == {"DIR_MP_VAR": 11}
    finally:
        store.close()


async def test_questbook_incremental_index_parity_rollback_mutation_and_fast_paths(
    graph, monkeypatch  # noqa: F811
):
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    link_cm, book, patches, chronicle = await _book(fake, store, graph)
    try:
        q1 = _quest(
            id="DIR_Q1",
            repairs=[{"goal": "DIR_Q1_S3G1", "dead": HILDA, "npc": LOBART, "reason": "передано"}],
        )
        q2 = Quest(
            id="DIR_Q2",
            giver=LOBART,
            title="Найти вора",
            give=_talk("Кто украл?"),
            stages=[
                Stage("Узнать, кто украл.", [Goal(BLAME, npc=LOBART, crime="crime_1", journal="Виновник.")]),
                Stage("Сказать Лобарту.", [Goal("talk", npc=LOBART, talk=_talk("Всё готово."))]),
            ],
            done_journal="Вор найден.",
            asked="найти вора.",
            names={LOBART: "Лобарт"},
        )
        q3 = _quest(id="DIR_Q3", giver=HILDA, title="Сорванный квест")

        await patches.make(
            [
                {"op": QUEST, "quest": q1.to_dict()},
                {"op": QUEST, "quest": q2.to_dict()},
                {"op": QUEST, "quest": q3.to_dict()},
            ],
            [
                {"op": "vars", "vars": {"DIR_Q1": 0, "DIR_Q2": 0, "DIR_Q3": 0}},
                {"op": "told", "node": goal_node(goal_id(q1, 1, 1))},
            ],
        )

        # Record facts covering all indexed fact kinds.
        chronicle.record({"fact": "blamed", "id": "b_early", "crime": "crime_1", "npc": LOBART})
        chronicle.record({"fact": "story_quest_given", "id": "DIR_Q1"})
        chronicle.record({"fact": "story_quest_stage", "id": "DIR_Q1", "stage": 2})
        chronicle.record({"fact": "triggered", "id": goal_id(q1, 1, 1), "count": 1})
        chronicle.record({"fact": "story_quest_goal", "id": "DIR_Q1", "goal": goal_id(q1, 2, 1)})
        chronicle.record(
            {
                "fact": "quest_terms",
                "quest": "DIR_Q1",
                "npc": HILDA,
                "drop": [goal_id(q1, 2, 1)],
                "why": "ладно",
            }
        )
        chronicle.record({"fact": "story_quest_given", "id": "DIR_Q2"})
        chronicle.record({"fact": "story_quest_given", "id": "DIR_Q3"})
        chronicle.record({"fact": "story_quest_failed", "id": "DIR_Q3"})
        chronicle.record({"fact": "repair", "quest": "DIR_Q3", "kind": "close"})
        chronicle.record({"fact": "npc_crime", "id": "npc_crime_42"})

        state = WorldState(
            vars={"DIR_Q1": LOG_RUNNING, stage_var(q1): 2, "DIR_Q2": LOG_RUNNING, stage_var(q2): 1},
            npcs={**{n: "alive" for n in NAMES}, HILDA: "dead"},
        )

        # Snapshot indexed outputs, then compare 1:1 against unindexed fallback (Chronicle.facts monkeypatch).
        idx_snapshot = {
            "p1": book.progress("DIR_Q1"),
            "p2": book.progress("DIR_Q2"),
            "p3": book.progress("DIR_Q3"),
            "p_missing": book.progress("DIR_MISSING"),
            "next_id": book.next_id(),
            "dead_ends": book.dead_ends(state),
            "sit_hilda": book.situation(HILDA),
            "sit_lobart": book.situation(LOBART),
            "sit_none": book.situation("NONE_100_XARDAS"),
            "tools_hilda": book.tools(HILDA),
            "tools_lobart": book.tools(LOBART),
            "tools_none": book.tools("NONE_100_XARDAS"),
            "done_q1": book._done_goals(q1),
            "rem_q1": book._removable(q1),
            "terms_q1": book._terms(q1),
            "npc_crimes": (await book.ground(q1)).npc_crimes,
        }
        assert idx_snapshot["p1"] == Progress("given", 2)
        assert idx_snapshot["p3"] == Progress("failed", 1)
        assert idx_snapshot["p_missing"] == Progress("open", 0)
        assert idx_snapshot["next_id"] == "DIR_Q4"
        assert "npc_crime_42" in idx_snapshot["npc_crimes"]
        assert idx_snapshot["sit_hilda"] is not None and "in time" not in idx_snapshot["sit_hilda"]

        orig_facts = Chronicle.facts
        monkeypatch.setattr(Chronicle, "facts", lambda self, kind=None: orig_facts(self, kind))
        assert questbook._uses_default_chronicle(chronicle) is False
        assert book.progress("DIR_Q1") == idx_snapshot["p1"]
        assert book.progress("DIR_Q2") == idx_snapshot["p2"]
        assert book.progress("DIR_Q3") == idx_snapshot["p3"]
        assert book.progress("DIR_MISSING") == idx_snapshot["p_missing"]
        assert book.next_id() == idx_snapshot["next_id"]
        assert book.dead_ends(state) == idx_snapshot["dead_ends"]
        assert book.situation(HILDA) == idx_snapshot["sit_hilda"]
        assert book.situation(LOBART) == idx_snapshot["sit_lobart"]
        assert book.situation("NONE_100_XARDAS") == idx_snapshot["sit_none"]
        assert book.tools(HILDA) == idx_snapshot["tools_hilda"]
        assert book.tools(LOBART) == idx_snapshot["tools_lobart"]
        assert book.tools("NONE_100_XARDAS") == idx_snapshot["tools_none"]
        assert book._done_goals(q1) == idx_snapshot["done_q1"]
        assert book._removable(q1) == idx_snapshot["rem_q1"]
        assert book._terms(q1) == idx_snapshot["terms_q1"]
        assert (await book.ground(q1)).npc_crimes == idx_snapshot["npc_crimes"]
        monkeypatch.undo()
        assert questbook._uses_default_chronicle(chronicle) is True

        # Returned Progress and _terms/_done_goals copies are isolated from internal index state.
        mut_p = book.progress("DIR_Q1")
        mut_p.state = "obsolete"
        mut_p.stage = 99
        assert book.progress("DIR_Q1") == Progress("given", 2)
        terms = book._terms(q1)
        terms.clear()
        assert len(book._terms(q1)) == 1

        # Warm steady-state: 0 Chronicle.entries scans, 0 Patches.of replays, and 0 Quest.of
        # re-parses across non-QUEST ops (e.g. DialogChosen -> "told") and unrelated NPC turns!
        await _until(lambda: not book._blame_tasks)
        orig_entries = Chronicle.entries
        entries_calls = 0

        def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            if self is chronicle:
                entries_calls += 1
            return orig_entries(self, kind)

        orig_patches_of = Patches.of
        patches_of_calls = 0

        def spy_patches_of(ops_iter: Any) -> Patches:
            nonlocal patches_of_calls
            patches_of_calls += 1
            return orig_patches_of(ops_iter)

        orig_quest_of = Quest.of
        quest_of_calls = 0

        def spy_quest_of(data: dict[str, Any]) -> Quest:
            nonlocal quest_of_calls
            quest_of_calls += 1
            return orig_quest_of(data)

        monkeypatch.setattr(Chronicle, "entries", spy_entries)
        monkeypatch.setattr(Patches, "of", staticmethod(spy_patches_of))
        monkeypatch.setattr(Quest, "of", staticmethod(spy_quest_of))

        # Warm once, then verify 0 calls across repeated turns + a non-QUEST "told" patch.
        _ = book.all()
        entries_calls = patches_of_calls = quest_of_calls = 0
        for _ in range(4):
            assert book.progress("DIR_Q1") == Progress("given", 2)
            assert book.next_id() == "DIR_Q4"
            assert book.dead_ends(state) == idx_snapshot["dead_ends"]
            assert book.situation(HILDA) == idx_snapshot["sit_hilda"]
            assert book.tools(HILDA) == idx_snapshot["tools_hilda"]
            assert book.tools("NONE_100_XARDAS") == []
            assert book.situation("NONE_100_XARDAS") is None
        await patches.apply({"op": "told", "node": done_node(q1)})
        assert book.dead_ends(state) == []
        assert entries_calls == 0
        assert patches_of_calls == 0
        assert quest_of_calls == 0
        monkeypatch.undo()

        # _settle_blame: early blamed fact (before story_quest_given) is ignored; a later one settles!
        fake.vars["DIR_Q2"] = LOG_RUNNING
        fake.vars[stage_var(q2)] = 1
        fake.vars[goal_id(q2, 1, 1)] = 0
        await book._settle_blame([q2])
        assert not any(f.get("id") == "DIR_Q2" for f in chronicle.facts("story_quest_goal"))

        chronicle.record({"fact": "blamed", "id": "b_after", "crime": "crime_1", "npc": LOBART})
        await book._settle_blame([q2])
        await _until(lambda: not book._blame_tasks)
        goals_q2 = [f for f in chronicle.facts("story_quest_goal") if f.get("id") == "DIR_Q2"]
        assert len(goals_q2) == 1 and goals_q2[0]["blamed"] == "b_after"

        # Direct MemoryStore.add_fact updates _QuestIndex; CoW branch rollback drops it cleanly.
        saved_seq = store.head("A")
        store.add_fact("A", json.dumps({"fact": "story_quest_done", "id": "DIR_Q1"}))
        assert book.progress("DIR_Q1") == Progress("done", 2)

        await fake.send(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load")
        await _until(lambda: chronicle.branch == "B" and patches.branch == "B")
        assert book.progress("DIR_Q1") == Progress("given", 2)

        # Instance-monkeypatched patches.records invalidates book.all() even when version == quest_version.
        fresh_store = MemoryStore(":memory:")
        fresh_fake = FakeGame(branch="A")
        fresh_cm, fresh_book, fresh_patches, _ = await _book(fresh_fake, fresh_store, graph)
        try:
            assert fresh_book.all() == {}
            assert fresh_patches.version == fresh_patches.quest_version
            q_mp = _quest(id="DIR_Q9", title="Патч")
            monkeypatch.setattr(
                fresh_patches, "records", lambda kind: [{"op": QUEST, "quest": q_mp.to_dict()}]
            )
            assert list(fresh_book.all()) == ["DIR_Q9"]
            monkeypatch.undo()
            assert fresh_book.all() == {}
        finally:
            await fresh_book.close()
            await fresh_cm.__aexit__(None, None, None)
            fresh_store.close()

        # ground() reads npc_crimes AFTER `await director.story()` (preserving original await ordering).
        orig_dir_story = book.director.story

        async def story_that_records_crime():
            result = await orig_dir_story()
            chronicle.record({"fact": "npc_crime", "id": "npc_crime_during_story"})
            return result

        monkeypatch.setattr(book.director, "story", story_that_records_crime)
        q_vanilla = _quest(id="DIR_QV", requires=["MIS_LOBART_RUEBEN"])
        ground_after_story = await book.ground(q_vanilla)
        assert "npc_crime_during_story" in ground_after_story.npc_crimes
        monkeypatch.undo()

        # Malformed persisted rows (isolated from legacy fallback) must not break _QuestIndex queries.
        store.add_fact("B", json.dumps({"fact": "story_quest_stage", "id": "DIR_BAD", "stage": "nan"}))
        store.add_fact("B", json.dumps({"fact": "story_quest_given", "id": ["bad"]}))
        store.add_fact("B", json.dumps({"fact": "triggered", "id": "T_BAD", "count": "bad"}))
        store.add_fact("B", json.dumps({"fact": "npc_crime"}))
        assert book.progress("DIR_Q1") == Progress("given", 2)
        assert "npc_crime_42" in (await book.ground(q1)).npc_crimes
        assert book._done_goals(q1) is not None
    finally:
        await book.close()
        await link_cm.__aexit__(None, None, None)
        store.close()


async def test_director_uses_applied_patches_without_repeated_replays(graph, monkeypatch):  # noqa: F811
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    link_cm, book, patches, _chronicle = await _book(fake, store, graph)
    director = book.director
    try:
        director.book = book
        await patches.make(
            {"op": QUEST, "quest": _quest(id="DIR_Q1").to_dict()},
            [
                {"op": "disable", "node": "DIA_LOBART_WORKNOW"},
                {"op": "vars", "vars": {"DIR_Q1": 1}},
                {"op": "told", "node": "DIR_Q1_S1_G1"},
            ],
        )

        orig_patches_of = Patches.of
        patches_of_calls = 0

        def spy_patches_of(ops_iter: Any) -> Patches:
            nonlocal patches_of_calls
            patches_of_calls += 1
            return orig_patches_of(ops_iter)

        monkeypatch.setattr(Patches, "of", staticmethod(spy_patches_of))

        s1 = await director.story()
        assert patches_of_calls == 1
        s2 = await director.story()
        s3 = await director._fresh_story("DIR_Q1")
        assert patches_of_calls == 1
        assert s1.patches == s2.patches == s3.patches == orig_patches_of(patches.ops())
        assert s1.patches is not s2.patches
        assert s2.patches is not s3.patches

        # Instance-monkeypatched patches.ops cleanly bypasses applied_patches cache in director.story().
        monkeypatch.setattr(patches, "ops", lambda: [{"op": "disable", "node": "DIA_OVERRIDE"}])
        s4 = await director.story()
        assert s4.patches.disabled == {"DIA_OVERRIDE"}
        monkeypatch.undo()
    finally:
        await book.close()
        await link_cm.__aexit__(None, None, None)
        store.close()

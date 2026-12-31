"""Parity, WAL/raw-SQL safety, and scale fast-path tests for fates.py & memory.py (#3356)."""

from __future__ import annotations

import json
import sqlite3
from pathlib import Path
from typing import Any

from gothic_ai import fates as fates_module
from gothic_ai.fates import _feats, _lineage, _root, collect_fates
from gothic_ai.memory import MemoryStore
from gothic_ai.protocol import ChronicleEnd, ChronicleFeat, ChronicleFork


def _record(store: MemoryStore, branch: str = "A", **fact: Any) -> int:
    return store.add_fact(branch, json.dumps(fact, ensure_ascii=False))


def _award(store: MemoryStore, feat_id: str, branch: str = "A", **changes: Any) -> int:
    return _record(
        store,
        branch,
        **{
            "fact": "feat",
            "id": feat_id,
            "title": f"Feat {feat_id}",
            "text": f"Text for {feat_id}.",
            "category": "gold",
            "chapter": 1,
            "day": 2,
            **changes,
        },
    )


def _end(store: MemoryStore, branch: str = "A", **changes: Any) -> int:
    return _record(
        store,
        branch,
        **{
            "fact": "fate_end",
            "kind": "death",
            "title": "Конец пути",
            "text": "Здесь путь героя оборвался.",
            "name": "Волк",
            "chapter": 2,
            "day": 9,
            **changes,
        },
    )


def _legacy_collect_fates(
    memory: MemoryStore, branch: str | None, *, art_root: Path
) -> tuple[list[ChronicleFeat], list[ChronicleFork]]:
    """Exact pre-#3356 reference implementation using branches(), feat_facts(), fact_clock()."""
    if branch is None:
        return [], []
    branches = {info.id: info for info in memory.branches()}
    if branch not in branches:
        return [], []
    current = _lineage(branch, branches)
    root = _root(current, branches)
    entries = [
        (seq, created, json.loads(content)) for seq, created, content in memory.feat_facts(branch)
    ]
    fate = [feat for _, _, feat in _feats(entries, art_root, set())]
    if root is None:
        return fate, []
    kept = {feat.id for feat in fate}
    seen_ends = {
        (created, json.dumps(fact, sort_keys=True))
        for _, created, fact in entries if fact.get("fact") == "fate_end"
    }
    ends: dict[tuple[str, int], list[tuple[float, ChronicleEnd]]] = {}
    others: dict[str, tuple[tuple[str, int], float, int, ChronicleFeat]] = {}
    for other in branches:
        if other == branch:
            continue
        lineage = _lineage(other, branches)
        if _root(lineage, branches) != root:
            continue
        common = next(ancestor for ancestor in lineage if ancestor in current)
        cutoff = min(current[common], lineage[common])
        while branches[common].parent is not None and cutoff <= branches[common].parent_seq:
            common = branches[common].parent
        key = common, cutoff
        entries = [
            (seq, created, json.loads(content)) for seq, created, content in memory.feat_facts(other)
        ]
        deeds = _feats(entries, art_root, kept)
        for seq, created, feat in deeds:
            if feat.id not in others:
                others[feat.id] = key, created, seq, feat
            elif feat.epilogue and not others[feat.id][3].epilogue:
                old_key, old_created, old_seq, old_feat = others[feat.id]
                others[feat.id] = (
                    old_key, old_created, old_seq, old_feat.model_copy(update={"epilogue": feat.epilogue}),
                )
        if any(others[feat.id][0] == key for _, _, feat in deeds):
            for _, created, fact in entries:
                if fact.get("fact") != "fate_end":
                    continue
                identity = created, json.dumps(fact, sort_keys=True)
                if identity in seen_ends:
                    continue
                seen_ends.add(identity)
                ends.setdefault(key, []).append((created, ChronicleEnd(
                    **{field: fact[field] for field in ("kind", "title", "text", "name", "chapter", "day")},
                )))
    grouped: dict[tuple[str, int], list[tuple[float, int, ChronicleFeat]]] = {}
    for key, created, seq, feat in others.values():
        grouped.setdefault(key, []).append((created, seq, feat))
    depth = {ancestor: i for i, ancestor in enumerate(reversed(current))}
    forks = []
    for (common, cutoff), feats in sorted(
        grouped.items(), key=lambda item: (depth[item[0][0]], item[0][1]), reverse=True,
    ):
        chapter, day = memory.fact_clock(common, cutoff)
        forks.append(ChronicleFork(
            chapter=chapter, day=day,
            feats=[feat for _, _, feat in sorted(feats, key=lambda item: item[:2])],
            ends=[end for _, end in sorted(ends.get((common, cutoff), []), key=lambda item: item[0])],
        ))
    return fate, forks


def test_collect_fates_and_memory_exact_parity_including_cow_legacy_and_wal(
    tmp_path: Path, monkeypatch: Any
) -> None:
    art_root = tmp_path / "art"
    categories = tmp_path / "categories"
    (art_root / "shared").mkdir(parents=True)
    (art_root / "shared" / "engraving.jpg").write_bytes(b"own")
    (categories / "gold").mkdir(parents=True)
    (categories / "gold" / "icon.png").write_bytes(b"icon")
    (categories / "combat").mkdir(parents=True)
    (categories / "combat" / "engraving.jpg").write_bytes(b"combat-eng")
    monkeypatch.setattr(fates_module, "CATEGORY_ICONS", categories)

    db_path = tmp_path / "fates_parity.sqlite3"
    store = MemoryStore(db_path)
    try:
        store.ensure_branch("A")
        store.append("A", "LOBART", "user", "Привет.")
        _award(store, "shared", "A", category="gold", day=1)
        _record(store, "A", fact="chapter", value=2, day=3)
        early = _record(store, "A", fact="visited", place="FARM", day=4)
        later = _record(store, "A", fact="visited", place="CITY", day=6)
        _award(store, "late_a", "A", category="combat", chapter=2, day=7)
        _end(store, "A", day=8)

        # Fork B from later; fork C from B before B's own fork (collapses to A, early).
        store.ensure_branch("B", "A", later)
        store.append("B", "HILDA", "user", "Как дела?")
        b_deed = _award(store, "b_deed", "B", category="combat", day=9)
        _record(store, "B", fact="feat_epilogue", feat="b_deed", text="Эпилог B.")
        _end(store, "B", kind="wrath", name="Ксардас", day=10)

        store.ensure_branch("C", "B", early)
        _award(store, "c_deed", "C", category="gold", day=5)

        # Child D copies B's deed and reveals its epilogue + adds a new deed & ending.
        store.ensure_branch("D", "B", b_deed)
        _record(store, "D", fact="feat_epilogue", feat="b_deed", text="Эпилог B.")
        _record(store, "D", fact="feat_epilogue_shown", feat="b_deed")
        _award(store, "d_deed", "D", category="word", day=11)
        _end(store, "D", kind="finale", name="", day=12)

        # Branch with no new deeds + empty branch + unknown-parent branch + unrelated playthrough.
        store.ensure_branch("NO_DEEDS", "A", store.head("A"))
        _record(store, "NO_DEEDS", fact="visited", place="PORT", day=13)
        store.ensure_branch("EMPTY", "A", 0)
        store.ensure_branch("ORPHAN", "MISSING_PARENT", 5)
        _award(store, "orphan_deed", "ORPHAN")
        store.ensure_branch("OTHER_GAME")
        store.append("OTHER_GAME", "XARDAS", "assistant", "Другая игра.")
        _award(store, "foreign", "OTHER_GAME")
        _end(store, "OTHER_GAME")

        # Raw SQL fact row with npc != '*' must still set day in fact_clock/fact_clocks/collect_fates.
        raw_day_seq = store.head("A") + 1
        with sqlite3.connect(db_path) as raw:
            raw.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES ('A', ?, 'RAW_NPC', 'fact', NULL, ?, NULL, NULL, ?)",
                (raw_day_seq, json.dumps({"fact": "custom", "day": 77}), 50.0),
            )
        store.ensure_branch("RAW_DAY_FORK", "A", raw_day_seq)
        _award(store, "raw_day_deed", "RAW_DAY_FORK", day=78)
        assert store.fact_clock("A", raw_day_seq) == (2, 77)
        assert store.fact_clocks([("A", raw_day_seq)])[("A", raw_day_seq)] == (2, 77)

        # Insert a legacy cow=0 branch with copied rows + a cow=1 child of that legacy branch.
        with sqlite3.connect(db_path) as raw:
            raw.execute(
                "INSERT INTO branches (id, parent, parent_seq, created, cow, cow_seq) "
                "VALUES ('LEGACY_E', 'A', ?, ?, 0, 0)",
                (early, 9999999999.0),
            )
            raw.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES ('LEGACY_E', 1, 'LOBART', 'message', 'user', 'Старое', NULL, NULL, 1.0)"
            )
            raw.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES ('LEGACY_E', 2, '*', 'fact', NULL, ?, NULL, NULL, 2.0)",
                (json.dumps({
                    "fact": "feat", "id": "legacy_deed", "title": "Legacy",
                    "text": "Copied.", "category": "gold", "chapter": 1, "day": 4,
                }),),
            )
        store.ensure_branch("LEGACY_CHILD", "LEGACY_E", 2)
        _award(store, "legacy_child_deed", "LEGACY_CHILD", day=6)

        # Verify branches() head and npc counts match exact per-slice semantics and don't populate _lineages.
        store._lineages.clear()
        branch_infos = store.branches()
        assert store._lineages == {}
        for info in branch_infos:
            assert info.head == store.head(info.id), info.id
            expected_npcs: set[str] = set()
            for s_branch, lo, hi in store._lineage_slices(info.id):
                rows = store._db.execute(
                    "SELECT DISTINCT npc FROM events WHERE branch=? AND npc != '*' AND seq>? AND seq<=?",
                    (s_branch, lo, hi),
                ).fetchall()
                expected_npcs.update(r[0] for r in rows)
            assert info.npcs == len(expected_npcs), info.id

        all_branches = [b.id for b in branch_infos]
        for b in (*all_branches, "NONEXISTENT", None):
            opt_fate, opt_forks = collect_fates(store, b, art_root=art_root)
            ref_fate, ref_forks = _legacy_collect_fates(store, b, art_root=art_root)
            assert opt_fate == ref_fate, b
            assert opt_forks == ref_forks, b
            if b == "A":
                assert any(
                    fk.chapter == 2 and fk.day == 77 and any(f.id == "raw_day_deed" for f in fk.feats)
                    for fk in opt_forks
                )

        # Verify fact_clocks() matches individual fact_clock() across all cutoffs (including raw npc != '*').
        clock_queries = [
            ("A", 0), ("A", early), ("A", later), ("A", raw_day_seq), ("B", b_deed), ("LEGACY_E", 2),
        ]
        batched = store.fact_clocks(clock_queries)
        for q in clock_queries:
            assert batched[q] == store.fact_clock(*q), q

        # On file-backed DBs, SQL trace includes PRAGMA data_version alongside SELECT queries.
        file_sql: list[str] = []
        store._db.set_trace_callback(file_sql.append)
        try:
            collect_fates(store, "A", art_root=art_root)
        finally:
            store._db.set_trace_callback(None)
        file_pragmas = [q for q in file_sql if q.lstrip().upper().startswith("PRAGMA")]
        file_selects = [q for q in file_sql if not q.lstrip().upper().startswith("PRAGMA")]
        assert len(file_pragmas) >= 1
        assert not any("npc != '*'" in q for q in file_selects), file_selects

        # Verify external WAL writer & rollback invalidation: raw SQL write is immediately visible.
        with sqlite3.connect(db_path) as writer:
            writer.execute(
                "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                "VALUES ('C', ?, '*', 'fact', NULL, ?, NULL, NULL, ?)",
                (
                    store.head("C") + 1,
                    json.dumps({
                        "fact": "feat", "id": "wal_deed", "title": "WAL",
                        "text": "External.", "category": "gold", "chapter": 2, "day": 14,
                    }),
                    100.0,
                ),
            )
        opt_after, opt_forks_after = collect_fates(store, "A", art_root=art_root)
        ref_after, ref_forks_after = _legacy_collect_fates(store, "A", art_root=art_root)
        assert opt_after == ref_after and opt_forks_after == ref_forks_after
        assert any(f.id == "wal_deed" for fork in opt_forks_after for f in fork.feats)

        # Open external transaction + rollback must not poison _lineages cache.
        store._db.execute("BEGIN")
        try:
            store._db.execute(
                "INSERT INTO branches (id, parent, parent_seq, created, cow, cow_seq) "
                "VALUES ('ROLLED_BACK', 'A', ?, ?, 1, ?)",
                (early, 9999999999.5, early),
            )
            assert any(b.id == "ROLLED_BACK" for b in store.branches())
        finally:
            store._db.execute("ROLLBACK")
        assert all(b.id != "ROLLED_BACK" for b in store.branches())
        assert "ROLLED_BACK" not in store._lineages
    finally:
        store.close()


def test_fates_and_memory_scale_fast_path_sql_json_and_stat_counts(
    tmp_path: Path, monkeypatch: Any
) -> None:
    art_root = tmp_path / "art"
    categories = tmp_path / "categories"
    (categories / "gold").mkdir(parents=True)
    (categories / "gold" / "engraving.jpg").write_bytes(b"g-eng")
    (categories / "gold" / "icon.png").write_bytes(b"g-icon")
    monkeypatch.setattr(fates_module, "CATEGORY_ICONS", categories)

    store = MemoryStore(":memory:")
    try:
        store.ensure_branch("A")
        for npc_i in range(10):
            for msg_i in range(20):
                store.append("A", f"NPC_{npc_i}", "user", f"Msg {msg_i}")
        _record(store, "A", fact="chapter", value=2, day=1)
        for n in range(1, 1501):
            if n % 100 == 0:
                _award(store, f"A-{n}", "A", day=n // 100 + 1)
            else:
                _record(store, "A", fact="visited", place="FARM", day=n // 100 + 1)

        current = "A"
        load_heads: dict[str, int] = {}
        for i in range(40):
            child = f"load-{i}"
            store.ensure_branch(child, current, store.head(current) - 25)
            for j in range(40):
                _record(store, child, fact="visited", place=f"P_{i}_{j}", day=20 + i)
            _award(store, f"deed-{i}", child, day=20 + i)
            if i % 5 == 0:
                _end(store, child, day=20 + i)
            load_heads[child] = store.head(child)
            current = child

        # Early-cutoff branches that rewind past their parent's fork into deep ancestors.
        early_a_seq = 500
        store.ensure_branch("rewind-to-A", "load-20", early_a_seq)
        _award(store, "rewind-a-deed", "rewind-to-A", day=90)
        store.ensure_branch("rewind-to-load5", "load-35", load_heads["load-5"] - 30)
        _award(store, "rewind-load5-deed", "rewind-to-load5", day=91)

        # Unrelated playthrough with 20 branches must not inflate SQL or JSON work.
        store.ensure_branch("FOREIGN_0")
        _award(store, "foreign-0", "FOREIGN_0")
        prev_foreign = "FOREIGN_0"
        for i in range(1, 20):
            fb = f"FOREIGN_{i}"
            store.ensure_branch(fb, prev_foreign, store.head(prev_foreign))
            _award(store, f"foreign-{i}", fb)
            prev_foreign = fb

        # 1. Verify MemoryStore.branches() uses 3 SELECTs total and does not populate _lineages.
        store._lineages.clear()
        branch_sql: list[str] = []
        store._db.set_trace_callback(branch_sql.append)
        try:
            all_branches = store.branches()
        finally:
            store._db.set_trace_callback(None)
        branch_selects = [q for q in branch_sql if not q.lstrip().upper().startswith("PRAGMA")]
        assert len(all_branches) == 63
        assert len(branch_selects) == 3, branch_sql
        assert store._lineages == {}

        # 2. Measure SQL, json.loads, and Path.is_file counts on collect_fates() over deep chain + cutoffs.
        store._lineages.clear()
        sql_log: list[str] = []
        loads_count = 0
        orig_loads = json.loads

        def spy_loads(s: Any, *args: Any, **kwargs: Any) -> Any:
            nonlocal loads_count
            loads_count += 1
            return orig_loads(s, *args, **kwargs)

        stat_count = 0
        orig_is_file = Path.is_file

        def spy_is_file(self: Path) -> bool:
            nonlocal stat_count
            stat_count += 1
            return orig_is_file(self)

        monkeypatch.setattr(json, "loads", spy_loads)
        monkeypatch.setattr(Path, "is_file", spy_is_file)
        store._db.set_trace_callback(sql_log.append)
        try:
            opt_fate, opt_forks = collect_fates(store, current, art_root=art_root)
        finally:
            store._db.set_trace_callback(None)

        monkeypatch.setattr(json, "loads", orig_loads)
        monkeypatch.setattr(Path, "is_file", orig_is_file)
        assert store._lineages == {}
        ref_fate, ref_forks = _legacy_collect_fates(store, current, art_root=art_root)
        assert opt_fate == ref_fate
        assert opt_forks == ref_forks

        # Also check exact parity from an early-cutoff branch as the active branch.
        rw_opt_fate, rw_opt_forks = collect_fates(store, "rewind-to-A", art_root=art_root)
        rw_ref_fate, rw_ref_forks = _legacy_collect_fates(store, "rewind-to-A", art_root=art_root)
        assert rw_opt_fate == rw_ref_fate
        assert rw_opt_forks == rw_ref_forks

        expected_fate_ids = [f"A-{n}" for n in range(100, 1500, 100)] + ["deed-39"]
        assert [f.id for f in opt_fate] == expected_fate_ids
        assert all(len(fk.feats) >= 1 for fk in opt_forks)
        expected_fork_feat_ids = {
            "A-1500",
            *(f"deed-{i}" for i in range(39)),
            "rewind-a-deed",
            "rewind-load5-deed",
        }
        actual_fork_feat_ids = {f.id for fk in opt_forks for f in fk.feats}
        assert actual_fork_feat_ids == expected_fork_feat_ids
        assert len(opt_forks) == 42 and sum(len(f.feats) for f in opt_forks) == 42

        # Separate PRAGMA statements explicitly; zero per-NPC scans and O(B) SELECTs (vs >1,600 legacy).
        select_sql = [q for q in sql_log if not q.lstrip().upper().startswith("PRAGMA")]
        assert not any("npc != '*'" in q for q in select_sql), select_sql
        assert len(select_sql) < 120, f"expected O(B) SELECT queries, got {len(select_sql)}"
        # Each unique feat/ending row in this playthrough is json.loads'd once (15 + 40 + 8 + 2 = 65 rows).
        assert loads_count == 65, f"expected 65 json.loads calls, got {loads_count}"
        # Path.is_file: 2 own checks per unique deed (57 * 2 = 114) + 2 fallback checks for 'gold' = 116.
        assert stat_count == 116, f"expected 116 Path.is_file calls, got {stat_count}"

        # 3. Monkeypatching memory.feat_facts falls back cleanly to calling the patched method.
        patched_calls = 0
        orig_feat_facts = store.feat_facts

        def spy_feat_facts(b: str) -> list[tuple[int, float, str]]:
            nonlocal patched_calls
            patched_calls += 1
            return orig_feat_facts(b)

        monkeypatch.setattr(store, "feat_facts", spy_feat_facts)
        fb_fate, fb_forks = collect_fates(store, current, art_root=art_root)
        assert fb_fate == ref_fate and fb_forks == ref_forks
        assert patched_calls == 43
    finally:
        store.close()

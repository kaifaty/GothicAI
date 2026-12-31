"""Read the current save's deeds and the abandoned fates of the same playthrough."""

from __future__ import annotations

import asyncio
import json
from bisect import bisect_right
from collections.abc import Mapping
from pathlib import Path
from typing import Any

from .chronicle import Chronicle, Fact
from .feat_art import DEFAULT_ROOT
from .feats import CATEGORY_ICONS
from .game import GameError, GameLink
from .memory import BranchInfo, MemoryStore, _iter_slices_rev_from_meta, _slices_from_meta
from .protocol import ChronicleCmd, ChronicleEnd, ChronicleFeat, ChronicleFork, ChronicleGet, GameMessage


def _lineage(branch: str, branches: dict[str, BranchInfo]) -> dict[str, int]:
    """The prefix of each ancestor actually inherited by this branch."""
    lineage = {}
    limit = branches[branch].head
    while branch in branches:
        lineage[branch] = limit
        parent = branches[branch]
        if parent.parent is None:
            break
        limit = min(limit, parent.parent_seq)
        branch = parent.parent
    return lineage


def _root(lineage: dict[str, int], branches: dict[str, BranchInfo]) -> str | None:
    root = next(reversed(lineage))
    return root if branches[root].parent is None else None


def _picture(
    root: Path,
    feat: Fact,
    filename: str,
    *,
    _cache: dict[tuple[str, str, str], str] | None = None,
    _fallback_cache: dict[tuple[str, str], str] | None = None,
) -> str:
    feat_id = feat["id"]
    category = feat["category"]
    if _cache is not None:
        key = (feat_id, category, filename)
        if key in _cache:
            return _cache[key]
    own = root / feat_id / filename
    if own.is_file():
        resolved = str(own.resolve())
    else:
        fb_key = (category, filename)
        if _fallback_cache is not None and fb_key in _fallback_cache:
            resolved = _fallback_cache[fb_key]
        else:
            fallback = CATEGORY_ICONS / category / filename
            resolved = str(fallback.resolve()) if fallback.is_file() else ""
            if _fallback_cache is not None:
                _fallback_cache[fb_key] = resolved
    if _cache is not None:
        _cache[(feat_id, category, filename)] = resolved
    return resolved


def _make_feat(
    fact: Fact,
    art_root: Path,
    epilogue: str,
    pic_cache: dict[tuple[str, str, str], str] | None = None,
    fallback_cache: dict[tuple[str, str], str] | None = None,
) -> ChronicleFeat:
    return ChronicleFeat(
        **{key: fact[key] for key in ("id", "title", "text", "category", "chapter", "day")},
        engraving=_picture(
            art_root, fact, "engraving.jpg", _cache=pic_cache, _fallback_cache=fallback_cache
        ),
        icon=_picture(
            art_root, fact, "icon.png", _cache=pic_cache, _fallback_cache=fallback_cache
        ),
        epilogue=epilogue,
    )


def _feats(
    entries: list[tuple[int, float, Fact]],
    art_root: Path,
    excluded: set[str],
    *,
    _pic_cache: dict[tuple[str, str, str], str] | None = None,
    _fallback_cache: dict[tuple[str, str], str] | None = None,
) -> list[tuple[int, float, ChronicleFeat]]:
    epilogues = {f["feat"]: f["text"] for _, _, f in entries if f.get("fact") == "feat_epilogue"}
    shown = {f["feat"] for _, _, f in entries if f.get("fact") == "feat_epilogue_shown"}
    fallback_cache = {} if _fallback_cache is None else _fallback_cache
    return [
        (
            seq,
            created,
            _make_feat(
                fact,
                art_root,
                epilogues.get(fact["id"], "") if fact["id"] in shown else "",
                _pic_cache,
                fallback_cache,
            ),
        )
        for seq, created, fact in entries if fact.get("fact") == "feat" and fact["id"] not in excluded
    ]


_ORIG_BRANCHES = MemoryStore.branches
_ORIG_FEAT_FACTS = MemoryStore.feat_facts
_ORIG_FACT_CLOCK = MemoryStore.fact_clock


def _can_batch_memory(memory: Any) -> bool:
    return (
        isinstance(memory, MemoryStore)
        and getattr(type(memory), "branches", None) is _ORIG_BRANCHES
        and getattr(type(memory), "feat_facts", None) is _ORIG_FEAT_FACTS
        and getattr(type(memory), "fact_clock", None) is _ORIG_FACT_CLOCK
        and "branches" not in memory.__dict__
        and "feat_facts" not in memory.__dict__
        and "fact_clock" not in memory.__dict__
    )


def _entries_for_branch(
    branch: str,
    branch_meta: Mapping[str, tuple[str | None, int, int]],
    parsed_by_branch: Mapping[str, tuple[list[int], list[tuple[int, float, Fact]]]],
) -> list[tuple[int, float, Fact]]:
    out: list[tuple[int, float, Fact]] = []
    for s_branch, lo, hi in _slices_from_meta(branch, branch_meta):
        seqs, rows = parsed_by_branch[s_branch]
        if not seqs:
            continue
        start = bisect_right(seqs, lo)
        stop = bisect_right(seqs, hi)
        if start < stop:
            out.extend(rows[start:stop])
    return out


def collect_fates(
    memory: MemoryStore, branch: str | None, *, art_root: Path = DEFAULT_ROOT,
) -> tuple[list[ChronicleFeat], list[ChronicleFork]]:
    """Return only this playthrough, deduplicating inherited copies of each deed."""
    if branch is None:
        return [], []
    batched = _can_batch_memory(memory)
    branch_meta: dict[str, tuple[str | None, int, int]] | None = None
    if batched:
        branch_infos, branch_meta = memory._branch_topology()
    else:
        branch_infos = memory.branches()
    branches = {info.id: info for info in branch_infos}
    if branch not in branches:
        return [], []
    current = _lineage(branch, branches)
    root = _root(current, branches)

    other_targets: list[tuple[str, tuple[str, int]]] = []
    if root is not None:
        for other in branches:
            if other == branch:
                continue
            lineage = _lineage(other, branches)
            if _root(lineage, branches) != root:
                continue
            common = next(ancestor for ancestor in lineage if ancestor in current)
            cutoff = min(current[common], lineage[common])
            # A load can precede its parent's own fork: those bytes still belong to the ancestor.
            while branches[common].parent is not None and cutoff <= branches[common].parent_seq:
                common = branches[common].parent
            other_targets.append((other, (common, cutoff)))

    parsed_by_branch: dict[str, tuple[list[int], list[tuple[int, float, Fact]]]] | None = None
    if batched and branch_meta is not None:
        needed_max_hi: dict[str, int] = {}
        for target_branch in (branch, *(other for other, _ in other_targets)):
            for s_branch, _lo, hi in _iter_slices_rev_from_meta(target_branch, branch_meta):
                prev_hi = needed_max_hi.get(s_branch)
                if prev_hi is not None and hi <= prev_hi:
                    break
                needed_max_hi[s_branch] = hi
        raw_by_branch = memory._feat_facts_for_branches(needed_max_hi)
        parsed_by_branch = {}
        for s_branch, raw_rows in raw_by_branch.items():
            max_hi = needed_max_hi[s_branch]
            seqs: list[int] = []
            parsed: list[tuple[int, float, Fact]] = []
            for seq, created, content in raw_rows:
                if seq > max_hi:
                    break
                seqs.append(seq)
                parsed.append((seq, created, json.loads(content)))
            parsed_by_branch[s_branch] = (seqs, parsed)
        entries = _entries_for_branch(branch, branch_meta, parsed_by_branch)
    else:
        entries = [
            (seq, created, json.loads(content)) for seq, created, content in memory.feat_facts(branch)
        ]

    pic_cache: dict[tuple[str, str, str], str] = {}
    fallback_cache: dict[tuple[str, str], str] = {}
    fate = [
        feat
        for _, _, feat in _feats(
            entries, art_root, set(), _pic_cache=pic_cache, _fallback_cache=fallback_cache
        )
    ]
    if root is None:
        return fate, []
    kept = {feat.id for feat in fate}
    seen_ends = {
        (created, json.dumps(fact, sort_keys=True))
        for _, created, fact in entries if fact.get("fact") == "fate_end"
    }
    ends: dict[tuple[str, int], list[tuple[float, ChronicleEnd]]] = {}
    # The first copy identifies the original recording; a revealed epilogue in a later copy
    # belongs to the same alternate fate, but never reveals it in the current branch.
    others: dict[str, tuple[tuple[str, int], float, int, ChronicleFeat]] = {}
    for other, key in other_targets:
        if parsed_by_branch is not None and branch_meta is not None:
            entries = _entries_for_branch(other, branch_meta, parsed_by_branch)
        else:
            entries = [
                (seq, created, json.loads(content)) for seq, created, content in memory.feat_facts(other)
            ]
        epilogues: dict[str, str] = {}
        shown: set[str] = set()
        raw_feats: list[tuple[int, float, Fact]] = []
        raw_ends: list[tuple[float, Fact]] = []
        for seq, created, fact in entries:
            kind = fact.get("fact")
            if kind == "feat":
                if fact["id"] not in kept:
                    raw_feats.append((seq, created, fact))
            elif kind == "feat_epilogue":
                epilogues[fact["feat"]] = fact["text"]
            elif kind == "feat_epilogue_shown":
                shown.add(fact["feat"])
            elif kind == "fate_end":
                raw_ends.append((created, fact))
        branch_owns_key = False
        for seq, created, fact in raw_feats:
            feat_id = fact["id"]
            existing = others.get(feat_id)
            if existing is None:
                epilogue = epilogues.get(feat_id, "") if feat_id in shown else ""
                feat = _make_feat(fact, art_root, epilogue, pic_cache, fallback_cache)
                others[feat_id] = key, created, seq, feat
                branch_owns_key = True
            else:
                old_key, old_created, old_seq, old_feat = existing
                if old_key == key:
                    branch_owns_key = True
                if not old_feat.epilogue and feat_id in shown:
                    epilogue = epilogues.get(feat_id, "")
                    if epilogue:
                        others[feat_id] = (
                            old_key,
                            old_created,
                            old_seq,
                            old_feat.model_copy(update={"epilogue": epilogue}),
                        )
        if branch_owns_key and raw_ends:
            for created, fact in raw_ends:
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
    ordered_forks = sorted(
        grouped.items(), key=lambda item: (depth[item[0][0]], item[0][1]), reverse=True,
    )
    clocks = (
        memory.fact_clocks((fork_key for fork_key, _ in ordered_forks), branch_meta=branch_meta)
        if batched and ordered_forks
        else None
    )
    forks = []
    for (common, cutoff), feats in ordered_forks:
        chapter, day = (
            clocks[(common, cutoff)] if clocks is not None else memory.fact_clock(common, cutoff)
        )
        forks.append(ChronicleFork(
            chapter=chapter, day=day,
            feats=[feat for _, _, feat in sorted(feats, key=lambda item: item[:2])],
            ends=[end for _, end in sorted(ends.get((common, cutoff), []), key=lambda item: item[0])],
        ))
    return fate, forks


class Fates:
    def __init__(
        self, link: GameLink, chronicle: Chronicle, *, enabled: bool = True, art_root: Path = DEFAULT_ROOT,
    ) -> None:
        self.link, self.chronicle = link, chronicle
        self.enabled, self.art_root = enabled, art_root
        self._sending: set[asyncio.Task[None]] = set()
        link.listeners.append(self._on_message)

    def read(self, req: str = "") -> ChronicleCmd:
        fate, others = collect_fates(
            self.chronicle.memory, self.chronicle.branch, art_root=self.art_root,
        ) if self.enabled else ([], [])
        return ChronicleCmd(req=req, fate=fate, others=others)

    def _on_message(self, message: GameMessage) -> None:
        if isinstance(message, ChronicleGet):
            task = asyncio.create_task(self._send(self.read(message.req)))
            self._sending.add(task)
            task.add_done_callback(self._sending.discard)

    async def _send(self, response: ChronicleCmd) -> None:
        try:
            await self.link.send(response)
        except GameError:
            pass  # The next request after reconnect reads the branch again.

    async def close(self) -> None:
        self.link.listeners.remove(self._on_message)
        for task in self._sending:
            task.cancel()
        await asyncio.gather(*self._sending, return_exceptions=True)

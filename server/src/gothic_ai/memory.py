"""What npc's remember, per save game: an append-only log in SQLite, branched like the saves themselves.

A *branch* is one line of play. The game starts a new one on "new game" and on every load; a load
branches off the saved branch at the sequence number written into the save, so whatever happened
after that save is forgotten, exactly like in the game world. New branches use copy-on-write
(`branches.cow = 1`), recording their inherited ceiling (`cow_seq`) without duplicating ancestor
rows, while legacy `cow = 0` branches keep their copied rows intact.

Events per npc: dialogue messages (`user` = the hero, `assistant` = the npc, `developer` = notes),
summaries that fold older messages into a short recollection, the npc's intents (JSON, see
executor.py): the latest one is what the npc wants now, and what it saw (JSON, sightings.py). Events of
the branch as a whole: patches of the story graph (story.py), which follow the saves the same way.

A person met under several script names (identity.py) has one memory of talks and sightings: an event keeps
the name it happened under, a read takes those of all his names in order.
"""

from __future__ import annotations

import asyncio
import hashlib
import logging
import os
import re
import sqlite3
import threading
import time
from collections import OrderedDict, defaultdict
from collections.abc import Callable, Iterable, Iterator, Mapping, Set
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

from .embeddings import EmbedClient, EmbedError
from .identity import Identities
from .llm import Message, Role

log = logging.getLogger(__name__)

DEFAULT_PATH = Path(os.environ.get("GOTHIC_AI_DATA", Path.home() / ".local" / "share" / "gothic-ai")) / (
    "memory.sqlite3"
)
LOAD_LIMIT = 100  # newest messages read back for one npc (older ones should be summarized already)
PERSON = "person"  # the role of a summary that folds in the talks under all names of the person
PATCHES = "*"  # the "npc" of story graph patches and facts: they belong to the branch
SEARCH_SCAN = 2000  # how far back a search looks
MEETING_NOTES = ("[You meet the hero again", "[Новая встреча с героем")
SEARCH_NOTES = (
    *MEETING_NOTES,
    "[You ended the conversation",
    "[The hero walked away",
    "[The hero interrupted you",
    "[Ты закончил разговор",
    "[Герой ушёл",
    "[Герой перебил тебя",
)
STEM = 4  # a crude stem for Russian: the first letters of longer words ("драконы" ~ "дракон")
_WORDS = re.compile(r"\w+")
_INF = (1 << 62) - 1
_VEC_CACHE_MAX = 16_384
_MATRIX_CACHE_MAX = 256
_HOT_CACHE_MAX = 16_384
_MISSING = object()

_SCHEMA = """
CREATE TABLE IF NOT EXISTS branches (
    id         TEXT PRIMARY KEY,
    parent     TEXT,
    parent_seq INTEGER NOT NULL DEFAULT 0,
    created    REAL NOT NULL,
    cow        INTEGER NOT NULL DEFAULT 0,
    cow_seq    INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS events (
    branch    TEXT NOT NULL,
    seq       INTEGER NOT NULL,
    npc       TEXT NOT NULL,
    kind      TEXT NOT NULL,          -- message|summary|intent|seen|chest; patch, fact (npc '*': JSON)
    role      TEXT,                   -- message: user | assistant | developer; summary: `PERSON` or none
    content   TEXT NOT NULL,
    covers    INTEGER,                -- summary: messages up to this seq are folded in
    game_time TEXT,
    created   REAL NOT NULL,
    PRIMARY KEY (branch, seq)
);
CREATE INDEX IF NOT EXISTS events_by_npc ON events (branch, npc, seq);
CREATE INDEX IF NOT EXISTS events_by_npc_kind ON events (branch, npc, kind, seq);
CREATE TABLE IF NOT EXISTS vectors (
    hash  TEXT NOT NULL,
    model TEXT NOT NULL,
    vec   BLOB NOT NULL,
    PRIMARY KEY (hash, model)
);
CREATE INDEX IF NOT EXISTS events_by_feat ON events (branch, seq)
WHERE kind='fact'
AND json_extract(content, '$.fact') IN ('feat', 'feat_epilogue', 'feat_epilogue_shown', 'fate_end');
"""


@dataclass(frozen=True)
class Entry:
    seq: int
    role: Role
    content: str

    def message(self) -> Message:
        return Message(self.role, self.content)


@dataclass(frozen=True)
class Recollection:
    seq: int
    role: Role
    content: str
    game_time: str | None


@dataclass
class NpcMemory:
    summary: str = ""
    summary_seq: int = 0  # entries up to this seq are folded into the summary
    entries: list[Entry] = field(default_factory=list)
    intent: str | None = None  # the latest intent, JSON


@dataclass(frozen=True)
class BranchInfo:
    id: str
    parent: str | None
    parent_seq: int
    created: float
    head: int
    npcs: int


@dataclass(frozen=True, slots=True)
class _SearchMatrix:
    before_seq: int
    scan_limit: int
    dim: int
    matrix: np.ndarray
    row_idx: np.ndarray
    seqs: np.ndarray
    recollections: tuple[Recollection, ...]


class MemoryStore:
    def __init__(
        self,
        path: str | Path = DEFAULT_PATH,
        *,
        embeddings: EmbedClient | None = None,
        identities: Identities | None = None,
    ) -> None:
        # who is one person under several script names: talks and sightings are read under all of them and
        # written under the current one; intents and chests stay with the name, they belong to its world
        self.identities = identities or Identities()
        self._identities_ref = self.identities
        self._offload_io = str(path) != ":memory:"
        if self._offload_io:
            Path(path).parent.mkdir(parents=True, exist_ok=True)
        self.path = path
        self.embeddings = embeddings
        self._embedding_npcs: set[tuple[str, str]] = set()
        self._embedding_task: asyncio.Task[None] | None = None
        self._embedding_error_at = float("-inf")
        self._lock = threading.RLock()
        self._own_tx_depth = 0
        self._patch_rev = 0
        self._lineages: dict[str, tuple[tuple[str, int, int], ...]] = {}
        self._branch_heads: dict[str, int] = {}
        self._no_facts_after: dict[str, int] = {}
        self._has_history: OrderedDict[tuple[str, str], bool] = OrderedDict()
        self._intents: OrderedDict[tuple[str, str], str | None] = OrderedDict()
        self._vec_cache: OrderedDict[tuple[str, str], np.ndarray] = OrderedDict()
        self._matrix_cache: OrderedDict[tuple[str, str, str], _SearchMatrix] = OrderedDict()
        self._db = sqlite3.connect(
            str(path), isolation_level=None, check_same_thread=False
        )  # autocommit; explicit transactions guarded by _lock
        self._db.execute("PRAGMA journal_mode=WAL")
        if self._offload_io:
            self._db.execute("PRAGMA synchronous=NORMAL")
        self._db.execute("PRAGMA busy_timeout=5000")
        self._db.execute("PRAGMA temp_store=MEMORY")
        index = self._db.execute(
            "SELECT sql FROM sqlite_master WHERE type='index' AND name='events_by_feat'",
        ).fetchone()
        if index and "'fate_end'" not in index[0]:
            self._db.execute("DROP INDEX events_by_feat")
        self._db.executescript(_SCHEMA)
        branch_cols = {row[1] for row in self._db.execute("PRAGMA table_info(branches)").fetchall()}
        if "cow" not in branch_cols:
            self._db.execute("ALTER TABLE branches ADD COLUMN cow INTEGER NOT NULL DEFAULT 0")
        if "cow_seq" not in branch_cols:
            self._db.execute("ALTER TABLE branches ADD COLUMN cow_seq INTEGER NOT NULL DEFAULT 0")
        self._tracked_changes = self._db.total_changes
        self._data_version: int | None = self._read_data_version() if self._offload_io else None

    def _read_data_version(self) -> int:
        row = self._db.execute("PRAGMA data_version").fetchone()
        return int(row[0]) if row else 0

    def _clear_event_caches(self) -> None:
        self._patch_rev += 1
        self._lineages.clear()
        self._branch_heads.clear()
        self._no_facts_after.clear()
        self._has_history.clear()
        self._intents.clear()
        self._matrix_cache.clear()

    def _invalidate_branch(self, branch: str) -> None:
        self._patch_rev += 1
        self._lineages.pop(branch, None)
        self._branch_heads.pop(branch, None)
        self._no_facts_after.pop(branch, None)
        for cache in (self._has_history, self._intents, self._matrix_cache):
            stale = [key for key in cache if key[0] == branch]
            for key in stale:
                del cache[key]

    def _external_tx(self) -> bool:
        return self._db.in_transaction and self._own_tx_depth == 0

    def _sync_db_state(self) -> tuple[int, int | None]:
        """Detect raw SQL writes, open external transactions, WAL commits, and identities changes."""
        if self.identities is not self._identities_ref:
            self._identities_ref = self.identities
            self._has_history.clear()
            self._matrix_cache.clear()
        if self._external_tx():
            self._clear_event_caches()
            self._tracked_changes = self._db.total_changes
            if self._offload_io:
                self._data_version = self._read_data_version()
            return self._tracked_changes, self._data_version
        changed = False
        cur_changes = self._db.total_changes
        if cur_changes != self._tracked_changes:
            self._tracked_changes = cur_changes
            changed = True
        if self._offload_io:
            cur_dv = self._read_data_version()
            if cur_dv != self._data_version:
                self._data_version = cur_dv
                changed = True
        if changed:
            self._clear_event_caches()
        return self._tracked_changes, self._data_version

    def _can_cache(self, changes_before: int, dv_before: int | None) -> bool:
        """Refuse to populate caches during an external transaction or if a WAL commit raced the read."""
        if self._external_tx():
            return False
        if self._db.total_changes != changes_before:
            self._tracked_changes = self._db.total_changes
            self._clear_event_caches()
            return False
        if self._offload_io and self._own_tx_depth == 0:
            cur_dv = self._read_data_version()
            if cur_dv != dv_before:
                self._data_version = cur_dv
                self._clear_event_caches()
                return False
        return True

    def _put_hot[K, V](self, cache: OrderedDict[K, V], key: K, value: V) -> None:
        cache[key] = value
        cache.move_to_end(key)
        while len(cache) > _HOT_CACHE_MAX:
            cache.popitem(last=False)

    def close(self) -> None:
        if self._embedding_task is not None:
            self._embedding_task.cancel()
        with self._lock:
            self._db.close()

    async def _run_db[T](self, fn: Callable[..., T], *args: Any) -> T:
        if self._offload_io:
            return await asyncio.to_thread(fn, *args)
        return fn(*args)

    def _lineage_slices(self, branch: str) -> tuple[tuple[str, int, int], ...]:
        """Return root-to-leaf disjoint `(slice_branch, lo_exclusive, hi_inclusive)` slices."""
        with self._lock:
            cached = self._lineages.get(branch)
            if cached is not None:
                return cached
            visited: set[str] = set()
            slices_rev: list[tuple[str, int, int]] = []
            cur: str | None = branch
            hi = _INF
            registered = False
            while cur is not None and cur not in visited and hi > 0:
                visited.add(cur)
                row = self._db.execute(
                    "SELECT parent, cow, cow_seq FROM branches WHERE id=?", (cur,),
                ).fetchone()
                if row is None:
                    slices_rev.append((cur, 0, hi))
                    break
                if cur == branch:
                    registered = True
                parent, cow, cow_seq = row[0], int(row[1] or 0), int(row[2] or 0)
                if not cow:
                    slices_rev.append((cur, 0, hi))
                    break
                if hi > cow_seq:
                    slices_rev.append((cur, cow_seq, hi))
                hi = min(hi, cow_seq)
                if parent is None or hi <= 0:
                    break
                cur = parent
            slices = tuple(reversed(slices_rev))
            if registered and not self._external_tx():
                self._lineages[branch] = slices
            return slices

    def _max_seq_up_to(self, branch: str, limit: int) -> int:
        if limit <= 0:
            return 0
        with self._lock:
            for s_branch, lo, hi in reversed(self._lineage_slices(branch)):
                if lo >= limit:
                    continue
                upper = min(hi, limit)
                row = self._db.execute(
                    "SELECT MAX(seq) FROM events WHERE branch=? AND seq>? AND seq<=?",
                    (s_branch, lo, upper),
                ).fetchone()
                if row and row[0] is not None:
                    return int(row[0])
            return 0

    def ensure_branch(self, branch: str, parent: str | None = None, parent_seq: int = 0) -> int:
        """Create the branch on first sight (copy-on-write from `parent`). Returns its head."""
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            if branch in self._lineages or self._db.execute(
                "SELECT 1 FROM branches WHERE id=?", (branch,)
            ).fetchone():
                return self._head_unlocked(branch, changes_before, dv_before)
            cow_seq = 0
            with self._tx():
                changes_before, dv_before = self._sync_db_state()
                if self._db.execute("SELECT 1 FROM branches WHERE id=?", (branch,)).fetchone():
                    return self._head_unlocked(branch, changes_before, dv_before)
                if parent:
                    if self._known(parent):
                        cow_seq = self._max_seq_up_to(parent, parent_seq)
                    elif parent_seq:
                        log.warning(
                            "branch %s: parent %s is unknown, starting without memories", branch, parent
                        )
                self._db.execute(
                    "INSERT INTO branches (id, parent, parent_seq, created, cow, cow_seq) "
                    "VALUES (?,?,?,?,1,?)",
                    (branch, parent, parent_seq, time.time(), cow_seq),
                )
            self._tracked_changes = self._db.total_changes
            self._invalidate_branch(branch)
            return cow_seq

    async def aensure_branch(self, branch: str, parent: str | None = None, parent_seq: int = 0) -> int:
        """Non-blocking counterpart to `ensure_branch` for async callers."""
        return await asyncio.to_thread(self.ensure_branch, branch, parent, parent_seq)

    def _head_unlocked(
        self, branch: str, changes_before: int, dv_before: int | None
    ) -> int:
        cached = self._branch_heads.get(branch)
        if cached is not None:
            return cached
        seq = self._max_seq_up_to(branch, _INF)
        if self._can_cache(changes_before, dv_before):
            self._branch_heads[branch] = seq
        return seq

    def head(self, branch: str) -> int:
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            return self._head_unlocked(branch, changes_before, dv_before)

    def _insert_message(
        self, branch: str, npc: str, role: Role, content: str, game_time: str | None = None
    ) -> int:
        seq = self._insert(branch, npc, "message", role, content, None, game_time)
        self._invalidate_matrix(branch, self._person(npc))
        return seq

    def append(self, branch: str, npc: str, role: Role, content: str, game_time: str | None = None) -> int:
        seq = self._insert_message(branch, npc, role, content, game_time)
        if not _search_note(role, content):
            self.queue_embeddings(branch, npc)
        return seq

    async def aappend(
        self, branch: str, npc: str, role: Role, content: str, game_time: str | None = None
    ) -> int:
        """Non-blocking counterpart to `append` for async callers."""
        seq = await asyncio.to_thread(self._insert_message, branch, npc, role, content, game_time)
        if not _search_note(role, content):
            self.queue_embeddings(branch, npc)
        return seq

    def add_summary(self, branch: str, npc: str, summary: str, covers: int) -> int:
        """`covers`: the last message folded in, under whichever of the person's names it was written."""
        role = PERSON if len(self.identities.names(npc)) > 1 else None
        return self._insert(branch, npc, "summary", role, summary, covers, None)

    def set_intent(self, branch: str, npc: str, intent: str, game_time: str | None = None) -> int:
        return self._insert(branch, npc, "intent", None, intent, None, game_time)

    def _person(self, npc: str) -> str:
        """The cache key of the person behind a script name."""
        return "|".join(self.identities.names(npc))

    def _last_summary(self, branch: str, npc: str) -> tuple[int, str, int, str | None] | None:
        """The latest summary written under this very name: seq, text, the last message in it, its role."""
        for s_branch, lo, hi in reversed(self._lineage_slices(branch)):
            row = self._db.execute(
                "SELECT seq, content, covers, role FROM events "
                "WHERE branch=? AND npc=? AND kind='summary' AND seq>? AND seq<=? "
                "ORDER BY seq DESC LIMIT 1",
                (s_branch, npc, lo, hi),
            ).fetchone()
            if row:
                return int(row[0]), row[1], int(row[2] or 0), row[3]
        return None

    def _summaries(self, branch: str, names: tuple[str, ...]) -> tuple[str, dict[str, int]]:
        """The person's summary, and for each name the last message folded into it. A summary written before
        the names were joined covers its own name only: it stands beside the others until the next one."""
        found = sorted((row[0], name, row) for name in names if (row := self._last_summary(branch, name)))
        joint = next((row for _, _, row in reversed(found) if row[3] == PERSON), None)
        texts = [joint[1]] if joint is not None else []
        texts += [row[1] for seq, _, row in found if joint is None or seq > joint[0]]
        return "\n\n".join(texts), self._covered(branch, names)

    def _covered(self, branch: str, names: tuple[str, ...]) -> dict[str, int]:
        """For each name the last message folded into any summary so far. A joint summary may cover less than
        an earlier one did: it folds in the older messages of another name, which were still in mind."""
        covered = dict.fromkeys(names, 0)
        for s_branch, lo, hi in self._lineage_slices(branch):
            rows = self._db.execute(
                "SELECT npc, role, MAX(covers) FROM events "
                f"WHERE branch=? AND kind='summary' AND npc IN ({','.join('?' * len(names))}) "
                "AND seq>? AND seq<=? GROUP BY npc, role",
                (s_branch, *names, lo, hi),
            ).fetchall()
            for name, role, covers in rows:
                for folded in names if role == PERSON else (name,):
                    covered[folded] = max(covered[folded], int(covers or 0))
        return covered

    def has_history(self, branch: str, npc: str) -> bool:
        """Whether `load(branch, npc)` would return any entries or a non-empty summary."""
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            names = self.identities.names(npc)
            key = (branch, "|".join(names))
            cached = self._has_history.get(key)
            if cached is not None:
                self._has_history.move_to_end(key)
                return cached
            slices = self._lineage_slices(branch)
            marks = _marks(names)
            found_any = False
            found_summary = False
            for s_branch, lo, hi in reversed(slices):
                row = self._db.execute(
                    "SELECT kind FROM events "
                    f"WHERE branch=? AND npc IN ({marks}) AND kind IN ('message', 'summary') "
                    "AND seq>? AND seq<=? LIMIT 1",
                    (s_branch, *names, lo, hi),
                ).fetchone()
                if row is not None:
                    found_any = True
                    if row[0] == "summary":
                        found_summary = True
                    break
            if not found_any:
                result = False
            else:
                if not found_summary:
                    for s_branch, lo, hi in reversed(slices):
                        if self._db.execute(
                            "SELECT 1 FROM events "
                            f"WHERE branch=? AND npc IN ({marks}) AND kind='summary' "
                            "AND seq>? AND seq<=? LIMIT 1",
                            (s_branch, *names, lo, hi),
                        ).fetchone() is not None:
                            found_summary = True
                            break
                if not found_summary:
                    result = True
                else:
                    summary, covered = self._summaries(branch, names)
                    if summary:
                        result = True
                    else:
                        oldest = min(covered.values())
                        wanted = " OR ".join("(npc=? AND seq>?)" for _ in names)
                        result = False
                        for s_branch, lo, hi in reversed(slices):
                            if hi <= oldest:
                                break
                            if self._db.execute(
                                "SELECT 1 FROM events "
                                f"WHERE branch=? AND kind='message' AND seq<=? AND ({wanted}) LIMIT 1",
                                (s_branch, hi, *(v for n in names for v in (n, max(lo, covered[n])))),
                            ).fetchone() is not None:
                                result = True
                                break
            if self._can_cache(changes_before, dv_before):
                self._put_hot(self._has_history, key, result)
            return result

    def load(self, branch: str, npc: str) -> NpcMemory:
        mem = NpcMemory()
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            names = self.identities.names(npc)
            slices = self._lineage_slices(branch)
            mem.summary, covered = self._summaries(branch, names)
            mem.summary_seq = max(covered.values())
            oldest = min(covered.values())
            wanted = " OR ".join("(npc=? AND seq>?)" for _ in names)
            collected: list[tuple[int, Role, str]] = []
            remaining = LOAD_LIMIT
            for s_branch, lo, hi in reversed(slices):
                if hi <= oldest or remaining <= 0:
                    break
                rows = self._db.execute(
                    "SELECT seq, role, content FROM events "
                    f"WHERE branch=? AND kind='message' AND seq<=? AND ({wanted}) "
                    "ORDER BY seq DESC LIMIT ?",
                    (s_branch, hi, *(v for n in names for v in (n, max(lo, covered[n]))), remaining),
                ).fetchall()
                collected.extend(rows)
                remaining -= len(rows)
            mem.entries = [Entry(int(seq), role, content) for seq, role, content in reversed(collected)]
            mem.intent = self._intent_unlocked(branch, npc, changes_before, dv_before)
        return mem

    async def aload(self, branch: str, npc: str) -> NpcMemory:
        """Non-blocking counterpart to `load` for async callers."""
        return await asyncio.to_thread(self.load, branch, npc)

    def _intent_unlocked(
        self, branch: str, npc: str, changes_before: int, dv_before: int | None
    ) -> str | None:
        key = (branch, npc)
        cached = self._intents.get(key, _MISSING)
        if cached is not _MISSING:
            self._intents.move_to_end(key)
            return cached  # type: ignore[return-value]
        result: str | None = None
        for s_branch, lo, hi in reversed(self._lineage_slices(branch)):
            row = self._db.execute(
                "SELECT content FROM events "
                "WHERE branch=? AND npc=? AND kind='intent' AND seq>? AND seq<=? "
                "ORDER BY seq DESC LIMIT 1",
                (s_branch, npc, lo, hi),
            ).fetchone()
            if row:
                result = row[0]
                break
        if self._can_cache(changes_before, dv_before):
            self._put_hot(self._intents, key, result)
        return result

    def intent(self, branch: str, npc: str) -> str | None:
        """The npc's latest intent (JSON), if it ever had one in this branch."""
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            return self._intent_unlocked(branch, npc, changes_before, dv_before)

    def queue_embeddings(self, branch: str, npc: str) -> None:
        """Encode an npc's missing lines in the background, including inherited history."""
        if self.embeddings is None:
            return
        self._embedding_npcs.add((branch, npc))
        try:
            loop = asyncio.get_running_loop()
        except RuntimeError:
            return  # synchronous imports can backfill once they enter an event loop
        if self._embedding_task is None:
            self._embedding_task = loop.create_task(self._encode_queued())

    async def _encode_queued(self) -> None:
        try:
            while self._embedding_npcs:
                branch, npc = self._embedding_npcs.pop()
                try:
                    await self.backfill(branch, npc)
                except EmbedError as exc:
                    self._embedding_npcs.add((branch, npc))
                    now = time.monotonic()
                    if now - self._embedding_error_at >= 60:
                        reason = str(exc).replace("\n", " ").replace("\r", " ")
                        log.warning("memory background embeddings: %s", reason)
                        self._embedding_error_at = now
                    return
        finally:
            self._embedding_task = None

    def _missing_backfill_texts(self, branch: str, npc: str, model: str, dim: int) -> list[str]:
        with self._lock:
            self._sync_db_state()
            names = self.identities.names(npc)
            rows: list[tuple[str, str]] = []
            for s_branch, lo, hi in self._lineage_slices(branch):
                rows.extend(
                    self._db.execute(
                        "SELECT role, content FROM events "
                        f"WHERE branch=? AND npc IN ({_marks(names)}) AND kind='message' "
                        "AND seq>? AND seq<=? ORDER BY seq",
                        (s_branch, *names, lo, hi),
                    ).fetchall()
                )
            texts = list(dict.fromkeys(content for role, content in rows if not _search_note(role, content)))
            cached = self._cached_vectors(texts, model, dim)
            return [text for text in texts if _text_hash(text) not in cached]

    async def backfill(self, branch: str, npc: str) -> None:
        """Encode all uncached searchable lines of this npc, in service-sized batches."""
        if self.embeddings is None:
            raise EmbedError("embeddings disabled")
        self.embeddings.check_backoff()
        if self.embeddings.model is None or self.embeddings.dim is None:
            await self.embeddings.health()
        model, dim = self.embeddings.model, self.embeddings.dim
        assert model is not None and dim is not None
        missing = await self._run_db(self._missing_backfill_texts, branch, npc, model, dim)
        for offset in range(0, len(missing), 256):
            await self._encode_documents(missing[offset:offset + 256], model, dim)

    def _put_vec_cache(self, model: str, key: str, vec: np.ndarray) -> np.ndarray:
        arr = np.asarray(vec, dtype=np.float32)
        arr.setflags(write=False)
        cache_key = (model, key)
        self._vec_cache[cache_key] = arr
        self._vec_cache.move_to_end(cache_key)
        while len(self._vec_cache) > _VEC_CACHE_MAX:
            self._vec_cache.popitem(last=False)
        return arr

    def _cached_vectors(self, texts: list[str], model: str, dim: int) -> dict[str, np.ndarray]:
        hashes = list(dict.fromkeys(_text_hash(text) for text in texts))
        cached: dict[str, np.ndarray] = {}
        missing_hashes: list[str] = []
        with self._lock:
            for key in hashes:
                cache_key = (model, key)
                vec = self._vec_cache.get(cache_key)
                if vec is not None:
                    if vec.shape != (dim,):
                        raise EmbedError("cached vector dimension does not match the service")
                    self._vec_cache.move_to_end(cache_key)
                    cached[key] = vec
                else:
                    missing_hashes.append(key)
            for offset in range(0, len(missing_hashes), 256):
                batch = missing_hashes[offset:offset + 256]
                marks = ",".join("?" for _ in batch)
                rows = self._db.execute(
                    f"SELECT hash, vec FROM vectors WHERE model=? AND hash IN ({marks})", (model, *batch)
                ).fetchall()
                for key, blob in rows:
                    if len(blob) != dim * 2:
                        raise EmbedError("cached vector dimension does not match the service")
                    vec = np.frombuffer(blob, dtype="<f2").astype(np.float32)
                    if not np.isfinite(vec).all():
                        raise EmbedError("cached vector contains non-finite values")
                    cached[key] = self._put_vec_cache(model, key, vec)
        return cached

    def _store_vectors(self, pairs: list[tuple[str, np.ndarray]], model: str) -> dict[str, np.ndarray]:
        encoded = [(key, vec.astype("<f2")) for key, vec in pairs]
        with self._lock:
            with self._tx():
                self._sync_db_state()
                self._db.executemany(
                    "INSERT OR REPLACE INTO vectors (hash, model, vec) VALUES (?,?,?)",
                    [(key, model, half.tobytes()) for key, half in encoded],
                )
            self._tracked_changes = self._db.total_changes
            cached: dict[str, np.ndarray] = {}
            for key, half in encoded:
                cached[key] = self._put_vec_cache(model, key, half.astype(np.float32))
        return cached

    async def _encode_documents(self, texts: list[str], model: str, dim: int) -> dict[str, np.ndarray]:
        assert self.embeddings is not None
        vectors = await self.embeddings.embed(texts, "document")
        if vectors.shape != (len(texts), dim):
            raise EmbedError("document vector dimension does not match the service")
        pairs = [(_text_hash(text), vec) for text, vec in zip(texts, vectors, strict=True)]
        return await self._run_db(self._store_vectors, pairs, model)

    def _get_matrix(
        self, branch: str, npc: str, model: str, before_seq: int, scan_limit: int, dim: int
    ) -> _SearchMatrix | None:
        with self._lock:
            self._sync_db_state()
            key = (branch, self._person(npc), model)
            entry = self._matrix_cache.get(key)
            if (
                entry is not None
                and entry.before_seq == before_seq
                and entry.scan_limit == scan_limit
                and entry.dim == dim
            ):
                self._matrix_cache.move_to_end(key)
                return entry
            return None

    def _build_and_cache_matrix(
        self,
        branch: str,
        npc: str,
        model: str,
        before_seq: int,
        scan_limit: int,
        dim: int,
        rows: list[tuple],
        cached: dict[str, np.ndarray],
    ) -> _SearchMatrix:
        unique_vecs: list[np.ndarray] = []
        hash_to_idx: dict[str, int] = {}
        row_indices: list[int] = []
        seqs_list: list[int] = []
        recollections: list[Recollection] = []
        for seq, role, content, game_time in rows:
            key = _text_hash(content)
            idx = hash_to_idx.get(key)
            if idx is None:
                idx = len(unique_vecs)
                hash_to_idx[key] = idx
                unique_vecs.append(cached[key])
            row_indices.append(idx)
            seq_i = int(seq)
            seqs_list.append(seq_i)
            recollections.append(Recollection(seq_i, role, content, game_time))
        entry = _SearchMatrix(
            before_seq=before_seq,
            scan_limit=scan_limit,
            dim=dim,
            matrix=np.ascontiguousarray(np.stack(unique_vecs, axis=0), dtype=np.float32),
            row_idx=np.asarray(row_indices, dtype=np.intp),
            seqs=np.asarray(seqs_list, dtype=np.int64),
            recollections=tuple(recollections),
        )
        cache_key = (branch, self._person(npc), model)
        with self._lock:
            if not self._external_tx():
                self._matrix_cache[cache_key] = entry
                self._matrix_cache.move_to_end(cache_key)
                while len(self._matrix_cache) > _MATRIX_CACHE_MAX:
                    self._matrix_cache.popitem(last=False)
        return entry

    def _invalidate_matrix(self, branch: str, person: str) -> None:
        with self._lock:
            stale = [key for key in self._matrix_cache if key[0] == branch and key[1] == person]
            for key in stale:
                del self._matrix_cache[key]

    async def semantic_search(
        self, branch: str, npc: str, query: str, before_seq: int, limit: int = 6,
        *, skip: Set[int] = frozenset(),
    ) -> list[Recollection]:
        """Rank the lexical search's candidate window by normalized embedding dot product."""
        if self.embeddings is None:
            raise EmbedError("embeddings disabled")
        self.embeddings.check_backoff()
        if before_seq <= 0 or limit <= 0:
            return []
        model, dim = self.embeddings.model, self.embeddings.dim
        entry = (
            self._get_matrix(branch, npc, model, before_seq, SEARCH_SCAN, dim)
            if model is not None and dim is not None
            else None
        )
        if entry is None:
            rows = await self._run_db(self._search_rows, branch, npc, before_seq)
            if not rows:
                return []
            if self.embeddings.model is None or self.embeddings.dim is None:
                await self.embeddings.health()
            model, dim = self.embeddings.model, self.embeddings.dim
            assert model is not None and dim is not None
            entry = self._get_matrix(branch, npc, model, before_seq, SEARCH_SCAN, dim)
            if entry is None:
                texts = list(dict.fromkeys(row[2] for row in rows))
                cached = await self._run_db(self._cached_vectors, texts, model, dim)
                missing = [text for text in texts if _text_hash(text) not in cached]
                if len(missing) > 256:
                    self.queue_embeddings(branch, npc)
                    raise EmbedError(
                        f"backfill pending: {len(missing)} missing document vectors (limit 256)"
                    )
                if missing:
                    cached.update(await self._encode_documents(missing, model, dim))
                entry = self._build_and_cache_matrix(
                    branch, npc, model, before_seq, SEARCH_SCAN, dim, rows, cached
                )
        assert dim is not None
        query_vectors = await self.embeddings.embed([query], "query")
        if query_vectors.shape != (1, dim):
            raise EmbedError("query vector dimension does not match the service")
        return _rank_recollections(entry, query_vectors[0], limit, skip)

    def _search_rows(self, branch: str, npc: str, before_seq: int) -> list[tuple]:
        if before_seq <= 0:
            return []
        collected: list[tuple] = []
        remaining = SEARCH_SCAN
        with self._lock:
            self._sync_db_state()
            names = self.identities.names(npc)
            for s_branch, lo, hi in reversed(self._lineage_slices(branch)):
                if remaining <= 0:
                    break
                if lo >= before_seq:
                    continue
                upper = min(hi, before_seq)
                rows = self._db.execute(
                    "SELECT seq, role, content, game_time FROM events "
                    f"WHERE branch=? AND npc IN ({_marks(names)}) AND kind='message' AND seq>? AND seq<=? "
                    "ORDER BY seq DESC LIMIT ?",
                    (s_branch, *names, lo, upper, remaining),
                ).fetchall()
                collected.extend(rows)
                remaining -= len(rows)
        return [row for row in collected if not _search_note(row[1], row[2])]

    def search(
        self, branch: str, npc: str, query: str, before_seq: int, limit: int = 6,
        *, skip: Set[int] = frozenset(),
    ) -> list[Recollection]:
        """Messages up to `before_seq` without `skip` (what the npc has in mind): those sharing the most word
        stems with `query`, topped up with the latest of them (a word search misses "как меня зовут" vs
        "моё имя"; the model reads what comes back). Matching is done here, not in SQL: SQLite's LIKE
        ignores case for ASCII only."""
        rows = [row for row in self._search_rows(branch, npc, before_seq) if row[0] not in skip]
        stems = _stems(query)
        scored = []
        for seq, role, content, game_time in rows:
            text = content.lower()
            score = sum(1 for stem in stems if stem in text)
            if score:
                scored.append((score, int(seq), Recollection(int(seq), role, content, game_time)))
        scored.sort(key=lambda x: (-x[0], -x[1]))
        found = {r.seq: r for _, _, r in scored[:limit]}
        for seq, role, content, game_time in rows:  # newest first
            if len(found) >= limit:
                break
            found.setdefault(int(seq), Recollection(int(seq), role, content, game_time))
        return sorted(found.values(), key=lambda r: r.seq)

    def _slice_contents(self, branch: str, kind: str, names: tuple[str, ...] = ()) -> list[str]:
        out: list[str] = []
        with self._lock:
            self._sync_db_state()
            for s_branch, lo, hi in self._lineage_slices(branch):
                if not names:
                    rows = self._db.execute(
                        "SELECT content FROM events "
                        "WHERE branch=? AND kind=? AND seq>? AND seq<=? ORDER BY seq",
                        (s_branch, kind, lo, hi),
                    ).fetchall()
                else:
                    rows = self._db.execute(
                        "SELECT content FROM events "
                        f"WHERE branch=? AND npc IN ({_marks(names)}) AND kind=? "
                        "AND seq>? AND seq<=? ORDER BY seq",
                        (s_branch, *names, kind, lo, hi),
                    ).fetchall()
                out.extend(row[0] for row in rows)
        return out

    def add_seen(self, branch: str, npc: str, sighting: str) -> int:
        """Something the npc saw itself (JSON, sightings.py); a later record of the same sighting wins."""
        return self._insert(branch, npc, "seen", None, sighting, None, None)

    def seen(self, branch: str, npc: str) -> list[str]:
        """What the npc saw, oldest first (inherited records included)."""
        return self._slice_contents(branch, "seen", self.identities.names(npc))

    def add_chest(self, branch: str, npc: str, record: str) -> int:
        """What the npc knows lies in its chest (JSON, chests.py): a later record of the same chest wins."""
        return self._insert(branch, npc, "chest", None, record, None, None)

    def chests(self, branch: str, npc: str) -> list[str]:
        """What the npc knows of its chests, oldest first."""
        return self._slice_contents(branch, "chest", (npc,))

    def add_fact(self, branch: str, fact: str) -> int:
        """Something that really happened on this branch (JSON, chronicle.py): what code knows as true."""
        return self._insert(branch, PATCHES, "fact", None, fact, None, None)

    def facts(self, branch: str) -> list[str]:
        """The branch's facts, oldest first (inherited ones included)."""
        return self._slice_contents(branch, "fact", (PATCHES,))

    def facts_since(self, branch: str, seq: int) -> list[tuple[int, str]]:
        """The branch's facts after `seq`, oldest first, with their seq: what a reader that has the facts up
        to `seq` lacks (seqs only grow on a branch, and CoW slices skip already-read ancestors)."""
        out: list[tuple[int, str]] = []
        with self._lock:
            changes_before, dv_before = self._sync_db_state()
            if (cached := self._no_facts_after.get(branch)) is not None and seq >= cached:
                return []
            for s_branch, lo, hi in self._lineage_slices(branch):
                if hi <= seq:
                    continue
                lower = max(lo, seq)
                rows = self._db.execute(
                    "SELECT seq, content FROM events "
                    "WHERE branch=? AND npc=? AND kind='fact' AND seq>? AND seq<=? ORDER BY seq",
                    (s_branch, PATCHES, lower, hi),
                ).fetchall()
                out.extend((int(s), content) for s, content in rows)
            if self._can_cache(changes_before, dv_before):
                if out:
                    self._no_facts_after[branch] = out[-1][0]
                else:
                    prev = self._no_facts_after.get(branch)
                    self._no_facts_after[branch] = seq if prev is None else min(prev, seq)
        return out

    async def afacts_since(self, branch: str, seq: int) -> list[tuple[int, str]]:
        """Non-blocking counterpart to `facts_since` for async callers."""
        return await asyncio.to_thread(self.facts_since, branch, seq)

    def feat_facts(self, branch: str) -> list[tuple[int, float, str]]:
        """Achievement and ending facts with original recording times, including inherited history."""
        out: list[tuple[int, float, str]] = []
        with self._lock:
            self._sync_db_state()
            for s_branch, lo, hi in self._lineage_slices(branch):
                rows = self._db.execute(
                    "SELECT seq, created, content FROM events "
                    "WHERE branch=? AND seq>? AND seq<=? AND kind='fact' "
                    "AND json_extract(content, '$.fact') "
                    "IN ('feat', 'feat_epilogue', 'feat_epilogue_shown', 'fate_end') "
                    "ORDER BY seq",
                    (s_branch, lo, hi),
                ).fetchall()
                out.extend((int(seq), created, content) for seq, created, content in rows)
        return out

    async def afeat_facts(self, branch: str) -> list[tuple[int, float, str]]:
        """Non-blocking counterpart to `feat_facts` for async callers."""
        return await asyncio.to_thread(self.feat_facts, branch)

    def _feat_facts_for_branches(
        self, slice_branches: Iterable[str]
    ) -> dict[str, list[tuple[int, float, str]]]:
        """Fetch raw feat/ending rows for the given slice branches in chunked indexed SQL queries."""
        names = list(dict.fromkeys(slice_branches))
        if not names:
            return {}
        out: dict[str, list[tuple[int, float, str]]] = {b: [] for b in names}
        with self._lock:
            self._sync_db_state()
            for i in range(0, len(names), 500):
                chunk = names[i : i + 500]
                rows = self._db.execute(
                    "SELECT branch, seq, created, content FROM events "
                    f"WHERE branch IN ({_marks(tuple(chunk))}) AND kind='fact' "
                    "AND json_extract(content, '$.fact') "
                    "IN ('feat', 'feat_epilogue', 'feat_epilogue_shown', 'fate_end') "
                    "ORDER BY branch, seq",
                    chunk,
                ).fetchall()
                for b, seq, created, content in rows:
                    out[b].append((int(seq), created, content))
        return out

    def _slice_clock(
        self,
        s_branch: str,
        lo: int,
        upper: int,
        want_chapter: bool,
        want_day: bool,
        chapter_cache: dict[tuple[str, int, int], Any] | None = None,
        day_cache: dict[tuple[str, int, int], Any] | None = None,
    ) -> tuple[Any, Any]:
        chapter = None
        day = None
        key = (s_branch, lo, upper)
        if want_chapter:
            if chapter_cache is not None and key in chapter_cache:
                chapter = chapter_cache[key]
            else:
                row = self._db.execute(
                    "SELECT CASE WHEN json_extract(content, '$.fact')='chapter' "
                    "THEN json_extract(content, '$.value') ELSE json_extract(content, '$.chapter') END "
                    "FROM events WHERE branch=? AND npc=? AND kind='fact' AND seq>? AND seq<=? "
                    "AND (json_extract(content, '$.fact')='chapter' "
                    "OR json_extract(content, '$.chapter') IS NOT NULL) ORDER BY seq DESC LIMIT 1",
                    (s_branch, PATCHES, lo, upper),
                ).fetchone()
                chapter = row[0] if row is not None else None
                if chapter_cache is not None:
                    chapter_cache[key] = chapter
        if want_day:
            if day_cache is not None and key in day_cache:
                day = day_cache[key]
            else:
                row = self._db.execute(
                    "SELECT json_extract(content, '$.day') FROM events "
                    "WHERE branch=? AND kind='fact' AND seq>? AND seq<=? "
                    "AND json_extract(content, '$.day') IS NOT NULL ORDER BY seq DESC LIMIT 1",
                    (s_branch, lo, upper),
                ).fetchone()
                day = row[0] if row is not None else None
                if day_cache is not None:
                    day_cache[key] = day
        return chapter, day

    def _fact_clock_unlocked(
        self,
        branch: str,
        seq: int,
        branch_meta: Mapping[str, tuple[str | None, int, int]] | None = None,
        chapter_cache: dict[tuple[str, int, int], Any] | None = None,
        day_cache: dict[tuple[str, int, int], Any] | None = None,
    ) -> tuple[int, int]:
        chapter = None
        day = None
        slices_rev = (
            reversed(self._lineage_slices(branch))
            if branch_meta is None
            else _iter_slices_rev_from_meta(branch, branch_meta)
        )
        for s_branch, lo, hi in slices_rev:
            if lo >= seq:
                continue
            upper = min(hi, seq)
            ch, dy = self._slice_clock(
                s_branch, lo, upper, chapter is None, day is None, chapter_cache, day_cache
            )
            if chapter is None and ch is not None:
                chapter = ch
            if day is None and dy is not None:
                day = dy
            if chapter is not None and day is not None:
                break
        return int(chapter or 1), int(day or 0)

    def fact_clock(self, branch: str, seq: int) -> tuple[int, int]:
        """Chapter and day last recorded in the shared prefix of a save fork."""
        with self._lock:
            self._sync_db_state()
            return self._fact_clock_unlocked(branch, seq)

    def fact_clocks(
        self,
        queries: Iterable[tuple[str, int]],
        *,
        branch_meta: Mapping[str, tuple[str | None, int, int]] | None = None,
    ) -> dict[tuple[str, int], tuple[int, int]]:
        """Batch counterpart to `fact_clock` sharing per-call ancestor slice lookups."""
        out: dict[tuple[str, int], tuple[int, int]] = {}
        chapter_cache: dict[tuple[str, int, int], Any] = {}
        day_cache: dict[tuple[str, int, int], Any] = {}
        with self._lock:
            self._sync_db_state()
            for branch, seq in queries:
                key = (branch, seq)
                if key in out:
                    continue
                out[key] = self._fact_clock_unlocked(branch, seq, branch_meta, chapter_cache, day_cache)
        return out

    def add_patch(self, branch: str, op: str) -> int:
        """A change to the story graph (JSON of one operation) made on this branch."""
        return self._insert(branch, PATCHES, "patch", None, op, None, None)

    def patches(self, branch: str) -> list[str]:
        """The story graph changes of the branch, oldest first (inherited ones included)."""
        return self._slice_contents(branch, "patch", (PATCHES,))

    def patch_revision(self) -> int | None:
        """Monotonic revision for branch patch logs, or None during an external SQL transaction."""
        with self._lock:
            self._sync_db_state()
            if self._external_tx():
                return None
            return self._patch_rev

    def _branch_topology(
        self,
    ) -> tuple[list[BranchInfo], dict[str, tuple[str | None, int, int]]]:
        """Read branch metadata and heads in O(B) time/memory without scanning per-NPC history."""
        with self._lock:
            self._sync_db_state()
            branch_rows = self._db.execute(
                "SELECT id, parent, parent_seq, created, cow, cow_seq FROM branches ORDER BY created"
            ).fetchall()
            own_heads = {
                b: int(seq)
                for b, seq in self._db.execute(
                    "SELECT branch, MAX(seq) FROM events GROUP BY branch"
                ).fetchall()
                if seq is not None
            }
            meta = {
                bid: (parent, int(cow or 0), int(cow_seq or 0))
                for bid, parent, _parent_seq, _created, cow, cow_seq in branch_rows
            }
            infos = [
                BranchInfo(
                    bid,
                    parent,
                    int(parent_seq),
                    created,
                    max(int(cow_seq or 0), own_heads.get(bid, 0)),
                    0,
                )
                for bid, parent, parent_seq, created, _cow, cow_seq in branch_rows
            ]
            return infos, meta

    def branches(self) -> list[BranchInfo]:
        # Separate NPC ranges let the events_by_npc index skip '*' facts and patches.
        with self._lock:
            self._sync_db_state()
            branch_rows = self._db.execute(
                "SELECT id, parent, parent_seq, created, cow, cow_seq FROM branches ORDER BY created"
            ).fetchall()
            own_heads = {
                b: int(seq)
                for b, seq in self._db.execute(
                    "SELECT branch, MAX(seq) FROM events GROUP BY branch"
                ).fetchall()
                if seq is not None
            }
            own_npcs: dict[str, list[tuple[str, int]]] = defaultdict(list)
            for b, npc, first_seq in self._db.execute(
                "SELECT branch, npc, MIN(seq) FROM events WHERE npc != '*' GROUP BY branch, npc"
            ).fetchall():
                own_npcs[b].append((npc, int(first_seq)))
            meta = {
                bid: (parent, int(cow or 0), int(cow_seq or 0))
                for bid, parent, _parent_seq, _created, cow, cow_seq in branch_rows
            }
            result: list[BranchInfo] = []
            for bid, parent, parent_seq, created, _cow, cow_seq in branch_rows:
                head = max(int(cow_seq or 0), own_heads.get(bid, 0))
                seen_npcs: set[str] = set()
                for s_branch, _lo, hi in _iter_slices_rev_from_meta(bid, meta):
                    for npc, first_seq in own_npcs.get(s_branch, ()):
                        if first_seq <= hi:
                            seen_npcs.add(npc)
                result.append(BranchInfo(bid, parent, int(parent_seq), created, head, len(seen_npcs)))
            return result

    def _insert(
        self,
        branch: str,
        npc: str,
        kind: str,
        role: str | None,
        content: str,
        covers: int | None,
        game_time: str | None,
    ) -> int:
        with self._lock:
            with self._tx():
                changes_before, dv_before = self._sync_db_state()
                seq = self._head_unlocked(branch, changes_before, dv_before) + 1
                self._db.execute(
                    "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
                    "VALUES (?,?,?,?,?,?,?,?,?)",
                    (branch, seq, npc, kind, role, content, covers, game_time, time.time()),
                )
            self._tracked_changes = self._db.total_changes
            self._branch_heads[branch] = seq
            if kind == "fact":
                self._no_facts_after.pop(branch, None)
            elif kind == "intent":
                self._put_hot(self._intents, (branch, npc), content)
            elif kind in ("message", "summary"):
                self._has_history.pop((branch, self._person(npc)), None)
            elif kind == "patch":
                self._patch_rev += 1
        return seq

    def _known(self, branch: str) -> bool:
        with self._lock:
            return (
                self._db.execute("SELECT 1 FROM branches WHERE id=?", (branch,)).fetchone() is not None
                or self._db.execute(
                    "SELECT 1 FROM events WHERE branch=? LIMIT 1", (branch,)
                ).fetchone()
                is not None
            )

    def _tx(self) -> _Transaction:
        return _Transaction(self)


class _Transaction:
    def __init__(self, store: MemoryStore) -> None:
        self._store = store

    def __enter__(self) -> None:
        self._store._lock.acquire()
        try:
            self._store._db.execute("BEGIN IMMEDIATE")
            self._store._own_tx_depth += 1
        except BaseException:
            self._store._lock.release()
            raise

    def __exit__(self, exc_type, *_exc) -> None:
        try:
            self._store._own_tx_depth -= 1
            if exc_type is not None:
                self._store._clear_event_caches()
                self._store._db.execute("ROLLBACK")
                self._store._tracked_changes = self._store._db.total_changes
            else:
                self._store._db.execute("COMMIT")
        finally:
            self._store._lock.release()


def _rank_recollections(
    entry: _SearchMatrix, query_vec: np.ndarray, limit: int, skip: Set[int] = frozenset()
) -> list[Recollection]:
    q = np.asarray(query_vec, dtype=np.float32)
    scores = (entry.matrix @ q)[entry.row_idx]
    order = np.lexsort((-entry.seqs, -scores))
    if skip:
        order = order[~np.isin(entry.seqs[order], list(skip))]
    top = order[:limit]
    return sorted((entry.recollections[int(i)] for i in top), key=lambda row: row.seq)


def _stems(text: str) -> set[str]:
    return {w[:STEM] for w in _WORDS.findall(text.lower()) if len(w) >= 3}


def _search_note(role: str, content: str) -> bool:
    return role == "developer" and content.startswith(SEARCH_NOTES)


def _iter_slices_rev_from_meta(
    branch: str, meta: Mapping[str, tuple[str | None, int, int]]
) -> Iterator[tuple[str, int, int]]:
    visited: set[str] = set()
    cur: str | None = branch
    hi = _INF
    while cur is not None and cur not in visited and hi > 0:
        visited.add(cur)
        row = meta.get(cur)
        if row is None:
            yield (cur, 0, hi)
            break
        parent, cow, cow_seq = row
        if not cow:
            yield (cur, 0, hi)
            break
        if hi > cow_seq:
            yield (cur, cow_seq, hi)
        hi = min(hi, cow_seq)
        if parent is None or hi <= 0:
            break
        cur = parent


def _slices_from_meta(
    branch: str, meta: Mapping[str, tuple[str | None, int, int]]
) -> tuple[tuple[str, int, int], ...]:
    return tuple(reversed(list(_iter_slices_rev_from_meta(branch, meta))))


def _marks(names: tuple[str, ...]) -> str:
    return ",".join("?" for _ in names)


def _text_hash(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()

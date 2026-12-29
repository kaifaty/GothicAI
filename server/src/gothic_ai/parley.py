"""Bandits bargain before attacking; the save branch owns threats and truces, never the model."""

from __future__ import annotations

import asyncio
import inspect
import logging
import math
import uuid
from bisect import bisect_right
from collections.abc import Callable, Collection, Coroutine, Mapping
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .dialogue import KILLERS
from .game import GameDisconnected, GameError, GameLink
from .gamedata import script_symbol
from .llm import Tool, ToolCall
from .protocol import (
    GameMessage,
    Hello,
    HeroDeed,
    HoldVerdictCmd,
    Loading,
    NpcDeed,
    NpcEvent,
    NpcRoster,
    NpcViews,
    Perception,
    PerceptionHeld,
    Session,
    Snapshot,
    WorldLoaded,
)
from .story import StoryPatches
from .storyguard import asleep
from .turn import ToolOutcome
from .worldpack import default_story_policy

_POLICY = default_story_policy()
_BANDIT_GUILD: int = int(_POLICY.get("bandit_guild", 9))
_HERO_ELITE_ARMORS: tuple[str, ...] = tuple(str(p) for p in (_POLICY.get("hero_elite_armor_prefixes") or ()))

if TYPE_CHECKING:
    from .bodies import Bodies
    from .dialogue import Conversation, DialogueManager
    from .gamedata.storygraph import StoryGraph
    from .perception import PerceptionDesk
    from .places import PlaceBook
    from .talk import TalkDesk

log = logging.getLogger(__name__)
NEAR_CM = 1500
LEAVE_CM = 3000
LEAVE_MS = 60000
LEASE_MS = 1000
HAIL_CUE = "[Чужак подходит к вашей стоянке]"
ULTIMATUM = "ultimatum"
ULTIMATUM_TOOL = Tool(
    ULTIMATUM,
    "Поставить герою ультиматум: потребовать плату, убрать оружие, уйти или пойти с вами. "
    "Срок 10–60 секунд. Если он отойдёт дальше 15 м, это требование уже не повод для драки.",
    {
        "type": "object",
        "properties": {
            "demand": {"type": "string", "description": "Что ты требуешь от героя."},
            "seconds": {"type": "integer", "minimum": 10, "maximum": 60},
        },
        "required": ["demand", "seconds"],
        "additionalProperties": False,
    },
)
NO_REASON = "Без повода сразу не нападаешь: сначала потребуй — ultimatum."
AGREEMENT = "У вас уговор: героя не трогать без нового повода."
EXPIRY_CUE = "[Срок вышел: герой не подчинился]"
DRAWN = frozenset({"melee", "ranged", "magic"})
Token = tuple[int, int, str | None, int]


def _is_hashable(value: Any) -> bool:
    if isinstance(value, (str, int, float, bool)) or value is None:
        return True
    try:
        hash(value)
    except TypeError:
        return False
    return True


def _hashable_seq(raw: Any) -> list[Any]:
    if not isinstance(raw, (list, tuple)):
        return []
    return list(dict.fromkeys(item for item in raw if _is_hashable(item)))


@dataclass
class _SeqBucket:
    seqs: list[int] = field(default_factory=list)
    facts: list[Fact] = field(default_factory=list)

    def append(self, seq: int, fact: Fact) -> None:
        self.seqs.append(seq)
        self.facts.append(fact)

    def since(self, after_seq: int) -> list[tuple[int, Fact]]:
        if not self.seqs:
            return []
        if after_seq <= 0:
            return list(zip(self.seqs, self.facts, strict=True))
        pos = bisect_right(self.seqs, after_seq)
        if pos >= len(self.seqs):
            return []
        return list(zip(self.seqs[pos:], self.facts[pos:], strict=True))


@dataclass
class _ParleyIndex:
    branch: str | None = None
    seq: int = 0
    fact_seq_by_obj: dict[int, tuple[int, Fact]] = field(default_factory=dict)
    defeated_latest_obj: dict[tuple[Any, Any], Fact] = field(default_factory=dict)
    encounter_order: dict[Any, int] = field(default_factory=dict)
    active_encounters: dict[Any, Fact] = field(default_factory=dict)
    active_encounters_dirty: bool = False
    ultimatum_order: dict[Any, int] = field(default_factory=dict)
    uncleared_ultimatums: dict[Any, Fact] = field(default_factory=dict)
    open_ultimatums: dict[Any, Fact] = field(default_factory=dict)
    open_ultimatums_dirty: bool = False
    truces_by_member: dict[Any, list[Fact]] = field(default_factory=dict)
    broken_truces: set[Any] = field(default_factory=set)
    bandit_npcs: set[Any] = field(default_factory=set)
    caught_npcs: set[Any] = field(default_factory=set)
    parley_causes_by_npc: dict[Any, _SeqBucket] = field(default_factory=dict)
    crimes_latest: dict[Any, Fact] = field(default_factory=dict)
    crimes_by_id: dict[Any, _SeqBucket] = field(default_factory=dict)
    crimes_by_witness: dict[Any, _SeqBucket] = field(default_factory=dict)
    crime_seen_by_npc: dict[Any, _SeqBucket] = field(default_factory=dict)
    crime_seen_by_crime: dict[Any, _SeqBucket] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.fact_seq_by_obj.clear()
        self.defeated_latest_obj.clear()
        self.encounter_order.clear()
        self.active_encounters.clear()
        self.active_encounters_dirty = False
        self.ultimatum_order.clear()
        self.uncleared_ultimatums.clear()
        self.open_ultimatums.clear()
        self.open_ultimatums_dirty = False
        self.truces_by_member.clear()
        self.broken_truces.clear()
        self.bandit_npcs.clear()
        self.caught_npcs.clear()
        self.parley_causes_by_npc.clear()
        self.crimes_latest.clear()
        self.crimes_by_id.clear()
        self.crimes_by_witness.clear()
        self.crime_seen_by_npc.clear()
        self.crime_seen_by_crime.clear()

    def after_seq_of(self, after: Fact | None) -> int:
        if not after:
            return 0
        found = self.fact_seq_by_obj.get(id(after))
        if found is not None and found[1] is after:
            return found[0]
        return 0

    def ordered_active_encounters(self) -> list[Fact]:
        if self.active_encounters_dirty:
            ordered = sorted(
                self.active_encounters.items(), key=lambda item: self.encounter_order[item[0]]
            )
            self.active_encounters = dict(ordered)
            self.active_encounters_dirty = False
        return list(self.active_encounters.values())

    def ordered_open_ultimatums(self) -> list[tuple[Any, Fact]]:
        if self.open_ultimatums_dirty:
            ordered = sorted(
                self.open_ultimatums.items(), key=lambda item: self.ultimatum_order[item[0]]
            )
            self.open_ultimatums = dict(ordered)
            self.open_ultimatums_dirty = False
        return list(self.open_ultimatums.items())

    def ingest(self, seq: int, fact: Fact) -> None:
        kind = fact.get("fact")
        if kind == "defeated":
            d_npc, d_day = fact.get("npc"), fact.get("day")
            if _is_hashable(d_npc) and _is_hashable(d_day):
                dkey = (d_npc, d_day)
                prev = self.defeated_latest_obj.get(dkey)
                if prev is not None:
                    self.fact_seq_by_obj.pop(id(prev), None)
                self.defeated_latest_obj[dkey] = fact
        self.fact_seq_by_obj[id(fact)] = (seq, fact)
        if kind == "parley_encounter":
            eid = fact.get("id")
            if eid is None or not _is_hashable(eid):
                return
            was_seen = eid in self.encounter_order
            if not was_seen:
                self.encounter_order[eid] = len(self.encounter_order)
            if fact.get("status") == "active":
                if was_seen and eid not in self.active_encounters and self.active_encounters:
                    self.active_encounters_dirty = True
                self.active_encounters[eid] = fact
            else:
                self.active_encounters.pop(eid, None)
        elif kind == "parley_ultimatum":
            npc_raw = fact.get("npc")
            if npc_raw is not None and _is_hashable(npc_raw):
                self.bandit_npcs.add(npc_raw)
            if "npc" in fact and _is_hashable(npc_raw):
                unpc = npc_raw
                was_seen = unpc in self.ultimatum_order
                if not was_seen:
                    self.ultimatum_order[unpc] = len(self.ultimatum_order)
                status = fact.get("status")
                if status != "cleared":
                    self.uncleared_ultimatums[unpc] = fact
                else:
                    self.uncleared_ultimatums.pop(unpc, None)
                if status in {"active", "expired"}:
                    if was_seen and unpc not in self.open_ultimatums and self.open_ultimatums:
                        self.open_ultimatums_dirty = True
                    self.open_ultimatums[unpc] = fact
                else:
                    self.open_ultimatums.pop(unpc, None)
        elif kind == "truce":
            for member in _hashable_seq(fact.get("members")):
                self.bandit_npcs.add(member)
                self.truces_by_member.setdefault(member, []).append(fact)
        elif kind == "truce_broken":
            truce_id = fact.get("truce")
            if _is_hashable(truce_id):
                self.broken_truces.add(truce_id)
        elif kind == "parley_cause":
            npc_raw = fact.get("npc")
            if _is_hashable(npc_raw):
                if npc_raw is not None:
                    self.bandit_npcs.add(npc_raw)
                self.parley_causes_by_npc.setdefault(npc_raw, _SeqBucket()).append(seq, fact)
        elif kind == "caught":
            caught_npc = fact.get("npc")
            if _is_hashable(caught_npc):
                self.caught_npcs.add(caught_npc)
        elif kind == "crime":
            cid = fact.get("id")
            if _is_hashable(cid):
                self.crimes_latest[cid] = fact
                self.crimes_by_id.setdefault(cid, _SeqBucket()).append(seq, fact)
            for witness in _hashable_seq(fact.get("witnesses")):
                self.crimes_by_witness.setdefault(witness, _SeqBucket()).append(seq, fact)
        elif kind == "crime_seen":
            seen_npc = fact.get("npc")
            if _is_hashable(seen_npc):
                self.crime_seen_by_npc.setdefault(seen_npc, _SeqBucket()).append(seq, fact)
            seen_crime = fact.get("crime")
            if _is_hashable(seen_crime):
                self.crime_seen_by_crime.setdefault(seen_crime, _SeqBucket()).append(seq, fact)


_PARLEY_INDEX: WeakKeyDictionary[Chronicle, _ParleyIndex] = WeakKeyDictionary()
_PATCH_DISABLED: WeakKeyDictionary[
    StoryPatches,
    tuple[str | None, int, int, tuple[tuple[str, str], ...], frozenset[str]],
] = WeakKeyDictionary()


def _parley_index(chronicle: Any) -> _ParleyIndex | None:
    if not isinstance(chronicle, Chronicle) or "facts" in chronicle.__dict__:
        return None
    idx = _PARLEY_INDEX.get(chronicle)
    if idx is None:
        idx = _ParleyIndex()
        _PARLEY_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    try:
        for seq, fact in entries:
            idx.ingest(seq, fact)
        idx.seq = head
    except Exception:
        idx.reset(None)
        raise
    return idx


def _collect_disabled(ops: list[dict[str, Any]]) -> frozenset[str]:
    disabled: set[str] = set()
    for op in ops:
        # an add_node's node is the whole dialog (amends, the director's quests): it frees nothing
        if op.get("op") in {"disable", "remove_node"}:
            disabled.add(script_symbol(op["node"]))
        elif op.get("op") == "enable":
            disabled.discard(script_symbol(op["node"]))
    return frozenset(disabled)


def _disabled_dialogs(patches: Any) -> frozenset[str]:
    if (
        isinstance(patches, StoryPatches)
        and "ops" not in patches.__dict__
        and callable(getattr(patches.memory, "head", None))
    ):
        static_sig = tuple(
            (str(op["op"]), script_symbol(op["node"]))
            for op in patches.static
            if op.get("op") in {"disable", "remove_node", "enable"}
        )
        head = patches.memory.head(patches.branch) if patches.branch else 0
        key = (patches.branch, patches.version, head, static_sig)
        cached = _PATCH_DISABLED.get(patches)
        if cached is not None and cached[:4] == key:
            return cached[4]
        disabled = _collect_disabled([*patches.static, *patches.ops()])
        _PATCH_DISABLED[patches] = (*key, disabled)
        return disabled
    return _collect_disabled([*patches.static, *patches.ops()])


def _link_closed(link: Any) -> bool:
    closed = getattr(link, "closed", None)
    return bool(closed is not None and closed.is_set())


def _world_generation(link: Any) -> int:
    return int(getattr(link, "world_generation", 0) or 0)


async def _wait_stop_or_disconnect(
    link: Any, stop_event: asyncio.Event | None, timeout: float | None
) -> bool:
    """Wait up to `timeout` seconds for stop_event or link.closed; returns True if either fired."""
    waiters: list[asyncio.Future[Any]] = []
    if stop_event is not None:
        waiters.append(asyncio.create_task(stop_event.wait()))
    closed = getattr(link, "closed", None)
    if closed is not None and callable(getattr(closed, "wait", None)):
        wait_call = closed.wait()
        if inspect.isawaitable(wait_call):
            waiters.append(asyncio.ensure_future(wait_call))
    if not waiters:
        if timeout is not None:
            await asyncio.sleep(timeout)
        return False
    try:
        done, pending = await asyncio.wait(waiters, timeout=timeout, return_when=asyncio.FIRST_COMPLETED)
        for task in pending:
            task.cancel()
        if pending:
            await asyncio.gather(*pending, return_exceptions=True)
        return bool(done)
    except asyncio.CancelledError:
        for task in waiters:
            if not task.done():
                task.cancel()
        await asyncio.gather(*waiters, return_exceptions=True)
        raise


class Parley:
    _loading: bool = False
    _generation: int = 0
    _closed: bool = False
    _seen_world_gen: int = 0
    _stop_event: asyncio.Event | None = None
    _world_invalidated: asyncio.Event | None = None

    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        chronicle: Chronicle,
        *,
        perception: PerceptionDesk | None = None,
        companion: Callable[[str], bool] = lambda npc: False,
        places: PlaceBook | None = None,
        lead: Callable[[str], int] = lambda npc: 0,
        bodies: Bodies | None = None,
        talk: TalkDesk | None = None,
        graph: StoryGraph | None = None,
        patches: StoryPatches | None = None,
        hail: bool = True,
        killer_guilds: Collection[int] | None = None,
    ) -> None:
        self.link, self.dialogue, self.chronicle = link, dialogue, chronicle
        self.perception, self.companion, self.places, self.lead = perception, companion, places, lead
        self.bodies, self.talk, self.graph, self.patches = bodies, talk, graph, patches
        self.hail = hail
        self._killers = frozenset(
            killer_guilds if killer_guilds is not None else getattr(dialogue, "killer_guilds", KILLERS)
        )
        self.offer_pending: Callable[[str], bool] = lambda npc: False
        snapshots = getattr(link, "snapshots", None) or {}
        self._ticks = max((s.t for s in snapshots.values()), default=0)
        self._minute: int | None = None
        self._roster: dict[str, Any] = {}
        self._roster_complete = False
        self._guilds: dict[str, int] = {}
        self._last_balance: dict[str, str] = {}
        self._loading = False
        self._generation = 0
        self._closed = False
        self._seen_world_gen = _world_generation(link)
        self._stop_event = asyncio.Event()
        self._world_invalidated = asyncio.Event()
        self._background: set[asyncio.Task[Any]] = set()
        self._pending_hails: dict[str, asyncio.Task[Any]] = {}
        self._hails: dict[str, asyncio.Task[Any]] = {}
        self._far_since: dict[str, int] = {}
        self._attacking: set[str] = set()
        dialogue.fight_reason = self.fight_reason
        dialogue.balance = self.balance
        dialogue.on_player_said.append(self.hero_said)
        link.listeners.append(self._on_message)

    def _snapshots(self) -> Mapping[str, Snapshot]:
        return getattr(getattr(self, "link", None), "snapshots", None) or {}

    def _token(self) -> Token:
        link = getattr(self, "link", None)
        chronicle = getattr(self, "chronicle", None)
        branch = getattr(chronicle, "branch", None) if chronicle is not None else None
        session_id = id(getattr(link, "session", None)) if link is not None else 0
        return (self._generation, _world_generation(link), branch, session_id)

    def _valid(self, token: Token) -> bool:
        return (
            not self._closed
            and not self._loading
            and not _link_closed(getattr(self, "link", None))
            and token[2] is not None
            and self._token() == token
        )

    def _active_sync(self) -> bool:
        if self._closed or self._loading:
            return False
        link = getattr(self, "link", None)
        if link is not None and _link_closed(link):
            return False
        chronicle = getattr(self, "chronicle", None)
        if chronicle is None or (hasattr(chronicle, "branch") and chronicle.branch is None):
            return False
        return True

    def _cancel_background(self) -> None:
        for task in tuple(getattr(self, "_background", ())):
            if not task.done() and not task.cancelling():
                task.cancel()

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._generation += 1
        self._seen_world_gen = _world_generation(getattr(self, "link", None))
        prev = getattr(self, "_world_invalidated", None)
        if prev is not None:
            prev.set()
        self._world_invalidated = asyncio.Event()
        self._cancel_background()
        for attr in ("_pending_hails", "_hails", "_far_since", "_attacking", "_roster", "_last_balance"):
            coll = getattr(self, attr, None)
            if isinstance(coll, (dict, set)):
                coll.clear()
        self._ticks = 0
        self._minute = None
        self._roster_complete = False

    def negotiable(self, npc: str) -> bool:
        """Unfreed important dialogs, including Dexter's guards, remain the scripts' own."""
        if not self._active_sync():
            return False
        npc = npc.upper()
        number = npc.split("_")[1:2]
        if npc.startswith("BDT_") and number and number[0].isdigit():
            if int(number[0]) in {*range(1040, 1050), *range(1060, 1069)}:
                return False
        if not self.bandit(npc):
            return False
        if self.graph is None:
            return True
        disabled = _disabled_dialogs(self.patches) if self.patches is not None else frozenset()
        return not any(n.important and n.id not in disabled for n in self.graph.dialogs_of(npc))

    def _encounters(self) -> list[Fact]:
        if (idx := _parley_index(self.chronicle)) is not None:
            return idx.ordered_active_encounters()
        latest = {f["id"]: f for f in self.chronicle.facts("parley_encounter")}
        return [f for f in latest.values() if f["status"] == "active"]

    def _encounter(self, npc: str) -> Fact:
        members = set(self.members(npc))
        encounters = [f for f in self._encounters() if members.intersection(f["members"])]
        if encounters:
            encounter = encounters[0]
            members.update(who for f in encounters for who in f["members"])
            for extra in encounters[1:]:
                self.chronicle.record({**extra, "status": "closed", "why": "joined"})
            updated = {**encounter, "members": sorted(members)}
            if any(f.get("hailed") for f in encounters):
                updated["hailed"] = True
            if any(f.get("hail_attempted") for f in encounters):
                updated["hail_attempted"] = True
            if updated != encounter:
                self.chronicle.record(updated)
            return updated
        encounter = {
            "fact": "parley_encounter", "id": f"enc-{uuid.uuid4().hex[:8]}",
            "members": sorted(members), "status": "active", "hailed": False,
        }
        self.chronicle.record(encounter)
        return encounter

    def _encounter_live(self, key: str) -> bool:
        if not self._active_sync():
            return False
        if (idx := _parley_index(self.chronicle)) is not None:
            return key in idx.active_encounters
        return any(f["id"] == key for f in self._encounters())

    def _replying(self, members: list[str]) -> bool:
        return any(
            conv is not None and conv.reply is not None and not conv.reply.done()
            for npc in members if (conv := self.dialogue.conversations.get(npc)) is not None
        )

    def _provoked(self, members: list[str]) -> bool:
        if any(self._armed(npc) or any(
            f.get("kind") in {"attack", "murder"} for f in self._causes(npc)
        ) for npc in members):
            return True
        now = self.now()
        if (idx := _parley_index(self.chronicle)) is not None:
            broken = idx.broken_truces
            if not broken:
                return False
            return any(
                f.get("id") in broken and (now is None or now < f["until"])
                for member in members
                for f in idx.truces_by_member.get(member, ())
            )
        broken = {f["truce"] for f in self.chronicle.facts("truce_broken")}
        return any(
            f["id"] in broken and set(members).intersection(f["members"])
            and (now is None or now < f["until"])
            for f in self.chronicle.facts("truce")
        )

    def quiet(self, npc: str) -> bool:
        """Keep both sides from starting a fight while the gang is still negotiating."""
        if not self._active_sync():
            return False
        npc = npc.upper()
        if not self.negotiable(npc):
            return False
        reason = self.fight_reason(npc)
        members = self.members(npc)
        active = any((threat := self.ultimatum(who)) and threat["status"] == "active" for who in members)
        # Answering a demand permits the model to fight; it must still be able to negotiate a payment.
        negotiating = self._replying(members) or active or any(self.offer_pending(who) for who in members)
        return reason is not None or negotiating and not self._provoked(members)

    async def _send_verdict(self, cmd: HoldVerdictCmd, token: Token) -> bool:
        if not self._valid(token):
            return False
        try:
            await self.link.send(cmd)
        except (GameError, TimeoutError):
            if not self._valid(token):
                return False
            raise
        return self._valid(token)

    async def _held(
        self, message: PerceptionHeld, generation: int, *, token: Token | None = None
    ) -> None:
        if generation != self._generation:
            return
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        npc = (message.other if message.kind == "party_enemy" else message.npc).upper()
        self._guilds[npc] = _BANDIT_GUILD  # these signals are emitted only for human bandit guilds
        if not self.negotiable(npc):
            await self._send_verdict(HoldVerdictCmd(hold=message.hold, to="scripts"), token)
            return
        conv = self.dialogue.conversations.get(npc)
        if (
            message.kind == "bandit_enemy" and message.other != "PLAYER"
            and conv is not None and (conv.intent.goal, conv.intent.target) == ("fight", message.other)
            and self.fight_reason(npc) is None
        ):
            await self._send_verdict(HoldVerdictCmd(hold=message.hold, to="scripts"), token)
            return  # The accepted intent already chose this party member; keep its target.
        truce = self.truce(npc)
        quiet = self.quiet(npc)
        if message.kind == "party_enemy":
            await self._send_verdict(
                HoldVerdictCmd(
                    hold=message.hold,
                    to="parley" if quiet else "scripts",
                    ms=LEASE_MS if quiet else None,
                ),
                token,
            )
            return
        if not quiet:
            if not await self._send_verdict(HoldVerdictCmd(hold=message.hold, to="scripts"), token):
                return
            if npc not in self._attacking:
                self._attacking.add(npc)
                try:
                    entry = self._roster.get(npc)
                    view = self.perception.view(npc) if self.perception else None
                    name = entry.name if entry else (view.name if view else npc)
                    self.dialogue.change_intent(
                        npc, name, body=False, goal="fight", target="PLAYER", attitude="hostile",
                    )
                    conv = self.dialogue.conversations[npc]
                    # Also covers AIV_EnemyOverride and a sighting whose other was a companion.
                    await self.dialogue._attack_hero(conv, conv.intent)
                finally:
                    if self._generation == token[0]:
                        self._attacking.discard(npc)
            return
        # Renew before any body RPC or model call; a slow hail must never reopen vanilla aggression.
        if not await self._send_verdict(HoldVerdictCmd(hold=message.hold, to="parley", ms=LEASE_MS), token):
            return
        if self.hail and not truce and npc not in self._pending_hails:
            task = self._spawn(self._hail(npc, generation, token=token))
            if task is None:
                return
            self._pending_hails[npc] = task

            def finished(done: asyncio.Task[Any]) -> None:
                if self._generation == token[0] and self._pending_hails.get(npc) is done:
                    self._pending_hails.pop(npc, None)

            task.add_done_callback(finished)

    async def _hail(self, npc: str, generation: int, *, token: Token | None = None) -> None:
        if generation != self._generation:
            return
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        if self.bodies is None or self.talk is None:
            return
        encounter = self._encounter(npc)
        if encounter["hailed"] or encounter.get("hail_attempted") or encounter["id"] in self._hails:
            return
        # Snapshots work for free NPCs too and give the local band even before pushed views arrive.
        try:
            await self.link.snapshot(npc, timeout=1)
        except (GameError, TimeoutError):
            if not self._valid(token):
                return
            raise
        if not self._valid(token):
            return
        encounter = self._encounter(npc)
        key, members = encounter["id"], encounter["members"]
        if encounter["hailed"] or encounter.get("hail_attempted") or key in self._hails:
            return
        leader = max(members, key=self.lead)
        row = self._roster.get(leader)
        view = self.perception.view(leader) if self.perception else None
        state = row.state if row else (view.state if view else "")
        conv = self.dialogue.conversations.get(leader)
        if (not self.negotiable(leader) or asleep(state)
            or row is not None and row.activity != "routine"
            or self.talk.partner is not None and self.talk.partner.npc in members
            or self.dialogue.body_busy(leader)
            or conv is not None and conv.reply is not None and not conv.reply.done()):
            return
        task = asyncio.current_task()
        if task is not None:
            self._hails[key] = task

        def valid() -> bool:
            return (self._valid(token) and self._encounter_live(key)
                    and self.fight_reason(leader) is not None
                    and not self.truce(leader)
                    and (self.talk.partner is None or self.talk.partner.npc not in members))

        try:
            from .initiative import approach

            try:
                state = await self.link.story_state(npcs=[leader], timeout=1)
            except (GameError, TimeoutError):
                if not self._valid(token):
                    return
                raise
            entry = self.talk.people.get(leader)
            if (not valid() or state.get("dialog") or state.get("cutscene")
                or entry is None or entry.activity != "routine" or asleep(entry.state)
                or self.talk.partner is not None or self.bodies.busy(leader)):
                return
            # A native conversation defers the greeting; only an eligible approach uses the attempt.
            encounter = next((f for f in self._encounters() if f["id"] == key), None)
            if encounter is None:
                return
            self.chronicle.record({**encounter, "hail_attempted": True})
            approached = await approach(self.link, self.bodies, self.talk, leader, valid=valid)
            if not approached or not valid():
                return
            view = self.perception.view(leader) if self.perception else None
            snap = self._snapshots().get(leader)
            name = row.name if row else (view.name if view else (snap.npc.name if snap else leader))
            if not self.talk.begin(leader, name):
                return
            self.dialogue.open(leader, name, warm=False)
            turn = self.dialogue.event_turn(
                leader, HAIL_CUE, relevant=lambda: self._valid(token)
                and self._encounter_live(key) and (self._distance(leader) or 0) <= LEAVE_CM,
                tools={ULTIMATUM, "propose_deal", "set_intent", "recall"}, kind="bandit_hail",
            )
            if turn is not None and self._valid(token):
                encounter = next((f for f in self._encounters() if f["id"] == key), None)
                if encounter is not None:
                    self.chronicle.record({**encounter, "hailed": True, "leader": leader})
        finally:
            if self._generation == token[0] and self._hails.get(key) is task:
                self._hails.pop(key, None)

    def _spawn(self, coro: Coroutine[Any, Any, Any]) -> asyncio.Task[Any] | None:
        if self._closed:
            coro.close()
            return None

        async def run() -> Any:
            try:
                return await coro
            except (GameError, TimeoutError) as error:
                if not isinstance(error, GameDisconnected) and self._active_sync():
                    log.info("parley: %s", error)

        task = asyncio.create_task(run())
        self._background.add(task)
        task.add_done_callback(self._background.discard)
        return task

    def bandit(self, npc: str) -> bool:
        if not self._active_sync():
            return False
        npc = npc.upper()
        guild = self.dialogue.guild_of(npc)
        if guild is not None:
            self._guilds[npc] = guild
        if npc in self._guilds:
            return self._guilds[npc] in self._killers
        # Only bandits can create these facts; they identify them before the roster arrives.
        if (idx := _parley_index(self.chronicle)) is not None:
            return npc in idx.bandit_npcs
        return any(
            (f.get("fact") == "truce" and npc in f.get("members", ()))
            or (f.get("fact") in {"parley_ultimatum", "parley_cause"} and f.get("npc") == npc)
            for f in self.chronicle.facts()
        )

    def _place(self, npc: str) -> str | None:
        view = self.perception.view(npc) if self.perception else None
        snap = self._snapshots().get(npc)
        points = (
            (view.waypoint, view.nearest_waypoint)
            if view
            else ((snap.npc.waypoint, snap.npc.nearest_waypoint) if snap else ())
        )
        place = self.places.of(*points) if self.places else None
        return place.id if place else None

    def members(self, npc: str) -> list[str]:
        """The band present at the deal: nearby bandits, or bandits at the same named place."""
        if not self._active_sync():
            return []
        npc = npc.upper()
        members = {npc}
        snapshots = self._snapshots()
        snap = snapshots.get(npc)
        if snap:
            self._guilds.update((o.id.upper(), o.guild) for o in snap.nearby_npcs)
            members.update(
                o.id.upper()
                for o in snap.nearby_npcs
                if o.guild in self._killers and not o.dead and o.distance <= NEAR_CM
            )
        view = self.perception.view(npc) if self.perception else None
        if view:
            members.update(
                o.id.upper()
                for o in view.sees
                if o.guild in self._killers and o.body != "dead" and o.distance <= NEAR_CM
            )
        if place := self._place(npc):
            known = set(snapshots) | set(self._roster)
            if self.perception:
                known.update(v.npc.upper() for v in self.perception.views())
            members.update(who for who in known if self.bandit(who) and self._place(who) == place)
        for encounter in self._encounters():
            if npc in encounter["members"]:
                members.update(encounter["members"])
        return sorted(members)

    def _distance(self, npc: str) -> float | None:
        if (entry := self._roster.get(npc)) is not None:
            return entry.distance
        if self._roster_complete:
            return math.inf  # absent from the full roster: beyond its 60 m radius, or gone
        view = self.perception.view(npc) if self.perception else None
        if view and view.hero:
            return view.hero.distance
        snap = self._snapshots().get(npc)
        player = getattr(getattr(self, "link", None), "player", None)
        if snap and player:
            return math.dist(snap.npc.pos, player.pos)
        return snap.player.distance if snap and snap.player else None

    def now(self) -> int | None:
        if not self._active_sync():
            return None
        if self._minute is not None:
            return self._minute
        snap = next(iter(self._snapshots().values()), None)
        if snap:
            return snap.world.day * 1440 + snap.world.hour * 60 + snap.world.minute
        return None

    def ultimatum(self, npc: str) -> Fact | None:
        if not self._active_sync():
            return None
        if (idx := _parley_index(self.chronicle)) is not None:
            return idx.uncleared_ultimatums.get(npc.upper())
        latest = next(
            (f for f in reversed(self.chronicle.facts("parley_ultimatum")) if f.get("npc") == npc.upper()),
            None,
        )
        return latest if latest and latest.get("status") != "cleared" else None

    def truce(self, npc: str) -> Fact | None:
        if not self._active_sync():
            return None
        now = self.now()
        key = npc.upper()
        if (idx := _parley_index(self.chronicle)) is not None:
            broken = idx.broken_truces
            truce = next(
                (
                    f
                    for f in reversed(idx.truces_by_member.get(key, ()))
                    if f.get("id") not in broken and (now is None or now < f["until"])
                ),
                None,
            )
        else:
            broken = {f.get("truce") for f in self.chronicle.facts("truce_broken")}
            truce = next(
                (
                    f
                    for f in reversed(self.chronicle.facts("truce"))
                    if key in f.get("members", ())
                    and f.get("id") not in broken
                    and (now is None or now < f["until"])
                ),
                None,
            )
        if truce:
            fresh = [f for member in truce["members"] for f in self._causes(member, truce)]
            armed = any(self._armed(member) for member in truce["members"])
            if fresh or (armed and not truce.get("armed", False)):
                self.chronicle.record(
                    {
                        "fact": "truce_broken",
                        "truce": truce["id"],
                        "npc": key,
                        "members": truce["members"],
                        "reason": fresh[-1].get("kind", "attack") if fresh else "weapon",
                    }
                )
                return None
        return truce

    def _armed(self, npc: str) -> bool:
        view = self.perception.view(npc) if self.perception else None
        return bool(view and view.hero and view.hero.seen and view.hero.weapon in DRAWN)

    def _causes(self, npc: str, after: Fact | None = None) -> list[Fact]:
        if (idx := _parley_index(self.chronicle)) is not None:
            after_seq = idx.after_seq_of(after)
            band = set(after["members"]) if after else set(self.members(npc))
            crimes = idx.crimes_latest
            seen_bucket = idx.crime_seen_by_npc.get(npc)
            seen = (
                {f.get("crime") for _, f in seen_bucket.since(after_seq)}
                if seen_bucket is not None
                else set()
            )
            matched: dict[int, Fact] = {}
            if (causes_bucket := idx.parley_causes_by_npc.get(npc)) is not None:
                for seq, f in causes_bucket.since(after_seq):
                    if not after or f.get("kind") in {"weapon", "theft"} or f.get("victim") in band:
                        matched[seq] = f
            if (witness_crimes := idx.crimes_by_witness.get(npc)) is not None:
                for seq, f in witness_crimes.since(after_seq):
                    kind = f.get("kind")
                    if (kind in {"attack", "murder"} and f.get("victim") in band) or (
                        after and kind == "theft"
                    ):
                        matched[seq] = f
            for cid in seen:
                if (id_crimes := idx.crimes_by_id.get(cid)) is not None:
                    for seq, f in id_crimes.since(after_seq):
                        kind = f.get("kind")
                        if (kind in {"attack", "murder"} and f.get("victim") in band) or (
                            after and kind == "theft"
                        ):
                            matched[seq] = f
                crime = crimes.get(cid, {})
                if crime.get("kind") in {"attack", "murder"} and crime.get("victim") in band:
                    if (seen_all := idx.crime_seen_by_crime.get(cid)) is not None:
                        for seq, f in seen_all.since(after_seq):
                            matched[seq] = f
            return [matched[seq] for seq in sorted(matched)]
        facts = self.chronicle.facts()
        start = next((i + 1 for i, f in enumerate(facts) if f is after), 0) if after else 0
        band = set(after["members"]) if after else set(self.members(npc))
        crimes = {f.get("id"): f for f in facts if f.get("fact") == "crime"}
        seen = {
            f.get("crime") for f in facts[start:] if f.get("fact") == "crime_seen" and f.get("npc") == npc
        }
        out = []
        for f in facts[start:]:
            if f.get("fact") == "parley_cause" and f.get("npc") == npc:
                # The witness and local victim were checked at the event; a truce has a fixed band.
                if not after or f.get("kind") in {"weapon", "theft"} or f.get("victim") in band:
                    out.append(f)
            if f.get("fact") == "crime" and (npc in f.get("witnesses", ()) or f.get("id") in seen):
                if f.get("kind") in {"attack", "murder"} and f.get("victim") in band:
                    out.append(f)
                elif after and f.get("kind") == "theft":
                    out.append(f)
            elif f.get("fact") == "crime_seen" and f.get("crime") in seen:
                crime = crimes.get(f.get("crime"), {})
                if crime.get("kind") in {"attack", "murder"} and crime.get("victim") in band:
                    out.append(f)
        return out

    def fight_reason(
        self, npc: str, snap: Snapshot | None = None, target: str | None = "PLAYER",
    ) -> str | None:
        if not self._active_sync():
            return None
        npc = npc.upper()
        target = target.upper() if target else None
        party = getattr(getattr(self, "link", None), "party", None) or {}
        if target != "PLAYER" and (
            target is None or not (self.companion(target) or party.get(target, (0, 0))[1])
        ):
            return None
        if not self.negotiable(npc):
            return None
        self.tick()
        truce = self.truce(npc)
        if truce:
            return AGREEMENT
        if self._armed(npc) or any(f.get("kind") in {"attack", "murder"} for f in self._causes(npc)):
            return None
        now = self.now()
        if (idx := _parley_index(self.chronicle)) is not None:
            truces = idx.truces_by_member.get(npc)
            latest_truce = truces[-1] if truces else None
            if (
                latest_truce
                and now is not None
                and now < latest_truce["until"]
                and latest_truce["id"] in idx.broken_truces
            ):
                return None
            if npc in idx.caught_npcs:
                return None
        else:
            latest_truce = next(
                (f for f in reversed(self.chronicle.facts("truce")) if npc in f.get("members", ())),
                None,
            )
            if (
                latest_truce
                and now is not None
                and now < latest_truce["until"]
                and any(
                    f.get("truce") == latest_truce["id"] for f in self.chronicle.facts("truce_broken")
                )
            ):
                return None
            if any(f.get("npc") == npc for f in self.chronicle.facts("caught")):
                return None
        own = self.ultimatum(npc)
        if own and (own.get("answered") or own.get("status") == "expired"):
            return None
        nearby = self.members(npc)
        leader = max(nearby, key=self.lead)
        threat = self.ultimatum(leader)
        if leader != npc and self.lead(leader) > self.lead(npc) and threat:
            if self._distance(leader) is not None and self._distance(leader) <= NEAR_CM:
                if threat.get("answered") or threat.get("status") == "expired":
                    return None
        return NO_REASON

    def hero_said(self, npc: str) -> None:
        if not self._active_sync():
            return
        threat = self.ultimatum(npc)
        if threat and threat.get("status") == "active" and not threat.get("answered"):
            self.chronicle.record({**threat, "answered": True})

    async def accept_deal(
        self, npc: str, hours: int | None = None, *, now: int | None = None,
        native_attitude: str = "ATT_NEUTRAL",
    ) -> None:
        token = self._token()
        if not self._valid(token):
            return
        npc = npc.upper()
        if not self.bandit(npc):
            return
        if threat := self.ultimatum(npc):
            self.chronicle.record({**threat, "status": "cleared", "why": "deal"})
        if hours is None:
            return
        if now is None:
            now = self.now()
        if now is None or not 1 <= hours <= 24:
            raise ValueError("truce needs the game clock and 1–24 hours")
        members = self.members(npc)
        self.chronicle.record(
            {
                "fact": "truce",
                "id": f"truce-{uuid.uuid4().hex[:8]}",
                "npc": npc,
                "members": members,
                "until": now + hours * 60,
                "hours": hours,
                "armed": any(self._armed(member) for member in members),
            }
        )
        calm = []
        snap = self._snapshots().get(npc)
        names = {o.id: o.name for o in snap.nearby_npcs} if snap else {}
        for member in members:
            conv = self.dialogue.conversations.get(member)
            if not (conv and (conv.intent.goal, conv.intent.target) == ("fight", "PLAYER")):
                if not self.dialogue.fights_hero(member):
                    continue
            name = conv.persona.name if conv else names.get(member, member)
            self.dialogue.change_intent(member, name, body=False, goal="none", target=None, attitude="wary")
            conv = self.dialogue.conversations[member]
            calm.append((conv, conv.intent))
        # The accepted truce cancels queued attacks and ends existing fights without waiting for speech.
        for conv, intent in calm:
            if not self._valid(token):
                return
            await self.dialogue._calm(conv, intent, native_attitude=native_attitude)

    def tick(self) -> None:
        if not self._active_sync():
            return
        token = self._token()
        for encounter in self._encounters():
            distances = [self._distance(who) for who in encounter["members"]]
            far = all(distance is not None and distance > LEAVE_CM for distance in distances)
            key = encounter["id"]
            since = self._far_since.get(key)
            if far and since is None:
                self._far_since[key] = self._ticks
            elif far and self._ticks - since >= LEAVE_MS:
                self.chronicle.record({**encounter, "status": "closed", "why": "left"})
                self._far_since.pop(key, None)
            elif not far and since is not None:
                self._far_since.pop(key, None)
        if (idx := _parley_index(self.chronicle)) is not None:
            open_items = idx.ordered_open_ultimatums()
        else:
            latest = {f["npc"]: f for f in self.chronicle.facts("parley_ultimatum")}
            open_items = [
                (npc, threat)
                for npc, threat in latest.items()
                if threat.get("status") in {"active", "expired"}
            ]
        for npc, threat in open_items:
            distance = self._distance(npc)
            if distance is not None and distance > NEAR_CM:
                self.chronicle.record({**threat, "status": "cleared", "why": "left"})
                continue
            elif threat["status"] == "active" and self._ticks >= threat["deadline"]:
                threat = {**threat, "status": "expired"}
                self.chronicle.record(threat)
            if threat.get("status") == "expired" and not threat.get("notified"):
                conv = self.dialogue.conversations.get(npc)
                if conv is None:
                    entry = self._roster.get(npc)
                    snap = self._snapshots().get(npc)
                    name = entry.name if entry else (snap.npc.name if snap else threat["name"])
                    conv = self.dialogue.open(npc, name, warm=False)
                if conv.reply is not None and not conv.reply.done():
                    continue  # event_turn queues only a remark when busy; deliver an actual turn later
                turn = self.dialogue.event_turn(
                    npc,
                    EXPIRY_CUE,
                    relevant=lambda npc=npc, key=threat["id"], token=token: self._relevant(npc, key, token),
                    tools={"set_intent", "recall", ULTIMATUM, "propose_deal"},
                    kind="ultimatum",
                )
                if turn is not None:
                    self.chronicle.record({**threat, "notified": True})

    def _relevant(self, npc: str, key: str, token: Token | None = None) -> bool:
        if token is not None:
            if not self._valid(token):
                return False
        elif not self._active_sync():
            return False
        threat = self.ultimatum(npc)
        distance = self._distance(npc)
        return bool(
            threat
            and threat.get("id") == key
            and threat.get("status") == "expired"
            and distance is not None
            and distance <= NEAR_CM
        )

    async def run(self) -> None:
        while not self._closed and not _link_closed(getattr(self, "link", None)):
            if self._active_sync():
                self.tick()
            if await _wait_stop_or_disconnect(
                getattr(self, "link", None), getattr(self, "_stop_event", None), 0.25
            ):
                break

    async def close(self) -> None:
        was_closed = self._closed
        self._closed = True
        if not was_closed:
            self._loading = False
            self._generation += 1
            self._seen_world_gen = _world_generation(getattr(self, "link", None))
            stop_event = getattr(self, "_stop_event", None)
            if stop_event is not None:
                stop_event.set()
            invalidated = getattr(self, "_world_invalidated", None)
            if invalidated is not None:
                invalidated.set()
            for attr in (
                "_pending_hails",
                "_hails",
                "_far_since",
                "_attacking",
                "_roster",
                "_guilds",
                "_last_balance",
            ):
                coll = getattr(self, attr, None)
                if isinstance(coll, (dict, set)):
                    coll.clear()
            self._ticks = 0
            self._minute = None
            self._roster_complete = False
            link = getattr(self, "link", None)
            listeners = getattr(link, "listeners", None)
            if isinstance(listeners, list) and self._on_message in listeners:
                listeners.remove(self._on_message)
            dialogue = getattr(self, "dialogue", None)
            extensions = getattr(dialogue, "extensions", None)
            if isinstance(extensions, list) and self in extensions:
                extensions.remove(self)
            on_player_said = getattr(dialogue, "on_player_said", None)
            if isinstance(on_player_said, list) and self.hero_said in on_player_said:
                on_player_said.remove(self.hero_said)
            if getattr(dialogue, "fight_reason", None) == self.fight_reason:
                dialogue.fight_reason = None
            if getattr(dialogue, "balance", None) == self.balance:
                dialogue.balance = None
        current = asyncio.current_task()
        background = getattr(self, "_background", None)
        tasks = [t for t in tuple(background) if t is not current] if background is not None else []
        for task in tasks:
            if not task.done() and not task.cancelling():
                task.cancel()
        if tasks:
            await asyncio.gather(*tasks, return_exceptions=True)

    async def prepare(self, npc: str) -> None:
        if not self._active_sync():
            return
        self.tick()

    def balance(self, npc: str) -> str | None:
        """The quick model's balance, using only snapshots and cached information, without I/O."""
        if not self._active_sync():
            return None
        npc = npc.upper()
        guild = self.dialogue.guild_of(npc)
        if guild is None:
            guild = self._guilds.get(npc)
        if guild is None:
            return self._last_balance.get(npc)
        if guild not in self._killers:
            return None
        return self._balance(npc) or self._last_balance.get(npc)

    def _balance(self, npc: str, *, combat: bool = False) -> str | None:
        snap = self._snapshots().get(npc)
        if snap is None or snap.player is None:
            return None
        view = self.perception.view(npc) if self.perception else None
        guild = self.dialogue.guild_of(npc) or self._guilds.get(npc)
        allies = {guild} if combat and guild not in self._killers else self._killers
        band = {
            npc,
            *(o.id for o in snap.nearby_npcs if o.guild in allies and (not combat or not self.companion(o.id))
              and not o.dead and o.distance <= NEAR_CM),
        }
        if view:
            band.update(
                o.id for o in view.sees if o.guild in allies and (not combat or not self.companion(o.id))
                and o.body != "dead" and o.distance <= NEAR_CM
            )
        down = {o.id for o in view.sees if o.body in {"down", "dead"}} if view else set()
        down |= {who for who in band if who in self._roster and self._roster[who].activity == "down"}
        if snap.npc.hp <= 0:
            down.add(npc)
        count = len(band - down)
        companions = {
            o.id
            for o in snap.nearby_npcs
            if not o.dead and o.distance <= NEAR_CM and self.companion(o.id) and o.id not in down
        }
        hero = snap.player
        health = hero.hp / max(1, hero.hp_max) if hero.hp is not None and hero.hp_max else 1
        armor = (
            1.5
            if hero.armor and _HERO_ELITE_ARMORS and hero.armor.startswith(_HERO_ELITE_ARMORS)
            else (0.5 if hero.armor else 0)
        )
        armed = 0.5 if hero.melee or hero.ranged else 0
        hero_strength = (0.75 + armor + armed) * max(0.2, health) + len(companions)
        own_health = snap.npc.hp / max(1, snap.npc.hp_max)
        band_strength = max(0, count - 1) + max(0, own_health)
        verdict = (
            "он опасен"
            if hero_strength > band_strength * 1.3
            else (
                "он слабее вас"
                if hero_strength < band_strength * 0.7
                else "силы равны"
            )
        )
        state = "ранен" if health < 1 else "цел"
        line = (
            f"Силы: {verdict}; вас на ногах {count}, "
            f"спутников у героя {len(companions)}; "
            f"герой {state}, {'в доспехе' if hero.armor else 'без доспеха'}, "
            f"{'с оружием' if armed else 'без оружия'}."
        )
        self._last_balance[npc] = line
        return line

    def combat_balance(self, npc: str) -> str | None:
        """The same comparison for a human fighting the hero, including non-bandits."""
        if not self._active_sync():
            return None
        return self._balance(npc.upper(), combat=True)

    def situation(self, npc: str) -> str | None:
        if not self._active_sync():
            return None
        npc = npc.upper()
        if not self.bandit(npc):
            return None
        lines = [balance] if (balance := self._balance(npc)) else []
        reason = self.fight_reason(npc)
        if truce := self.truce(npc):
            until = truce["until"]
            lines.append(
                f"У вашей шайки уговор с героем до дня {until // 1440 + 1}, "
                f"{until % 1440 // 60:02d}:{until % 60:02d}: "
                "не трогать его без нового повода."
            )
        if threat := self.ultimatum(npc):
            left = max(0, math.ceil((threat["deadline"] - self._ticks) / 1000))
            lines.append(
                f"Твой ультиматум: {threat['demand']}; "
                + ("срок вышел." if threat["status"] == "expired" else f"осталось {left} с.")
            )
        if reason == NO_REASON:
            lines.append("Сначала давишь словами: требуешь, торгуешься, пугаешь; дерёшься, когда есть повод.")
        return "\n".join(lines) or None

    all_tools = (ULTIMATUM_TOOL,)

    def tools(self, npc: str) -> list[Tool]:
        if not self._active_sync():
            return []
        return [ULTIMATUM_TOOL] if self.negotiable(npc) else []

    async def handle(
        self,
        dialogue: DialogueManager,
        conv: Conversation,
        call: ToolCall,
        snap: Snapshot | None,
    ) -> ToolOutcome | None:
        if call.name != ULTIMATUM:
            return None
        if not self._active_sync():
            return ToolOutcome("Отклонено: мир сейчас загружается.", "rejected")
        demand, seconds = call.arguments.get("demand"), call.arguments.get("seconds")
        if not self.bandit(conv.npc):
            return ToolOutcome("Отклонено: ultimatum доступен только бандитам.", "rejected")
        if not isinstance(demand, str) or not demand.strip():
            return ToolOutcome("Отклонено: укажи своё требование.", "rejected")
        if type(seconds) is not int or not 10 <= seconds <= 60:
            return ToolOutcome("Отклонено: seconds — целое число от 10 до 60.", "rejected")
        if snap:
            self._ticks = max(self._ticks, snap.t)
        self.chronicle.record(
            {
                "fact": "parley_ultimatum",
                "id": f"ult-{uuid.uuid4().hex[:8]}",
                "npc": conv.npc,
                "name": conv.persona.name,
                "demand": demand.strip(),
                "seconds": seconds,
                "deadline": self._ticks + seconds * 1000,
                "status": "active",
                "answered": False,
            }
        )
        return ToolOutcome(
            "Принято: требование поставлено; дай герою ответить или дождись срока.", "accepted"
        )

    def _victim(self, npc: str, name: str | None) -> str:
        if not name or name == "you":
            return npc
        if self.bandit(name):
            return name.upper()
        snap = self._snapshots().get(npc)
        return next((o.id for o in snap.nearby_npcs if o.name == name), name) if snap else name

    def _cause(self, npc: str, kind: str, culprit: str, victim: str = "") -> None:
        if not self._active_sync():
            return
        npc, culprit, victim = npc.upper(), culprit.upper(), victim.upper()
        if not self.bandit(npc) or (culprit != "PLAYER" and not self.companion(culprit)):
            return
        if kind in {"attack", "murder"}:
            band = set(self.members(npc))
            snap = self._snapshots().get(npc)
            if snap:
                band.update(o.id.upper() for o in snap.nearby_npcs if o.guild in self._killers)
            view = self.perception.view(npc) if self.perception else None
            if view:
                band.update(o.id.upper() for o in view.sees if o.guild in self._killers)
            if victim not in band:
                return
        self.chronicle.record(
            {"fact": "parley_cause", "npc": npc, "kind": kind, "culprit": culprit, "victim": victim}
        )

    def _on_message(self, msg: GameMessage) -> None:
        if self._closed:
            return
        match msg:
            case Hello():
                self._reset_world(loading=False)
            case Loading():
                self._reset_world(loading=True)
            case Session():
                self._reset_world(loading=False)
            case WorldLoaded():
                portal = self._loading
                if portal or self._seen_world_gen != _world_generation(getattr(self, "link", None)):
                    self._reset_world(loading=False)
                    if portal and self._active_sync():
                        # No Session means a portal: the hero left the old world's demands behind.
                        if (idx := _parley_index(self.chronicle)) is not None:
                            npcs = list(idx.ultimatum_order)
                        else:
                            npcs = list(
                                dict.fromkeys(
                                    f["npc"] for f in self.chronicle.facts("parley_ultimatum")
                                )
                            )
                        for npc in npcs:
                            if threat := self.ultimatum(npc):
                                self.chronicle.record({**threat, "status": "cleared", "why": "left"})
                        for encounter in self._encounters():
                            self.chronicle.record({**encounter, "status": "closed", "why": "world"})
            case Snapshot():
                if not self._active_sync():
                    return
                self._ticks = max(self._ticks, msg.t)
                self._minute = msg.world.day * 1440 + msg.world.hour * 60 + msg.world.minute
            case NpcViews():
                if not self._active_sync():
                    return
                self._ticks = max(self._ticks, msg.t)
                for view in msg.views:
                    if view.time is not None:
                        self._minute = view.time
            case NpcRoster():
                if not self._active_sync():
                    return
                self._ticks = max(self._ticks, msg.t)
                if msg.full:
                    self._roster.clear()
                    self._roster_complete = True
                self._roster.update((p.id.upper(), p) for p in msg.npcs)
                self._guilds.update((p.id.upper(), p.guild) for p in msg.npcs)
            case PerceptionHeld(kind="bandit_enemy" | "party_enemy"):
                token = self._token()
                if self._active_sync() and self._valid(token):
                    self._spawn(self._held(msg, self._generation, token=token))
            case Perception():
                if not self._active_sync():
                    return
                kind = {
                    "ASSESSDAMAGE": "attack",
                    "ASSESSOTHERSDAMAGE": "attack",
                    "ASSESSMURDER": "murder",
                    "DRAWWEAPON": "weapon",
                    "ASSESSTHEFT": "theft",
                }.get(msg.perc)
                if kind:
                    self._cause(
                        msg.npc, kind, msg.other, msg.npc if msg.perc == "ASSESSDAMAGE" else msg.victim or ""
                    )
            case NpcEvent():
                if not self._active_sync():
                    return
                kind = {
                    "attack": "attack",
                    "npc_attack": "attack",
                    "murder": "murder",
                    "theft": "theft",
                    "weapon_drawn": "weapon",
                }.get(msg.kind)
                if kind:
                    self._cause(msg.npc, kind, msg.other, msg.victim or self._victim(msg.npc, msg.detail))
            case HeroDeed() | NpcDeed():
                if not self._active_sync():
                    return
                culprit = msg.culprit if isinstance(msg, NpcDeed) else "PLAYER"
                # Raw item pickup is not proof of theft (own property, dropped items, public rooms).
                # Theft uses the existing crime facts or native ASSESSTHEFT/NpcEvent witnesses.
                kind = {"attack": "attack", "murder": "murder"}.get(msg.kind)
                if kind:
                    for witness in msg.witnesses:
                        self._cause(witness, kind, culprit, msg.victim)

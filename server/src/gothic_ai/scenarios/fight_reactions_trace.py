"""Combat observation trace, melee geometry checks, and hit-window guards for fight_reactions."""

from __future__ import annotations

import asyncio
import logging
import math
import re
import time
from collections import deque
from collections.abc import Awaitable, Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from ..game import GameError, GameLink
from ..protocol import Beasts, DebugCmd, GameMessage, LineStarted, NpcEvent, PerceptionHeld, Result

log = logging.getLogger(__name__)


@dataclass
class CombatTrace:
    """Keep actual game timestamps, independently of command receipts and wall-clock polling."""

    symbols: dict[int, str]
    armed: dict[str, int] = field(default_factory=dict)
    strikes: dict[str, list[int]] = field(default_factory=dict)
    strike_targets: dict[str, list[tuple[int, int]]] = field(default_factory=dict)
    contacts: dict[str, list[tuple[int, int]]] = field(default_factory=dict)
    received_contacts: dict[str, list[tuple[int, int]]] = field(default_factory=dict)
    event_ids: set[int] = field(default_factory=set)
    native_events: dict[str, deque[dict[str, Any]]] = field(default_factory=dict)
    damage: dict[str, list[tuple[int, int]]] = field(default_factory=dict)
    damage_wall: dict[str, list[float]] = field(default_factory=dict)
    positions: dict[str, tuple[float, float, float]] = field(default_factory=dict)
    target: dict[str, int] = field(default_factory=dict)
    targets_seen: dict[str, set[int]] = field(default_factory=dict)
    entities: dict[str, int] = field(default_factory=dict)
    hp: dict[str, int] = field(default_factory=dict)
    weapons: dict[str, int] = field(default_factory=dict)
    interruptible: dict[str, bool] = field(default_factory=dict)
    latest: dict[str, dict[str, Any]] = field(default_factory=dict)
    latest_rows: dict[str, dict[str, Any]] = field(default_factory=dict)
    game_ms: dict[str, int] = field(default_factory=dict)
    attacking: dict[str, bool] = field(default_factory=dict)
    events: list[tuple[float, GameMessage]] = field(default_factory=list)
    commands: list[tuple[float, str, str, dict[str, Any]]] = field(default_factory=list)
    wolves: list[str] = field(default_factory=list)
    wolf_states: dict[str, list[str]] = field(default_factory=dict)

    def body(self, packet: dict[str, Any]) -> None:
        for row in packet["observations"]:
            who = self.symbols.get(row["script_symbol"])
            if who is None:
                continue
            own, now = row["self"], row["t_game_ms"]
            if who not in self.entities:
                log.info(
                    "fight_reactions body npc=%s entity=%d pos=%s weapon=%d hp=%d",
                    who,
                    row["entity_id"],
                    own["position_world_cm"],
                    own["weapon_state"],
                    own["hp"],
                )
            self.positions[who] = tuple(own["position_world_cm"])
            self.target[who] = row["target"]["entity_id"]
            self.targets_seen.setdefault(who, set()).add(self.target[who])
            self.entities[who] = row["entity_id"]
            self.weapons[who] = own["weapon_state"]
            self.interruptible[who] = own["interruptible"]
            self.latest[who] = own
            self.latest_rows[who] = row
            self.game_ms[who] = now
            if own["weapon_state"] >= 2:
                self.armed.setdefault(who, now)
            attacking = bool(own["attack_anim"])
            if attacking and not self.attacking.get(who, False):
                self.strikes.setdefault(who, []).append(now)
                self.strike_targets.setdefault(who, []).append((now, self.target[who]))
                log.info(
                    "fight_reactions strike npc=%s target_entity=%d game_ms=%d", who, self.target[who], now
                )
            self.attacking[who] = attacking
            before = self.hp.get(who)
            if before is not None and own["hp"] < before:
                self.damage.setdefault(who, []).append((now, before - own["hp"]))
                self.damage_wall.setdefault(who, []).append(time.monotonic())
                log.info("fight_reactions damage npc=%s game_ms=%d hp_lost=%d", who, now, before - own["hp"])
            self.hp[who] = own["hp"]
            for event in row.get("events", []):
                if (
                    event["perspective"] != "self"
                    or event["source_entity_id"] != row["entity_id"]
                    or event["event_id"] in self.event_ids
                ):
                    continue
                self.event_ids.add(event["event_id"])
                at, code = event["source_game_ms"], event["code"]
                self.native_events.setdefault(who, deque(maxlen=256)).append({
                    "event": event, "observed_target": self.target[who],
                    "attack_anim": attacking, "body_state_base": own.get("body_state_base"),
                    "defence_active": own.get("defence_active"),
                    "queued_primitive": own.get("queued_primitive"), "hp": own["hp"],
                })
                if code == 3:  # Native hit applied after the real range/focus checks.
                    # Native events omit the victim. This is the target observed with the
                    # event's delivery, retained for diagnostics rather than authoritative attribution.
                    self.contacts.setdefault(who, []).append((at, self.target[who]))
                    log.info(
                        "fight_reactions contact npc=%s observed_target_entity=%d game_ms=%d event_id=%d",
                        who, self.target[who], at, event["event_id"],
                    )
                elif code in (9, 10):  # A contact is real even when armor absorbs all HP loss.
                    self.received_contacts.setdefault(who, []).append((at, code))
                    log.info(
                        "fight_reactions contact received npc=%s code=%d game_ms=%d event_id=%d",
                        who, code, at, event["event_id"],
                    )

    def message(self, msg: GameMessage) -> None:
        if isinstance(msg, Beasts):
            self.wolves = [w.id for w in msg.wolves]
            for wolf in msg.wolves:
                history = self.wolf_states.setdefault(wolf.id, [])
                if not history or history[-1] != wolf.state:
                    history.append(wolf.state)
        if isinstance(msg, LineStarted | NpcEvent | PerceptionHeld):
            self.events.append((time.monotonic(), msg))

    def distance(self, one: str, other: str) -> float | None:
        a, b = self.positions.get(one), self.positions.get(other)
        return math.dist(a, b) if a is not None and b is not None else None

    def horizontal_distance(self, one: str, other: str) -> float | None:
        a, b = self.positions.get(one), self.positions.get(other)
        return math.dist(a[::2], b[::2]) if a is not None and b is not None else None

    def strike_after(self, npc: str, target: str, after: int) -> int | None:
        """A real post-hit strike at the attacker, with the target captured when the strike began."""
        entity = self.entities.get(target)
        return next(
            (t for t, victim in self.strike_targets.get(npc, []) if t >= after and victim == entity), None
        )

    def window_interference(self, npc: str, start: int, end: int) -> tuple[list[int], list[int]]:
        """Attack starts and native contacts in (start, end], regardless of observed target."""
        return (
            [t for t in self.strikes.get(npc, ()) if start < t <= end],
            [t for t, _ in self.contacts.get(npc, ()) if start < t <= end],
        )

    def hit_ready(self, attacker: str, defender: str) -> bool:
        a, b = self.latest_rows.get(attacker, {}), self.latest_rows.get(defender, {})
        own, target = a.get("self", {}), b.get("target", {})
        return (
            not own.get("attack_anim", True) and not own.get("prehit", True)
            and attacker in self.entities and target.get("entity_id") == self.entities[attacker]
            and all(target.get(k) is True for k in ("visible", "melee_line_clear", "in_w_range", "focus_30"))
            and obstacles_clear(a, 120) and obstacles_clear(b, 120)
        )

    def companion_idle(self, npc: str) -> bool:
        row = self.latest_rows.get(npc, {})
        own = row.get("self", {})
        return (
            row.get("target", {}).get("entity_id") == 0
            and not own.get("attack_anim", True) and not own.get("prehit", True)
        )

    def validate_hit_preparation(self, attacker: str, hit: int, geometry: dict[str, Any]) -> None:
        recent = [t for t in self.strikes.get(attacker, ()) if hit - 100 <= t <= hit]
        if (
            recent or geometry.get("attacker_attack_anim") is not False
            or geometry.get("attacker_prehit") is not False
        ):
            raise GameError(
                f"fight_reactions setup: companion was attacking at H={hit}; "
                f"recent_strikes_game_ms={recent}, geometry={geometry}"
            )

    def hit_geometry(self, attacker: str, defender: str) -> dict[str, Any]:
        target = self.latest_rows.get(defender, {}).get("target", {})
        return {
            "positions": {n: self.positions.get(n) for n in (attacker, defender)},
            "body_game_ms": {n: self.game_ms.get(n) for n in (attacker, defender)},
            "distance_cm": self.distance(attacker, defender),
            "target_entity": target.get("entity_id"),
            **{k: target.get(k) for k in ("visible", "melee_line_clear", "in_w_range", "focus_30")},
            "attacker_target_entity": self.target.get(attacker),
            "attacker_attack_anim": self.latest.get(attacker, {}).get("attack_anim"),
            "attacker_prehit": self.latest.get(attacker, {}).get("prehit"),
            "defender_attack_anim": self.latest.get(defender, {}).get("attack_anim"),
            "local_obstacles": {
                n: self.latest_rows.get(n, {}).get("local_obstacles") for n in (attacker, defender)
            },
        }

    def first_contact(self, npc: str, target: str) -> int | None:
        """Diagnostic applied event with its target observed on delivery, possibly already changed."""
        entity = self.entities.get(target)
        return min((t for t, victim in self.contacts.get(npc, []) if victim == entity), default=None)

    def first_received_contact(self, npc: str) -> int | None:
        return min((t for t, _ in self.received_contacts.get(npc, [])), default=None)


def obstacles_clear(row: dict[str, Any], clearance_cm: float) -> bool:
    scan = row.get("local_obstacles", {})
    rays = scan.get("rays", ())
    return (
        scan.get("ray_range_cm", 0) >= clearance_cm and len(rays) == 16
        and all(not ray.get("hit", True) or ray.get("distance_cm", 0) >= clearance_cm for ray in rays)
    )


async def wait_hit_geometry(
    link: GameLink, trace: CombatTrace, attacker: str, defender: str, timeout: float = 5,
) -> bool:
    """Wait for an idle companion and an open melee line; the defender may be attacking."""
    def ready() -> bool:
        return trace.hit_ready(attacker, defender) and trace.companion_idle(attacker)

    if ready():
        return True
    changed = asyncio.Event()

    def observed(_packet: dict[str, Any]) -> None:
        # CombatTrace.body is registered first, so these states belong to this packet.
        changed.set()

    link.raw_body_listeners.append(observed)
    try:
        async with asyncio.timeout(timeout):
            while not ready():
                await changed.wait()
                changed.clear()
        return True
    except TimeoutError:
        return False
    finally:
        link.raw_body_listeners.remove(observed)


@contextmanager
def suppress_companion_defense(
    orders: Any, npc: str, link: GameLink, closed: Callable[[], bool],
) -> Iterator[Callable[[], None]]:
    """Mute only this companion, restoring synchronously in the boundary body packet."""
    original = orders._stand_up
    restored = False

    def stand_up(who: str, foe: str, did: str, *, struck: bool) -> None:
        if who.upper() != npc.upper():
            original(who, foe, did, struck=struck)

    def restore() -> None:
        nonlocal restored
        if not restored:
            orders._stand_up = original
            restored = True

    def check_closed() -> None:
        if closed():
            restore()

    def observed(_packet: dict[str, Any]) -> None:
        check_closed()

    orders._stand_up = stand_up
    link.raw_body_listeners.append(observed)
    try:
        yield check_closed
    finally:
        restore()
        link.raw_body_listeners.remove(observed)


async def stopped_companion_hit(
    link: GameLink, trace: CombatTrace, attacker: str, defender: str,
    stop: Callable[[], Awaitable[None]],
    *, on_hit: Callable[[dict[str, Any], dict[str, Any]], None] | None = None,
) -> tuple[dict[str, Any], dict[str, Any]]:
    """A stop receipt and observed idle body must precede the guaranteed hit."""
    await stop()
    if not await wait_hit_geometry(link, trace, attacker, defender):
        geometry = trace.hit_geometry(attacker, defender)
        log.error("fight_reactions H=None geometry=%s", geometry)
        raise GameError(f"fight_reactions setup: no idle open melee geometry before hit; {geometry}")
    selected = trace.hit_geometry(attacker, defender)
    command = DebugCmd(req=link._next_id("r"), cmd="npc_hit", npc=defender, by=attacker)
    notified = False

    def publish(value: Any) -> None:
        nonlocal notified
        if (
            on_hit is not None and not notified and isinstance(value, dict)
            and type(value.get("game_ms")) is int
        ):
            notified = True
            on_hit(value, selected)

    def received(msg: GameMessage) -> None:
        if isinstance(msg, Result) and msg.req == command.req and msg.ok:
            # Result precedes post-H body packets on this WS. Arm the boundary now,
            # before the receive loop can dispatch another frame without yielding.
            publish(msg.value)

    link.listeners.append(received)
    try:
        response = await link._request(command, 5)
        publish(response.value)  # Also support links that return without dispatching Result.
        return response.value or {}, selected
    finally:
        link.listeners.remove(received)


def combat_shouts(log_file: Path, npc: str) -> list[int]:
    """Only successful native audio playback logs count; a queued or suppressed SVM is insufficient."""
    if not log_file.exists():
        return []
    pattern = re.compile(
        rf"\[ai\] {re.escape(npc)} combat shout \S+ audio_ms=(\d+)(?: replaced=0)? game_ms=(\d+)"
    )
    return [int(t) for ms, t in pattern.findall(log_file.read_text(errors="replace")) if int(ms) > 0]

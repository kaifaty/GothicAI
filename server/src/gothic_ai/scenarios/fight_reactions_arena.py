"""Arena constants, shared ReactionSession state, and setup helpers for fight_reactions."""

from __future__ import annotations

import asyncio
import logging
import time
from dataclasses import dataclass, field
from typing import Any

from ..bodies import Bodies
from ..brain import NpcPlanner
from ..dialogue import DialogueManager
from ..executor import Intent
from ..game import GameError, GameLink
from ..incidents import IncidentDesk
from ..protocol import ActionCmd, DebugCmd, GameMessage, NpcActCmd, NpcActResult, TriggerFired
from ..talk import TalkDesk
from ..triggers import STATE, removal, trigger
from .common import SharedBodyWatch, _until
from .fight_reactions_trace import CombatTrace, obstacles_clear

log = logging.getLogger(__name__)

CAVALORN = "BAU_4300_ADDON_CAVALORN"
BANDITS = ("BDT_1014_BANDIT_L", "BDT_1015_BANDIT_L")
ARENA = "NW_FARM1_FIELD_06"
PARKING = "NW_FARM1_PATH_CITY_16"
IDLE = "ZS_STAND_ARMSCROSSED"


@dataclass
class ReactionSession:
    """Shared mutable scenario state across setup, measurement, and cleanup phases."""

    link: GameLink
    dialogue: DialogueManager
    talk: TalkDesk
    incidents: IncidentDesk
    planner: NpcPlanner
    case: str
    log_dir: str
    trace: CombatTrace
    body_watch: SharedBodyWatch
    old_traits: Any
    old_allow: Any
    runner: asyncio.Task[None] | None
    event_turn: Any
    orig_send: Any
    parked: set[str] = field(default_factory=set)
    preparing: set[str] = field(default_factory=lambda: {CAVALORN, *BANDITS})
    results: dict[str, str] = field(default_factory=dict)
    anchor: tuple[float, float, float] = (0.0, 0.0, 0.0)

    def point(self, x: float, z: float = 0) -> list[float]:
        # The field is an open, gently sloping pasture. Move actors with the existing debug API:
        # npc_goto(to=PC_HERO,distance=0) supports arbitrary ground positions without a new command.
        return [self.anchor[0] + x, self.anchor[1], self.anchor[2] + z]

    async def put(self, npc: str, x: float, z: float = 0, face: str | None = None) -> None:
        await self.link.debug("player_goto", pos=self.point(x, z))
        await self.link.debug("npc_goto", npc=npc, to="PC_HERO", distance=0, face=face)

    def check(self, name: str, ok: bool, detail: object) -> None:
        self.results[name] = f"{'done' if ok else 'failed'} ({detail})"
        log.info("fight_reactions %-26s %s", name, self.results[name])

    def setup_allow(self, record: Any, choice: str) -> str | None:
        if record.id in self.preparing:
            return "scenario_setup"
        return self.old_allow(record, choice) if self.old_allow is not None else None

    async def finish_preparation(self) -> None:
        # A setup answer already in flight must not acquire authority when the gate opens.
        # Use the planner's normal conversation lifecycle to age it out, preserving any
        # real listen/follow hold, then let all setup requests settle behind the gate.
        for npc in self.preparing:
            record = self.planner.npcs.get(npc)
            if record is not None:
                was_talking = record.talking
                self.planner.talking(npc, not was_talking)
                self.planner.talking(npc, was_talking)
        if not await _until(
            lambda: all(
                record.flight is None and record.pending is None
                for npc in self.preparing
                if (record := self.planner.npcs.get(npc)) is not None
            ),
            10,
        ):
            raise GameError("fight_reactions setup: planner requests did not settle")
        self.preparing.clear()
        self.planner.allow = self.old_allow

    async def record_command(self, cmd: Any) -> None:
        if isinstance(cmd, ActionCmd | NpcActCmd):
            self.trace.commands.append((time.monotonic(), cmd.npc.upper(), cmd.action, dict(cmd.args)))
            if cmd.npc.upper() == CAVALORN and cmd.action == "fight":
                target = str(cmd.args.get("npc", "")).upper()
                log.info(
                    "fight_reactions companion fight target=%s companion_cm=%s hero_cm=%s hp=%s",
                    target,
                    self.trace.distance(CAVALORN, target),
                    self.trace.distance("PLAYER", target),
                    self.trace.hp,
                )
        await self.orig_send(cmd)

    async def setup_program(self, npc: str, tag: str, calls: list[Any]) -> None:
        """Execute native setup through a one-time program; story_eval accepts only predicates."""
        id = f"DIR_FIGHT_SETUP_{self.case.upper()}_{tag}"
        fired: asyncio.Future[TriggerFired] = asyncio.get_running_loop().create_future()

        def heard(msg: GameMessage) -> None:
            if isinstance(msg, TriggerFired) and msg.id == id and not fired.done():
                fired.set_result(msg)

        self.link.listeners.append(heard)
        try:
            await self.link.patch_graph([
                trigger(id, STATE, [{"do": "call", "call": call} for call in calls], npc=npc),
            ])
            result = await asyncio.wait_for(fired, 5)
            log.info("fight_reactions setup program %s result=%s", id, result)
            if result.error:
                raise GameError(f"fight_reactions setup: {id}: {result.error}")
        finally:
            self.link.listeners.remove(heard)
            await self.link.patch_graph([removal(id)])

    async def ready_companion_sword(self) -> None:
        # Attaching ends the idle script but its pose can still have occupied hands.
        # AI_ReadyMeleeWeapon drops its request if that pose cannot switch weapons.
        neutral = await self.link.act(CAVALORN, "play_ani", name="S_RUN")
        if neutral.status != "done":
            raise GameError(f"fight_reactions setup: neutral pose {neutral.status}: {neutral.detail}")
        ready = await _until(
            lambda: (
                self.trace.latest[CAVALORN].get("body_state_base") in (0, 1, 2, 3)
                and self.trace.interruptible.get(CAVALORN)
                and not any(self.trace.latest[CAVALORN].get("gates", {}).values())
            ),
            5,
        )
        before = await self.link.snapshot(CAVALORN, fresh=True)
        log.info(
            "fight_reactions companion pre-draw neutral=%s body=%s snapshot=%s",
            ready,
            self.trace.latest.get(CAVALORN),
            before.model_dump(),
        )
        if not ready:
            raise GameError("fight_reactions setup: companion did not reach switchable neutral pose")
        drawn = await self.link.act(CAVALORN, "draw_weapon", kind="melee")
        actual = await _until(
            lambda: self.trace.weapons.get(CAVALORN) in (2, 3) and self.trace.interruptible.get(CAVALORN),
            5,
        )
        after = await self.link.snapshot(CAVALORN, fresh=True)
        log.info(
            "fight_reactions companion post-draw receipt=%s actual=%s body=%s snapshot=%s",
            drawn,
            actual,
            self.trace.latest.get(CAVALORN),
            after.model_dump(),
        )
        if drawn.status != "done" or not actual:
            raise GameError("fight_reactions setup: companion melee preparation did not finish")

    async def grounded(self, npc: str, stage: str, hp: int, low: int, high: int) -> None:
        stable_at: int | None = None
        stable_y: float | None = None
        ready = False
        until = time.monotonic() + 5
        while time.monotonic() < until:
            own = self.trace.latest[npc]
            now = self.trace.game_ms[npc]
            y = own["position_world_cm"][1]
            distance = self.trace.distance(npc, CAVALORN)
            velocity = own.get("linear_velocity_cm_s")
            on_ground = (
                own["hp"] == hp and hp > 0
                and not own["in_air"] and not own["down"]
                and velocity is not None and abs(velocity[1]) <= 20
                and distance is not None and low <= distance <= high
            )
            if not on_ground:
                stable_at = None
            elif stable_at is None or stable_y is None or abs(y - stable_y) > 5:
                stable_at = now
                stable_y = y
            elif now - stable_at >= 750:
                ready = True
                break
            await asyncio.sleep(0.05)
        snapshot = await self.link.snapshot(CAVALORN if npc == "PLAYER" else npc, fresh=True)
        actual_hp = (
            snapshot.player.hp if npc == "PLAYER" and snapshot.player is not None else snapshot.npc.hp
        )
        log.info(
            "fight_reactions stage=%s npc=%s ready=%s body_game_ms=%s body=%s snapshot=%s",
            stage, npc, ready, self.trace.game_ms[npc], self.trace.latest[npc], snapshot.model_dump(),
        )
        if not ready or actual_hp != hp:
            raise GameError(f"fight_reactions setup: {npc} not safely grounded for {stage}")

    async def arena_geometry(self, stage: str, defenders: list[str]) -> dict[str, Any]:
        report: dict[str, Any] = {"stage": stage, "clear": True, "pairs": {}}
        for defender in defenders:
            response = await self.link._request(
                DebugCmd(req=self.link._next_id("r"), cmd="npc_los", npc=CAVALORN, to=defender), 5,
            )
            ray = response.value or {}
            clear = bool(
                (ray.get("center_clear") or ray.get("head_clear"))
                and obstacles_clear(self.trace.latest_rows[CAVALORN], 150)
                and obstacles_clear(self.trace.latest_rows[defender], 150)
            )
            report["pairs"][defender] = {
                "geometry": self.trace.hit_geometry(CAVALORN, defender),
                "npc_los": ray,
                "clear": clear,
            }
            report["clear"] = report["clear"] and clear
        log.info("fight_reactions arena_geometry=%s", report)
        return report

    async def stop_companion(self) -> None:
        assert self.talk.orders is not None
        orders = self.talk.orders
        stopped = await self.link.act(CAVALORN, "stop")
        if not stopped.ok:
            raise GameError(
                f"fight_reactions setup: stop {stopped.status}: {stopped.detail}"
            )
        if not await _until(lambda: CAVALORN not in orders.fights, 3):
            raise GameError("fight_reactions setup: prior companion duel did not stop")

    async def place_idle(self, npc: str, waypoint: str) -> None:
        receipts: dict[str, NpcActResult] = {}

        def heard(msg: GameMessage) -> None:
            if isinstance(msg, NpcActResult):
                receipts[msg.id] = msg

        self.link.listeners.append(heard)
        try:
            act = await self.link.npc_act(
                npc, "start_activity", state=IDLE, waypoint=waypoint,
                place=True, arrive=False, minutes=60,
            )
            if not await _until(lambda: act in receipts, 5):
                raise GameError(f"fight_reactions setup: {npc} placement receipt missing")
            ready = receipts[act]
            log.info(
                "fight_reactions placement npc=%s waypoint=%s result=%s", npc, waypoint, ready
            )
            if ready.status != "queued":
                raise GameError(
                    f"fight_reactions setup: {npc} placement {ready.status}: {ready.detail}"
                )
        finally:
            self.link.listeners.remove(heard)
        # Physical completion is proved by grounded(), not by leaving a long idle state.

    async def prepare_arena_base(self) -> None:
        await self.link.debug("player_goto", waypoint=ARENA)
        await self.link.debug("player_equip", item="ITAR_PAL_H")
        await self.link.debug("player_hp", hp=1000)
        await self.link.debug("skip_important", near=CAVALORN)
        await self.link.debug("npc_goto", npc=CAVALORN, waypoint=ARENA)
        ready = await Bodies(self.link).act(
            CAVALORN,
            "start_activity",
            state=IDLE,
            waypoint=ARENA,
            minutes=60,
            arrive=True,
            radius=100,
            timeout=15,
        )
        if ready.status != "arrived":
            raise GameError(f"fight_reactions setup: Cavalorn idle {ready.status}: {ready.detail}")
        self.anchor = (await self.link.snapshot(CAVALORN, fresh=True)).npc.pos

        # No stock wolf or sheep can become an unintended target or mask whose damage was observed.
        animals = {
            n.id
            for n in (await self.link.snapshot(CAVALORN, fresh=True)).nearby_npcs
            if n.guild >= 16 and not n.dead
        }
        animals.update(
            n.id
            for v in await self.link.npc_view([CAVALORN])
            for n in v.sees
            if n.guild >= 16 and n.body != "dead"
        )
        for other in animals:
            if other != CAVALORN:
                try:
                    await self.link.debug("kill", instance=other, near=CAVALORN)
                except GameError as err:
                    if str(err) != "it can't die now":
                        raise

        # The hero stays passive throughout all cases. No player attack or threat is injected.
        await self.link.debug("player_goto", pos=self.point(-900))
        if not await _until(lambda: CAVALORN in self.talk.people, 10):
            raise GameError("fight_reactions setup: Cavalorn absent from roster")
        if self.case != "sight":
            self.dialogue.open(CAVALORN, "Кавалорн").intent = Intent("follow_hero", "PLAYER", "friendly")

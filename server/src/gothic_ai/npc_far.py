"""Distance-level NPC results using live positions and the current routine as fallback.

A refresh is one tick's world, never a persistent cache. Routines decide distant meetings and sleep;
engine positions decide distances whenever the bridge has them. Distant witness truth has no ray or
field-of-view gate: those cannot be reconstructed outside the ordinary simulation.
"""

from __future__ import annotations

import asyncio
import json
import math
import time
from collections.abc import Mapping
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .chronicle import Fact
from .game import GameDisconnected, GameError
from .npc_far_fight import Coefficients, Combatant, Result, resolve
from .social import DAY, Social, Spot
from .storyguard import asleep

SIMULATION_CM = 3000
MEET_CM = 1500
VIEW_SECONDS = 3.0
HUMAN_GUILD_LIMIT = 16
_HEROES = frozenset({"PLAYER", "HERO", "PC_HERO"})
_TWO_HANDED = (1 << 16) | (1 << 17)  # Item::is2H: ITM_2HD_SWD | ITM_2HD_AXE


def _fight_inputs(npc: str) -> list[Any]:
    actor = ["inst", npc]
    melee = ["call", "NPC_GETEQUIPPEDMELEEWEAPON", actor]
    readied = ["call", "NPC_GETREADIEDWEAPON", actor]
    return [
        ["field", actor, "LEVEL"],
        *[["field", actor, "ATTRIBUTE", i] for i in (0, 1, 4)],
        *[["field", actor, "HITCHANCE", i] for i in range(3)],
        *[["field", actor, field, i] for field in ("PROTECTION", "DAMAGE") for i in range(8)],
        ["field", actor, "DAMAGETYPE"],
        *[["call", "NPC_GETTALENTSKILL", actor, ["int", talent]] for talent in (1, 2)],
        ["call", "HLP_ISVALIDITEM", melee],
        *[["field", melee, field] for field in ("FLAGS", "DAMAGETYPE", "DAMAGETOTAL")],
        *[["field", melee, "DAMAGE", i] for i in range(8)],
        *[["field", readied, field] for field in ("DAMAGETYPE", "DAMAGETOTAL")],
        *[["field", readied, "DAMAGE", i] for i in range(8)],
    ]


def _combatant(npc: str, values: list[int]) -> Combatant:
    _, hp, _, strength = values[:4]
    hitchance, protection, damage = values[4:7], values[7:15], values[15:23]
    damage_type, one_handed, two_handed, equipped, flags, melee_type, melee_total = values[23:30]
    melee_damage = values[30:38]
    readied_type, readied_total = values[38:40]
    readied_damage = values[40:48]
    # Inventory applies only the readied item's stats. Replace that contribution with the
    # equipped melee weapon, exactly as drawing it would before swordDamage reads NPC.DAMAGE.
    damage = tuple(damage[i] - readied_damage[i] - (readied_total if readied_type & (1 << i) else 0)
                   + melee_damage[i] + (melee_total if melee_type & (1 << i) else 0)
                   for i in range(8))
    talent = (2 if flags & _TWO_HANDED else 1) if equipped else 0
    tier = (two_handed if talent == 2 else one_handed) if equipped else 0
    if hp <= 0 or not 0 <= tier <= 2:
        raise GameError("Invalid distant combatant HP or melee talent tier")
    return Combatant(npc, hp, strength, damage, melee_type if equipped else damage_type,
                     tuple(protection), hitchance[talent], tier, ("fist", "1h", "2h")[talent])


@dataclass
class _Fight:
    result: Result
    goods: int
    expected_hp: tuple[int, int] | None
    applied: bool | None = None


def _position(value: Any) -> tuple[float, float, float] | None:
    if (isinstance(value, (list, tuple)) and len(value) == 3
            and all(type(v) in (float, int) and math.isfinite(v) for v in value)):
        return tuple(float(v) for v in value)
    return None


@dataclass(frozen=True)
class FarPosition:
    pos: tuple[float, float, float]
    state: str
    waypoint: str
    source: str  # engine or routine
    world: str = ""


class FarWorld:
    def __init__(self, will: Any, *, far_fight_data: Mapping[str, Any] | None = None) -> None:
        self.will = will
        self._key: tuple[int, int, int | None] | None = None
        self._world_generation: int = self._link_world_generation()
        self._refreshed_at: float | None = None
        self._refresh_ok: bool = False
        self._runtime: dict[str, dict[str, Any]] = {}
        self._positions: dict[str, FarPosition | None] = {}
        self._snapshot_rejected: set[str] = set()
        self._hero: tuple[float, float, float] | None = None
        self._fight_lock = asyncio.Lock()
        self._fights: dict[str, _Fight] = {}
        self._fight_generation = will._generation
        data = far_fight_data if far_fight_data is not None else getattr(will, "far_fight_data", None)
        if data is None:
            raw_path = Path(__file__).parent / "gamedata" / "far_fight.json"
            raw = json.loads(raw_path.read_text(encoding="utf-8"))
            self._fight_coefficients = Coefficients.from_mapping(raw)
        else:
            self._fight_coefficients = Coefficients.from_mapping(data) if data else None

    def _link_world_generation(self) -> int:
        return int(getattr(getattr(self.will, "link", None), "world_generation", 0))

    def _link_world(self) -> str:
        return str(getattr(getattr(self.will, "link", None), "world", None) or "")

    def _clock(self) -> float:
        clock = getattr(self.will, "clock", None)
        return float(clock()) if callable(clock) else time.monotonic()

    def reset(self) -> None:
        self._key = None
        self._refreshed_at = None
        self._refresh_ok = False
        self._runtime.clear()
        self._positions.clear()
        self._snapshot_rejected.clear()
        self._hero = None
        self._fights.clear()
        self._world_generation = self._link_world_generation()
        self._fight_generation = self.will._generation

    @property
    def social(self) -> Social | None:
        rumors = self.will.rumors
        return rumors.social if rumors is not None else None

    def all_names(self) -> list[str]:
        social = self.social
        stale = set(getattr(self.will, "_stale_roster", ()))
        names = set(social.days if social is not None else ()) | (set(self.will.roster) - stale)
        crimes = self.will.npc_crimes.crimes
        if crimes is not None:
            names.update(crimes.people)
        return sorted({n.upper() for n in names if n.upper() not in _HEROES})

    def routine(self, npc: str) -> Spot | None:
        social = self.social
        return social.spot(npc, self.will._now or 0) if social is not None else None

    def _current(self, generation: int, world_generation: int | None = None) -> bool:
        if generation != self.will._generation:
            return False
        if world_generation is not None:
            return self._link_world_generation() == world_generation
        return True

    async def refresh(self, generation: int) -> None:
        """Fetch real positions once per rules tick, including the hero in the same response."""
        self._key = None
        self._refreshed_at = None
        self._refresh_ok = False
        self._runtime.clear()
        self._positions.clear()
        self._snapshot_rejected.clear()
        self._hero = None
        world_gen = self._link_world_generation()
        self._world_generation = world_gen
        if not self._current(generation, world_gen):
            return
        if self.social is None:
            self._refresh_ok = True
            self._key = (generation, world_gen, self.will._now)
            self._refreshed_at = self._clock()
            return
        for attempt in range(2):
            self._runtime.clear()
            self._positions.clear()
            self._snapshot_rejected.clear()
            self._hero = None
            try:
                state = await self.will.link.story_state(npcs=[*self.all_names(), "PC_HERO"])
            except (GameError, TimeoutError, ConnectionError):
                if self._current(generation, world_gen):
                    self._refresh_ok = False
                    self._key = (generation, world_gen, self.will._now)
                    self._refreshed_at = self._clock()
                return
            if not self._current(generation, world_gen):
                self._runtime.clear()
                self._positions.clear()
                self._snapshot_rejected.clear()
                self._hero = None
                return
            batch_at = self._clock()
            for npc, entry in state.get("npcs", {}).items():
                if isinstance(entry, dict):
                    copied = dict(entry)
                    if (pos := _position(copied.get("pos"))) is not None:
                        copied["pos"] = pos
                    elif isinstance(copied.get("pos"), list):
                        copied["pos"] = list(copied["pos"])
                    self._runtime[npc.upper()] = copied
            hero = self._runtime.pop("PC_HERO", {})
            self._hero = _position(hero.get("pos"))
            # Older bridges have no batch position. A fresh snapshot also supplies the hero, without
            # trusting GameLink.player from before a teleport or a load.
            if self._hero is None:
                stale = getattr(self.will, "_stale_roster", ())
                present = next((n for n, entry in self._runtime.items()
                                if entry.get("state") == "alive"), None)
                present = present or next((n for n in self.will.roster if n not in stale), None)
                if present is not None:
                    await self._snapshot(present, generation)
            if not self._current(generation, world_gen):
                self._runtime.clear()
                self._positions.clear()
                self._snapshot_rejected.clear()
                self._hero = None
                return
            if self._clock() - batch_at > VIEW_SECONDS:
                if attempt == 0:
                    continue
                self._runtime.clear()
                self._positions.clear()
                self._snapshot_rejected.clear()
                self._hero = None
                self._refresh_ok = False
                self._key = (generation, world_gen, self.will._now)
                self._refreshed_at = self._clock()
                return
            self._refresh_ok = True
            self._key = (generation, world_gen, self.will._now)
            self._refreshed_at = batch_at
            return

    async def _ensure(self, generation: int) -> bool:
        if not self._current(generation):
            return False
        world_gen = self._link_world_generation()
        if (self._key != (generation, world_gen, self.will._now)
                or self._refreshed_at is None
                or self._clock() - self._refreshed_at > VIEW_SECONDS):
            await self.refresh(generation)
        return bool(
            self._refresh_ok
            and self._current(generation, world_gen)
            and self._key == (generation, world_gen, self.will._now)
            and self._refreshed_at is not None
            and self._clock() - self._refreshed_at <= VIEW_SECONDS
        )

    async def _snapshot(self, npc: str, generation: int) -> FarPosition | None:
        world_gen = self._link_world_generation()
        self._snapshot_rejected.discard(npc)
        try:
            snapshot = await self.will.link.snapshot(npc, fresh=True)
        except (GameError, TimeoutError, ConnectionError, KeyError):
            return None
        if not self._current(generation, world_gen) or snapshot.npc.id.upper() != npc:
            return None
        link_world = self._link_world()
        if link_world and snapshot.world.name and snapshot.world.name.upper() != link_world.upper():
            self._snapshot_rejected.add(npc)
            return None
        if snapshot.player is not None:
            self._hero = snapshot.player.pos
        if snapshot.npc.hp <= 0:
            self._runtime[npc] = {"state": "dead"}
            self._positions[npc] = None
            return None
        spot = self.routine(npc)
        stale = getattr(self.will, "_stale_roster", ())
        entry = None if npc in stale else self.will.roster.get(npc)
        result = FarPosition(
            snapshot.npc.pos, spot.state if spot else entry.state if entry else "",
            spot.waypoint if spot else snapshot.npc.waypoint or snapshot.npc.nearest_waypoint or "",
            "engine", world=snapshot.world.name,
        )
        self._positions[npc] = result
        return result

    async def position(self, npc: str, generation: int) -> FarPosition | None:
        npc = npc.upper()
        if not await self._ensure(generation):
            return None
        world_gen = self._world_generation
        if not self._current(generation, world_gen):
            return None
        if npc in self._positions:
            return self._positions[npc]
        runtime = self._runtime.get(npc, {})
        if runtime.get("state") in {"dead", "absent"}:
            self._positions[npc] = None
            return None
        spot = self.routine(npc)
        stale = getattr(self.will, "_stale_roster", ())
        entry = None if npc in stale else self.will.roster.get(npc)
        state = spot.state if spot else entry.state if entry else ""
        waypoint = spot.waypoint if spot else ""
        if (pos := _position(runtime.get("pos"))) is not None:
            result = FarPosition(pos, state, waypoint, "engine")
        else:
            result = await self._snapshot(npc, generation)
            if not self._current(generation, world_gen):
                return None
            if result is None and (self._runtime.get(npc, {}).get("state") == "dead"
                                  or npc in self._snapshot_rejected):
                self._positions[npc] = None
                return None
            if result is None and spot is not None and spot.pos is not None:
                result = FarPosition(spot.pos, spot.state, spot.waypoint, "routine")
        self._positions[npc] = result
        return result

    async def far(self, npc: str, generation: int) -> bool:
        if self.social is None:
            return False
        position = await self.position(npc, generation)
        if position is None or not self._current(generation, self._world_generation):
            return False
        if self._hero is not None:
            return math.dist(position.pos, self._hero) >= SIMULATION_CM
        return False

    def human(self, npc: str) -> bool:
        npc = npc.upper()
        stale = getattr(self.will, "_stale_roster", ())
        entry = None if npc in stale else self.will.roster.get(npc)
        guild = entry.guild if entry is not None and "guild" in entry.model_fields_set else None
        if guild is None and self.social is not None:
            guild = self.social.guilds.get(npc)
        crimes = self.will.npc_crimes.crimes
        if guild is None and crimes is not None:
            guild = crimes.people.get(npc, {}).get("guild")
        return type(guild) is int and 0 <= guild < HUMAN_GUILD_LIMIT

    def free(self, npc: str) -> bool:
        npc = npc.upper()
        stale = getattr(self.will, "_stale_roster", ())
        entry = None if npc in stale else self.will.roster.get(npc)
        spot = self.routine(npc)
        runtime = (
            self._runtime.get(npc, {})
            if self._link_world_generation() == self._world_generation
            else {}
        )
        if (not self.human(npc) or runtime.get("state") in {"dead", "absent"}
                or (spot is None and entry is None)):
            return False
        states = [spot.state] if spot is not None else []
        if entry is not None:
            if entry.activity != "routine":
                return False
            states.append(entry.state)
        return bool(
            all(not asleep(state) and not self.will.guard.body(npc, state) for state in states)
            and not self.will.busy(npc)
            and not getattr(self.will.link, "body_owned", lambda _: False)(npc)
            and npc not in self.will._active
        )

    async def meeting(self, a: str, b: str, generation: int) -> bool:
        if a.upper() == b.upper():
            return False
        for attempt in range(2):
            if not await self._ensure(generation):
                return False
            world_gen = self._world_generation
            refreshed_at = self._refreshed_at
            if not self.free(a) or not self.free(b):
                return False
            first, second, social = self.routine(a), self.routine(b), self.social
            if first is None or second is None or social is None:
                return False
            same_place = bool(first.waypoint and first.waypoint.upper() == second.waypoint.upper())
            tie = social.ties.get(a.upper(), {}).get(b.upper())
            now = (self.will._now or 0) % DAY
            if not same_place:
                same_place = bool(tie is not None and any(s <= now < e for s, e in tie.meets))
            if not same_place:
                return False
            pos_a = await self.position(a, generation)
            pos_b = await self.position(b, generation)
            if pos_a is None or pos_b is None or not self._current(generation, world_gen):
                return False
            stale = (
                self._refreshed_at is None
                or self._refreshed_at != refreshed_at
                or self._clock() - self._refreshed_at > VIEW_SECONDS
            )
            if stale:
                if attempt == 0:
                    if self._refreshed_at is None or self._clock() - self._refreshed_at > VIEW_SECONDS:
                        await self.refresh(generation)
                    continue
                return False
            if pos_a.world and pos_b.world and pos_a.world.upper() != pos_b.world.upper():
                return False
            if (self._hero is None or math.dist(pos_a.pos, self._hero) < SIMULATION_CM
                    or math.dist(pos_b.pos, self._hero) < SIMULATION_CM):
                return False
            if pos_a.source == "engine" and pos_b.source == "engine":
                return math.dist(pos_a.pos, pos_b.pos) <= MEET_CM
            if pos_a.source == "routine" and pos_b.source == "routine":
                return True
            eng, partner, own_spot = (
                (pos_a, pos_b, first) if pos_a.source == "engine" else (pos_b, pos_a, second)
            )
            return math.dist(eng.pos, partner.pos) <= MEET_CM or (
                own_spot.pos is not None and math.dist(eng.pos, own_spot.pos) <= MEET_CM
            )
        return False

    async def alone(self, thief: str, generation: int) -> bool:
        """The thief's belief uses its real view, independently of distant witness truth."""
        world_gen = self._link_world_generation()
        views = await self.will.link.npc_view([thief])
        if not self._current(generation, world_gen):
            return False
        view = next((v for v in views if v.npc.upper() == thief.upper()), None)
        return bool(view is not None and not view.sees and not (view.hero and view.hero.seen))

    async def witnesses(self, thief: str, generation: int) -> list[str]:
        actor = await self.position(thief, generation)
        if actor is None:
            return []
        world_gen = self._world_generation
        if not self._current(generation, world_gen):
            return []
        names = [n for n in self.all_names() if n != thief.upper() and self.human(n)
                 and (spot := self.routine(n)) is not None and not asleep(spot.state)
                 and self._runtime.get(n, {}).get("state") not in {"dead", "absent"}]
        views = await self.will.link.npc_view(names) if names else []
        if not self._current(generation, world_gen):
            return []
        ranges = {v.npc.upper(): v.theft_range for v in views}
        witnesses = []
        for npc in names:
            radius = ranges.get(npc)
            if type(radius) not in (int, float) or not math.isfinite(radius) or radius <= 0:
                continue
            position = await self.position(npc, generation)
            if not self._current(generation, world_gen):
                return []
            if position is not None and math.dist(actor.pos, position.pos) <= radius:
                witnesses.append(npc)
        return witnesses

    async def fight(
        self, crime: Fact, fighter: str, generation: int, *, role: str = "reclaim",
    ) -> Fact | None:
        """Apply one seeded hits-to-down result before recording the distant defense."""
        async with self._fight_lock:
            return await self._fight(crime, fighter, generation, role=role)

    async def _fight(
        self, crime: Fact, fighter: str, generation: int, *, role: str,
    ) -> Fact | None:
        world_gen = self._link_world_generation()
        if not self._current(generation, world_gen) or self.will.npc_crimes.settled(crime["id"]):
            return None
        culprit, cid = crime["culprit"], crime["id"]
        action = f"far:{cid}:{fighter}:{role}:{culprit}:{crime.get('blamed', '')}"
        chronicle = self.will.chronicle
        deeds = self.will.npc_crimes
        previous = (
            deeds.defense_by_act(cid, action)
            if deeds.chronicle is chronicle
            else next(
                (
                    f
                    for f in chronicle.facts("npc_crime_defense")
                    if f.get("act") == action and f.get("crime") == cid
                ),
                None,
            )
        )
        if previous is not None:
            return previous
        if self._fight_generation != generation:
            self._fights.clear()
            self._fight_generation = generation
        theft = crime["kind"] == "theft"
        pending = self._fights.get(action)
        if pending is None:
            if not self.free(fighter) or not self.free(culprit):
                raise GameError("Distant combatants are busy or story-protected")
            actor, target = self.routine(fighter), self.routine(culprit)
            if reason := self.will.guard.harm(
                fighter, target=culprit, state=actor.state if actor else "",
                target_state=target.state if target else "", item=crime.get("item", ""),
            ):
                raise GameError(reason)
            first, second = _fight_inputs(fighter), _fight_inputs(culprit)
            exprs = first + second
            if theft:
                exprs.append(["call", "NPC_HASITEMS", ["inst", culprit], ["sym", crime["item"]]])
            values = await self.will.link.story_eval(fighter, exprs)
            if not self._current(generation, world_gen) or self.will.npc_crimes.settled(cid):
                return None
            if len(values) != len(exprs) or any(type(v) is not int for v in values):
                raise GameError("Could not read distant combatants' melee stats")
            if self._fight_coefficients is None:
                raise GameError("Distant fight model not configured for this world pack")
            result = resolve(action, _combatant(fighter, values[:len(first)]),
                             _combatant(culprit, values[len(first):len(first) + len(second)]),
                             self._fight_coefficients)
            expected_hp = ((max(1, values[1] - result.loss),
                            max(1, values[len(first) + 1] - result.by_loss))
                           if result.winner is None else None)
            pending = _Fight(result, values[-1] if theft else 0, expected_hp)
            # Reserve before sending. A lost response never authorizes a second effect,
            # even if readback is unavailable or has not observed the effect yet.
            self._fights[action] = pending
            target = culprit if result.winner == fighter else fighter
            effect = ({"do": "wound", "by": culprit, "loss": result.loss,
                       "by_loss": result.by_loss} if result.winner is None else
                      {"do": "knockout", "by": result.winner, "loss": result.loss})
            try:
                await self.will.link.story_effect(target, [effect], check=True)
            except (TimeoutError, ConnectionError, GameDisconnected):
                if not self._current(generation, world_gen):
                    return None
                pending.applied = await self._fight_applied(
                    pending, fighter, culprit, generation, world_generation=world_gen,
                )
                if not self._current(generation, world_gen):
                    return None
                if not pending.applied:
                    raise
            except GameError:
                self._fights.pop(action, None)
                raise
            else:
                pending.applied = True
            if not self._current(generation, world_gen):
                return None
        result = pending.result
        if pending.applied is not True:
            pending.applied = await self._fight_applied(
                pending, fighter, culprit, generation, world_generation=world_gen,
            )
            if not self._current(generation, world_gen):
                return None
        if not pending.applied:
            raise GameError("Distant fight outcome is not confirmed; this act cannot be replayed")
        if self.will.npc_crimes.settled(cid):
            return None
        wins = result.winner == fighter
        returned = 0
        outcome = "timeout" if result.winner is None else "defeated" if wins else "defender_down"
        already_returned = (
            deeds.restituted(cid)
            if deeds.chronicle is chronicle
            else any(f.get("crime") == cid for f in chronicle.facts("npc_crime_restitution"))
        )
        restitution = (deeds._generation, cid)
        if wins and theft:
            returned = min(max(0, int(crime.get("count", 0))), max(0, pending.goods))
            if already_returned or restitution in deeds._restitution_started:
                outcome, returned = "resolved_elsewhere", 0
            elif not returned:
                outcome = "no_goods"
            else:
                # Share the native defense reservation: a body fight already resolving the same
                # goods must not race a distant result across the simulation boundary.
                deeds._restitution_started.add(restitution)
                try:
                    await self.will.link.story_effect(culprit, [{
                        "do": "give", "item": crime["item"], "count": returned,
                        "to": "npc", "npc": crime["owner"],
                    }], check=True)
                except GameError:
                    # An explicit rejection proves that nothing moved. A lost response or timeout
                    # is uncertain, so those retain the reservation against a duplicate transfer.
                    deeds._restitution_started.discard(restitution)
                    raise
                if not self._current(generation, world_gen):
                    return None
                chronicle.record({
                    "fact": "npc_crime_restitution", "crime": cid, "npc": crime["owner"],
                    "culprit": culprit, "fighter": fighter, "item": crime["item"], "count": returned,
                    "how": "defeated_thief", "far": True,
                    **({"blamed": crime["blamed"]} if crime.get("blamed") else {}),
                })
                outcome = "reclaimed"
        chronicle.record({
            "fact": "npc_crime_reaction", "crime": cid, "npc": fighter,
            "culprit": culprit,
            "reaction": "fight", "role": role, "act": action, "far": True,
            **({"blamed": crime["blamed"]} if crime.get("blamed") else {}),
        })
        assert self._fight_coefficients is not None
        result = {
            "fact": "npc_crime_defense", "crime": cid, "culprit": culprit,
            "fighter": fighter, "act": action, "outcome": outcome,
            "reason": "deadline" if result.winner is None else "hits_to_down",
            "item": crime.get("item", ""), "count": crime.get("count", 0), "returned": returned,
            "far": True, "model": self._fight_coefficients.model,
            "winner": result.winner, "loss": result.loss,
            "duration_s": result.duration_s, "hits": result.hits, "p_win": round(result.p_win, 3),
            "p_timeout": round(result.p_timeout, 3),
            **({"by_loss": result.by_loss} if result.winner is None else {}),
            **({"blamed": crime["blamed"]} if crime.get("blamed") else {}),
        }
        chronicle.record(result)
        return result

    async def _fight_applied(
        self, pending: _Fight, fighter: str, culprit: str, generation: int, *,
        world_generation: int | None = None,
    ) -> bool:
        world_gen = self._link_world_generation() if world_generation is None else world_generation
        if pending.result.winner is not None:
            loser = culprit if pending.result.winner == fighter else fighter
            return await self._knockout_applied(loser, generation, world_generation=world_gen)
        values = await self.will.link.story_eval(fighter, [
            ["field", ["inst", npc], "ATTRIBUTE", 0] for npc in (fighter, culprit)
        ])
        if not self._current(generation, world_gen):
            return False
        if len(values) != 2 or any(type(v) is not int for v in values):
            raise GameError("Could not verify distant wound state")
        return tuple(values) == pending.expected_hp

    async def _knockout_applied(
        self, loser: str, generation: int, *, world_generation: int | None = None,
    ) -> bool:
        world_gen = self._link_world_generation() if world_generation is None else world_generation
        values = await self.will.link.story_eval(loser, [
            ["field", ["inst", loser], "ATTRIBUTE", 0],
            ["call", "NPC_ISINSTATE", ["inst", loser], ["sym", "ZS_UNCONSCIOUS"]],
        ])
        if not self._current(generation, world_gen):
            return False
        if len(values) != 2 or any(type(v) is not int for v in values):
            raise GameError("Could not verify distant knockout state")
        return values[0] == 1 and values[1] != 0

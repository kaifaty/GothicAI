"""Bandits and flee scenario phases for fight_reactions."""

from __future__ import annotations

import logging
import math
import time
from pathlib import Path
from typing import Any

from ..bodies import Bodies
from ..game import GameError
from ..protocol import DebugCmd, NpcEvent, PerceptionHeld
from .common import _until
from .fight_reactions_arena import ARENA, BANDITS, CAVALORN, IDLE, PARKING, ReactionSession
from .fight_reactions_trace import combat_shouts, stopped_companion_hit, suppress_companion_defense

log = logging.getLogger(__name__)


async def _prepare_bandits_arena(session: ReactionSession) -> None:
    link = session.link
    trace = session.trace
    # Both real cave bandits stand idle beside the unarmed hero. The second is held
    # listening, matching the ownership gap in the user's game.
    # FARM1_FIELD's open centre, independent of FIELD_06's arrival offset.
    session.anchor = (11052.0, session.anchor[1], -12932.0)
    for i, bandit in enumerate(BANDITS):
        await link.debug("skip_important", near=bandit)
        await link.debug("npc_goto", npc=bandit, waypoint=ARENA)
        ready = await Bodies(link).act(
            bandit,
            "start_activity",
            state=IDLE,
            waypoint=ARENA,
            minutes=60,
            arrive=True,
            radius=100,
            timeout=15,
        )
        if ready.status != "arrived":
            raise GameError(f"fight_reactions setup: {bandit} idle {ready.status}: {ready.detail}")
        if session.case == "bandits":
            # Stock bandits have 40 HP: Cavalorn can kill one with its first hit,
            # leaving no living defender on which to measure the post-hit response.
            # Set this baseline once, before combat; every measured hit stays native.
            hp, maximum = await link.story_eval(
                bandit,
                [["field", ["inst", "SELF"], "ATTRIBUTE", attr] for attr in (0, 1)],
            )
            await session.setup_program(
                bandit,
                f"HP_{i}",
                [
                    [
                        "call", "NPC_CHANGEATTRIBUTE", ["inst", "SELF"],
                        ["int", 1], ["int", 500 - maximum],
                    ],
                    [
                        "call", "NPC_CHANGEATTRIBUTE", ["inst", "SELF"],
                        ["int", 0], ["int", 500 - hp],
                    ],
                ],
            )
            baseline = (await link.snapshot(bandit, fresh=True)).npc
            log.info(
                "fight_reactions bandit baseline npc=%s hp=%s/%s -> %s/%s",
                bandit,
                hp,
                maximum,
                baseline.hp,
                baseline.hp_max,
            )
            if (baseline.hp, baseline.hp_max) != (500, 500):
                raise GameError(f"fight_reactions setup: {bandit} HP baseline was not installed")
        # Face into the open field near FARM1_FIELD, away from the static
        # obstacle east of FIELD_06 that blocked the former +x approach.
        await session.put(bandit, i * 300, i * 400)
    await session.put(CAVALORN, 0, 1800, face=BANDITS[0])
    await link.debug("player_goto", pos=session.point(650, 800))
    if not await session.talk.hold(CAVALORN, "follow"):
        raise GameError("fight_reactions setup: cannot hold companion")
    await link.act(CAVALORN, "stop")
    if not await session.talk.hold(BANDITS[1], "listen"):
        raise GameError("fight_reactions setup: cannot hold listening bandit")
    watch = [CAVALORN, *BANDITS, "PLAYER"]
    symbols = await link.story_eval(
        CAVALORN, [["sym", "PC_HERO" if n == "PLAYER" else n] for n in watch]
    )
    trace.symbols = dict(zip(symbols, watch, strict=True))
    await session.body_watch.watch(watch)
    if not await _until(lambda: all(n in trace.positions for n in watch), 5):
        raise GameError("fight_reactions setup: missing bandit body observations")

    initial_geometry = await session.arena_geometry("initial", list(BANDITS))
    if not initial_geometry["clear"]:
        raise GameError(
            f"fight_reactions setup: obstructed initial arena; geometry={initial_geometry}"
        )
    await session.ready_companion_sword()
    if not await _until(lambda: all(n in session.planner.npcs for n in BANDITS), 5):
        raise GameError("fight_reactions setup: bandits absent from planner roster")
    await session.finish_preparation()


async def _run_flee_case(session: ReactionSession) -> None:
    trace = session.trace
    bandit = BANDITS[1]
    before = trace.distance(bandit, CAVALORN)
    started = time.monotonic()
    assert session.talk.orders is not None
    session.talk.orders.fight_intent(CAVALORN, bandit)
    fled = await _until(
        lambda: any(
            t >= started and who == bandit and action == "flee" and args.get("npc") == CAVALORN
            for t, who, action, args in trace.commands
        ),
        15,
    )
    # Distance alone is not enough: the pursuer moves too. Require the coward's
    # own body to move at least 3 m, with its flee command aimed at Cavalorn.
    origin = trace.positions.get(bandit)
    moved = await _until(
        lambda: (
            origin is not None
            and bandit in trace.positions
            and math.dist(origin, trace.positions[bandit]) >= 300
        ),
        8,
    )
    session.check(
        "flees_companion",
        fled and moved and trace.target.get(bandit) == trace.entities.get(CAVALORN),
        f"flee_target={CAVALORN if fled else None}, moved={moved}, "
        f"distance_cm={before}->{trace.distance(bandit, CAVALORN)}",
    )
    session.check(
        "hero_passive",
        not trace.strikes.get("PLAYER") and not trace.damage.get("PLAYER"),
        f"hero_strikes={trace.strikes.get('PLAYER', [])}, "
        f"hero_damage={trace.damage.get('PLAYER', [])}",
    )


async def _wait_both_respond(session: ReactionSession, charge_started: float) -> bool:
    trace = session.trace
    game_log = Path(session.log_dir) / "game.log"

    def both_prepared() -> bool:
        for bandit in BANDITS:
            threat = any(
                t >= charge_started
                and isinstance(m, NpcEvent | PerceptionHeld)
                and m.npc == bandit
                and m.kind == "npc_threat"
                and m.other == CAVALORN
                for t, m in trace.events
            )
            draw = trace.armed.get(bandit)
            shouts = combat_shouts(game_log, bandit)
            hit = next(iter(trace.damage.get(bandit, [])), (None, 0))[0]
            if not (
                threat and draw is not None and shouts
                and (hit is None or (draw < hit and any(t < hit for t in shouts)))
            ):
                return False
        return True

    prepared = await _until(both_prepared, 15)
    session.check(
        "both_respond_before_contact",
        prepared,
        f"draw_game_ms={trace.armed}, native_shout_game_ms="
        f"{ {b: combat_shouts(game_log, b) for b in BANDITS} }",
    )
    return prepared


async def _park_second_bandit(session: ReactionSession) -> int:
    # Both defenders have reacted. Isolate their post-hit measurements so a native
    # target switch or two opponents pinning Cavalorn cannot prevent the first hit.
    await session.stop_companion()
    parked_hp = (await session.link.snapshot(BANDITS[1], fresh=True)).npc.hp
    session.preparing.add(BANDITS[1])
    session.planner.allow = session.setup_allow
    await session.place_idle(BANDITS[1], PARKING)
    await session.grounded(BANDITS[1], "before_hold", parked_hp, 4000, 50000)
    await session.link.attach(BANDITS[1])
    session.parked.add(BANDITS[1])
    await session.grounded(BANDITS[1], "parked", parked_hp, 4000, 50000)
    await session.finish_preparation()
    return parked_hp


async def _return_parked_bandit(session: ReactionSession, bandit: str, parked_hp: int) -> None:
    link = session.link
    await session.stop_companion()
    await session.grounded(bandit, "before_return", parked_hp, 4000, 50000)
    session.preparing.add(bandit)
    session.planner.allow = session.setup_allow
    companion_pos = (await link.snapshot(CAVALORN, fresh=True)).npc.pos
    points = [
        p for p in await link.waypoints()
        if p["name"].startswith("NW_FARM1_FIELD_")
        and not p["fp"]
        and abs(p["y"] - companion_pos[1]) < 500
        and 1300 <= math.dist(companion_pos, (p["x"], p["y"], p["z"])) <= 2200
    ]
    if not points:
        raise GameError(
            "fight_reactions setup: no authored return point 13–22 m away; "
            f"companion_position={companion_pos}"
        )
    return_point = min(
        points,
        key=lambda p: abs(math.dist(companion_pos, (p["x"], p["y"], p["z"])) - 1800),
    )
    log.info("fight_reactions authored return point=%s", return_point)
    await link.detach(bandit)
    session.parked.remove(bandit)
    await session.place_idle(bandit, return_point["name"])
    await link.attach(bandit)
    session.parked.add(bandit)
    await session.grounded(bandit, "returned", parked_hp, 1200, 2500)
    returned_geometry = await session.arena_geometry("returned", [bandit])
    if not returned_geometry["clear"]:
        raise GameError(
            "fight_reactions setup: obstructed returned arena; "
            f"geometry={returned_geometry}"
        )
    await session.finish_preparation()
    # Facing the previous duel can leave the returned defender behind
    # Cavalorn, sending an ordinary fight order to its remembered place.
    turned = await link.act(CAVALORN, "turn_to", npc=bandit)
    if turned.status != "done":
        raise GameError(
            f"fight_reactions setup: face defender {turned.status}: {turned.detail}"
        )
    views = await link.npc_view([CAVALORN])
    seen = any(n.id.upper() == bandit for view in views for n in view.sees)
    response = await link._request(
        DebugCmd(req=link._next_id("r"), cmd="npc_los", npc=CAVALORN, to=bandit), 5,
    )
    ray = response.value or {}
    distance = ray.get("distance_cm", 0)
    log.info(
        "fight_reactions returned defender npc=%s seen=%s distance_cm=%s "
        "native_ray=%s view=%s",
        bandit, seen, distance, ray, [view.model_dump() for view in views],
    )
    if not (
        seen and 1200 <= distance <= 2500
        and (ray.get("center_clear") or ray.get("head_clear"))
    ):
        raise GameError(
            "fight_reactions setup: returned defender is not visibly in range"
        )
    await link.detach(bandit)
    session.parked.remove(bandit)


async def _hit_from_companion(session: ReactionSession, bandit: str) -> int:
    # Test the defender's response to a confirmed contact, independently of
    # whether Cavalorn's native tactics choose or land an attack animation.
    link = session.link
    trace = session.trace
    close = await _until(
        lambda: (
            (distance := trace.distance(CAVALORN, bandit)) is not None
            and distance <= 300
            and trace.target.get(CAVALORN) == trace.entities.get(bandit)
        ), 15,
    )
    if not close:
        geometry = trace.hit_geometry(CAVALORN, bandit)
        log.error("fight_reactions H=None geometry=%s", geometry)
        raise GameError(f"fight_reactions setup: companion did not close; {geometry}")
    selected = trace.hit_geometry(CAVALORN, bandit)
    contacts: dict[int, dict[str, Any]] = {}
    hit: int | None = None

    def window_closed() -> bool:
        return hit is not None and (
            trace.strike_after(bandit, CAVALORN, hit) is not None
            or trace.game_ms.get(bandit, 0) >= hit + 3000
        )

    def capture_hit(packet: dict[str, Any]) -> None:
        for row in packet["observations"]:
            if row["entity_id"] != trace.entities[bandit]:
                continue
            for event in row.get("events", ()):
                if event["perspective"] == "self" and event["code"] == 9:
                    contacts.setdefault(
                        event["source_game_ms"], trace.hit_geometry(CAVALORN, bandit),
                    )

    with suppress_companion_defense(
        session.talk.orders, CAVALORN, link, window_closed,
    ) as check_closed:
        def arm_hit(proof: dict[str, Any], geometry: dict[str, Any]) -> None:
            nonlocal hit, selected
            hit, selected = proof["game_ms"], geometry
            check_closed()

        link.raw_body_listeners.append(capture_hit)
        try:
            proof, selected = await stopped_companion_hit(
                link, trace, CAVALORN, bandit, session.stop_companion,
                on_hit=arm_hit,
            )
            hit = proof.get("game_ms")
            log.info("fight_reactions guaranteed hit evidence=%s", proof)
            if not (
                type(hit) is int
                and proof.get("attacker") == CAVALORN and proof.get("victim") == bandit
                and proof.get("hp_before", 0) > proof.get("hp_after", 0) > 0
            ):
                raise GameError("fight_reactions setup: native hit evidence is invalid")
            # The boundary packet may already have arrived with the receipt.
            check_closed()
            observed = await _until(
                lambda: (
                    any(t == hit for t, _ in trace.contacts.get(CAVALORN, ()))
                    and (hit, 9) in trace.received_contacts.get(bandit, ())
                    and trace.hp.get(bandit, proof["hp_before"]) <= proof["hp_after"]
                ), 5,
            )
            if not observed:
                raise GameError(
                    "fight_reactions setup: native hit is absent from body history"
                )
            trace.validate_hit_preparation(CAVALORN, hit, contacts.get(hit, selected))
            if not await _until(window_closed, 10):
                raise GameError(
                    "fight_reactions setup: incomplete 3000 ms observation window; "
                    f"npc={bandit}, hit={hit}, last_game_ms={trace.game_ms.get(bandit)}"
                )
            return hit
        finally:
            link.raw_body_listeners.remove(capture_hit)
            log.info(
                "fight_reactions H=%s geometry=%s selected_geometry=%s",
                hit, contacts.get(hit, selected), selected,
            )


async def _verify_bandit_counter(
    session: ReactionSession, bandit: str, hit: int, charge_started: float,
) -> None:
    trace = session.trace
    first = trace.strike_after(bandit, CAVALORN, hit) if hit is not None else None
    threat = next(
        (
            t
            for t, m in trace.events
            if t >= charge_started
            and isinstance(m, NpcEvent | PerceptionHeld)
            and m.npc == bandit
            and m.kind == "npc_threat"
            and m.other == CAVALORN
        ),
        None,
    )
    armed = trace.armed.get(bandit)
    shouts = combat_shouts(Path(session.log_dir) / "game.log", bandit)
    native_voice_before = hit is not None and any(t < hit for t in shouts)
    session.check(
        f"{bandit}_prepares",
        threat is not None
        and native_voice_before
        and hit is not None
        and armed is not None
        and armed < hit,
        f"threat={threat is not None}, native_shout_game_ms={shouts}, "
        f"draw_game_ms={armed}, first_hit_game_ms={hit}",
    )
    window_end = min(first, hit + 3000) if first is not None else hit + 3000
    companion_strikes, companion_contacts = trace.window_interference(
        CAVALORN, hit, window_end,
    )
    clean_window = not companion_strikes and not companion_contacts
    session.check(
        f"{bandit}_fights_3s",
        hit is not None and first is not None and first <= hit + 3000 and clean_window,
        f"first_hit_game_ms={hit}, first_return_strike_game_ms={first}, "
        f"delay_ms={first - hit if first is not None and hit is not None else None}, "
        f"window_end_game_ms={window_end}, clean_window={clean_window}, "
        f"companion_strikes_game_ms={companion_strikes}, "
        f"companion_contacts_game_ms={companion_contacts}",
    )
    if hit is not None and (first is None or first - hit > 3000 or not clean_window):
        rows = {n: trace.latest_rows.get(n) for n in (bandit, CAVALORN)}
        native_events = {
            n: [
                e for e in trace.native_events.get(n, ())
                if e["event"]["source_game_ms"] >= hit
            ]
            for n in (bandit, CAVALORN)
        }
        snapshot = await session.link.snapshot(bandit, fresh=True)
        activity = {
            n: trace.window_interference(n, hit, window_end)
            for n in (bandit, CAVALORN)
        }
        log.error(
            "fight_reactions failed counter npc=%s first_hit_game_ms=%s "
            "window_end_game_ms=%s strikes_and_contacts=%s "
            "last_game_ms=%s body_owned=%s rows=%s native_events=%s commands=%s snapshot=%s",
            bandit, hit, window_end, activity,
            trace.game_ms.get(bandit), session.link.body_owned(bandit), rows,
            native_events, [c for c in trace.commands if c[1] in {bandit, CAVALORN}][-20:],
            snapshot.model_dump(),
        )


async def run_bandit_case(session: ReactionSession) -> None:
    await _prepare_bandits_arena(session)
    if session.case == "flee":
        await _run_flee_case(session)
        return
    assert session.talk.orders is not None
    charge_started = time.monotonic()
    session.talk.orders.fight_intent(CAVALORN, BANDITS[0])
    if not await _wait_both_respond(session, charge_started):
        return
    parked_hp = await _park_second_bandit(session)
    for bandit in BANDITS:
        if bandit in session.parked:
            await _return_parked_bandit(session, bandit, parked_hp)
        session.talk.orders.fight_intent(CAVALORN, bandit)
        hit = await _hit_from_companion(session, bandit)
        await _verify_bandit_counter(session, bandit, hit, charge_started)
        # Its metrics are complete. Remove it without a player blow, then stage the
        # other still-living defender; no damage/voice/strike history is reset.
        if bandit == BANDITS[0]:
            await session.link.debug("kill", npc=bandit)
    session.check(
        "hero_passive",
        not session.trace.strikes.get("PLAYER") and not session.trace.damage.get("PLAYER"),
        f"hero_strikes={session.trace.strikes.get('PLAYER', [])}, "
        f"hero_damage={session.trace.damage.get('PLAYER', [])}",
    )

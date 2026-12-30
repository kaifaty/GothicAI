"""Parity, RNG-order, direct-mutation and scale fast-path tests for event-driven NpcPlanner.tick() (#3314)."""

from __future__ import annotations

import random
from typing import Any

from gothic_ai.brain import LogApplier, NpcPlanner, PlannerConfig, Tier
from gothic_ai.brain.planner import FETCH_WAIT_S, INVESTIGATION_MAX_S, Investigation, NpcRecord
from gothic_ai.brain.stimuli import Stimulus
from tests.fakes import Clock, FakeDecider
from tests.test_planner import entry, settle


class _CountingDict(dict[str, NpcRecord]):
    """Tracks full dict iterations (.values() / .items() / .keys() / __iter__)."""

    def __init__(self, *args: Any, **kwargs: Any) -> None:
        super().__init__(*args, **kwargs)
        self.full_scans = 0

    def values(self):  # type: ignore[override]
        self.full_scans += 1
        return super().values()

    def items(self):  # type: ignore[override]
        self.full_scans += 1
        return super().items()

    def keys(self):  # type: ignore[override]
        self.full_scans += 1
        return super().keys()

    def __iter__(self):
        self.full_scans += 1
        return super().__iter__()


def _legacy_tick(planner: NpcPlanner, now: float) -> None:
    """Exact pre-#3314 three-pass O(3*N) tick() reference implementation."""
    planner._refill(now)
    for rec in planner.npcs.values():
        if rec.investigation is not None and now - rec.investigation.since >= INVESTIGATION_MAX_S:
            planner._finish_investigation(rec, now, resume=True)
        if rec.investigation is not None:
            continue
        if rec.deferred:
            planner._resume_deferred(rec, now)
            if rec.deferred:
                continue
        if rec.tier is Tier.OFF or rec.talking or rec.pending or rec.flight or rec.next_check > now:
            continue
        soon = False
        if planner._plan_due(rec, now):
            info = planner._routine_ready(rec, now)
            if info is not None and planner._in_routine(rec, info):
                planner._want(rec, "plan", False, now, not_before=now)
                continue
            soon = info is None and planner.routines[rec.id].fetching
        if rec.tier is not Tier.FAR and planner._has_reason(rec, now):
            planner._want(rec, "react", False, now, not_before=now)
            continue
        if rec.tier is not Tier.FAR:
            planner.stats.quiet += 1
        planner._schedule(rec, now)
        if soon:
            rec.next_check = min(rec.next_check, now + FETCH_WAIT_S)

    ready = []
    for rec in planner.npcs.values():
        pend = rec.pending
        if (
            pend is None
            or rec.flight is not None
            or rec.investigation is not None
            or pend.not_before > now
        ):
            continue
        if pend.deadline < now:
            rec.pending = None
            planner.stats.stale += 1
            planner._schedule(rec, now)
            continue
        ready.append(rec)
    ready.sort(key=lambda r: (not r.pending.urgent, -r.importance, r.pending.created))
    inflight = sum(1 for r in planner.npcs.values() if r.flight is not None)
    for rec in ready:
        urgent = rec.pending.urgent
        if not urgent and (inflight >= planner.cfg.max_inflight or planner._tokens < 1):
            break
        if not urgent:
            planner._tokens -= 1
        planner._send(rec, now)
        inflight += 1


def _make_pair() -> tuple[tuple[NpcPlanner, FakeDecider, Clock], tuple[NpcPlanner, FakeDecider, Clock]]:
    def one() -> tuple[NpcPlanner, FakeDecider, Clock]:
        decider, applier, clock = FakeDecider(), LogApplier(), Clock()
        cfg = PlannerConfig(max_inflight=2, bg_rate=4.0)
        planner = NpcPlanner(decider, applier, config=cfg, clock=clock, rng=random.Random(42))
        return planner, decider, clock

    return one(), one()


def _assert_invariants(planner: NpcPlanner) -> None:
    assert planner._pending_ids == {k for k, r in planner.npcs.items() if r.pending is not None}
    assert planner._inflight_ids == {k for k, r in planner.npcs.items() if r.flight is not None}
    assert planner._investigating_ids == {k for k, r in planner.npcs.items() if r.investigation is not None}
    assert planner._deferred_ids == {k for k, r in planner.npcs.items() if r.deferred}


def _snapshot(planner: NpcPlanner, decider: FakeDecider) -> dict[str, Any]:
    return {
        "npcs": {
            npc: (
                rec.tier,
                round(rec.importance, 9),
                round(rec.next_check, 9),
                rec.pending,
                rec.investigation,
                len(rec.deferred),
                rec.talking,
            )
            for npc, rec in planner.npcs.items()
        },
        "quiet": planner.stats.quiet,
        "stale": planner.stats.stale,
        "sent": dict(planner.stats.sent),
        "calls": [(c["rid"], c["lane"], tuple(sorted(c["questions"]))) for c in decider.calls],
    }


async def test_planner_tick_bit_exact_parity_including_rng_and_different_importances() -> None:
    (opt, dec_opt, clk_opt), (ref, dec_ref, clk_ref) = _make_pair()

    # Mixed importances (distance + in_view + activity) under cap: verifies assign_tiers RNG order parity.
    roster = [
        entry("FAR_LOW", 45.0, in_view=False),
        entry("NEAR_HIGH", 4.0, in_view=True),
        entry("NEAR_LOW", 18.0, in_view=False),
        entry("MID_VIEW", 26.0, in_view=False),
        entry("NEAR_MID", 10.0, in_view=True),
        entry("FIGHTER", 8.0, in_view=True, activity="fight"),
    ]
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.on_roster(roster, c.t, full=True)

    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    _assert_invariants(opt)

    # 1. Multiple NPCs due on the same tick -> exact rec._order RNG sequence parity.
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.npcs["NEAR_LOW"].next_check = c.t + 1.0
        p.npcs["NEAR_HIGH"].next_check = c.t + 0.5  # earlier next_check, later insertion order vs FAR_LOW
        p.npcs["NEAR_MID"].next_check = c.t + 0.2
        c.t += 1.0
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    _assert_invariants(opt)

    # 2. Direct external investigation assignment + timeout & deferred stimulus resume in the same tick.
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        rec = p.npcs["NEAR_HIGH"]
        rec.investigation = Investigation(c.t, "noise1")
        p._defer(rec, Stimulus("player_near", c.t, "PLAYER", 300.0))
        rec.next_check = c.t + 1.0
        rec.roster_at = c.t + INVESTIGATION_MAX_S  # fresh roster so deferred resumes on timeout
        c.t += INVESTIGATION_MAX_S
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    assert len(dec_opt.calls) >= 1
    _assert_invariants(opt)

    # 2b. Same-tick investigation timeout -> timer check without _want in exact rec._order.
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        rec_a = p.npcs["NEAR_HIGH"]
        rec_b = p.npcs["NEAR_LOW"]
        rec_a.stimuli.clear()
        rec_a.agenda = None
        rec_b.stimuli.clear()
        rec_b.agenda = None
        rec_a.investigation = Investigation(c.t, "noise2")
        rec_a.next_check = c.t + 1.0  # already due when investigation times out
        rec_b.next_check = c.t + 0.5  # later _order than NEAR_HIGH, earlier next_check
        c.t += INVESTIGATION_MAX_S
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    _assert_invariants(opt)

    # 3. Talking toggle + urgent event + stale pending expiry + full roster shrink + reset.
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.talking("NEAR_LOW", True)
        p.npcs["NEAR_LOW"].next_check = c.t
        p.on_event("NEAR_MID", "monster_near", c.t, other="WOLF", distance_cm=400.0)
        p._want(p.npcs["MID_VIEW"], "react", False, c.t, not_before=c.t + 1.0)
        p.npcs["MID_VIEW"].pending.deadline = c.t + 0.5  # becomes stale at +1.0
        c.t += 1.0
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    assert opt.stats.stale == ref.stats.stale == 1
    _assert_invariants(opt)

    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.talking("NEAR_LOW", False)
        c.t += 0.1
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    _assert_invariants(opt)

    # Shrink roster (detaches removed NPCs cleanly), then re-add the same NPC ID so stale heap entries
    # cannot collide even when the new record reaches the same _check_gen.
    detached_opt = opt.npcs["NEAR_MID"]
    shrunk = [entry("NEAR_HIGH", 5.0, in_view=True), entry("NEAR_LOW", 12.0)]
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.npcs["NEAR_MID"].next_check = c.t + 2.0  # leaves a stale entry in opt._check_heap
        c.t += 1.0
        p.on_roster(shrunk, c.t, full=True)
    assert detached_opt._planner is None
    detached_opt.next_check = clk_opt.t
    detached_opt.investigation = Investigation(clk_opt.t, "detached")
    detached_opt.deferred = [Stimulus("player_near", clk_opt.t, "PLAYER", 200.0)]
    _assert_invariants(opt)
    assert "NEAR_MID" not in opt._investigating_ids
    assert "NEAR_MID" not in opt._deferred_ids

    readded = [*shrunk, entry("NEAR_MID", 9.0, in_view=True)]
    expected_readded = clk_opt.t + 50.0
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.on_roster(readded, c.t, full=True)
        p.npcs["NEAR_MID"].next_check = c.t + 50.0
        c.t += 2.0  # passes the stale heap entry's timestamp (old t + 2.0)
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    assert opt.npcs["NEAR_MID"].next_check == expected_readded  # stale entry did NOT fire new record
    _assert_invariants(opt)

    for p in (opt, ref):
        p.reset(clear_npcs=False)
    _assert_invariants(opt)
    kept_before_clear = opt.npcs["NEAR_HIGH"]
    for p in (opt, ref):
        p.reset(clear_npcs=True)
    assert kept_before_clear._planner is None
    kept_before_clear.next_check = 0.0
    kept_before_clear.investigation = Investigation(0.0, "after-clear")
    _assert_invariants(opt)
    assert opt._check_heap == []


async def test_planner_tick_remove_readd_same_gen_no_double_fire() -> None:
    """Stale heap tuple from a removed record with matching _check_gen must not double-fire on re-add."""
    def make() -> tuple[NpcPlanner, FakeDecider, Clock]:
        decider, applier, clock = FakeDecider(), LogApplier(), Clock()
        cfg = PlannerConfig(near_period_s=(0.0, 0.0))  # zero period makes a duplicate due entry fire twice
        return NpcPlanner(decider, applier, config=cfg, clock=clock, rng=random.Random(11)), decider, clock

    (opt, dec_opt, clk_opt), (ref, dec_ref, clk_ref) = make(), make()
    one = [entry("REJOIN", 5.0, in_view=True)]
    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.on_roster(one, c.t, full=True)
    old_order, old_gen = opt.npcs["REJOIN"]._order, opt.npcs["REJOIN"]._check_gen

    for p, c in ((opt, clk_opt), (ref, clk_ref)):
        p.on_roster([], c.t, full=True)
        p.on_roster(one, c.t, full=True)
    new_rec = opt.npcs["REJOIN"]
    assert new_rec._check_gen == old_gen
    assert new_rec._order != old_order

    for c in (clk_opt, clk_ref):
        c.t += 1.0
    opt.tick(clk_opt.t)
    _legacy_tick(ref, clk_ref.t)
    await settle()
    assert opt.stats.quiet == ref.stats.quiet == 1
    assert _snapshot(opt, dec_opt) == _snapshot(ref, dec_ref)
    _assert_invariants(opt)


async def test_planner_tick_heap_resilience_nan_and_neg_inf() -> None:
    decider, applier, clock = FakeDecider(), LogApplier(), Clock()
    planner = NpcPlanner(decider, applier, config=PlannerConfig(), clock=clock, rng=random.Random(9))
    planner.on_roster([entry("A", 5.0, in_view=True), entry("B", 6.0, in_view=True)], clock.t, full=True)
    planner.npcs["A"].next_check = float("nan")
    planner.npcs["B"].next_check = float("-inf")
    planner.tick(clock.t)
    await settle()
    # NaN does not poison the heap and -inf fires immediately.
    assert planner.stats.quiet == 1
    assert planner.npcs["B"].next_check > clock.t
    _assert_invariants(planner)


async def test_planner_tick_fast_path_at_1000_npcs_zero_roster_scans() -> None:
    decider, applier, clock = FakeDecider(), LogApplier(), Clock()
    planner = NpcPlanner(
        decider, applier, config=PlannerConfig(max_inflight=4, bg_rate=8.0), clock=clock, rng=random.Random(7)
    )
    roster = [
        entry(f"NPC_{i:04d}", distance, in_view=(i < 5))
        for i in range(1000)
        for distance in (5.0 + (i % 15) if i < 20 else 22.0 + (i % 7) if i < 60 else 40.0 + (i % 50),)
    ]
    planner.on_roster(roster, clock.t, full=True)
    # Push all timers into the future so 100 idle 20 Hz ticks have 0 due timers.
    for rec in planner.npcs.values():
        rec.next_check = clock.t + 100.0
    planner._compact_check_heap()
    assert len(planner._check_heap) == 1000

    counting = _CountingDict(planner.npcs)
    planner.npcs = counting

    # 100 consecutive idle 20 Hz ticks: 0 full-roster scans.
    for _ in range(100):
        clock.t += 0.05
        planner.tick(clock.t)
    assert counting.full_scans == 0

    # Active tick with 3 due timers + 1 urgent event + 1 timed-out investigation: still 0 full scans.
    planner.npcs["NPC_0001"].next_check = clock.t
    planner.npcs["NPC_0002"].next_check = clock.t
    planner.npcs["NPC_0003"].next_check = clock.t
    planner.npcs["NPC_0004"].investigation = Investigation(clock.t - INVESTIGATION_MAX_S, "act-1")
    planner.on_event("NPC_0005", "npc_attack", clock.t, other="WOLF", distance_cm=300.0)

    planner.tick(clock.t)
    await settle()
    assert counting.full_scans == 0
    assert planner.stats.quiet == 3
    assert planner.npcs["NPC_0004"].investigation is None
    assert any(c["rid"].startswith("NPC_0005#") for c in decider.calls)
    _assert_invariants(planner)

    # Heap compaction prevents unbounded growth under frequent next_check updates.
    rec = planner.npcs["NPC_0001"]
    for step_i in range(5000):
        rec.next_check = clock.t + 50.0 + step_i * 0.01
    assert len(planner._check_heap) <= max(64, 4 * len(planner.npcs))
    planner.reset(clear_npcs=True)

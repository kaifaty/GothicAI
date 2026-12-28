"""Replay a synthetic village's daily cargo losses against unmet meal requests.

Requires --summary-only --flows --access and the legacy daily loss rule.
This is a fixed-trace feasibility experiment. Nothing feeds back into the teacher.
"""

import argparse
import csv
import json
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

from society_poverty import summarize


DAY = 86400


@dataclass
class Lot:
    owner: int
    partner: int
    deposited: int
    ready: int
    portions: int = 2


def replay(events, end, budget, access, capacity, days, fee):
    """One public service account, one square. Depositors retain or donate access rights."""
    if access not in ("private", "family", "public") or capacity < 0 or days < 1 or fee < 0:
        raise ValueError("invalid storage rules")
    stock = []
    stats = Counter()
    fed_until = Counter()
    recipients = set()
    poor_recipients = set()
    examples = {}
    previous = 0

    def advance(now):
        nonlocal previous
        if not previous <= now <= end:
            raise ValueError("unordered or out-of-range market event")
        for lot in stock.copy():
            deadline = lot.deposited + days*DAY
            released = deadline if lot.portions else lot.ready
            stats["slot_sec"] += min(now, released)-previous
            if released <= now:
                stats["expired"] += lot.portions
                stock.remove(lot)
        previous = now

    for now, npc, deposit, partner, trip, blocked, poor, available in events:
        advance(now)
        duration = trip + (600 if deposit else 300)
        finish = now + duration
        reason = None
        if deposit:
            stats["losses"] += 1
        elif now < fed_until[npc]:
            continue
        if blocked:
            reason = blocked
        elif trip < 0 or duration > 3600:
            reason = "unreachable"
        elif finish > available or finish > end:
            reason = "no_time"
        elif stats["fees"] + fee > budget:
            reason = "unfunded"
        elif deposit:
            if len(stock) >= capacity:
                reason = "full"
            else:
                stock.append(Lot(npc, partner, now, finish))
                stats["stored"] += 1
                stats["peak"] = max(stats["peak"], len(stock))
        else:
            reason = "restricted" if stock else "empty"
            for lot in stock:
                family = access == "family" and partner == lot.owner and npc == lot.partner
                if access != "public" and npc != lot.owner and not family:
                    continue
                if not lot.portions or lot.ready > now or finish >= lot.deposited + days*DAY:
                    reason = "not_ready_or_expiring"
                    continue
                # Reserve immediately. The unused half returns to the same receipt and deadline.
                reason = None
                stats["used_lots"] += lot.portions == 2
                stats["consumed"] += 1
                stats["poor_meals"] += poor
                stats["nonowner"] += npc != lot.owner
                recipients.add(npc)
                if poor:
                    poor_recipients.add(npc)
                examples.setdefault("issued", dict(owner=lot.owner, deposited=lot.deposited,
                                                   recipient=npc, requested=now, finished=finish))
                fed_until[npc] = finish + DAY//2
                lot.portions -= 1
                lot.ready = finish
                break
        if reason:
            stats[("deposit_" if deposit else "issue_")+reason] += 1
            if not deposit and stock:
                examples.setdefault("miss", dict(npc=npc, requested=now, reason=reason, oldest=stock[0].owner))
            continue
        stats["fees"] += fee
        stats["deposit_sec" if deposit else "issue_sec"] += duration

    advance(end)
    stats["treasury_left"] = budget-stats["fees"]
    stats["recipients"] = len(recipients)
    stats["poor_recipients"] = len(poor_recipients)
    stats["remaining"] = sum(lot.portions for lot in stock)
    stats["rejected"] = stats["losses"]-stats["stored"]
    if (2*stats["stored"] != stats["consumed"]+stats["expired"]+stats["remaining"]
            or stats["fees"] != fee*(stats["stored"]+stats["consumed"]) or stats["fees"] > budget):
        raise ValueError("storage ledger mismatch")
    return dict(counts=stats, examples=examples,
                closing=[dict(owner=lot.owner, age_sec=end-lot.deposited, portions=lot.portions) for lot in stock])


def experiment(folder, days=None):
    if (folder/"society-freshness.csv").exists():
        raise ValueError("storage replay requires legacy daily losses")
    available = summarize(folder)["days"]
    if days is None:
        days = available
    elif days not in (7, 30, 365) or days > available:
        raise ValueError(f"{folder}: expected a complete 7, 30 or 365 day prefix")
    end = DAY*days
    with (folder/"society-flows.csv").open(newline="") as stream:
        world = [r for r in csv.DictReader(stream) if r["scope"] == "world" and int(r["day"]) <= days]
    budget = min(int(r["treasury"]) for r in world)
    with (folder/"society-residents.csv").open(newline="") as stream:
        residents = [r for r in csv.DictReader(stream) if int(r["day"]) <= days]
    poor = {(int(r["day"]), int(r["npc"])) for r in residents if int(r["poor_7d"])}
    expected = Counter()
    last = Counter()
    for r in residents:
        npc = int(r["npc"])
        total = int(r["cargo_spoiled"])
        expected[int(r["day"]), npc] = total-last[npc]
        last[npc] = total
    observed = Counter()
    events = []
    pending = {}
    with (folder/"society-market.csv").open(newline="") as stream:
        rows = csv.DictReader(stream)
        if not {"store_trip_sec", "partner"} <= set(rows.fieldnames or ()):
            raise ValueError("missing storage observations")
        for r in rows:
            now, npc = int(r["elapsed"]), int(r["npc"])
            # Include closing write-offs. Later observations cannot extend a pending trip.
            if now > end and days < available:
                break
            # The next observed action by the same actor bounds the available time.
            if npc not in last:
                raise ValueError("market event for an unknown resident")
            if npc in pending:
                events[pending.pop(npc)][-1] = now
            deposit = r["kind"] == "cargo_loss"
            if deposit:
                if int(r["amount"]) != 1 or int(r["cargo"]) < 1 or r["reason"] not in ("free", "contract"):
                    raise ValueError("invalid cargo loss")
                if now % DAY:
                    raise ValueError("unexpected daily loss")
                observed[now//DAY, npc] += 1
            elif (r["kind"] != "menu" or not int(r["critical"]) or int(r["food"])
                  or int(r["home_food"]) or int(r["meal_offers"])):
                continue
            blocked = "contract" if deposit and r["reason"] == "contract" else "anchored" if int(r["anchored"]) else ""
            pending[npc] = len(events)
            events.append([now, npc, deposit, int(r["partner"]), int(r["store_trip_sec"]),
                           blocked, ((now-1)//DAY, npc) in poor, end])
    if observed != expected or observed.total() != int(world[-1]["cargo_spoiled"]):
        raise ValueError("trace does not reconcile with daily cargo losses")
    baseline = {k: sum(int(r[k]) for r in world[1:]) for k in ("workers", "work_sec", "critical_person_sec", "poor_7d")}
    baseline["turnover"] = sum(int(world[-1][k]) for k in ("cargo_sold", "peer_sold", "consigned_sales"))
    baseline["hires"] = int(world[-1]["job_started"])
    baseline["budget"] = budget
    baseline["days"] = days
    rules = dict(off=("private", 0, 2, 1), private=("private", 4, 2, 1), family=("family", 4, 2, 1),
                 public=("public", 4, 2, 1), short=("public", 4, 1, 1), large=("public", 8, 2, 1))
    return dict(baseline=baseline, runs={k: replay(events, end, budget, *v) for k, v in rules.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--days", type=int, choices=(7, 30, 365), help="Replay only the first N days")
    args = parser.parse_args()
    print(json.dumps(experiment(args.folder, args.days), sort_keys=True, indent=2))

"""Controlled #3166 order book. No simulated village receipts are changed."""

from collections import Counter
from fractions import Fraction


def orders(demand, *, novice=False, search=0, premium=0, short=False, train=False,
           absent=(), wallet=50, travel=1, outside=0):
    """One offer per delivery window. A missed order expires, harvested stock stays."""
    skill = 1 if novice else 5
    stock = 0
    progress = Fraction()
    result = Counter()
    for window, lots in enumerate(demand):
        # Allocate existing stock first. Receipts arrive only at closing.
        sold = min(stock, lots)
        stock -= sold
        gap = lots - sold
        seconds_worked = 0
        if gap and window < search:
            result["vacant"] += 1
        elif gap:
            half = short and skill == 5 and gap == 1
            seconds = 1800 if half else 3600
            wage = 7 if half else 7 + premium
            tuition = 7 if train and skill == 1 else 0
            if wage - travel - 6 < outside:
                result["refusals"] += 1
            elif wallet < wage + tuition:
                result["unfunded"] += 1
            elif window in absent:
                result["missed"] += 1
            else:
                wallet -= wage + tuition
                result["wages"] += wage
                result["training"] += tuition
                result["meal_days"] += 1
                seconds_worked = seconds
                # #3161 field rates. Only capped workers take half shifts.
                progress += Fraction(seconds, 3600 - 450 * (skill - 1))
                made = int(progress)
                progress -= made
                result["made"] += made
                sold += min(gap, made)
                stock += max(0, made - gap)
                skill = min(5, skill + seconds // 3600 + int(bool(tuition)))
        result["idle_seconds"] += 3600 - seconds_worked
        result["sold"] += sold
        result["lost"] += lots - sold
        wallet += 12 * sold
    result["stock"] = stock
    result["profit"] = 12 * result["sold"] - result["wages"] - result["training"]
    result["cash"] = wallet
    return result


if __name__ == "__main__":
    for phase, demand in (("steady", (2, 2, 2, 2)), ("slump", (1, 1, 1, 1)),
                          ("recovery", (1, 1, 2, 2))):
        # No premium can recover more than the gain over the best available option.
        incumbent = orders(demand)
        for delay in (0, 1):
            replacement = max(orders(demand, search=delay, **terms)["profit"]
                              for terms in ({}, {"novice": True}, {"novice": True, "train": True}))
            surplus = incumbent["profit"] - max(0, replacement)
            print(phase, "search", delay, "break-even per full shift",
                  Fraction(surplus, incumbent["meal_days"]))
        for name, terms in (
            ("renew", dict(premium=2)), ("short", dict(short=True, premium=2)),
            ("novice", dict(novice=True, search=1)), ("new_now", dict(novice=True)),
            ("train", dict(novice=True, search=1, train=True)),
            ("peer", dict(search=1)), ("ready", {}), ("pause", dict(search=3)),
            ("absent", dict(premium=2, absent=(0,))), ("thin", dict(premium=2, wallet=8)),
        ):
            print(phase, name, dict(orders(demand, **terms)))

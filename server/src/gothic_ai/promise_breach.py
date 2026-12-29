"""Match a real disclosure to the accepted silence or cover that an NPC intended to break."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .npc_cheat import keeps


@dataclass
class _SilenceIndex:
    branch: str | None = None
    seq: int = 0
    forgiven_by_crime: dict[Any, set[str]] = field(default_factory=dict)
    ordinary_by_crime: dict[Any, list[tuple[str, Any]]] = field(default_factory=dict)
    cover_by_crime: dict[Any, list[tuple[str, Any]]] = field(default_factory=dict)
    deals_by_npc: dict[str, list[Fact]] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.forgiven_by_crime.clear()
        self.ordinary_by_crime.clear()
        self.cover_by_crime.clear()
        self.deals_by_npc.clear()


_SILENCE_INDEX: WeakKeyDictionary[Chronicle, _SilenceIndex] = WeakKeyDictionary()


def _sync_silence_index(chronicle: Chronicle) -> _SilenceIndex:
    idx = _SILENCE_INDEX.get(chronicle)
    if idx is None:
        idx = _SilenceIndex()
        _SILENCE_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    for _, f in entries:
        kind = f.get("fact")
        if kind == "forgiven":
            crime = f.get("crime")
            if crime is not None:
                idx.forgiven_by_crime.setdefault(crime, set()).add(f.get("npc", ""))
        elif kind == "silenced":
            crime = f.get("crime")
            if crime is not None:
                deal = f.get("deal", "")
                npc = f.get("npc", "")
                if f.get("cover"):
                    idx.cover_by_crime.setdefault(crime, []).append((npc, deal))
                else:
                    idx.ordinary_by_crime.setdefault(crime, []).append((npc, deal))
        elif kind == "deal":
            npc_raw = f.get("npc", "")
            idx.deals_by_npc.setdefault(str(npc_raw).upper(), []).append(f)
            deal = str(f.get("deal", ""))
            for key in f.get("silence", ()):
                if isinstance(key, str) and key.startswith("crime:"):
                    idx.ordinary_by_crime.setdefault(key.removeprefix("crime:"), []).append(
                        (npc_raw, deal)
                    )
            promise = f.get("cover")
            if isinstance(promise, dict) and promise.get("crime"):
                idx.cover_by_crime.setdefault(promise["crime"], []).append((npc_raw, deal))
    idx.seq = head
    return idx


def crime_silenced_npcs(chronicle: Chronicle, crime: str, *, cover: bool = True) -> set[str]:
    """NPCs who forgave or hold a kept silence/cover promise for `crime`, in O(1) steady-state."""
    if not isinstance(chronicle, Chronicle):
        out: set[str] = set()
        for f in chronicle.facts():
            promises = [f] if f.get("fact") == "forgiven" else silence_facts(chronicle, f, cover=cover)
            out.update(p.get("npc", "") for p in promises if p.get("crime") == crime)
        return out
    idx = _sync_silence_index(chronicle)
    out = set(idx.forgiven_by_crime.get(crime, ()))
    for npc, deal in idx.ordinary_by_crime.get(crime, ()):
        if keeps(chronicle, deal, "silence"):
            out.add(npc)
    if cover:
        for npc, deal in idx.cover_by_crime.get(crime, ()):
            if keeps(chronicle, deal, "cover"):
                out.add(npc)
    return out


def silence_facts(chronicle: Chronicle, fact: Fact, *, cover: bool = True) -> list[Fact]:
    """Project kept crime promises, including raw deals whose deception switch was later disabled."""
    kind = fact.get("fact")
    if kind == "silenced":
        how = "cover" if fact.get("cover") else "silence"
        return [fact] if (cover or how != "cover") and keeps(chronicle, fact.get("deal", ""), how) else []
    if kind != "deal":
        return []
    deal = str(fact.get("deal", ""))
    out = []
    if keeps(chronicle, deal, "silence"):
        for key in fact.get("silence", ()):
            if isinstance(key, str) and key.startswith("crime:"):
                plain = {key: value for key, value in fact.items() if key != "cover"}
                out.append({**plain, "fact": "silenced", "crime": key.removeprefix("crime:")})
    promise = fact.get("cover")
    if cover and isinstance(promise, dict) and promise.get("crime") and keeps(chronicle, deal, "cover"):
        out.append({**fact, "fact": "silenced", "crime": promise["crime"], "cover": deal})
    return out


def broken_promises(
    chronicle: Chronicle,
    npc: str,
    *,
    crime: str = "",
    rumor: str = "",
    cover: bool = True,
    at: int | None = None,
) -> list[Fact]:
    """Crime cover includes silence; day cover affects traces in testimony, not every crime that day."""
    npc = npc.upper()
    keys = {key for key in (rumor, f"crime:{crime}" if crime else "") if key}
    deals = (
        _sync_silence_index(chronicle).deals_by_npc.get(npc, ())
        if isinstance(chronicle, Chronicle)
        else chronicle.facts("deal")
    )
    out = []
    for f in deals:
        if str(f.get("npc", "")).upper() != npc:
            continue
        if at is not None:
            when = f.get("at")
            if when is None and all(key in f for key in ("day", "hour", "minute")):
                when = int(f["day"]) * 1440 + int(f["hour"]) * 60 + int(f["minute"])
            if when is not None and int(when) > at:
                continue  # an overdue report may already have arrived before this promise was made
        deal = str(f.get("deal", ""))
        silence = bool(keys.intersection(f.get("silence", ()))) and not keeps(chronicle, deal, "silence")
        covering = (
            cover and bool(crime) and isinstance(f.get("cover"), dict)
            and f["cover"].get("crime") == crime and not keeps(chronicle, deal, "cover")
        )
        if silence or covering:
            out.append(f)
    return out

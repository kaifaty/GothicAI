"""Deal proposal, validation, and item-resolution mixin for negotiated deals."""

from __future__ import annotations

import logging
from collections.abc import Collection
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle
from .contracts import Give, Reward, Task, carried, parse_kills, parse_teach, split
from .deal_items import APPRAISE_TOOL, DealItemLookup, appraise_deal, format_appraisal, parse_items
from .deal_models import (
    ENDED,
    LIE_KINDS,
    MAX_DAYS,
    MAX_VOUCH,
    PROPOSE_DEAL,
    STORY_ITEMS,
    WITHDRAW_DEAL,
    Cover,
    CrimeRef,
    Deal,
    Debt,
    Later,
    LieRef,
    NpcLater,
    Token,
    _has,
    _kind,
    _StaleToken,
    _swapped,
    _title,
)
from .deal_tools import (
    _NO_SECRET_TOOLS,
    _NO_TRUCE_TOOLS,
    _SECRETS,
    NO_COVER_NO_GATES_TOOL,
    NO_COVER_TOOL,
    NO_GATES_TOOL,
    PROPOSE_TOOL,
    WITHDRAW_TOOL,
    _parse_days,
    _parse_later,
    _parse_npc_later,
    _parse_xp,
    _tool_for_currency,
)
from .game import GameError
from .gamedata import session_language
from .llm import Tool, ToolCall
from .npc_cheat import keeps
from .people_knowledge import rumor_subject
from .purse import meeting_words
from .turn import ToolOutcome
from .worldpack import active_currency_item

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager
    from .guide import Way
    from .meetings import MeetTerm
    from .protocol import Snapshot

log = logging.getLogger("gothic_ai.deals")


@dataclass
class _LiesIndex:
    branch: str | None = None
    seq: int = 0
    known_by_npc: dict[str, dict[str, LieRef]] = field(default_factory=dict)
    forgiven_by_npc: dict[str, set[str]] = field(default_factory=dict)
    silence_deals_by_npc: dict[str, list[tuple[Any, tuple[Any, ...]]]] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.known_by_npc.clear()
        self.forgiven_by_npc.clear()
        self.silence_deals_by_npc.clear()


_LIES_INDEX: WeakKeyDictionary[Chronicle, _LiesIndex] = WeakKeyDictionary()


def _sync_lies_index(chronicle: Chronicle) -> _LiesIndex:
    idx = _LIES_INDEX.get(chronicle)
    if idx is None:
        idx = _LiesIndex()
        _LIES_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    for _, f in entries:
        kind = f.get("fact")
        if kind == "rumor" and rumor_subject(f) != "PLAYER":
            continue
        if kind in {"found_out", "caught"}:
            npc = f.get("npc")
            if isinstance(npc, str):
                key = f"{kind}:{npc}:{f.get('quest', '')}"
                ref = LieRef(key, _title(f), npc, f.get("name") or npc, said=bool(f.get("said")))
                idx.known_by_npc.setdefault(npc, {}).setdefault(key, ref)
        elif kind == "rumor":
            rkind = f.get("kind", "found_out")
            to = f.get("to")
            if rkind in LIE_KINDS and isinstance(to, str):
                about = f.get("about") or f.get("from", "")
                key = f"{rkind}:{about}:{f.get('quest', '')}"
                ref = LieRef(
                    key, _title(f), about, f.get("about_name") or about, said=bool(f.get("said"))
                )
                idx.known_by_npc.setdefault(to, {}).setdefault(key, ref)
        elif kind == "deal":
            npc = f.get("npc")
            if isinstance(npc, str):
                if forgive := f.get("forgive"):
                    idx.forgiven_by_npc.setdefault(npc, set()).update(forgive)
                if silence := f.get("silence"):
                    idx.silence_deals_by_npc.setdefault(npc, []).append(
                        (f.get("deal", ""), tuple(silence))
                    )
        elif kind == "amends" and (lie := f.get("lie")):
            seen: set[str] = set()
            for target in (f.get("npc"), f.get("to")):
                if isinstance(target, str) and target not in seen:
                    seen.add(target)
                    idx.forgiven_by_npc.setdefault(target, set()).add(lie)
    idx.seq = head
    return idx


class DealProposeMixin:
    """Proposal, validation, knowledge lookup, and item-resolution methods for ``Deals``."""

    @property
    def all_tools(self) -> tuple[Tool, ...]:
        if self.gates is not None:
            # The offered schema depends on whether this npc is at its gate post.
            return (APPRAISE_TOOL, WITHDRAW_TOOL)
        tool = NO_GATES_TOOL if self.cover and self.crimes is not None else NO_COVER_NO_GATES_TOOL
        if self.parley is None:
            tool = _NO_TRUCE_TOOLS[tool.description]
        if self.bounty is None:
            tool = _NO_SECRET_TOOLS[tool.description]
        return (tool, APPRAISE_TOOL, WITHDRAW_TOOL)

    def tools(self, npc: str) -> list[Tool]:
        if not self._active_sync():
            return []
        if (deal := self.open.get(npc.upper())) is not None and deal.state == "unknown":
            return []
        if self.gates is not None and self.gates.on_post(npc):
            tool = PROPOSE_TOOL if self.cover and self.crimes is not None else NO_COVER_TOOL
        else:
            tool = NO_GATES_TOOL if self.cover and self.crimes is not None else NO_COVER_NO_GATES_TOOL
        if self.parley is None:
            tool = _NO_TRUCE_TOOLS[tool.description]
        if self.bounty is None:
            tool = _NO_SECRET_TOOLS[tool.description]
        tool = _tool_for_currency(tool, active_currency_item())
        return [tool, APPRAISE_TOOL, WITHDRAW_TOOL] if npc.upper() in self.open else [tool, APPRAISE_TOOL]

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name not in (APPRAISE_TOOL.name, PROPOSE_DEAL, WITHDRAW_DEAL):
            return None
        token = self._token()
        if not self._valid(token):
            return ToolOutcome("Rejected: world is loading or unavailable.", "rejected")
        if call.name == APPRAISE_TOOL.name:
            outcome = await appraise_deal(self.link, call.arguments, self.item_labels)
            if not self._valid(token):
                return ToolOutcome("Rejected: world changed.", "rejected")
            return outcome
        if call.name == PROPOSE_DEAL:
            return await self.propose(
                conv.npc, conv.persona.name, call.arguments, snap, hero_words=meeting_words(conv)
            )
        if call.name == WITHDRAW_DEAL:
            deal = self.open.get(conv.npc)
            if deal is None:
                return ToolOutcome("Rejected: you have no outstanding offer.", "rejected")
            if deal.state in ("accepting", "unknown"):
                return ToolOutcome(
                    "Rejected: the hero has accepted and the exchange is in progress.", "rejected"
                )
            await self._close(deal, "withdrawn", token=token)
            if not self._valid(token):
                return ToolOutcome("Rejected: world changed.", "rejected")
            return ToolOutcome("Offer withdrawn.", "accepted")
        return None

    async def propose(
        self,
        npc: str,
        name: str,
        args: dict[str, Any],
        snap: Snapshot | None,
        *,
        hero_words: Collection[str] = (),
    ) -> ToolOutcome:
        token = self._token()
        if not self._valid(token):
            return ToolOutcome("Rejected: world is loading or unavailable.", "rejected")
        try:
            npc = npc.upper()
            current = self.open.get(npc)
            if current is not None and current.state in ("accepting", "unknown"):
                return ToolOutcome("Rejected: the hero has already accepted the previous terms.", "rejected")
            truce, why = self._truce(npc, args.get("truce"))
            if why:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            let_pass = args.get("let_pass", False)
            if type(let_pass) is not bool:
                return ToolOutcome("Rejected: let_pass must be true or false.", "rejected")
            if let_pass and self.gates is None:
                return ToolOutcome("Rejected: gate passage is disabled.", "rejected")
            secret = args.get("secret", "")
            if not isinstance(secret, str) or (secret and secret not in _SECRETS):
                return ToolOutcome(
                    ("Rejected: secret must be client_name, client_place or an empty string."), "rejected"
                )
            if secret and self.bounty is None:
                return ToolOutcome("Rejected: selling secrets is disabled.", "rejected")
            npc_gives, why = self._npc_gives(npc, args.get("npc_gives"), snap)
            if npc_gives is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            xp, why = _parse_xp(args.get("npc_xp"))
            if xp is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            teach, why = await parse_teach(self.link, args.get("npc_teach"))
            self._require_valid(token)
            if teach is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            task_raw = args.get("task") if isinstance(args.get("task"), dict) else {}
            reward_raw = args.get("reward") if isinstance(args.get("reward"), dict) else {}
            kills, why = await parse_kills(self.link, task_raw.get("kill"), self.names)
            self._require_valid(token)
            if kills is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            bring, why = parse_items(task_raw.get("bring"))
            if bring is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            days, why = _parse_days(task_raw.get("days"))
            if days is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            paid, why = self._npc_gives(npc, reward_raw.get("npc_gives"), snap)
            if paid is None:
                return ToolOutcome(f"Rejected: reward: {why}", "rejected")
            paid_xp, why = _parse_xp(reward_raw.get("xp"))
            if paid_xp is None:
                return ToolOutcome(f"Rejected: reward: {why}", "rejected")
            paid_teach, why = await parse_teach(self.link, reward_raw.get("teach"))
            self._require_valid(token)
            if paid_teach is None:
                return ToolOutcome(f"Rejected: reward: {why}", "rejected")
            # what it pays with is decided when it pays: what it carries then, the rest from its stash
            reward = Reward(tuple(Give(g.item, g.count, g.name) for g in paid), paid_xp, paid_teach)
            if reward and not (kills or bring):
                return ToolOutcome(
                    "Rejected: a reward requires a task. For an immediate gift use npc_gives, npc_xp or "
                    "npc_teach.",
                    "rejected",
                )
            forgive, silence, why = self._lies(npc, args.get("forgive"), args.get("silence"))
            if forgive is None or silence is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            repay, crime_repay, why = self._repay(npc, args.get("repay"))
            if repay is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            later_raw, why = _parse_later(args.get("hero_later"))
            if later_raw is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            npc_later_raw, why = _parse_npc_later(args.get("npc_later"))
            if why:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            wanted, why = parse_items(args.get("hero_gives"))
            if wanted is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            later_ids = {i for i, _, _ in later_raw}
            asked = {*wanted, *bring, *later_ids, *(npc_later_raw[0] if npc_later_raw else ())}
            wares = {g.item: g.count for g in npc_gives}
            price_items = set(wares) | {d.give.item for d in repay}
            lookup, why = await self._items(
                npc, asked, set(wanted) - set(bring) - later_ids, price_items, token=token
            )
            self._require_valid(token)
            if lookup is None:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            things, swaps, day = lookup.names, lookup.swaps, lookup.day
            npc_later = None
            if npc_later_raw:
                items, due = npc_later_raw
                if not day <= due <= day + MAX_DAYS:
                    return ToolOutcome(
                        (f"Rejected: npc_later must be on a day from {day + 1} to {day + MAX_DAYS + 1}."),
                        "rejected",
                    )
                npc_later = NpcLater(tuple(Give(i, c, things[i]) for i, c in items.items()), due)
            cover, why = self._cover(npc, args.get("cover"), day)
            if why:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            wanted = _swapped(wanted, swaps)
            hero_gives = tuple(Give(i, c, things[i]) for i, c in wanted.items())
            if secret and (why := self.bounty.validate_sale(npc, secret, hero_gives, npc_gives)):
                return ToolOutcome(f"Rejected: {why}", "rejected")
            if why := self._crime_payment(crime_repay, hero_gives):
                return ToolOutcome(f"Rejected: {why}", "rejected")
            later = tuple(Later(Give(i, c, things[i]), day + d) for i, c, d in later_raw)
            task = None
            if kills or bring:
                brought = tuple(Give(i, c, things[i]) for i, c in bring.items())
                task = Task(kills, brought, day + days if days else None)
            lead, why = await self._lead(npc, args.get("lead"), snap)
            self._require_valid(token)
            if why:
                return ToolOutcome(f"Rejected: {why}", "rejected")
            meet, why = await self._meet(npc, args.get("meet"), snap)
            self._require_valid(token)
            if why:
                return ToolOutcome(f"Rejected: meeting: {why}", "rejected")
            given = (
                npc_gives,
                hero_gives,
                forgive,
                silence,
                later,
                repay,
                crime_repay,
                xp,
                teach,
                task,
                lead,
                meet,
                cover,
                npc_later,
                truce,
                secret,
            )
            if let_pass:
                if any(given[:1] + given[2:]):
                    return ToolOutcome(
                        "Rejected: gate passage can only be sold for gold now, with no other terms.",
                        "rejected",
                    )
                currency = active_currency_item()
                if not hero_gives or any(g.item != currency for g in hero_gives):
                    return ToolOutcome("Rejected: the hero must pay gold now for passage.", "rejected")
                try:
                    why = await self.gates.bribe_error(npc, sum(g.count for g in hero_gives))
                except (GameError, TimeoutError) as err:
                    why = f"could not check gate permission: {err}"
                self._require_valid(token)
                if why:
                    return ToolOutcome(f"Rejected: {why}", "rejected")
            if not any(given):
                return ToolOutcome("Rejected: the deal contains no terms.", "rejected")
            current = self.open.get(npc)  # he may have accepted the shown terms meanwhile
            if current is not None and current.state in ("accepting", "unknown"):
                return ToolOutcome("Rejected: the hero has already accepted the previous terms.", "rejected")
            deal_id, version = (current.id, current.version + 1) if current else (f"D{next(self._ids)}", 1)
            deal = Deal(
                deal_id,
                npc,
                name,
                version,
                npc_gives,
                hero_gives,
                forgive,
                silence,
                later,
                repay,
                xp,
                teach,
                task,
                reward,
                lead,
                meet,
                crime_repay,
                cover,
                npc_later=npc_later,
                truce=truce,
                let_pass=let_pass,
                secret=secret,
                item_labels=self.item_labels,
            )
            if (price_items | wanted.keys()) - {active_currency_item()}:
                payment = wanted.copy()
                for debt in repay:
                    give = debt.give
                    payment[give.item] = payment.get(give.item, 0) + give.count
                deal.appraisal = format_appraisal(wares, payment, things, lookup.values, self.item_labels)
            if why := self.purse.error(deal, self.debts.values(), hero_words):
                return ToolOutcome(why, "rejected")
            if current is not None and current.same(deal):
                return ToolOutcome(f"The hero already sees these terms: {current.terms()}.", "accepted")
            self._require_valid(token)
            try:
                await self.link.send(deal.show())
            except GameError as err:
                self._require_valid(token)
                return ToolOutcome(f"Rejected: {err}", "rejected")
            self._require_valid(token)
            self.open[npc] = deal
            log.info("deal %s v%d with %s: %s", deal.id, deal.version, npc, deal.terms())
            terms = deal.terms()
            self.journal.add(
                "deal_offer", npc=npc, name=name, deal=deal.id, version=deal.version, terms=terms
            )
            changed = "Terms updated" if current is not None else "The hero sees your offer"
            after = "The hero can accept it. Until then you can keep bargaining."
            if swaps:
                after += " " + " ".join(
                    f"Unknown item {guess}. Substituted the quest item the hero carries: "
                    f"{self.stash.model_name(i, things[i])} ({i})."
                    for guess, i in swaps.items()
                )
            twice = [g for g in hero_gives if any(d.give.item == g.item for d in repay)]
            if twice:  # the debt brings its own: what was added on top is more, not the debt again
                total = ", ".join(
                    Give(
                        g.item, g.count + sum(d.give.count for d in repay if d.give.item == g.item), g.name
                    ).text()
                    for g in twice
                )
                after += (
                    f" The debt is included automatically. With hero_gives, the hero pays {total} in total."
                )
            if deal.appraisal:
                after += "\n" + deal.appraisal
            return ToolOutcome(f"{changed}: {deal.terms()}. {after}", "accepted")
        except _StaleToken:
            return ToolOutcome("Rejected: the world changed before the offer was sent.", "rejected")

    def end(self, npc: str, why: str = "") -> None:
        """The conversation is over (`why` as TalkDesk tells it: npc, gone, walked_away, switched): an
        offer not taken goes."""
        if not self._active_sync():
            return
        if (deal := self.open.get(npc.upper())) is not None and deal.state == "open":
            token = self._token()
            self._spawn(self._close(deal, "expired", ENDED.get(why, ENDED["walked_away"]), token=token))

    # --- what the npc knows ----------------------------------------------------------------------

    def lies_of(self, npc: str) -> tuple[dict[str, LieRef], set[str], set[str]]:
        """The hero's lies the npc knows of (lied to it, or heard of), those it forgave, those it keeps
        silent about."""
        if not self._active_sync():
            return {}, set(), set()
        npc = npc.upper()
        if isinstance(self.chronicle, Chronicle):
            idx = _sync_lies_index(self.chronicle)
            known = dict(idx.known_by_npc.get(npc, ()))
            forgiven = set(idx.forgiven_by_npc.get(npc, ()))
            silent = {
                key
                for deal_id, keys in idx.silence_deals_by_npc.get(npc, ())
                if keeps(self.chronicle, deal_id, "silence")
                for key in keys
            }
            return known, forgiven, silent
        known = {}
        forgiven = set()
        silent = set()
        for f in self.chronicle.facts():
            if f.get("fact") == "rumor" and rumor_subject(f) != "PLAYER":
                continue
            match f.get("fact"):
                case "found_out" | "caught" if f.get("npc") == npc:
                    key = f"{f['fact']}:{npc}:{f.get('quest', '')}"
                    ref = LieRef(key, _title(f), npc, f.get("name") or npc, said=bool(f.get("said")))
                    known.setdefault(key, ref)
                case "rumor" if f.get("to") == npc and f.get("kind", "found_out") in LIE_KINDS:
                    about = f.get("about") or f.get("from", "")
                    key = f"{f.get('kind', 'found_out')}:{about}:{f.get('quest', '')}"
                    ref = LieRef(
                        key, _title(f), about, f.get("about_name") or about, said=bool(f.get("said"))
                    )
                    known.setdefault(key, ref)
                case "deal" if f.get("npc") == npc:
                    forgiven.update(f.get("forgive", []))
                    if keeps(self.chronicle, f.get("deal", ""), "silence"):
                        silent.update(f.get("silence", []))
                case "amends" if npc in (f.get("npc"), f.get("to")) and f.get("lie"):
                    forgiven.add(f["lie"])
        return known, forgiven, silent

    def crimes_of(self, npc: str) -> tuple[dict[str, CrimeRef], set[str], set[str]]:
        """Deal options come exclusively from this npc's certain chronicle knowledge."""
        known: dict[str, CrimeRef] = {}
        forgiven, silent = set(), set()
        if not self._active_sync() or self.crimes is None:
            return known, forgiven, silent
        for knowledge in self.crimes.known(npc):
            if knowledge.degree not in {"seen", "heard"} or knowledge.suspect != "PLAYER":
                continue
            crime = knowledge.crime
            key = f"crime:{crime['id']}"
            items = crime.get("items") or [{"item": crime.get("item", ""), "count": crime.get("count", 0)}]
            ref = CrimeRef(
                key,
                self.crimes.describe(crime),
                crime.get("victim") or crime.get("owner") or "",
                crime["kind"],
                knowledge.degree,
                tuple(
                    (entry["item"], entry["count"]) for entry in items if entry["item"] and entry["count"] > 0
                ),
                window_title=self.crimes.describe(crime, session_language()),
            )
            known[key] = ref
            if knowledge.forgiven:
                forgiven.add(key)
            if knowledge.silenced:
                silent.add(key)
        return known, forgiven, silent

    # --- the terms ------------------------------------------------------------------------------

    def _npc_gives(self, npc: str, raw: Any, snap: Snapshot | None) -> tuple[tuple[Give, ...] | None, str]:
        """What the npc gives: what it carries first, the rest from its stash (contracts.py)."""
        wanted, why = parse_items(raw)
        if wanted is None:
            return None, why
        if not wanted:
            return (), ""
        kept = self.stash.left(npc)
        if snap is None and not kept:
            return None, "your inventory is unavailable."
        have = carried(snap)
        out = []
        for item, count in wanted.items():
            n, name = have.get(item, (0, ""))
            got = split(item, count, name or self.stash.names.get(item, item), n, kept.get(item, 0))
            if got is None:
                listed = "; ".join(
                    f"{self.stash.model_name(i, nm)} ({i}) ×{c}" for i, (c, nm) in have.items()
                ) or "empty"
                hidden = f" Your stash: {self.stash.text(npc)}." if kept else ""
                stored = self.in_chests(npc).get(item)
                if stored is not None:
                    hidden += (
                        f" Your chest holds {self.stash.model_name(item, stored[1])} ({item}) ×{stored[0]}. "
                        "Retrieve it with chest "
                        "before offering it."
                    )
                if n or kept.get(item):
                    label = self.stash.model_name(item, name)
                    return None, f"you have only {n + kept.get(item, 0)} of {label} ({item}).{hidden}"
                return None, f"you have no {item}. Your inventory: {listed}.{hidden}"
            out.append(got)
        return tuple(out), ""

    def _truce(self, npc: str, raw: Any) -> tuple[int | None, str]:
        if raw is None:
            return None, ""
        if self.parley is None:
            return None, "truces are disabled."
        if self.dialogue.guild_of(npc) not in self._killer_guilds:
            return None, "only a bandit can offer a truce with their gang."
        if not isinstance(raw, dict) or set(raw) != {"hours"}:
            return None, "truce must contain hours, from 1 to 24 game hours."
        hours = raw["hours"]
        if type(hours) is not int or not 1 <= hours <= 24:
            return None, "truce.hours must be a whole number from 1 to 24."
        return hours, ""

    def _lies(
        self, npc: str, forgive: Any, silence: Any
    ) -> tuple[tuple[LieRef | CrimeRef, ...] | None, tuple[LieRef | CrimeRef, ...] | None, str]:
        known, forgiven, silent = self.lies_of(npc)
        crimes, crime_forgiven, crime_silent = self.crimes_of(npc)
        refs: dict[str, LieRef | CrimeRef] = {**known, **crimes}
        forgiven.update(crime_forgiven)
        silent.update(crime_silent)
        out: list[tuple[LieRef | CrimeRef, ...]] = []
        for raw, done, what in (
            (forgive, forgiven, "forgiven"),
            (silence, silent, "promised silence about"),
        ):
            keys = [str(k).strip() for k in (raw or [])]
            unknown = [k for k in keys if k not in refs]
            if unknown:
                listed = ", ".join(refs) or "none"
                why = f"unknown lie or deed: {', '.join(unknown)}. Known IDs: {listed}."
                return None, None, why
            again = [k for k in keys if k in done]
            if again:
                return None, None, f"you have already {what} these lies: {', '.join(again)}."
            for key in keys:
                if key not in crimes:
                    continue
                ref = crimes[key]
                if what == "forgiven" and ref.victim != npc:
                    return None, None, f"only the victim can forgive deed {key}."
                if what != "forgiven" and ref.degree != "seen":
                    return None, None, f"only a witness can promise silence about deed {key}."
            out.append(tuple(refs[k] for k in dict.fromkeys(keys)))
        return out[0], out[1], ""

    def _cover(self, npc: str, raw: Any, today: int) -> tuple[Cover | None, str]:
        if raw is None:
            return None, ""
        if not self.cover or self.crimes is None:
            return None, "cover is disabled."
        if not isinstance(raw, dict):
            return None, "cover must contain crime, day or vouch."
        if set(raw) - {"crime", "day", "vouch"}:
            return None, "only crime, day and vouch are valid in cover."
        crime, day, vouch = raw.get("crime"), raw.get("day"), raw.get("vouch")
        if crime is None and day is None and vouch is None:
            return None, "supply at least one of crime, day or vouch."
        ref = None
        if crime is not None:
            if not isinstance(crime, str) or not crime.strip():
                return None, "cover.crime must be the ID of a deed you witnessed."
            key = f"crime:{crime.strip().removeprefix('crime:')}"
            ref = self.crimes_of(npc)[0].get(key)
            if ref is None or ref.degree != "seen":
                return None, f"only a witness can cover for deed {key}."
        if day is not None:
            if type(day) is not int or day < 1 or day - 1 not in {today, today - 1}:
                return None, f"cover.day must be today (day {today + 1}) or yesterday (day {today})."
            day -= 1
        if vouch is not None:
            if not isinstance(vouch, str) or len(vouch) > MAX_VOUCH:
                return None, f"cover.vouch must be at most {MAX_VOUCH} characters."
            vouch = vouch.strip()
        if ref is None and day is None:
            day = today
        return Cover(ref, day, vouch), ""

    async def _lead(self, npc: str, raw: Any, snap: Snapshot | None) -> tuple[Way | None, str]:
        """Where it leads him (`lead`), None for nowhere; or why it cannot ("" when it can)."""
        what = str(raw or "").strip()
        if not what:
            return None, ""
        if self.guide is None:
            return None, "you cannot guide the hero"
        way, why = await self.guide.way(npc, what, snap)
        return way, "" if way is not None else why

    async def _meet(self, npc: str, raw: Any, snap: Snapshot | None) -> tuple[MeetTerm | None, str]:
        """Where and when they meet (`meet`), None for no meeting; or why not ("" when it is fine)."""
        where = str(raw.get("where") or "").strip() if isinstance(raw, dict) else ""
        if not where:
            return None, ""
        if self.meetings is None:
            return None, "you cannot arrange a meeting"
        return await self.meetings.term(npc, raw, snap)

    def _repay(self, npc: str, raw: Any) -> tuple[tuple[Debt, ...] | None, tuple[CrimeRef, ...], str]:
        ids = [str(k).strip() for k in (raw or [])]
        mine = {d.id: d for d in self.debts.values() if d.npc == npc and not d.paid}
        crimes, forgiven, _ = self.crimes_of(npc)
        claims = {
            key: ref
            for key, ref in crimes.items()
            if ref.victim == npc and ref.kind == "theft" and ref.items and key not in forgiven
        }
        unknown = [i for i in ids if i not in mine and i not in claims]
        if unknown:
            options = [f"{d.id} ({d.what()})" for d in mine.values()] + list(claims)
            listed = ", ".join(options) or "none"
            return (
                None,
                (),
                (f"the hero owes you no such debt: {', '.join(unknown)}. Outstanding debt IDs: {listed}."),
            )
        ids = list(dict.fromkeys(ids))
        return tuple(mine[i] for i in ids if i in mine), tuple(claims[i] for i in ids if i in claims), ""

    @staticmethod
    def _crime_payment(refs: tuple[CrimeRef, ...], gives: tuple[Give, ...]) -> str:
        if not refs:
            return ""
        paid = {give.item: give.count for give in gives}
        if paid.get(active_currency_item(), 0) > 0:
            return ""  # the victim agreed this price; the normal atomic transfer must still succeed
        wanted: dict[str, int] = {}
        for ref in refs:
            for item, count in ref.items:
                wanted[item] = wanted.get(item, 0) + count
        if any(paid.get(item, 0) < count for item, count in wanted.items()):
            return (
                "to make amends for theft, include all stolen goods or the agreed gold price in hero_gives."
            )
        return ""

    async def _items(
        self,
        npc: str,
        items: set[str],
        hero: set[str],
        price_items: set[str],
        *,
        token: Token | None = None,
    ) -> tuple[DealItemLookup | None, str]:
        """Resolve requested item symbols (including guesses for a hero's story item) and look up
        unit prices for the immediate exchange in the same read."""
        try:
            self._require_valid(token)
            story = sorted(set(self.things(npc)) - items) if self.things is not None else []
            catalogue = sorted(items | price_items | set(story))
            try:
                state = await self.link.story_state(symbols=[*items, *story], items=catalogue)
            except (GameError, TimeoutError) as err:
                self._require_valid(token)
                return None, f"could not check items: {err}"
            self._require_valid(token)
            kinds, names = state.get("symbols", {}), state.get("items", {})
            story = [i for i in story if kinds.get(i) == "item"]
            unknown = sorted(i for i in items if kinds.get(i) != "item")
            swaps: dict[str, str] = {}
            for guess in (i for i in unknown if i in hero):
                self._require_valid(token)
                alike = [i for i in story if _kind(i) == _kind(guess)]
                try:
                    have = await self.link.story_eval(npc, [_has(i) for i in alike]) if alike else []
                except (GameError, TimeoutError) as err:
                    self._require_valid(token)
                    log.info("deal: what %s means by %s: %s", npc, guess, err or type(err).__name__)
                    have = []
                self._require_valid(token)
                held = [i for i, n in zip(alike, have, strict=False) if isinstance(n, int) and n > 0]
                if len(held) == 1:
                    log.info("deal: %s guessed %s for %s", npc, guess, held[0])
                    swaps[guess] = held[0]
            unknown = [i for i in unknown if i not in swaps]
            if unknown:
                why = f"unknown items: {', '.join(unknown)}."
                if story:
                    kinds_asked = {_kind(i) for i in unknown}
                    story.sort(key=lambda i: (_kind(i) not in kinds_asked, i))
                    listed = "; ".join(
                        f"{self.stash.model_name(i, names.get(i))} ({i})" for i in story[:STORY_ITEMS]
                    )
                    why += f" Items from your quests: {listed}."
                return None, why
            known = ((items | price_items) - swaps.keys()) | set(swaps.values())
            return DealItemLookup(
                names={i: str(names.get(i) or i) for i in known},
                values=state.get("item_values", {}),
                swaps=swaps,
                day=int(state.get("day", 0)),
            ), ""
        except _StaleToken:
            return None, "world changed."

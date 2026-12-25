"""Debt tracking, deferred NPC payments, day rollover, and chronicle loading for deals."""

from __future__ import annotations

import asyncio
import itertools
import logging

from .chronicle import Fact
from .contracts import Give, carried, split
from .deal_models import Debt, NpcLater, Token, _link_closed, _list, _wait_stop_or_disconnect
from .game import GameError
from .npc_cheat import INTENT_LABELS, breach, hearers, keeps
from .talk_text import notice
from .worldpack import active_currency_item

log = logging.getLogger("gothic_ai.deals")


class DealDebtsMixin:
    async def prepare(self, npc: str) -> None:
        token = self._token()
        generation = token[0]
        if not self._valid(token):
            return
        pending = [x for x in self.npc_later.values() if x.npc == npc.upper() and not x.paid]
        if not pending:
            return
        day = await self._read_day()
        if not self._valid(token) or "day" not in day:
            return
        self._set_day(day["day"])
        for later in pending:
            if not self._valid(token):
                return
            if day["day"] < later.day:
                continue
            task = self._paying.get(later.deal)
            if task is None or task.done():
                task = self._paying[later.deal] = asyncio.create_task(
                    self.pay_later(later, day, generation=generation, token=token)
                )
            try:
                await asyncio.shield(task)
            except asyncio.CancelledError:
                current = asyncio.current_task()
                if (current is None or current.cancelling() == 0) and not self._valid(token):
                    return
                raise

    def situation(self, npc: str) -> str | None:
        if not self._active_sync():
            return None
        npc = npc.upper()
        lines = []
        if self.cheat:
            for intent in self.chronicle.facts("npc_intent"):
                if intent.get("npc") == npc and not intent.get("keeps", True):
                    terms = ", ".join(INTENT_LABELS.get(h, h) for h in intent.get("how", ()))
                    lines.append(
                        f"You do not intend to honor these terms of deal {intent['deal']}: {terms}."
                    )
        for later in self.npc_later.values():
            if later.npc != npc or later.paid:
                continue
            if not keeps(self.chronicle, later.deal, "npc_later") and any(
                f.get("deal") == later.deal and f.get("how") == "unpaid"
                for f in self.chronicle.facts("npc_broken")
            ):
                lines.append("[The hero expects the promised goods or money. You decided to withhold them.]")
            else:
                missing = f"; {later.missing}" if later.missing else ""
                lines.append(
                    f"You promised the hero a later payment: {later.text()} ({later.deal}){missing}."
                )
        if (deal := self.open.get(npc)) is not None:
            if deal.state == "unknown":
                lines.append("The outcome of the gate deal is unknown. Do not collect payment again.")
            else:
                lines.append(f"The hero has yet to accept your offer: {deal.terms()}.")
                if deal.appraisal:
                    lines.append(deal.appraisal)
        known, forgiven, silent = self.lies_of(npc)
        open_lies = {k: lie for k, lie in known.items() if k not in forgiven}
        if open_lies:
            lines.append("Known lies: use forgive or silence with a listed ID.")
            for k, lie in open_lies.items():
                hushed = " (you already promised silence)" if k in silent else ""
                lines.append(f"- {k}: the hero {lie.words(npc)}{hushed}")
        crimes, forgiven_crimes, silent_crimes = self.crimes_of(npc)
        open_crimes = {k: ref for k, ref in crimes.items() if k not in forgiven_crimes}
        if open_crimes:
            lines.append("Known deeds for a deal (use only these IDs):")
            for key, ref in open_crimes.items():
                terms = []
                if ref.victim == npc:
                    terms.append("forgive")
                    if ref.kind == "theft" and ref.items:
                        terms.append("repay: put the goods or agreed gold price in hero_gives")
                if ref.degree == "seen" and key not in silent_crimes:
                    terms.append("silence")
                if ref.degree == "seen" and self.cover and self.crimes is not None:
                    terms.append("cover")
                if key in silent_crimes:
                    terms.append("you already promised silence")
                if terms:
                    lines.append(f"- {key}: {ref.title}; {'; '.join(terms)}")
        debts = [d for d in self.debts.values() if d.npc == npc and not d.paid]
        if debts:
            lines.append("The hero's debts to you (use repay with the ID):")
            for d in debts:
                state = " — overdue, the hero broke his word" if d.broken else ""
                lines.append(f"- {d.id}: {d.what()}{state}")
        return "\n".join(lines) or None

    async def pay_later(
        self,
        later: NpcLater,
        day: dict[str, int],
        *,
        generation: int | None = None,
        token: Token | None = None,
    ) -> bool:
        """The NPC's deferred items, once due: an honest transfer or its recorded refusal."""
        if token is None:
            token = self._token()
        orig_branch = token[2]
        orig_load_epoch = self._load_epoch
        if (generation is not None and generation != self._world_generation) or not self._valid(token):
            return False
        if later.paid:
            return True
        if later.unsure:
            return False
        if not keeps(self.chronicle, later.deal, "npc_later"):
            breach(
                self.chronicle,
                later.npc,
                later.deal,
                "unpaid",
                npc_name=later.name,
                items=[g.fact() for g in later.gives],
                witnesses=hearers(self.dialogue, later.npc, self.roster()),
                **day,
            )
            return False
        have, kept = carried(self.link.snapshots.get(later.npc)), self.stash.left(later.npc)
        gives = []
        for give in later.gives:
            count, name = have.get(give.item, (0, give.name))
            got = split(give.item, give.count, name or give.name, count, kept.get(give.item, 0))
            if got is None:
                later.missing = f"you cannot pay because you lack {give.text()}"
                return False
            gives.append(got)
        effects = [effect for give in gives for effect in give.effects("hero")]
        paying_in_flight = getattr(self, "_paying_in_flight", None)
        in_flight = False
        try:
            in_flight = True
            if isinstance(paying_in_flight, set):
                paying_in_flight.add(later.deal)
            await self.link.story_effect(later.npc, effects, check=True)
            in_flight = False
        except asyncio.CancelledError:
            if in_flight and self._can_commit_settled(orig_branch, orig_load_epoch):
                later.unsure = True
                later.missing = (
                    later.missing
                    or "the game did not confirm the handover, it may be made: do not give again"
                )
                if self._loading or later.deal not in self.npc_later:
                    pending = getattr(self, "_pending_uncertain", None)
                    if not isinstance(pending, dict):
                        pending = {}
                        self._pending_uncertain = pending
                    pending[later.deal] = later.missing
            raise
        except TimeoutError:
            in_flight = False
            if (generation is not None and generation != self._world_generation) or not self._valid(token):
                return False
            # No answer is not a refusal: a paused game keeps the command and runs it once it wakes.
            later.unsure = True
            later.missing = "the game did not confirm the handover, it may be made: do not give again"
            log.warning("npc_later %s: the game did not confirm the handover, not sent again", later.deal)
            return False
        except GameError as err:
            in_flight = False
            if (generation is not None and generation != self._world_generation) or not self._valid(token):
                return False
            if "missing: npc" in str(err):
                later.missing = "you can no longer supply what you promised"
            else:
                log.info("npc_later %s: %s", later.deal, err)
            return False
        finally:
            in_flight = False
            if isinstance(paying_in_flight, set):
                paying_in_flight.discard(later.deal)
        stale = (generation is not None and generation != self._world_generation) or not self._valid(token)
        if stale and not self._can_commit_settled(orig_branch, orig_load_epoch):
            return False
        later.paid, later.missing, later.unsure = True, "", False
        if (current := self.npc_later.get(later.deal)) is not None and current is not later:
            current.paid, current.missing, current.unsure = True, "", False
        pending = getattr(self, "_pending_uncertain", None)
        if isinstance(pending, dict):
            pending.pop(later.deal, None)
        self.chronicle.record(
            {
                "fact": "npc_later_paid",
                "deal": later.deal,
                "npc": later.npc,
                "gives": [g.fact() for g in gives],
                **day,
            }
        )
        self.dialogue.note(
            later.npc, f"You paid the hero what you promised in deal {later.deal}: {_list(later.gives)}"
        )
        if stale:
            return True
        await self._notice(notice("payment"))
        return True

    async def run(self) -> None:
        """A debt not paid by the end of its day is a broken word."""
        while not self._closed and not _link_closed(getattr(self, "link", None)):
            if await _wait_stop_or_disconnect(
                getattr(self, "link", None), getattr(self, "_stop_event", None), self._debts_every_s()
            ):
                break
            if self._closed or _link_closed(getattr(self, "link", None)):
                break
            if not self._active_sync():
                continue
            tasks = any(c.state == "open" and c.due is not None for c in self.contracts.contracts.values())
            if not tasks and not any(not d.paid and not d.broken for d in self.debts.values()):
                continue
            token = self._token()
            if not self._valid(token):
                continue
            wait_world = getattr(self.link, "wait_world", None)
            if callable(wait_world):
                if not await self._await_while_valid(wait_world(), token, cancel_target=True):
                    continue
            if not self._valid(token):
                continue
            state_task = asyncio.create_task(self.link.story_state())
            try:
                if not await self._await_while_valid(state_task, token, cancel_target=True):
                    continue
                if not self._valid(token):
                    continue
                day = int(state_task.result().get("day", 0))
            except (GameError, TimeoutError) as err:
                if self._valid(token):
                    log.info("debts: %s", err or type(err).__name__)
                continue
            if not self._valid(token):
                continue
            self._set_day(day)
            if not self._valid(token):
                continue
            self.overdue(day)
            if not self._valid(token):
                continue
            self.contracts.overdue(day)

    def overdue(self, day: int) -> list[Debt]:
        """The debts past their day as of `day`, now broken words."""
        if not self._active_sync():
            return []
        out = []
        for d in self.debts.values():
            if d.paid or d.broken or day <= d.due:
                continue
            d.broken = True
            out.append(d)
            self.chronicle.record(
                {
                    "fact": "broken",
                    "debt": d.id,
                    "npc": d.npc,
                    "name": d.name,
                    "what": d.what(),
                    "due": d.due,
                    "day": day,
                }
            )
            self.journal.add("debt_broken", npc=d.npc, name=d.name, what=d.what())
            log.info("debt %s to %s broken: %s", d.id, d.npc, d.what())
            broke = f"The hero missed the debt deadline: {d.what()}. He broke his word"
            self.dialogue.remember(d.npc, d.name, broke)
        return out

    def _set_day(self, day: int) -> None:
        if not self._active_sync():
            return
        if day != self.day:
            self.day = day
            for listener in self.on_day:
                listener(day)

    def reload(self) -> None:
        """The debts again from the chronicle: after a fact written past the deals (the e2e seeds a debt)."""
        if self._closed:
            return
        self._load()
        for listener in self.on_reload:
            listener()

    def _load(self, *, preserve_uncertain: bool = True) -> None:
        if self._closed:
            return
        branch = self.chronicle.branch
        pending = getattr(self, "_pending_uncertain", None)
        stashed = dict(pending) if isinstance(pending, dict) else {}
        if isinstance(pending, dict):
            pending.clear()
        # Transport reconnects and portals do not roll back the save branch; keep unconfirmed results.
        if preserve_uncertain and branch is not None and branch == self._loaded_branch:
            uncertain = {
                **stashed,
                **{key: value.missing for key, value in self.npc_later.items() if value.unsure},
            }
        else:
            uncertain = {}
        self._loaded_branch = branch
        self._cancel_payments()
        self.debts.clear()
        self.npc_later.clear()
        ids = [d.id for d in self.open.values()]
        ids.extend(
            did
            for did, br in (getattr(self, "_pending_accept_ids", None) or {}).items()
            if br == branch
        )
        for f in self.chronicle.facts():
            self._on_fact(f)
            if f.get("fact") == "deal":
                ids.append(f.get("deal", ""))
        for key, missing in uncertain.items():
            if (value := self.npc_later.get(key)) is not None and not value.paid:
                value.unsure, value.missing = True, missing
        highest = max((int(i[1:]) for i in ids if i.startswith("D") and i[1:].isdigit()), default=0)
        self._ids = itertools.count(highest + 1)

    def _cancel_payments(self) -> None:
        """An in-flight payment belongs only to the world in which the conversation started."""
        self._world_generation += 1
        current = asyncio.current_task()
        paying = getattr(self, "_paying", None)
        if isinstance(paying, dict):
            for task in tuple(paying.values()):
                if task is not current and not task.done() and not task.cancelling():
                    task.cancel()
            paying.clear()
        paying_in_flight = getattr(self, "_paying_in_flight", None)
        if isinstance(paying_in_flight, set):
            paying_in_flight.clear()

    def _on_fact(self, f: Fact) -> None:
        match f.get("fact"):
            case "deal" if f.get("npc_later"):
                raw = f["npc_later"]
                gives = tuple(
                    Give(x["item"], int(x["count"]), x.get("name") or x["item"]) for x in raw["items"]
                )
                later = NpcLater(gives, int(raw["day"]), f["deal"], f["npc"], f.get("name") or f["npc"])
                self.npc_later[later.deal] = later
            case "npc_later_paid" if f.get("deal") in self.npc_later:
                self.npc_later[f["deal"]].paid = True
            case "debt":
                give = Give(
                    f.get("item", active_currency_item()),
                    int(f.get("count", 1)),
                    f.get("name") or f.get("item", ""),
                )
                npc = f.get("npc", "")
                self.debts[f["id"]] = Debt(f["id"], npc, f.get("npc_name") or npc, give, int(f["due"]))
            case "debt_paid" if f.get("id") in self.debts:
                self.debts[f["id"]].paid = True
            case "broken" if f.get("debt") in self.debts:
                self.debts[f["debt"]].broken = True

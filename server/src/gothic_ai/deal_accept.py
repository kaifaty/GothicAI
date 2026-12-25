"""Accepting, declining, failing, and closing negotiated deals."""

from __future__ import annotations

import logging
import uuid

from .deal_models import PROPOSE_DEAL, CrimeRef, Deal, DealState, Debt, Token
from .game import GameError
from .gates import GateResultUnknown
from .npc_cheat import decide, keeps
from .protocol import DealHideCmd
from .talk_text import notice

log = logging.getLogger("gothic_ai.deals")


class DealAcceptMixin:
    def _abort_accepting(self, deal: Deal, token: Token) -> bool:
        if self._valid(token):
            return False
        if deal.state == "accepting":
            deal.state = "open"
        return True

    def _still_valid(self, token: Token | None) -> bool:
        return (token is None or self._valid(token)) and self._active_sync()

    async def _fail_withdraw(
        self,
        deal: Deal,
        token: Token | None,
        notice_key: str,
        note_text: str,
        cue_text: str,
        *,
        tools: tuple[str, ...] = (PROPOSE_DEAL,),
    ) -> None:
        await self._close(deal, "withdrawn", token=token)
        if not self._still_valid(token):
            return
        await self._notice(notice(notice_key))
        if not self._still_valid(token):
            return
        self.dialogue.note(deal.npc, note_text)
        self.dialogue.event_turn(deal.npc, cue_text, tools=tools)

    async def accept(self, deal_id: str, version: int, *, token: Token | None = None) -> None:
        token = self._token() if token is None else token
        orig_branch = token[2]
        orig_load_epoch = self._load_epoch
        if not self._valid(token):
            return
        deal = next((d for d in self.open.values() if d.id == deal_id), None)
        if deal is None or deal.state != "open":
            log.info("deal %s v%d accepted, but it is not open", deal_id, version)
            return
        if version != deal.version:
            # the terms changed as he pressed: he takes only what he saw
            log.info("deal %s: v%d accepted, v%d is shown", deal_id, version, deal.version)
            await self._notice(notice("deal_changed"))
            if not self._valid(token):
                return
            await self._send(deal.show())
            return
        truce_now = self.parley.now() if self.parley is not None else None
        if deal.truce is not None and self.parley is not None and truce_now is None:
            raise ValueError("truce needs the game clock")
        was_bandit = bool(
            self.parley is not None
            and callable(getattr(self.parley, "bandit", None))
            and self.parley.bandit(deal.npc)
        )
        truce_members = (
            list(self.parley.members(deal.npc))
            if self.parley is not None
            and deal.truce is not None
            and callable(getattr(self.parley, "members", None))
            else [deal.npc]
        )
        truce_armed = bool(
            self.parley is not None
            and deal.truce is not None
            and callable(getattr(self.parley, "_armed", None))
            and any(self.parley._armed(m) for m in truce_members)
        )
        meet_lead = (
            self._meeting_lead(deal.npc, deal.meet)
            if deal.meet is not None and self.meetings is not None
            else 20
        )
        pending_ids = getattr(self, "_pending_accept_ids", None)
        if isinstance(pending_ids, dict):
            pending_ids[deal.id] = orig_branch
        try:
            deal.state = "accepting"
            day = await self._read_day()
            if self._abort_accepting(deal, token):
                return
            if "day" in day:
                self._set_day(day["day"])
            effects = deal.effects()
            try:
                if deal.let_pass:
                    why = (
                        await self.gates.bribe_error(deal.npc, deal.gold())
                        if self.gates is not None
                        else "gate passage is disabled."
                    )
                    if self._abort_accepting(deal, token):
                        return
                    if why:
                        await self._failed(deal, why, token=token)
                        return
                    await self.gates.bribe(deal.npc, effects=effects)
                elif effects:
                    await self.link.story_effect(deal.npc, effects, check=True)
            except GateResultUnknown as err:
                deal.state = "unknown"
                if not self._valid(token):
                    if self.open.get(deal.npc) is deal:
                        del self.open[deal.npc]
                    return
                await self._send(DealHideCmd(deal=deal.id))
                if not self._valid(token):
                    return
                await self._notice(notice("gate_unknown"))
                if not self._valid(token):
                    return
                self.dialogue.note(
                    deal.npc,
                    f"The outcome of the accepted gate deal is unknown: {err}. Do not charge again.",
                )
                return
            except (GameError, TimeoutError) as err:
                if self._abort_accepting(deal, token):
                    return
                await self._failed(deal, str(err), token=token)
                return
            if not self._valid(token) and not self._can_commit_settled(orig_branch, orig_load_epoch):
                if deal.state == "accepting":
                    deal.state = "open"
                return
            debts = [Debt(uuid.uuid4().hex[:6], deal.npc, deal.name, x.give, x.due) for x in deal.later]
            how = []
            for obligation, present in (
                ("silence", deal.silence),
                ("cover", deal.cover),
                ("contract", deal.task),
                ("npc_later", deal.npc_later),
                ("meet", deal.meet),
            ):
                if present:
                    how.append(obligation)
            decide(
                self.chronicle,
                deal.npc,
                deal.id,
                how,
                cards=self.cards,
                crimes=self.crimes,
                enabled=self.cheat,
            )
            self.chronicle.record(
                {
                    "fact": "deal",
                    "npc": deal.npc,
                    "name": deal.name,
                    "deal": deal.id,
                    "version": deal.version,
                    "npc_gives": [g.fact() for g in deal.npc_gives],
                    "hero_gives": [g.fact() for g in deal.hero_gives],
                    "gold": deal.gold(),
                    **({"let_pass": True} if deal.let_pass else {}),
                    "forgive": [lie.key for lie in deal.forgive],
                    "silence": [lie.key for lie in deal.silence],
                    "later": [{**d.give.fact(), "due": d.due, "debt": d.id} for d in debts],
                    "repay": [d.id for d in deal.repay] + [ref.key for ref in deal.crime_repay],
                    **({"xp": deal.xp} if deal.xp else {}),
                    **({"teach": [t.fact() for t in deal.teach]} if deal.teach else {}),
                    **({"lead": deal.lead.place.id} if deal.lead else {}),
                    **({"meet": deal.meet.text()} if deal.meet else {}),
                    **({"cover": deal.cover.fact()} if deal.cover else {}),
                    **({"npc_later": deal.npc_later.fact()} if deal.npc_later else {}),
                    **({"truce": {"hours": deal.truce}} if deal.truce is not None else {}),
                    **({"secret": deal.secret} if deal.secret else {}),
                    **day,
                }
            )
            deal.state = "done"
            if self.open.get(deal.npc) is deal:
                del self.open[deal.npc]
            repaid = {ref.key for ref in deal.crime_repay}
            forgiven = {
                ref.key: ref for ref in (*deal.forgive, *deal.crime_repay) if isinstance(ref, CrimeRef)
            }
            for ref in forgiven.values():
                self.chronicle.record(
                    {
                        "fact": "forgiven",
                        "npc": deal.npc,
                        "crime": ref.crime,
                        "deal": deal.id,
                        "paid": ref.key in repaid,
                        **({"hero_gives": [g.fact() for g in deal.hero_gives]} if ref.key in repaid else {}),
                        **day,
                    }
                )
            for ref in deal.silence:
                if isinstance(ref, CrimeRef) and keeps(self.chronicle, deal.id, "silence"):
                    self.chronicle.record(
                        {"fact": "silenced", "npc": deal.npc, "crime": ref.crime, "deal": deal.id, **day}
                    )
            if deal.cover and keeps(self.chronicle, deal.id, "cover"):
                self.chronicle.record(
                    {"fact": "covered", "npc": deal.npc, "deal": deal.id, **deal.cover.fact()}
                )
                if deal.cover.crime is not None:
                    self.chronicle.record(
                        {
                            "fact": "silenced",
                            "npc": deal.npc,
                            "crime": deal.cover.crime.crime,
                            "deal": deal.id,
                            "cover": deal.id,
                            **day,
                        }
                    )
            if deal.task:
                self.contracts.add(deal.id, deal.npc, deal.name, deal.task, deal.reward, day.get("day"))
            if deal.npc_later:
                later = deal.npc_later
                later.deal, later.npc, later.name = deal.id, deal.npc, deal.name
                self.npc_later[deal.id] = later
            for d in debts:
                self.debts[d.id] = d
                self.chronicle.record(
                    {
                        "fact": "debt",
                        "id": d.id,
                        "npc": d.npc,
                        "npc_name": d.name,
                        **d.give.fact(),
                        "due": d.due,
                        **day,
                    }
                )
            for d in deal.repay:
                d.paid = True
                if (current_debt := self.debts.get(d.id)) is not None:
                    current_debt.paid = True
                self.chronicle.record({"fact": "debt_paid", "id": d.id, "npc": d.npc, **day})
            self.journal.add("deal", npc=deal.npc, name=deal.name, deal=deal.id, version=deal.version)
            log.info("deal %s v%d with %s done: %s", deal.id, deal.version, deal.npc, deal.terms())
            self.dialogue.note(
                deal.npc, (f"The hero accepted your deal and the exchange is complete: {deal.terms()}")
            )
            if self.parley is not None:
                truce_before = len(self.chronicle.facts("truce"))
                if self._valid(token):
                    await self.parley.accept_deal(deal.npc, deal.truce, now=truce_now)
                if not self._valid(token) and self._can_commit_settled(orig_branch, orig_load_epoch):
                    if was_bandit:
                        latest_threat = next(
                            (
                                f
                                for f in reversed(self.chronicle.facts("parley_ultimatum"))
                                if f.get("npc") == deal.npc
                            ),
                            None,
                        )
                        if latest_threat and latest_threat.get("status") != "cleared":
                            self.chronicle.record({**latest_threat, "status": "cleared", "why": "deal"})
                        if (
                            deal.truce is not None
                            and truce_now is not None
                            and len(self.chronicle.facts("truce")) == truce_before
                        ):
                            self.chronicle.record(
                                {
                                    "fact": "truce",
                                    "id": f"truce-{uuid.uuid4().hex[:8]}",
                                    "npc": deal.npc,
                                    "members": truce_members,
                                    "until": truce_now + deal.truce * 60,
                                    "hours": deal.truce,
                                    "armed": truce_armed,
                                }
                            )
            if deal.meet is not None and self.meetings is not None:
                if self._valid(token):
                    self.meetings.add(deal.npc, deal.name, deal.meet, deal.id)
                elif (
                    self._can_commit_settled(orig_branch, orig_load_epoch)
                    and isinstance(getattr(self.meetings, "meetings", None), dict)
                    and callable(getattr(self.meetings, "_of", None))
                ):
                    from .meetings import Meeting

                    meet_fact = Meeting(
                        f"meet-{uuid.uuid4().hex[:6]}",
                        deal.npc,
                        deal.name,
                        deal.meet,
                        deal.id,
                        meet_lead,
                    ).fact()
                    self.chronicle.record(meet_fact)
                    if (m := self.meetings._of(meet_fact)) is not None:
                        self.meetings.meetings[m.id] = m
            if not self._valid(token):
                return
            await self._send(DealHideCmd(deal=deal.id))
            if not self._valid(token):
                return
            await self._notice(notice("deal_done"))
            if not self._valid(token):
                return
            if deal.lead is not None and self.guide is not None:
                self.guide.start(deal.npc, deal.name, deal.lead, deal.id)
                return
            self.dialogue.event_turn(
                deal.npc,
                "[The hero accepted and the deal is complete. Respond briefly. If this fulfills your intent, "
                "update it with set_intent.]",
                tools=("set_intent",),
            )
        finally:
            if isinstance(pending_ids, dict):
                pending_ids.pop(deal.id, None)

    async def decline(self, deal_id: str, version: int, *, token: Token | None = None) -> None:
        """The hero declined (N): the offer goes, the npc hears of it and may offer otherwise."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        deal = next((d for d in self.open.values() if d.id == deal_id), None)
        if deal is None or deal.state != "open":
            log.info("deal %s v%d declined, but it is not open", deal_id, version)
            return
        await self._close(deal, "declined", token=token)
        if not self._valid(token):
            return
        self.dialogue.note(deal.npc, f"The hero declined your offer: {deal.terms()}")
        self.dialogue.event_turn(
            deal.npc,
            "[The hero declined the deal. Respond briefly. You may offer different terms.]",
            tools=(PROPOSE_DEAL,),
        )

    async def _failed(self, deal: Deal, error: str, *, token: Token | None = None) -> None:
        """Something is missing after all: the hero's things (his window marks them), or the npc's (it no
        longer has what it offered: the offer goes)."""
        if not self._still_valid(token):
            if deal.state == "accepting":
                deal.state = "open"
            return
        log.info("deal %s v%d with %s failed: %s", deal.id, deal.version, deal.npc, error)
        if deal.let_pass and "missing:" not in error:
            await self._fail_withdraw(
                deal,
                token,
                "gate_closed",
                f"The gate deal failed: {error}",
                f"[The gate deal failed: {error}. Explain this to the hero.]",
            )
            return
        if "missing: hero LP" in error:
            # he can't find learning points in his pocket: the offer goes, the npc may offer otherwise
            need = error.removeprefix("missing: hero LP ").replace("(has", "(available")
            await self._fail_withdraw(
                deal,
                token,
                "need_lp",
                f"The deal failed because the hero lacks learning points. Required: {need}",
                f"[The deal failed because the hero lacks learning points. Required: {need}. Tell the "
                "hero. You may offer different terms.]",
            )
            return
        if "missing: npc" in error:
            await self._fail_withdraw(
                deal,
                token,
                "deal_failed",
                "The deal failed because you no longer have the promised goods",
                "[The deal failed because you no longer have the offered goods. Explain this to the hero.]",
                tools=(),
            )
            return
        deal.state = "open"
        await self._notice(notice("need_goods"))
        if not self._still_valid(token):
            return
        await self._send(deal.show())  # the same version: the window lets Y be pressed again

    async def _close(
        self, deal: Deal, state: DealState, how: str = "", *, token: Token | None = None
    ) -> None:
        if not self._still_valid(token):
            return
        deal.state = state
        if self.open.get(deal.npc) is deal:
            del self.open[deal.npc]
        await self._send(DealHideCmd(deal=deal.id))
        if not self._still_valid(token):
            return
        log.info("deal %s with %s: %s", deal.id, deal.npc, state)
        self.journal.add(f"deal_{state}", npc=deal.npc, name=deal.name, deal=deal.id, version=deal.version)
        if state == "expired":
            self.dialogue.note(deal.npc, f"{how}. Your offer was withdrawn: {deal.terms()}")

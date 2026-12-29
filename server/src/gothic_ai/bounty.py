"""The bandits' bounty: tiered knowledge, disclosure leverage and vanilla consequences."""

from __future__ import annotations

from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .contracts import GOLD, Give
from .game import GameError, GameLink
from .llm import Tool, ToolCall
from .protocol import (
    Detached,
    GameMessage,
    HeroDeed,
    Loading,
    NpcEvent,
    NpcRoster,
    Perception,
    Session,
    Snapshot,
)
from .turn import ToolOutcome
from .worldpack import default_bounty

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager
    from .perception import PerceptionDesk

_DEFAULT_BOUNTY = default_bounty()
_DEFAULT_NPCS = list((_DEFAULT_BOUNTY.get("npcs") or {}).keys())
LURE: str = str(_DEFAULT_BOUNTY.get("lure_npc", ""))
BRAGO: str = str(_DEFAULT_NPCS[1]) if len(_DEFAULT_NPCS) > 1 else ""
SECRETS = ("client_name", "client_place")
TELL_SECRET = Tool(
    "tell_secret",
    "Раскрыть герою свою тайну об охоте: client_name — имя заказчика, client_place — его логово. "
    "Только если знаешь это и есть настоящий рычаг: принятая сделка secret с платой не ниже минимума, "
    "проигранная герою и прекращённая тобой драка (calm) или дружба BDT13_FRIEND у зазывалы. "
    "Без разрешения инструмента тайну словами не выдавай. Общие угрозы о награде и листовках — свободно.",
    {
        "type": "object",
        "properties": {"secret": {"type": "string", "enum": list(SECRETS)}},
        "required": ["secret"],
        "additionalProperties": False,
    },
)

_DEFAULT_CHRONICLE_FACTS = Chronicle.facts
_DEFAULT_CHRONICLE_ENTRIES_SINCE = Chronicle.entries_since
_UNSET: Any = object()


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is _DEFAULT_CHRONICLE_FACTS
        and getattr(type(chronicle), "entries_since", None) is _DEFAULT_CHRONICLE_ENTRIES_SINCE
    )


@dataclass
class _BountyIndex:
    branch: str | None = None
    seq: int = 0
    latest_fight_by_npc: dict[str, Fact] = field(default_factory=dict)
    revealed_by_npc_secret: dict[tuple[str, str], Fact] = field(default_factory=dict)
    has_any_secret: bool = False
    paid_secrets: set[tuple[str, str]] = field(default_factory=set)
    betrayed_npcs: set[str] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.latest_fight_by_npc.clear()
        self.revealed_by_npc_secret.clear()
        self.has_any_secret = False
        self.paid_secrets.clear()
        self.betrayed_npcs.clear()

    def ingest(self, fact: Fact) -> None:
        kind = fact.get("fact")
        if not isinstance(kind, str):
            return
        if kind == "bounty_fight":
            npc = fact.get("npc")
            if isinstance(npc, str):
                self.latest_fight_by_npc[npc] = fact
        elif kind == "bounty_secret":
            self.has_any_secret = True
            npc = fact.get("npc")
            secret = fact.get("secret")
            if isinstance(npc, str) and isinstance(secret, str):
                self.revealed_by_npc_secret.setdefault((npc, secret), fact)
        elif kind == "deal":
            npc = fact.get("npc")
            secret = fact.get("secret")
            if isinstance(npc, str) and isinstance(secret, str):
                self.paid_secrets.add((npc, secret))
        elif kind == "bounty_betrayal":
            npc = fact.get("npc")
            if isinstance(npc, str):
                self.betrayed_npcs.add(npc)


_BOUNTY_INDEX: WeakKeyDictionary[Chronicle, _BountyIndex] = WeakKeyDictionary()


def _bounty_index(chronicle: Any) -> _BountyIndex | None:
    if not _can_index(chronicle):
        return None
    idx = _BOUNTY_INDEX.get(chronicle)
    if idx is None:
        idx = _BountyIndex()
        _BOUNTY_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    if entries:
        try:
            for _, fact in entries:
                idx.ingest(fact)
        except BaseException:
            idx.reset(None)
            raise
    idx.seq = head
    return idx


class Bounty:
    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        chronicle: Chronicle,
        *,
        perception: PerceptionDesk | None = None,
        data: Mapping[str, Any] | None = None,
    ) -> None:
        self.link, self.dialogue, self.chronicle = link, dialogue, chronicle
        self.perception = perception
        if data is None:
            from .worldpack import WorldPack

            cfg: Mapping[str, Any] = WorldPack.default().bounty
        else:
            cfg = data
        self.data: dict[str, Any] = dict(cfg)
        def _str_opt(key: str, default: str) -> str:
            val = self.data.get(key)
            return default if val is None else str(val)

        self.lure_npc: str = _str_opt("lure_npc", LURE).upper()
        self.world: str = _str_opt("world", str(_DEFAULT_BOUNTY.get("world", ""))).upper()
        self.friend_var: str = _str_opt("friend_var", str(_DEFAULT_BOUNTY.get("friend_var", "")))
        self.betray_var: str = _str_opt("betray_var", str(_DEFAULT_BOUNTY.get("betray_var", "")))
        self.quest_var: str = _str_opt("quest_var", str(_DEFAULT_BOUNTY.get("quest_var", "")))
        client = self.data.get("client") or {}
        self.hideout_place: str = str(self.data.get("hideout_place") or client.get("place") or "")
        self.bandit_guilds: frozenset[int] = frozenset(
            int(g) for g in self.data.get("bandit_guilds", (9,))
        )
        self.witness_radius_cm: int = int(self.data.get("witness_radius_cm", 1500))
        self._friend = False
        dialogue.on_calm.append(self._calmed)
        link.listeners.append(self._on_message)

    def tier(self, npc: str) -> dict | None:
        npc = npc.upper()
        if not self.data:
            return None
        client = self.data.get("client") or {}
        # The client keeps his vanilla knowledge, including who hired him.
        if (self.link.world or "").upper() != self.world or npc == str(client.get("npc", "")).upper():
            return None
        npcs = self.data.get("npcs") or {}
        if npc in npcs:
            return npcs[npc]
        return self.data.get("default") if self.dialogue.guild_of(npc) in self.bandit_guilds else None

    def validate_sale(
        self, npc: str, secret: str, hero_gives: Iterable[Give], npc_gives: Iterable[Give]
    ) -> str | None:
        tier = self.tier(npc)
        if not tier or secret not in tier["secrets"]:
            return "you do not know that secret about the hunt"
        gold = sum(g.count for g in hero_gives if g.item == GOLD)
        gold -= sum(g.count for g in npc_gives if g.item == GOLD)
        if gold < tier["minimum_gold"]:
            return f"you require at least {tier['minimum_gold']} gold now for that secret"
        return None

    def revealed(self, npc: str, secret: str) -> Fact | None:
        npc_upper = npc.upper()
        if isinstance(secret, str) and (idx := _bounty_index(self.chronicle)) is not None:
            return idx.revealed_by_npc_secret.get((npc_upper, secret))
        return next((f for f in self.chronicle.facts("bounty_secret")
                     if f.get("npc") == npc_upper and f.get("secret") == secret), None)

    def _fight(self, npc: str) -> Fact | None:
        npc_upper = npc.upper()
        if (idx := _bounty_index(self.chronicle)) is not None:
            return idx.latest_fight_by_npc.get(npc_upper)
        return next((f for f in reversed(self.chronicle.facts("bounty_fight"))
                     if f.get("npc") == npc_upper), None)

    def _state(self, npc: str, state: str, *, previous: Fact | None = _UNSET) -> None:
        prev = self._fight(npc) if previous is _UNSET else previous
        if prev is None or prev["state"] != state:
            self.chronicle.record({"fact": "bounty_fight", "npc": npc.upper(), "state": state})

    def _hurt(self, npc: str, *, down: bool = False, fight: Fact | None = _UNSET) -> None:
        cur = self._fight(npc) if fight is _UNSET else fight
        snap = self.link.snapshots.get(npc.upper())
        if cur and cur["state"] == "hit" and (
            down or (snap and snap.npc.hp < snap.npc.hp_max / 2)
        ):
            self._state(npc, "lost", previous=cur)

    def _hit(self, npc: str) -> None:
        if self.tier(npc):
            fight = self._fight(npc)
            if not fight or fight["state"] != "lost":
                self._state(npc, "hit", previous=fight)
            self._hurt(npc)

    def _calmed(self, npc: str) -> None:
        self._hurt(npc)
        if (fight := self._fight(npc)) and fight["state"] == "lost":
            self._state(npc, "calm", previous=fight)

    def _on_message(self, msg: GameMessage) -> None:
        match msg:
            case Loading() | Session():
                self._friend = False
            case Perception(perc="ASSESSDAMAGE", other="PLAYER"):
                self._hit(msg.npc)
            case HeroDeed(kind="attack"):
                self._hit(msg.victim)
            case NpcEvent(kind="attack", other="PLAYER"):
                if msg.detail in (None, "you") or msg.victim == msg.npc:
                    self._hit(msg.npc)
            case Perception(perc="ASSESSDAMAGE") | NpcEvent(kind="attack" | "npc_attack"):
                if (fight := self._fight(msg.npc)) and fight["state"] in {"hit", "lost"}:
                    self._state(msg.npc, "ended", previous=fight)
            case Snapshot():
                fight = self._fight(msg.npc.id)
                if fight and fight["state"] == "lost" and msg.npc.hp == msg.npc.hp_max:
                    self._state(msg.npc.id, "ended", previous=fight)
                else:
                    self._hurt(msg.npc.id, fight=fight)
            case Detached(reason="down"):
                self._hurt(msg.npc, down=True)
            case NpcRoster():
                for npc in msg.npcs:
                    if npc.activity == "down":
                        self._hurt(npc.id, down=True)

    async def prepare(self, npc: str) -> None:
        if npc.upper() == self.lure_npc and self.tier(npc):
            self._friend = await self._bond()

    async def _bond(self) -> bool:
        if not self.friend_var:
            return False
        state = await self.link.story_state(vars=[self.friend_var])
        return state.get("vars", {}).get(self.friend_var) == 1

    def situation(self, npc: str) -> str | None:
        tier = self.tier(npc)
        if tier is None:
            return None
        lines = ["Охота на героя:", self.data["public"]]
        if not tier["secrets"]:
            lines.append("Кто платит, где его искать и сколько он даёт — ты не знаешь.")
            return "\n".join(lines)
        client = self.data["client"]
        lines.extend([
            f"Твоё знание (тайна client_name): заказчика зовут {client['name']}.",
            f"Твоё знание (тайна client_place): {client['place_text']} ({client['place']}).",
        ])
        if tier.get("seen_client"):
            reward = self.data["reward"]
            client_obj = client.get("name_accusative") or (
                "Декстера" if client.get("name") == "Декстер" else str(client.get("name", ""))
            )
            lead_hint = f" и предложить lead к {self.hideout_place}" if self.hideout_place else ""
            lines.append(
                f"Ты сам видел {client_obj}. Он платит {reward['alive']} золотых за героя живым, "
                f"{reward['dead']} за мёртвого; пленника надо привести к нему. "
                f"Это знаешь ты; можешь требовать от героя пойти с тобой{lead_hint}."
            )
        else:
            raw_seen = self.data.get("seen_by_label")
            seen_by = str(raw_seen) if raw_seen is not None else "Браго"
            lines.append(
                f"Сам ты заказчика не видел; из вашей шайки его видел только {seen_by}. Сумму не знаешь."
            )
        lines.append(
            f"Имя и место не выдавай без tell_secret: продаёшь тайну условием secret в сделке "
            f"не дешевле {tier['minimum_gold']} золотых; либо допрос после поражения герою и calm."
        )
        npc_upper = npc.upper()
        if npc_upper == self.lure_npc and self._friend:
            lines.append(f"{self.friend_var}: герой тебе друг; можешь раскрыть тайну через tell_secret.")
        idx = _bounty_index(self.chronicle)
        fight = idx.latest_fight_by_npc.get(npc_upper) if idx is not None else self._fight(npc)
        if fight and fight["state"] == "calm":
            lines.append("Ты проиграл герою и прекратил драку: он может допросить тебя через tell_secret.")
        for secret in tier["secrets"]:
            is_revealed = (
                (npc_upper, secret) in idx.revealed_by_npc_secret
                if idx is not None and isinstance(secret, str)
                else self.revealed(npc, secret) is not None
            )
            if is_revealed:
                lines.append(f"{secret}: ты уже раскрыл герою эту тайну, можешь говорить о ней.")
            else:
                is_paid = (
                    (npc_upper, secret) in idx.paid_secrets
                    if idx is not None and isinstance(secret, str)
                    else any(
                        f.get("npc") == npc_upper and f.get("secret") == secret
                        for f in self.chronicle.facts("deal")
                    )
                )
                if is_paid:
                    lines.append(f"{secret}: герой оплатил тайну; теперь раскрой её через tell_secret.")
        return "\n".join(lines)

    all_tools = (TELL_SECRET,)

    def tools(self, npc: str) -> list[Tool]:
        tier = self.tier(npc)
        return [TELL_SECRET] if tier and tier["secrets"] else []

    def _witnesses(self, npc: str) -> dict[str, str]:
        snap = self.link.snapshots.get(npc)
        witnesses = {
            o.id: o.name
            for o in snap.nearby_npcs
            if o.guild in self.bandit_guilds and not o.dead and o.distance <= self.witness_radius_cm
        } if snap else {}
        if self.perception and (view := self.perception.view(npc)):
            witnesses.update({
                o.id: o.name
                for o in view.sees
                if o.guild in self.bandit_guilds and o.body != "dead" and o.distance <= self.witness_radius_cm
            })
        witnesses.pop(npc, None)
        return witnesses

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name != "tell_secret":
            return None
        npc, secret = conv.npc.upper(), call.arguments.get("secret")
        tier = self.tier(npc)
        if not tier or secret not in tier["secrets"]:
            return ToolOutcome("Rejected: you do not know that secret about the hunt.", "rejected")
        client = self.data["client"]
        text = client["name"] if secret == "client_name" else client["place_text"]
        idx = _bounty_index(self.chronicle)
        is_revealed = (
            (npc, secret) in idx.revealed_by_npc_secret
            if idx is not None and isinstance(secret, str)
            else self.revealed(npc, secret) is not None
        )
        if is_revealed:
            return ToolOutcome(f"Уже раскрыто: {text}.", "accepted")
        paid = (
            (npc, secret) in idx.paid_secrets
            if idx is not None and isinstance(secret, str)
            else any(f.get("npc") == npc and f.get("secret") == secret for f in self.chronicle.facts("deal"))
        )
        fight = idx.latest_fight_by_npc.get(npc) if idx is not None else self._fight(npc)
        leverage = "paid" if paid else ("beaten" if fight and fight["state"] == "calm" else "")
        try:
            if not leverage and npc == self.lure_npc and await self._bond():
                leverage = "bond"
            if not leverage:
                return ToolOutcome(
                    "Отклонено: нет рычага — нужна оплаченная сделка secret, поражение герою и calm "
                    f"или дружба {self.friend_var} у зазывалы.",
                    "rejected",
                )
            idx = _bounty_index(self.chronicle)
            has_secret = (
                idx.has_any_secret
                if idx is not None
                else bool(self.chronicle.facts("bounty_secret"))
            )
            if not has_secret and self.betray_var:
                # Read the native guard too: an earlier request may have applied but timed out.
                vars_to_read = [self.betray_var] + ([self.quest_var] if self.quest_var else [])
                state = await self.link.story_state(vars=vars_to_read)
                variables = state.get("vars", {})
                if variables.get(self.betray_var, 0) != 1:
                    effects: list[dict[str, Any]] = [
                        {"do": "set", "var": self.betray_var, "value": 1}
                    ]
                    if self.quest_var and variables.get(self.quest_var, 0) <= 1:
                        effects.append({"do": "set", "var": self.quest_var, "value": 1})
                        if self.data.get("journal"):
                            effects.append({"do": "journal", **self.data["journal"]})
                    await self.link.story_effect(npc, effects)
        except (GameError, TimeoutError) as err:
            return ToolOutcome(
                f"Отклонено: игра не подтвердила раскрытие ({str(err) or type(err).__name__}).", "rejected",
            )
        self.chronicle.record({"fact": "bounty_secret", "npc": npc, "name": conv.persona.name,
                               "secret": secret, "leverage": leverage})
        idx = _bounty_index(self.chronicle)
        already_betrayed = (
            npc in idx.betrayed_npcs
            if idx is not None
            else any(f.get("npc") == npc for f in self.chronicle.facts("bounty_betrayal"))
        )
        if not already_betrayed:
            witnesses = self._witnesses(npc)
            self.chronicle.record({
                "fact": "bounty_betrayal", "id": f"bounty:{npc}", "npc": npc,
                "name": conv.persona.name, "witnesses": list(witnesses), "witness_names": witnesses,
                "day": snap.world.day if snap else 0,
            })
        return ToolOutcome(f"Раскрыто ({leverage}): {text}.", "accepted")

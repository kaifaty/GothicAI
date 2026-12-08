"""What an npc perceives (docs/npc-tools.md «Восприятие NPC», wave 1 step 4).

The bridge reports what the npc can see right now, with the engine's own sight (npc_view, protocol v11):
where it is, what it does, the hero, whom it sees and what they look like. Here that becomes meaning, the
same for both models:
- names only for those the npc knows: people it meets by its routine or has dealings with (social.py),
  the hero once they have talked or he has heard its dialogs. A stranger is told by his look, by his armor:
  in militia armor the hero is a militiaman to whoever does not know him;
- in English for the conversational model, in place of the omniscient lines of the situation
  (npc_tools.render_situation), and a `look` tool for the details of whom it sees;
- a few English lines for the behavioral model (NpcContext.view), the most telling first.

The npc's nearest to the hero are pushed once a second (npc_views); before a turn of the conversational
model its view is asked afresh.

What it sees is told with the ids its intent may point to, where each is from the hero as he faces («слева
от героя»: as on his screen) and who is its enemy or the hero's (protocol v18), and whom the hero looks at:
so "вон тот бандит", "там" and "бей его" have something to point to. Those close by out of its field of
view it notices all the same. Its intent may point only to whom it sees, saw a moment ago (`RECENT_S`) or
the hero looks at: not to everyone within 15 m, wall or no wall, as the snapshot had it.

The dead it sees by who they were: «carcass: Волк» (a beast is a beast, dead or alive), «body: Малет» if it
knew him, else by the look of what he wears; with ids, so «вон тот мёртвый волк» has something to point to.

Ground items (protocol v22) include their names, item IDs, distances and directions. The NPC can pick
up an item the hero drops for it with take_item (npc_tools.py).

Physical traces (v37) are shown on a separate line: stuck arrows, displaced or tilted furniture, where
they are and how old they look. A trace never tells it who caused it.
"""

from __future__ import annotations

import logging
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import TYPE_CHECKING

from .brain.situation import GUILD_ROLES
from .game import GameError, GameLink
from .llm import Tool, ToolCall
from .protocol import (
    TRACE_PROTOCOL,
    GameMessage,
    GroundItem,
    HeroLook,
    Loading,
    Look,
    NpcView,
    NpcViews,
    Session,
    Snapshot,
    Trace,
    trace_supported,
)
from .turn import ToolOutcome

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager
    from .places import Place, PlaceBook
    from .social import Social

log = logging.getLogger(__name__)

FRESH_S = 3.0  # a pushed view older than this is not used
RECENT_S = 60.0  # someone seen this long ago may still be its intent's target (out of sight for a moment)
HEARD_CM = 1500  # the hero unseen but this close: it hears him
AT_FEET_CM = 150  # a thing this close to the hero lies at his feet
PEOPLE_MAX, EN_OTHERS_MAX = 8, 3
BEASTS = 16  # GIL_SEPERATOR_HUM: the guilds from it up are animals and monsters, dead or alive
# guilds whose members know each other wherever they meet: an order, a garrison, a band of mercenaries
ORDERS = {1, 2, 4, 5, 6, 7, 14}

LOOK = "look"
LOOK_TOOL = Tool(
    LOOK,
    "Look closely at someone you can see: clothing, held items, weapons, wounds, activity and conversation.",
    {
        "type": "object",
        "properties": {
            "who": {
                "type": "string",
                "description": "A visible person's name or description, or 'hero' for the player.",
            }
        },
        "required": ["who"],
        "additionalProperties": False,
    },
)

# what someone looks like by his armor (the scripts' own table, C_PlayerHasFakeGuild): Russian, English
ARMOR_LOOKS = {
    "ITAR_MIL": ("ополченец", "a militiaman"),
    "ITAR_PAL": ("паладин", "a paladin"),
    "ITAR_SLD": ("наёмник", "a mercenary"),
    "ITAR_DJG": ("охотник на драконов", "a dragon hunter"),
    "ITAR_BAU": ("крестьянин", "a farmer"),
    "ITAR_VLK": ("горожанин", "a townsman"),
    "ITAR_KDF": ("маг Огня", "a Fire Mage"),
    "ITAR_KDW": ("маг Воды", "a Water Mage"),
    "ITAR_NOV": ("послушник", "a novice"),
    "ITAR_BDT": ("бандит", "a bandit"),
    "ITAR_THORUS": ("бандит", "a bandit"),
    "ITAR_PIR": ("пират", "a pirate"),
    "ITAR_PRISONER": ("каторжник", "a convict"),
    "ITAR_DEMENTOR": ("человек в чёрном балахоне", "a man in a black robe"),
}

# what someone does, by script state: of others (3rd person), of the npc itself (2nd person)
DOING = {
    "ZS_STAND_ARMSCROSSED": ("стоит, скрестив руки", "стоишь, скрестив руки", "stand with arms crossed"),
    "ZS_STAND_GUARDING": ("стоит на страже", "стоишь на страже", "stand guard"),
    "ZS_GUARD_PASSAGE": ("охраняет проход", "охраняешь проход", "guard the passage"),
    "ZS_STAND_EATING": ("ест", "ешь", "eat"),
    "ZS_STAND_DRINKING": ("пьёт", "пьёшь", "drink"),
    "ZS_STAND_SWEEPING": ("подметает", "подметаешь", "sweep"),
    "ZS_STAND_WP": ("стоит", "стоишь", "stand"),
    "ZS_SIT_BENCH": ("сидит на скамье", "сидишь на скамье", "sit on a bench"),
    "ZS_SIT_CHAIR": ("сидит на стуле", "сидишь на стуле", "sit on a chair"),
    "ZS_SIT_THRONE": ("сидит на троне", "сидишь на троне", "sit on a throne"),
    "ZS_SIT_CAMPFIRE": ("сидит у костра", "сидишь у костра", "sit at the campfire"),
    "ZS_SIT_GROUND": ("сидит на земле", "сидишь на земле", "sit on the ground"),
    "ZS_SLEEP": ("спит", "спишь", "sleep"),
    "ZS_SLEEP_GROUND": ("спит на земле", "спишь на земле", "sleep on the ground"),
    "ZS_GOTOBED": ("спит", "спишь", "sleep"),
    "ZS_SMALLTALK": ("болтает", "болтаешь", "chat"),
    "ZS_READ_BOOKSTAND": ("читает у книжной стойки", "читаешь у книжной стойки", "read at a bookstand"),
    "ZS_POTION_ALCHEMY": ("варит зелья", "варишь зелья", "brew potions"),
    "ZS_PRACTICE_MAGIC": ("упражняется в магии", "упражняешься в магии", "practice magic"),
    "ZS_PRACTICE_SWORD": ("упражняется с мечом", "упражняешься с мечом", "practice swordplay"),
    "ZS_SMITH_FIRE": ("работает у горна", "работаешь у горна", "work at the forge"),
    "ZS_SMITH_ANVIL": ("куёт на наковальне", "куёшь на наковальне", "hammer at the anvil"),
    "ZS_SMITH_COOL": ("закаляет клинок", "закаляешь клинок", "quench a blade"),
    "ZS_SMITH_SHARP": ("точит клинок", "точишь клинок", "sharpen a blade"),
    "ZS_COOK_CAULDRON": ("готовит у котла", "готовишь у котла", "cook at the cauldron"),
    "ZS_COOK_STOVE": ("готовит у плиты", "готовишь у плиты", "cook at the stove"),
    "ZS_COOK_PAN": ("жарит на сковороде", "жаришь на сковороде", "cook in a pan"),
    "ZS_ROAST_SCAVENGER": ("жарит мясо", "жаришь мясо", "roast meat"),
    "ZS_PICK_FIELD": ("работает в поле", "работаешь в поле", "work in the field"),
    "ZS_PICK_FP": ("работает в поле", "работаешь в поле", "work in the field"),
    "ZS_RAKE_FP": ("работает граблями", "работаешь граблями", "rake"),
    "ZS_PICK_ORE": ("добывает руду", "добываешь руду", "mine ore"),
    "ZS_RAKE_FIP": ("работает граблями", "работаешь граблями", "rake"),
    "ZS_PRAY_INNOS": ("молится Инносу", "молишься Инносу", "pray to Innos"),
    "ZS_PRAY_INNOS_FP": ("молится Инносу", "молишься Инносу", "pray to Innos"),
    "ZS_PRAY_SLEEPER": ("молится Спящему", "молишься Спящему", "pray to the Sleeper"),
    "ZS_PLAY_LUTE": ("играет на лютне", "играешь на лютне", "play the lute"),
    "ZS_STOMP_HERB": ("толчёт травы", "толчёшь травы", "grind herbs"),
    "ZS_SAW": ("пилит", "пилишь", "saw wood"),
    "ZS_REPAIR_HUT": ("чинит хижину", "чинишь хижину", "repair a hut"),
    "ZS_WASH_FP": ("умывается", "умываешься", "wash"),
    "ZS_TALK": ("разговаривает", "разговариваешь", "talk"),
    "ZS_ATTACK": ("дерётся", "дерёшься", "fight"),
    "ZS_FLEE": ("убегает", "убегаешь", "flee"),
    "ZS_FOLLOW_PLAYER": ("идёт за героем", "идёшь за героем", "follow the hero"),
    "ZS_GUIDE_PLAYER": ("ведёт героя", "ведёшь героя", "guide the hero"),
    "ZS_UNCONSCIOUS": ("лежит без сознания", "лежишь без сознания", "lie unconscious"),
    "ZS_DEAD": ("мёртв", "мёртв", "lie dead"),
}
BODY = {  # by the body, when the state says nothing
    "walk": ("идёт", "идёшь"),
    "run": ("бежит", "бежишь"),
    "swim": ("плывёт", "плывёшь"),
    "sit": ("сидит", "сидишь"),
    "lie": ("лежит", "лежишь"),
    "down": ("лежит без сознания", "лежишь без сознания"),
    "dead": ("мёртв", "мёртв"),
}
WEAPON = {  # drawn
    "fists": ("сжал кулаки", "fists up"),
    "melee": ("оружие наголо", "a weapon drawn"),
    "ranged": ("лук или арбалет наготове", "a bow drawn"),
    "magic": ("готовит заклинание", "a spell ready"),
}
EN_DOING = {
    "ZS_ATTACK": "fighting",
    "ZS_FLEE": "running away",
    "ZS_SLEEP": "asleep",
    "ZS_SLEEP_GROUND": "asleep",
    "ZS_GOTOBED": "asleep",
    "ZS_TALK": "talking",
    "ZS_SMALLTALK": "chatting",
}


# where someone is from the hero as he faces (v18), and how one treats the viewer and the hero
EN_SIDES = {"ahead": "ahead of the hero", "left": "left of the hero", "right": "right of the hero",
            "behind": "behind the hero"}  # fmt: skip
TO_YOU = {"hostile": "hostile to you", "angry": "angry with you"}
TO_HERO = {"hostile": "hostile to the hero", "angry": "angry with the hero"}
# words by which one asks to look at the dead one, not the living
DEAD_WORDS = ("мёрт", "мерт", "труп", "туш", "тело", "убит", "дохл", "dead", "body", "carcass", "corpse")


@dataclass(frozen=True)
class Sight:
    """The npc's view for the conversational model's situation, in place of the omniscient lines."""

    place: str
    hero: str | None
    people: str
    # whom its intent may point to: id -> how it knows him (the hero, whom it sees or saw a moment ago)
    targets: dict[str, str] = field(default_factory=dict)
    ground: str | None = None  # «On the ground: …», what it sees lying about
    things: dict[str, GroundItem] = field(default_factory=dict)  # what take_item may pick up, by item id
    traces: str | None = None  # «Physical traces: …», visible physical evidence, never its culprit


def armor_look(armor: str | None) -> tuple[str, str] | None:
    if not armor:
        return None
    for prefix, look in ARMOR_LOOKS.items():
        if armor.upper().startswith(prefix):
            return look
    return None


class PerceptionDesk:
    """What npc's perceive: the views the game pushes and the ones asked before a turn; a TurnExtension
    (the `look` tool) for the conversational model, English lines for the behavioral one."""

    def __init__(
        self,
        link: GameLink,
        *,
        social: Callable[[], Social | None] = lambda: None,
        knows_hero: Callable[[str], bool] = lambda npc: False,
        places: PlaceBook | None = None,
        clock: Callable[[], float] = time.monotonic,
    ) -> None:
        self.link = link
        self.social = social
        self.knows_hero = knows_hero
        self.places = places  # the book of place names (places.py); without it, waypoints
        self.clock = clock
        self._views: dict[str, tuple[float, NpcView]] = {}
        self._recent: dict[str, dict[str, tuple[float, Look]]] = {}  # npc -> whom it saw, when
        self.on_view: list[Callable[[NpcView], None]] = []  # every view that comes, pushed or asked
        # whom it saw lately and does not see now (sightings.py, step M2): id -> how it knows him
        self.remembered: Callable[[str], dict[str, str]] = lambda npc: {}
        link.listeners.append(self._on_message)

    def _on_message(self, msg: GameMessage) -> None:
        match msg:
            case NpcViews():
                for v in msg.views:
                    self._store(v)
            case Session() | Loading():
                self._views.clear()
                self._recent.clear()

    def view(self, npc: str) -> NpcView | None:
        """Its latest view, if fresh enough."""
        got = self._views.get(npc.upper())
        return got[1] if got is not None and self.clock() - got[0] <= FRESH_S else None

    def views(self) -> list[NpcView]:
        """The fresh views of all npc's."""
        now = self.clock()
        return [v for t, v in self._views.values() if now - t <= FRESH_S]

    async def fresh(self, npc: str) -> NpcView | None:
        """Its view asked from the game now (a free npc far from the hero is not pushed)."""
        views = await self.link.npc_view([npc])
        for v in views:
            self._store(v)
        return self.view(npc)

    def _store(self, view: NpcView) -> None:
        hello = getattr(self.link, "hello", None)
        if hello is not None and hello.protocol < TRACE_PROTOCOL and view.traces:
            view = view.model_copy(update={"traces": []})
        elif hello is not None and any(not trace_supported(t.kind, hello.protocol) for t in view.traces):
            # kinds an older bridge does not have (broken before v40, body before v58, blood before v60)
            # are not believed
            traces = [t for t in view.traces if trace_supported(t.kind, hello.protocol)]
            view = view.model_copy(update={"traces": traces})
        now = self.clock()
        self._views[view.npc.upper()] = (now, view)
        recent = self._recent.setdefault(view.npc.upper(), {})
        for o in view.sees:
            recent[o.id.upper()] = (now, o)
        for who in [w for w, (t, _) in recent.items() if now - t > RECENT_S]:
            del recent[who]
        self._seen(view)

    def _seen(self, view: NpcView) -> None:
        for listener in self.on_view:
            try:
                listener(view)
            except Exception:
                log.exception("a view listener failed")

    # --- who is who ------------------------------------------------------------------------------

    def knows(self, viewer: str, other: Look) -> bool:
        """Whether `viewer` knows `other` by name: whom it meets or has dealings with, its order's people."""
        if other.kind == "monster":
            return True  # a wolf is a wolf
        social = self.social()
        if social is not None and social.ties.get(viewer.upper(), {}).get(other.id.upper()) is not None:
            return True
        guild = social.guilds.get(viewer.upper()) if social is not None else None
        return guild is not None and guild in ORDERS and guild == other.guild

    def label(self, viewer: str, other: Look, *, english: bool = True) -> str:
        """Identify familiar people by name and strangers only by appearance."""
        if _beast(other) or self.knows(viewer, other):
            who = other.name
        else:
            look = armor_look(other.armor.item if other.armor else None)
            if english:
                who = f"a stranger who looks like {look[1]}" if look else "a stranger"
            else:
                who = f"незнакомец, по виду {look[0]}" if look else "незнакомец"
        if other.kind == "body":
            kind = ("carcass" if english else "туша") if _beast(other) else ("body" if english else "тело")
            return f"{kind}: {who}"
        return who

    # --- the conversational model ---------------------------------------------------------------

    def sight(self, npc: str, snap: Snapshot | None = None) -> Sight | None:
        view = self.view(npc)
        if view is None:
            return None
        return Sight(
            self._place(view),
            self._hero(view, snap),
            self._people(view),
            self.targets(view),
            ground=_ground(view.items),
            things={t.item.upper(): t for t in view.items},
            traces=self._traces(view),
        )

    def _traces(self, view: NpcView) -> str | None:
        if not view.traces:
            return None
        told = []
        for trace in view.traces:
            where = [f"{_m(trace.distance)} m"]
            place = self.places.of(trace.waypoint) if self.places is not None and trace.waypoint else None
            if place is not None:
                where.append(place.where_en)
            elif trace.waypoint:
                where.append(f"at waypoint {trace.waypoint}")
            if trace.hero_cm is not None and trace.hero_cm <= AT_FEET_CM:
                where.append("at the hero's feet")
            elif trace.from_hero in EN_SIDES:
                where.append(EN_SIDES[trace.from_hero])
            where.append(f"age: {trace.age} min" if trace.age is not None else "age unknown")
            dead = self.dead_of(view, trace)
            what = self.label(view.npc, dead) if dead is not None else trace_name(trace.kind, trace.name)
            told.append(f"{what} ({', '.join(where)})")
        return "Physical traces: " + "; ".join(told) + "."

    @staticmethod
    def dead_of(view: NpcView, trace: Trace) -> Look | None:
        """The body a body trace is (v58), as the npc sees it: the bridge names the trace only «тело»."""
        if trace.kind != "body" or not trace.npc:
            return None
        return next((o for o in view.sees if o.kind == "body" and o.id.upper() == trace.npc.upper()), None)

    def targets(self, view: NpcView) -> dict[str, str]:
        """Whom its intent may point to: the hero, whom it sees, saw a moment ago, whom the hero looks at
        (he points at him), and the strangers and creatures it saw lately (sightings.py); id -> how it
        knows him."""
        out = {"PLAYER": "the hero"}
        for o in view.sees:
            out.setdefault(o.id.upper(), f"{self.label(view.npc, o)}, {_m(o.distance)} m")
        now = self.clock()
        for who, (t, o) in self._recent.get(view.npc.upper(), {}).items():
            if who != view.npc.upper() and now - t <= RECENT_S:
                out.setdefault(who, f"{self.label(view.npc, o)}, just seen")
        focus = view.hero.focus.upper() if view.hero is not None and view.hero.focus else None
        if focus and focus not in out and focus != view.npc.upper():
            out[focus] = "the hero is looking at them"
        for who, how in self.remembered(view.npc).items():  # «там бандиты, разберись»
            if who.upper() != view.npc.upper():
                out.setdefault(who.upper(), how)
        return out

    def place(self, view: NpcView) -> Place | None:
        """Where the npc is, by name."""
        return self.places.of(view.waypoint, view.nearest_waypoint) if self.places is not None else None

    def _place(self, view: NpcView) -> str:
        roof = "indoors" if view.indoors else "outdoors"
        if view.indoors and view.room_guild in _EN_ROOMS:
            roof += f" (in the {_EN_ROOMS[view.room_guild]} quarters)"
        if (place := self.place(view)) is not None:
            line = f"You are {place.where_en}, {roof}."
        else:
            wp = view.waypoint or view.nearest_waypoint
            line = f"You are {roof}" + (f", at waypoint {wp}" if wp else "") + "."
        if view.state in DOING:
            line += f" You {DOING[view.state][2]}."
        elif view.body == "mob" and view.mob:
            line += f" You are using {view.mob}."
        elif view.body in BODY:
            line += f" Current movement: {view.body}."
        if view.weapon in WEAPON:
            line += " Your spell is ready." if view.weapon == "magic" else " Your weapon is ready."
        if view.in_hands:
            line += f" In your hands: {view.in_hands.name}."
        return line

    def _hero(self, view: NpcView, snap: Snapshot | None) -> str | None:
        hero = view.hero
        if hero is None:
            return None
        metres = _m(hero.distance)
        if not hero.seen:
            if hero.distance <= HEARD_CM:
                return f"You cannot see the hero, but you hear him {metres} m away."
            return f"The hero is out of sight, {metres} m away."
        known = self.knows_hero(view.npc)
        line = f"The hero is {metres} m away" + (
            ", looking at you" if hero.faces_you or hero.focus == view.npc else ""
        )
        details = _details(hero)
        look = armor_look(hero.armor.item if hero.armor else None)
        if known:
            if snap is not None and snap.player is not None:
                details.insert(0, f"role: {GUILD_ROLES.get(snap.player.guild, 'a creature')}")
        else:
            details.insert(0, "you do not know him" + (f", he looks like {look[1]}" if look else ""))
        if hero.armor is None:
            details.append("unarmored")
        line += (": " + "; ".join(details) if details else "") + "."
        if hero.focus and hero.focus.upper() != view.npc.upper():
            seen = next((o for o in view.sees if o.id.upper() == hero.focus.upper()), None)
            whom = (
                f"{self.label(view.npc, seen)} (id {seen.id})"
                if seen
                else f"someone you cannot see (id {hero.focus})"
            )
            line += f" The hero is looking at: {whom}."
        return line

    def _people(self, view: NpcView) -> str:
        # creatures of a kind that only stand about are told once: «Овца ×6 (6–14 м)», the dead of a kind
        # too: «туша: Волк ×3 (5–9 м)»
        herds: dict[tuple[str, str], list[Look]] = {}
        for o in view.sees:
            if _beast(o) and o.state != "ZS_MM_ATTACK":
                herds.setdefault((o.kind, o.name), []).append(o)
        items: list[str] = []
        told: set[tuple[str, str]] = set()
        for o in view.sees:
            if len(items) >= PEOPLE_MAX:
                break
            herd = herds.get((o.kind, o.name), []) if _beast(o) else []
            if len(herd) > 1:
                if (o.kind, o.name) not in told:
                    told.add((o.kind, o.name))
                    near, far = _m(herd[0].distance), _m(herd[-1].distance)
                    span = f"{near}–{far} m" if near != far else f"{near} m"
                    items.append(f"{self.label(view.npc, o)} ×{len(herd)} (id {o.id}; {span})")
                continue
            if o.kind == "body":
                items.append(f"{self.label(view.npc, o)} (id {o.id}; {_m(o.distance)} m{_side(o)})")
                continue
            parts = [f"{self.label(view.npc, o)} (id {o.id}; {_m(o.distance)} m{_side(o)})"]
            if o.att in TO_YOU:
                parts.append(TO_YOU[o.att])
            elif o.att_hero in TO_HERO:
                parts.append(TO_HERO[o.att_hero])
            parts += _details(o, with_armor=False)
            if o.talking_to == view.npc:
                parts.append("talking to you")
            elif o.talking_to == "PLAYER":
                parts.append("talking to the hero")
            elif o.talking_to:
                partner = next((p for p in view.sees if p.id == o.talking_to), None)
                if partner is not None:
                    parts.append(f"talking to: {self.label(view.npc, partner)}")
            items.append(", ".join(parts))
        return ("You see: " + "; ".join(items) + ".") if items else "You see nobody else."

    def look(self, npc: str, who: str) -> str:
        """The `look` tool: the details of one it sees."""
        view = self.view(npc)
        if view is None:
            return "You cannot see clearly right now."
        target = self._find(view, who)
        if target is None:
            return f"Out of sight: {who}."
        name = "The hero" if isinstance(target, HeroLook) else self.label(view.npc, target)
        details = _details(target)
        if target.kind == "human" and target.armor is None:
            details.append("unarmored")
        if target.in_hands:
            details.append(f"holding: {target.in_hands.name}")
        if target.talking_to:
            details.append(
                "talking to you"
                if target.talking_to == view.npc
                else "talking to the hero"
                if target.talking_to == "PLAYER"
                else "talking to someone"
            )
        if not details:
            details.append("nothing unusual")
        return f"{name}, {_m(target.distance)} m: " + "; ".join(details) + "."

    def _find(self, view: NpcView, who: str) -> Look | None:
        text = who.lower().strip()
        if view.hero is not None and view.hero.seen and (
            "геро" in text or text in ("player", "hero", "the hero", "bohater")
        ):
            return view.hero
        dead = any(w in text for w in DEAD_WORDS)
        # «мёртвый волк» is the dead one, «волк» the living, the nearest of them first
        for o in sorted(view.sees, key=lambda o: (o.kind == "body") != dead):
            if text == self.label(view.npc, o).lower():
                return o
            if o.name.lower() in text or text in o.name.lower() or text == o.id.lower():
                if self.knows(view.npc, o) or _beast(o):
                    return o
        strangers = [o for o in view.sees if o.kind == "human" and not self.knows(view.npc, o)]
        for o in strangers:  # a stranger, by what he looks like
            look = armor_look(o.armor.item if o.armor else None)
            if look is not None and (look[0] in text or look[1].lower().removeprefix("a ") in text):
                return o
        if strangers and ("незнаком" in text or "stranger" in text):
            return strangers[0]  # the nearest one
        return None

    # --- TurnExtension --------------------------------------------------------------------------

    async def prepare(self, npc: str) -> None:
        try:
            await self.fresh(npc)
        except GameError as err:
            log.info("no view of %s: %s", npc, err)

    def situation(self, npc: str) -> str | None:
        return None  # the view goes into the situation itself (npc_tools.render_situation)

    all_tools: tuple[Tool, ...] = (LOOK_TOOL,)

    def tools(self, npc: str) -> list[Tool]:
        view = self.view(npc)
        seen = view is not None and (bool(view.sees) or (view.hero is not None and view.hero.seen))
        return [LOOK_TOOL] if seen else []

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name != LOOK:
            return None
        return ToolOutcome(self.look(conv.npc, str(call.arguments.get("who", ""))), "read")

    # --- the behavioral model -------------------------------------------------------------------

    def english(self, npc: str) -> tuple[str, ...]:
        """A few lines of what it perceives, the most telling first: for NpcContext.view."""
        view = self.view(npc)
        if view is None:
            return ()
        lines = []
        place = self.place(view)
        if place is not None:
            lines.append(f"You are {place.where_en}" + (", indoors." if view.indoors else "."))
        elif view.indoors:
            room = f", in the {_EN_ROOMS[view.room_guild]} quarters" if view.room_guild in _EN_ROOMS else ""
            lines.append(f"You are indoors{room}.")
        hero = view.hero
        if hero is not None:
            if not hero.seen:
                lines.append("You cannot see the hero.")
            else:
                said = []
                if not self.knows_hero(view.npc):
                    look = armor_look(hero.armor.item if hero.armor else None)
                    said.append("you do not know him" + (f", he looks like {look[1]}" if look else ""))
                if hero.weapon in WEAPON:
                    said.append(f"he has {WEAPON[hero.weapon][1]}")
                if hero.hurt:
                    said.append("he is wounded")
                if said:
                    lines.append("The hero: " + "; ".join(said) + ".")
        others = sorted(view.sees, key=lambda o: (_salience(o), o.distance))
        for o in others[:EN_OTHERS_MAX]:
            where = f", {EN_SIDES[o.from_hero]}" if o.from_hero in EN_SIDES else ""
            if o.kind == "body":
                if _beast(o):
                    whose = f"A dead {o.name}"
                elif self.knows(view.npc, o):
                    whose = f"The body of {o.name}"
                else:
                    look = armor_look(o.armor.item if o.armor else None)
                    whose = (
                        f"The body of a stranger who looks like {look[1]}" if look else "A stranger's body"
                    )
                lines.append(f"{whose} lies {_m(o.distance)} m away{where}.")
                continue
            if o.kind == "monster":
                who = o.name  # a creature: its name as the game shows it
            elif self.knows(view.npc, o):
                who = f"{o.name}, whom you know,"
            else:
                look = armor_look(o.armor.item if o.armor else None)
                who = f"A stranger who looks like {look[1]}," if look else "A stranger"
            what = []
            if o.att == "hostile":
                what.append("hostile to you")
            elif o.att_hero == "hostile":
                what.append("hostile to the hero")
            if o.weapon in WEAPON and o.kind == "human":
                what.append(f"with {WEAPON[o.weapon][1]}")
            if o.state in EN_DOING:
                what.append(EN_DOING[o.state])
            what_s = ", " + ", ".join(what) if what else ""
            lines.append(f"{who} is {_m(o.distance)} m away{where}{what_s}.")
        if view.items:
            t = view.items[0]
            at = " at the hero's feet" if t.hero_cm is not None and t.hero_cm <= AT_FEET_CM else ""
            lines.append(f"On the ground: {t.name}, {_m(t.distance)} m away{at}.")
        if view.traces:
            kinds = {
                "arrow": "a stuck arrow", "moved": "a displaced object", "tilted": "a tilted object",
                "broken": "debris", "body": "a dead body", "blood": "blood on the ground",
            }
            for trace in view.traces:
                lines.append(
                    f"You see {kinds[trace.kind]}: {trace.name}, {_m(trace.distance)} m away "
                    + (f"(age {trace.age} game minutes)." if trace.age is not None else "(age unknown).")
                )
        return tuple(lines)


_EN_ROOMS = {
    1: "paladins'",
    2: "militia's",
    4: "Fire Mages'",
    5: "novices'",
    7: "mercenaries'",
    9: "bandits'",
}


def _beast(o: Look) -> bool:
    """An animal or a monster, dead or alive: told by its kind, not by a name one has to know."""
    return o.kind == "monster" or o.guild >= BEASTS


def _side(o: Look) -> str:
    """Where it is: from the hero as he faces, and whether the viewer has it only out of the corner of its
    eye (close by, out of its field of view)."""
    parts = [EN_SIDES[o.from_hero]] if o.from_hero in EN_SIDES else []
    if o.noticed:
        parts.append("beside or behind you")
    return "".join(f", {p}" for p in parts)


def _ground(items: list[GroundItem]) -> str | None:
    """Visible ground items with IDs, counts, distances and directions relative to the hero."""
    if not items:
        return None
    told = []
    for t in items:
        where = [f"{_m(t.distance)} m"]
        if t.hero_cm is not None and t.hero_cm <= AT_FEET_CM:
            where.append("at the hero's feet")
        elif t.from_hero in EN_SIDES:
            where.append(EN_SIDES[t.from_hero])
        count = f" ×{t.count}" if t.count > 1 else ""
        told.append(f"{t.name}{count} ({t.item}; {', '.join(where)})")
    return "On the ground: " + "; ".join(told) + "."


def trace_name(kind: str, name: str) -> str:
    if kind == "broken":
        return name
    if kind == "blood":
        return {"": "blood", "кровь": "blood", "лужа крови": "pool of blood"}.get(name.strip().lower(), name)
    if kind == "body" and name.strip().lower() in ("", "тело"):
        return "body"
    kinds = {"arrow": "stuck arrow", "moved": "displaced object", "tilted": "tilted object", "body": "body"}
    return f"{kinds.get(kind, 'trace')}: {name}"


def _salience(o: Look) -> int:
    """Danger first: monsters and the armed, then the fighting, then the rest."""
    if o.kind == "monster" or (o.weapon in WEAPON and o.kind == "human"):
        return 0
    if o.state in ("ZS_ATTACK", "ZS_FLEE"):
        return 1
    return 2 if o.kind == "human" else 3


def _doing(state: str, body: str, person: int) -> str:
    """What someone does: 0 and 1 are stored Russian forms, 2 is the English activity."""
    if state in DOING:
        return DOING[state][person]
    if body in BODY:
        return BODY[body][person] if person < 2 else {"down": "unconscious", "dead": "dead"}.get(body, body)
    return ""


def _details(o: Look, with_armor: bool = True) -> list[str]:
    out = []
    if (doing := _doing(o.state, o.body, 2)) and o.kind != "monster":
        out.append(f"activity: {doing}")
    elif o.kind == "monster" and o.moving:
        out.append("running" if o.body == "run" else "roaming")
    if o.weapon in WEAPON and o.kind == "human":
        out.append(WEAPON[o.weapon][1])
    if o.hurt:
        out.append("bloodied")
    if with_armor and o.armor:
        out.append(f"wearing: {o.armor.name}")
    return out


def _m(cm: float) -> int:
    return max(1, round(cm / 100))

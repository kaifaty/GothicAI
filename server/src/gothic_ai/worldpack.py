"""WorldPack loader: world-specific AI data (places, characters, lore, communities, optional story graph).

The default WorldPack loads Gothic II: Night of the Raven from ``gamedata/`` so vanilla Gothic II
keeps identical behavior. Standalone RPG packages (``--game <dir>`` or ``--world-pack <dir>``) and
addon overlays (``<mod>/ai/``) provide their own data without Khorinis assumptions, ``story.json``,
or ``OU.BIN``.
"""

from __future__ import annotations

import json
import logging
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, field, fields
from functools import cache
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .brain.day import Habit

if TYPE_CHECKING:
    from .characters import Card
    from .protocol import Hello

log = logging.getLogger(__name__)

GAMEDATA_DIR = Path(__file__).parent / "gamedata"
COMMUNITIES_FILE = GAMEDATA_DIR / "communities.json"

DAY_MINUTES = 24 * 60
DEFAULT_REPORT_DELAYS: dict[str, int] = {
    "theft": DAY_MINUTES,
    "sheep": DAY_MINUTES,
    "attack": DAY_MINUTES // 2,
    "murder": 120,
}


@dataclass(frozen=True)
class Community:
    name: str
    helper: str = ""
    lawkeepers: tuple[str, ...] = ()
    guilds: tuple[int, ...] = ()
    guard_guilds: tuple[int, ...] = ()
    npctypes: tuple[int, ...] = ()
    exclude_npctypes: tuple[int, ...] = ()
    members: tuple[str, ...] = ()
    requires_npctype: bool = False
    solidarity: bool = True


@dataclass(frozen=True)
class FineSchedule:
    per_crime: int = 50
    murder_bonus: int = 500
    surrender_bonus: int = 250
    sheep_only: int = 100
    cap: int = 1000

    def compute(self, counters: Mapping[str, int], surrendered: int = 0) -> int:
        total = sum(counters.values())
        if total and total == counters.get("SHEEPKILLER", 0):
            return self.sheep_only
        raw = (
            self.per_crime * total
            + (self.murder_bonus if counters.get("MURDER", 0) else 0)
            + self.surrender_bonus * surrendered
        )
        return min(self.cap, raw)


@dataclass(frozen=True)
class LawRules:
    communities: dict[str, Community]
    report_delays: dict[str, int] = field(default_factory=lambda: dict(DEFAULT_REPORT_DELAYS))
    fines: FineSchedule = field(default_factory=FineSchedule)

    @property
    def law_communities(self) -> tuple[str, ...]:
        return tuple(key for key, value in self.communities.items() if value.lawkeepers)

    def guard_guilds(self, community: str) -> frozenset[int]:
        spec = self.communities.get(community)
        return frozenset(spec.guard_guilds) if spec is not None else frozenset()

    def all_guard_guilds(self) -> frozenset[int]:
        return frozenset(g for spec in self.communities.values() for g in spec.guard_guilds)

    def ambiguous_guilds(self) -> frozenset[int]:
        return frozenset(
            g
            for spec in self.communities.values()
            if spec.requires_npctype
            for g in spec.guilds
        )

    def has_solidarity(self, community: str | None) -> bool:
        if not community:
            return False
        spec = self.communities.get(community)
        return bool(spec.solidarity) if spec is not None else True

    def match_community(self, guild: int, npctype: int = 0, npc: str = "") -> str | None:
        symbol = npc.upper() if npc else ""
        if symbol:
            for key, spec in self.communities.items():
                if symbol in spec.lawkeepers or symbol in spec.members:
                    return key
        for key, spec in self.communities.items():
            if spec.guilds:
                if guild not in spec.guilds:
                    continue
                if spec.npctypes and npctype not in spec.npctypes:
                    continue
                if spec.exclude_npctypes and npctype in spec.exclude_npctypes:
                    continue
                return key
            if spec.npctypes and npctype in spec.npctypes:
                return key
        return None


@dataclass(frozen=True)
class WorldMeta:
    game_id: str = "gothic2"
    title: str = "Gothic II: Night of the Raven (island of Khorinis)"
    setting: str = "in the world of Gothic II: Night of the Raven (island of Khorinis)"
    hero_intro: str = "You are speaking to the Nameless Hero."
    resident_fallback: str = "a resident of Khorinis"
    world_boundary: str = "the world of Gothic"
    is_gothic_default: bool = True


@dataclass(frozen=True)
class WorldPack:
    meta: WorldMeta
    root: Path
    overlays: tuple[Path, ...] = ()
    places_data: dict[str, Any] | None = None
    cards: dict[str, Card] = field(default_factory=dict)
    biographies: dict[str, str] = field(default_factory=dict)
    voices: dict[str, str] = field(default_factory=dict)
    traits: dict[str, str] = field(default_factory=dict)
    habits: dict[str, list[Habit]] = field(default_factory=dict)
    lore_data: dict[str, Any] | None = None
    law: LawRules = field(default_factory=lambda: default_law_rules())
    story_graph_path: Path | None = None
    read_original_lines: bool = True

    @property
    def is_gothic_default(self) -> bool:
        return self.meta.is_gothic_default

    def with_overlays(self, overlays: Sequence[Path]) -> WorldPack:
        valid = tuple(Path(p) for p in overlays if Path(p).is_dir())
        if not valid:
            return self
        places_data = _clone_places(self.places_data)
        cards = dict(self.cards)
        biographies = dict(self.biographies)
        voices = dict(self.voices)
        traits = dict(self.traits)
        habits = {k: list(v) for k, v in self.habits.items()}
        lore_data = _clone_lore(self.lore_data)
        law = self.law
        meta = self.meta
        story_graph_path = self.story_graph_path
        for overlay in valid:
            meta = _merge_world_meta(meta, overlay / "world.json")
            places_data = _merge_places(places_data, _read_json(overlay / "places.json"))
            _merge_characters(overlay / "characters.json", cards, biographies, voices, traits, habits)
            lore_data = _merge_lore(lore_data, _read_json(overlay / "lore.json"))
            law = _merge_law_rules(law, _read_json(overlay / "communities.json"))
            if (candidate := overlay / "story.json").is_file():
                story_graph_path = candidate
        return WorldPack(
            meta=meta,
            root=self.root,
            overlays=(*self.overlays, *valid),
            places_data=places_data,
            cards=cards,
            biographies=biographies,
            voices=voices,
            traits=traits,
            habits=habits,
            lore_data=lore_data,
            law=law,
            story_graph_path=story_graph_path,
            read_original_lines=self.read_original_lines,
        )

    @classmethod
    def default(cls) -> WorldPack:
        """Built-in Gothic II: Night of the Raven pack from ``gamedata/``."""
        return _default_world_pack()

    @classmethod
    def from_dir(
        cls,
        ai_dir: Path,
        *,
        overlays: Sequence[Path] = (),
        game_id: str = "",
    ) -> WorldPack:
        """Load a standalone RPG WorldPack from ``ai_dir`` (and optional addon overlays)."""
        root = Path(ai_dir)
        inferred_id = game_id.strip() or root.parent.name or root.name or "custom"
        inferred_title = inferred_id.replace("_", " ").replace("-", " ").strip().title() or "Custom RPG"
        base_meta = WorldMeta(
            game_id=inferred_id,
            title=inferred_title,
            setting=f"in the world of {inferred_title}",
            hero_intro="You are speaking to the hero.",
            resident_fallback=f"a resident of {inferred_title}",
            world_boundary=f"the world of {inferred_title}",
            is_gothic_default=False,
        )
        meta = _merge_world_meta(base_meta, root / "world.json")
        places_data = _merge_places(None, _read_json(root / "places.json"))
        cards: dict[str, Card] = {}
        biographies: dict[str, str] = {}
        voices: dict[str, str] = {}
        traits: dict[str, str] = {}
        habits: dict[str, list[Habit]] = {}
        _merge_characters(root / "characters.json", cards, biographies, voices, traits, habits)
        lore_data = _merge_lore(None, _read_json(root / "lore.json"))
        comm_raw = _read_json(root / "communities.json")
        law = (
            parse_law_rules(comm_raw)
            if comm_raw is not None
            else LawRules(communities={}, report_delays=dict(DEFAULT_REPORT_DELAYS), fines=FineSchedule())
        )
        story_path = root / "story.json"
        pack = cls(
            meta=meta,
            root=root,
            places_data=places_data,
            cards=cards,
            biographies=biographies,
            voices=voices,
            traits=traits,
            habits=habits,
            lore_data=lore_data,
            law=law,
            story_graph_path=story_path if story_path.is_file() else None,
            read_original_lines=False,
        )
        return pack.with_overlays(overlays)


def parse_law_rules(data: Mapping[str, Any]) -> LawRules:
    delays_raw = data.get("report_delays") or {}
    delays = dict(DEFAULT_REPORT_DELAYS)
    for kind, minutes in delays_raw.items():
        delays[str(kind)] = int(minutes)
    fines_raw = data.get("fines") or {}
    fines = FineSchedule(
        per_crime=int(fines_raw.get("per_crime", 50)),
        murder_bonus=int(fines_raw.get("murder_bonus", 500)),
        surrender_bonus=int(fines_raw.get("surrender_bonus", 250)),
        sheep_only=int(fines_raw.get("sheep_only", 100)),
        cap=int(fines_raw.get("cap", 1000)),
    )
    communities: dict[str, Community] = {}
    for key, spec in (data.get("communities") or {}).items():
        communities[str(key)] = Community(
            name=str(spec.get("name", key)),
            helper=str(spec.get("helper", "")),
            lawkeepers=tuple(str(n).upper() for n in spec.get("lawkeepers", ())),
            guilds=tuple(int(g) for g in spec.get("guilds", ())),
            guard_guilds=tuple(int(g) for g in spec.get("guard_guilds", ())),
            npctypes=tuple(int(t) for t in spec.get("npctypes", ())),
            exclude_npctypes=tuple(int(t) for t in spec.get("exclude_npctypes", ())),
            members=tuple(str(n).upper() for n in spec.get("members", ())),
            requires_npctype=bool(spec.get("requires_npctype", False)),
            solidarity=bool(spec.get("solidarity", True)),
        )
    return LawRules(communities=communities, report_delays=delays, fines=fines)


@cache
def default_law_rules() -> LawRules:
    data = _read_json(COMMUNITIES_FILE)
    if data is None:
        raise RuntimeError(f"missing built-in communities file: {COMMUNITIES_FILE}")
    return parse_law_rules(data)


@cache
def _default_world_pack() -> WorldPack:
    from . import characters
    from .persona import BIOGRAPHIES, HABITS, TRAITS, VOICES

    places_data = _read_json(GAMEDATA_DIR / "places.json")
    lore_data = _read_json(GAMEDATA_DIR / "lore.json")
    cards = characters.load(GAMEDATA_DIR / "characters.json")
    return WorldPack(
        meta=WorldMeta(),
        root=GAMEDATA_DIR,
        places_data=places_data,
        cards=cards,
        biographies=dict(BIOGRAPHIES),
        voices=dict(VOICES),
        traits=dict(TRAITS),
        habits={k: list(v) for k, v in HABITS.items()},
        lore_data=lore_data,
        law=default_law_rules(),
        story_graph_path=None,
        read_original_lines=True,
    )


def resolve_session_pack(env_pack: WorldPack | None, hello: Hello | None) -> WorldPack:
    """Pick the active WorldPack for a connected game session."""
    overlays = [Path(p) for p in (hello.ai_overlays if hello is not None else ()) if p]
    if hello is not None and hello.ai_pack:
        ai_dir = Path(hello.ai_pack)
        if ai_dir.is_dir():
            log.info(
                "worldpack: using %s (game_id=%s, overlays=%d)",
                ai_dir, hello.game_id or "-", len(overlays),
            )
            return WorldPack.from_dir(ai_dir, overlays=overlays, game_id=hello.game_id)
        log.warning("worldpack: hello.ai_pack directory missing: %s", ai_dir)
    if env_pack is not None:
        return env_pack.with_overlays(overlays) if overlays else env_pack
    if hello is not None and hello.game_id and hello.game_id.lower() != "gothic2":
        # Standalone game without an ai/ directory: do NOT leak Khorinis cards, lore, or communities.
        title = hello.game_id.replace("_", " ").replace("-", " ").strip().title() or hello.game_id
        empty = WorldPack(
            meta=WorldMeta(
                game_id=hello.game_id,
                title=title,
                setting=f"in the world of {title}",
                hero_intro="You are speaking to the hero.",
                resident_fallback=f"a resident of {title}",
                world_boundary=f"the world of {title}",
                is_gothic_default=False,
            ),
            root=Path("."),
            law=LawRules(communities={}, report_delays=dict(DEFAULT_REPORT_DELAYS), fines=FineSchedule()),
            read_original_lines=False,
        )
        return empty.with_overlays(overlays)
    base = WorldPack.default()
    return base.with_overlays(overlays) if overlays else base


def build_session_resources(
    env_pack: WorldPack | None,
    hello: Hello | None,
    *,
    game_dir: Path | None,
    default_graph: Any,
    default_place_book: Any,
    default_personas: Any,
) -> tuple[WorldPack, Any, Any, Any]:
    """Resolve ``WorldPack``, ``StoryGraph``, ``PlaceBook`` and ``PersonaProvider`` for a session."""
    from .gamedata import storygraph
    from .persona import PersonaProvider
    from .places import PlaceBook

    pack = resolve_session_pack(env_pack, hello)
    if env_pack is None and pack.is_gothic_default and not pack.overlays:
        return pack, default_graph, default_place_book, default_personas
    place_book = PlaceBook(pack.places_data) if pack.places_data is not None else None
    personas = PersonaProvider(game_dir if pack.read_original_lines else None, world_pack=pack)
    if pack.story_graph_path is not None:
        graph = storygraph.load(pack.story_graph_path)
    elif pack.is_gothic_default:
        graph = default_graph
    else:
        graph = None
    return pack, graph, place_book, personas


# --- JSON helpers & deterministic overlay merges ----------------------------------------------------


def _read_json(path: Path) -> dict[str, Any] | None:
    if not path.is_file():
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as err:
        log.warning("worldpack: failed reading %s: %s", path, err)
        return None
    return data if isinstance(data, dict) else None


def _merge_world_meta(base: WorldMeta, path: Path) -> WorldMeta:
    data = _read_json(path)
    if data is None:
        return base
    title = str(data.get("title") or base.title)
    game_id = str(data.get("id") or data.get("game_id") or base.game_id)
    is_gothic = bool(data.get("is_gothic_default", base.is_gothic_default))
    setting_default = base.setting if title == base.title else f"in the world of {title}"
    resident_default = base.resident_fallback if title == base.title else f"a resident of {title}"
    boundary_default = base.world_boundary if title == base.title else f"the world of {title}"
    return WorldMeta(
        game_id=game_id,
        title=title,
        setting=str(data.get("setting_en") or data.get("setting_ru") or setting_default),
        hero_intro=str(data.get("hero_intro_en") or data.get("hero_intro_ru") or base.hero_intro),
        resident_fallback=str(
            data.get("resident_fallback_en") or data.get("resident_fallback_ru") or resident_default
        ),
        world_boundary=str(
            data.get("world_boundary_en") or data.get("world_boundary_ru") or boundary_default
        ),
        is_gothic_default=is_gothic,
    )


def _clone_places(data: dict[str, Any] | None) -> dict[str, Any] | None:
    if data is None:
        return None
    return {
        "version": data.get("version", 2),
        "world": data.get("world", ""),
        "places": [dict(p) for p in data.get("places", [])],
        "points": dict(data.get("points", {})),
    }


def _merge_places(base: dict[str, Any] | None, overlay: dict[str, Any] | None) -> dict[str, Any] | None:
    if overlay is None:
        return base
    merged = _clone_places(base) or {
        "version": int(overlay.get("version", 2)),
        "world": str(overlay.get("world", "")),
        "places": [],
        "points": {},
    }
    if overlay.get("world"):
        merged["world"] = str(overlay["world"])
    by_id: dict[str, int] = {str(p["id"]).upper(): idx for idx, p in enumerate(merged["places"])}
    overlay_places = overlay.get("places", [])
    overlay_idx_to_merged: dict[int, int] = {}
    for oidx, raw_place in enumerate(overlay_places):
        place = dict(raw_place)
        pid = str(place["id"]).upper()
        place["id"] = pid
        if pid in by_id:
            midx = by_id[pid]
            merged["places"][midx] = place
        else:
            midx = len(merged["places"])
            by_id[pid] = midx
            merged["places"].append(place)
        overlay_idx_to_merged[oidx] = midx
        for wp in place.get("waypoints", ()):
            merged["points"][str(wp).upper()] = midx
    for wp, oidx in (overlay.get("points") or {}).items():
        if isinstance(oidx, int) and oidx in overlay_idx_to_merged:
            merged["points"][str(wp).upper()] = overlay_idx_to_merged[oidx]
        elif isinstance(oidx, str) and oidx.upper() in by_id:
            merged["points"][str(wp).upper()] = by_id[oidx.upper()]
    return merged


def _merge_characters(
    path: Path,
    cards: dict[str, Card],
    biographies: dict[str, str],
    voices: dict[str, str],
    traits: dict[str, str],
    habits: dict[str, list[Habit]],
) -> None:
    from .characters import Card

    data = _read_json(path)
    if data is None:
        return
    card_fields = {f.name for f in fields(Card)}
    for npc, raw in (data.get("cards") or {}).items():
        symbol = str(npc).upper()
        if not isinstance(raw, Mapping):
            continue
        payload = {
            "npc": symbol,
            "name": str(raw.get("name") or symbol),
            "ru": str(raw.get("ru") or f"Ты — {raw.get('name') or symbol}."),
            "en": str(raw.get("en") or "ordinary resident"),
            "greed": int(raw.get("greed", 3)),
            "honesty": int(raw.get("honesty", 3)),
            "courage": int(raw.get("courage", 3)),
            "talk": int(raw.get("talk", 3)),
            "pushy": int(raw.get("pushy", 3)),
            "strangers": int(raw.get("strangers", 3)),
        }
        if "lie_skill" in raw and raw["lie_skill"] is not None:
            payload["lie_skill"] = float(raw["lie_skill"])
        try:
            cards[symbol] = Card(**{k: v for k, v in payload.items() if k in card_fields})
        except (TypeError, ValueError) as err:
            log.warning("worldpack: bad card %s in %s: %s", symbol, path, err)
            continue
        if bio := raw.get("biography"):
            biographies[symbol] = str(bio)
        if voice := raw.get("voice"):
            voices[symbol] = str(voice)
        if trait := raw.get("traits"):
            traits[symbol] = str(trait)
        if raw_habits := raw.get("habits"):
            habits[symbol] = [
                Habit(str(h["text"]), str(h["state"]), h.get("waypoint"))
                for h in raw_habits
                if isinstance(h, Mapping) and "text" in h and "state" in h
            ]
    for npc, bio in (data.get("biographies") or {}).items():
        biographies[str(npc).upper()] = str(bio)
    for npc, voice in (data.get("voices") or {}).items():
        voices[str(npc).upper()] = str(voice)
    for npc, trait in (data.get("traits") or {}).items():
        traits[str(npc).upper()] = str(trait)
    for npc, raw_habits in (data.get("habits") or {}).items():
        habits[str(npc).upper()] = [
            Habit(str(h["text"]), str(h["state"]), h.get("waypoint"))
            for h in raw_habits
            if isinstance(h, Mapping) and "text" in h and "state" in h
        ]


def _clone_lore(data: dict[str, Any] | None) -> dict[str, Any] | None:
    if data is None:
        return None
    return {
        "version": data.get("version", 1),
        "world": data.get("world", ""),
        "npcs": {k: [dict(item) for item in items] for k, items in data.get("npcs", {}).items()},
        "names": dict(data.get("names", {})),
        "names_en": dict(data.get("names_en", {})),
        "world_facts": [dict(item) for item in data.get("world_facts", ())],
    }


def _merge_lore(base: dict[str, Any] | None, overlay: dict[str, Any] | None) -> dict[str, Any] | None:
    if overlay is None:
        return base
    merged = _clone_lore(base) or {
        "version": int(overlay.get("version", 1)),
        "world": str(overlay.get("world", "")),
        "npcs": {},
        "names": {},
        "names_en": {},
        "world_facts": [],
    }
    if overlay.get("world"):
        merged["world"] = str(overlay["world"])
    for npc, items in (overlay.get("npcs") or {}).items():
        key = str(npc).upper()
        bucket = merged["npcs"].setdefault(key, [])
        for raw in items:
            item = dict(raw)
            item.setdefault("dialog", "")
            bucket.append(item)
    for raw in overlay.get("world_facts", ()) or overlay.get("facts", ()):
        item = dict(raw)
        item.setdefault("dialog", "")
        merged["world_facts"].append(item)
    for key in ("names", "names_en"):
        for npc, name in (overlay.get(key) or {}).items():
            merged[key][str(npc).upper()] = str(name)
    return merged


def _merge_law_rules(base: LawRules, overlay: dict[str, Any] | None) -> LawRules:
    if overlay is None:
        return base
    parsed = parse_law_rules(overlay)
    communities = {**base.communities, **parsed.communities}
    extra_delays = {str(k): int(v) for k, v in (overlay.get("report_delays") or {}).items()}
    delays = {**base.report_delays, **extra_delays}
    fines = parsed.fines if "fines" in overlay else base.fines
    return LawRules(communities=communities, report_delays=delays, fines=fines)

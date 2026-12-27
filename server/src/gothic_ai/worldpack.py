"""WorldPack loader: world-specific AI data (places, characters, lore, communities, rules, voices,
prompts, optional OU lines & story graph).

The default WorldPack loads Gothic II: Night of the Raven from ``gamedata/`` so vanilla Gothic II
keeps identical behavior. Standalone RPG packages (``--game <dir>`` or ``--world-pack <dir>``) and
addon overlays (``<mod>/ai/``) provide their own data without Khorinis assumptions, ``story.json``,
or ``OU.BIN``.
"""

from __future__ import annotations

import copy
import json
import logging
from collections.abc import Mapping, Sequence
from contextvars import ContextVar, Token
from dataclasses import dataclass, field, fields, replace
from functools import cache
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .brain.day import Habit
from .gamedata import session_language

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

DEFAULT_MOOD_DELIVERY: dict[str, str] = {
    "neutral": "",
    "friendly": "say warmly and kindly, with a slight smile in the voice",
    "angry": "say angrily, with irritation and force",
    "hostile": "say coldly and menacingly, in a low threatening voice",
    "afraid": "say fearfully, in a tense trembling voice",
    "pain": "say through pain, strained and breathless, as if wounded",
}

NEUTRAL_DEFAULT_VOICE = "An ordinary adult voice, speaking calmly"
NEUTRAL_FEMALE_VOICE = "An ordinary woman's voice, speaking calmly"

GOTHIC_GAME_IDS = frozenset({"base_gothic", "gothic2"})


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
    locations: dict[int, str] = field(default_factory=dict)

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
class VoicesConfig:
    hero_voice: str | None = None
    female_indexes: tuple[str, ...] = ()
    default_voice: str = NEUTRAL_DEFAULT_VOICE
    female_voice: str = NEUTRAL_FEMALE_VOICE
    mood_delivery: dict[str, str] = field(default_factory=lambda: dict(DEFAULT_MOOD_DELIVERY))
    npc_profiles: dict[str, str] = field(default_factory=dict)
    guild_defaults: dict[str, str] = field(default_factory=dict)
    voice_catalog: dict[str, str] = field(default_factory=dict)


@dataclass(frozen=True)
class WorldMeta:
    game_id: str = "gothic2"
    title: str = "Gothic II: Night of the Raven (island of Khorinis)"
    setting: str = "in the world of Gothic II: Night of the Raven (island of Khorinis)"
    hero_intro: str = "You are speaking to the Nameless Hero."
    resident_fallback: str = "a resident of Khorinis"
    world_boundary: str = "the world of Gothic"
    is_gothic_default: bool = True
    killer_guilds: tuple[int, ...] = (9,)
    plot_npcs: tuple[str, ...] = ()
    freed_dialogs: tuple[str, ...] = ()
    special_guides: dict[str, dict[str, Any]] = field(default_factory=dict)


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
    gates: dict[str, Any] = field(default_factory=dict)
    bounty: dict[str, Any] = field(default_factory=dict)
    stash: dict[str, Any] = field(default_factory=dict)
    quest_rewards: dict[str, dict[str, int]] = field(default_factory=dict)
    far_fight: dict[str, Any] = field(default_factory=dict)
    svm_events: dict[str, Any] = field(default_factory=dict)
    prompts: dict[str, Any] = field(default_factory=dict)
    voices_config: VoicesConfig = field(default_factory=VoicesConfig)
    ou_lines: dict[str, dict[str, str]] = field(default_factory=dict)
    story_data: dict[str, Any] | None = None
    story_patches: tuple[dict[str, Any], ...] = ()
    has_data_ou: bool = False
    ou_removed: frozenset[str] = frozenset()
    wraths: dict[str, dict[str, Any]] = field(default_factory=dict)
    story_policy: dict[str, Any] = field(default_factory=dict)
    mod_tools: tuple[dict[str, Any], ...] = ()
    people: dict[str, Any] = field(default_factory=dict)  # one person's script names (identity.py)
    own: WorldPack | None = field(default=None, repr=False)  # as written, before `_with_shared_personas`

    @property
    def is_gothic_default(self) -> bool:
        return self.meta.is_gothic_default

    def load_story_graph(self, base_graph: Any = None) -> Any:
        """Build the effective StoryGraph from base ``story_data`` / ``base_graph`` + overlays."""
        from .gamedata import storygraph

        base_dict: dict[str, Any] | None
        if self.story_data is not None:
            base_dict = copy.deepcopy(self.story_data)
        elif base_graph is not None and self.is_gothic_default:
            if not self.story_patches:
                return base_graph
            base_dict = storygraph.to_dict(base_graph)
        else:
            base_dict = None

        if not self.story_patches:
            return storygraph.from_dict(base_dict) if base_dict is not None else None

        merged = base_dict
        for patch in self.story_patches:
            merged = merge_story_data(merged, patch)
        return storygraph.from_dict(merged) if merged is not None else None

    def with_overlays(self, overlays: Sequence[Path]) -> WorldPack:
        valid_dirs: list[Path] = []
        for raw_overlay in overlays:
            candidate = Path(raw_overlay)
            if not candidate.is_dir():
                continue
            if (candidate / "ai").is_dir() and not any(
                (candidate / marker).is_file()
                for marker in (
                    "world.json",
                    "places.json",
                    "characters.json",
                    "voices.json",
                    "communities.json",
                    "wraths.json",
                    "tools.json",
                    "story_policy.json",
                    "people.json",
                )
            ):
                candidate = candidate / "ai"
            valid_dirs.append(candidate)
        valid = tuple(valid_dirs)
        if not valid:
            return self
        if self.own is not None:  # an overlay changes the persona, its residents inherit the result
            return self.own.with_overlays(valid)
        places_data = _clone_places(self.places_data)
        cards = dict(self.cards)
        biographies = dict(self.biographies)
        voices = dict(self.voices)
        traits = dict(self.traits)
        habits = {k: list(v) for k, v in self.habits.items()}
        lore_data = _clone_lore(self.lore_data)
        law = self.law
        meta = self.meta
        read_original_lines = self.read_original_lines
        story_graph_path = self.story_graph_path
        gates = copy.deepcopy(self.gates)
        bounty = copy.deepcopy(self.bounty)
        stash = copy.deepcopy(self.stash)
        quest_rewards = {k: dict(v) for k, v in self.quest_rewards.items()}
        far_fight = copy.deepcopy(self.far_fight)
        svm_events = copy.deepcopy(self.svm_events)
        prompts = copy.deepcopy(self.prompts)
        voices_config = self.voices_config
        ou_lines = {k: dict(v) for k, v in self.ou_lines.items()}
        ou_removed = set(self.ou_removed)
        has_data_ou = self.has_data_ou
        story_data = copy.deepcopy(self.story_data)
        story_patches = list(self.story_patches)
        wraths = copy.deepcopy(self.wraths)
        story_policy = copy.deepcopy(self.story_policy)
        mod_tools = tuple(copy.deepcopy(list(self.mod_tools)))
        people = copy.deepcopy(self.people)

        for overlay in valid:
            world_raw = _read_json(overlay / "world.json")
            meta = _merge_world_meta(meta, overlay / "world.json")
            if world_raw is not None and "read_original_lines" in world_raw:
                read_original_lines = bool(world_raw["read_original_lines"])
            places_data = _merge_places(places_data, _read_json(overlay / "places.json"))
            _merge_characters(overlay / "characters.json", cards, biographies, voices, traits, habits)
            lore_data = _merge_lore(lore_data, _read_json(overlay / "lore.json"))
            law = _merge_law_rules(law, _read_json(overlay / "communities.json"))
            gates = _merge_gates(gates, _read_json(overlay / "gates.json"))
            bounty = _merge_bounty(bounty, _read_json(overlay / "bandit_bounty.json"))
            stash = _merge_stash(stash, _read_json(overlay / "stash.json"))
            quest_rewards = _merge_quest_rewards(quest_rewards, _read_json(overlay / "quest_rewards.json"))
            far_fight = _merge_far_fight(far_fight, _read_json(overlay / "far_fight.json"))
            svm_events = _merge_svm_events(svm_events, _read_json(overlay / "svm_events.json"))
            prompts_overlay = _read_json(overlay / "prompts.json")
            prompts = _merge_prompts(prompts, prompts_overlay)
            if prompts_overlay is not None:
                _extract_persona_extras(prompts_overlay, biographies, traits, habits)
            voices_config, voices = _merge_voices(
                voices_config, _read_json(overlay / "voices.json"), voices, biographies, traits, habits
            )
            wraths = _merge_wraths(wraths, _read_json(overlay / "wraths.json"))
            story_policy = _merge_dict_ops(story_policy, _read_json(overlay / "story_policy.json"))
            mod_tools = _merge_mod_tools(mod_tools, _read_json_any(overlay / "tools.json"))
            people = _merge_people(people, _read_json(overlay / "people.json"))
            _merge_ou_dir(ou_lines, overlay, removed=ou_removed)

            if (candidate := overlay / "story.json").is_file():
                if story_graph_path is None:
                    story_graph_path = candidate
                raw_story = _read_json(candidate)
                if raw_story is not None:
                    if story_data is not None:
                        story_data = merge_story_data(story_data, raw_story)
                    elif self.is_gothic_default:
                        story_patches.append(raw_story)
                    else:
                        story_data = merge_story_data(None, raw_story)
            if (patch_file := overlay / "story_patches.json").is_file():
                raw_patch = _read_json(patch_file)
                if raw_patch is not None:
                    if story_data is not None:
                        story_data = merge_story_data(story_data, raw_patch)
                    else:
                        story_patches.append(raw_patch)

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
            read_original_lines=read_original_lines,
            gates=gates,
            bounty=bounty,
            stash=stash,
            quest_rewards=quest_rewards,
            far_fight=far_fight,
            svm_events=svm_events,
            prompts=prompts,
            voices_config=voices_config,
            ou_lines=ou_lines,
            story_data=story_data,
            story_patches=tuple(story_patches),
            has_data_ou=has_data_ou,
            ou_removed=frozenset(ou_removed),
            wraths=wraths,
            story_policy=story_policy,
            mod_tools=mod_tools,
            people=people,
        )._with_shared_personas()

    def _with_shared_personas(self) -> WorldPack:
        """The persona's card, voice, habits and community serve every resident who has it."""
        shared = _residents_by_persona((self.root, *self.overlays))
        if not shared:
            return self

        def inherit(own: dict[str, Any]) -> dict[str, Any]:
            given = {npc: own[persona] for persona, ids in shared.items() if persona in own for npc in ids}
            return {**given, **own}

        def with_ids(names: tuple[str, ...]) -> tuple[str, ...]:
            return tuple(dict.fromkeys([*names, *(npc for n in names for npc in shared.get(n, ()))]))

        return replace(
            self,
            own=self,
            cards={npc: replace(card, npc=npc) for npc, card in inherit(self.cards).items()},
            biographies=inherit(self.biographies),
            voices=inherit(self.voices),
            traits=inherit(self.traits),
            habits=inherit(self.habits),
            law=replace(self.law, communities={
                key: replace(spec, members=with_ids(spec.members), lawkeepers=with_ids(spec.lawkeepers))
                for key, spec in self.law.communities.items()
            }),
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
        """Load a WorldPack from ``ai_dir`` (and optional addon overlays)."""
        root = Path(ai_dir)
        if (root / "ai").is_dir() and not any(
            (root / marker).is_file()
            for marker in (
                "world.json",
                "places.json",
                "characters.json",
                "voices.json",
                "communities.json",
                "wraths.json",
                "tools.json",
                "story_policy.json",
                "people.json",
            )
        ):
            root = root / "ai"
        inferred_id = game_id.strip() or root.parent.name or root.name or "custom"
        is_gothic = inferred_id.lower() in GOTHIC_GAME_IDS
        if is_gothic:
            base_meta = _default_world_meta()
        else:
            inferred_title = inferred_id.replace("_", " ").replace("-", " ").strip().title() or "Custom RPG"
            base_meta = WorldMeta(
                game_id=inferred_id,
                title=inferred_title,
                setting=f"in the world of {inferred_title}",
                hero_intro="You are speaking to the hero.",
                resident_fallback=f"a resident of {inferred_title}",
                world_boundary=f"the world of {inferred_title}",
                is_gothic_default=False,
                killer_guilds=(),
                plot_npcs=(),
                freed_dialogs=(),
                special_guides={},
            )

        world_raw = _read_json(root / "world.json")
        meta = _merge_world_meta(base_meta, root / "world.json")
        if world_raw is not None and "read_original_lines" in world_raw:
            read_original_lines = bool(world_raw["read_original_lines"])
        else:
            read_original_lines = meta.is_gothic_default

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
        gates = _merge_gates({}, _read_json(root / "gates.json"))
        bounty = _merge_bounty({}, _read_json(root / "bandit_bounty.json"))
        stash = _merge_stash({}, _read_json(root / "stash.json"))
        quest_rewards = _merge_quest_rewards({}, _read_json(root / "quest_rewards.json"))
        far_fight = _merge_far_fight({}, _read_json(root / "far_fight.json"))
        svm_events = _merge_svm_events({}, _read_json(root / "svm_events.json"))
        prompts = _merge_prompts({}, _read_json(root / "prompts.json"))
        _extract_persona_extras(prompts, biographies, traits, habits)

        base_voices = (
            VoicesConfig(
                hero_voice="15",
                female_indexes=("16", "17"),
                default_voice="A middle-aged man with an ordinary, slightly rough voice, speaking calmly",
                female_voice="A middle-aged woman with an ordinary, clear voice, speaking calmly",
            )
            if meta.is_gothic_default
            else VoicesConfig()
        )
        voices_config, voices = _merge_voices(
            base_voices, _read_json(root / "voices.json"), voices, biographies, traits, habits
        )

        ou_lines: dict[str, dict[str, str]] = {}
        ou_removed: set[str] = set()
        has_data_ou = _merge_ou_dir(ou_lines, root, removed=ou_removed)
        wraths = _merge_wraths({}, _read_json(root / "wraths.json"))
        story_policy = _merge_dict_ops({}, _read_json(root / "story_policy.json"))
        mod_tools = _merge_mod_tools((), _read_json_any(root / "tools.json"))
        people_raw = _read_json(root / "people.json")
        if people_raw is None and is_gothic:  # a base imported before the file appeared
            people_raw = _read_json(GAMEDATA_DIR / "people.json")
        people = _merge_people({}, people_raw)

        story_path = root / "story.json"
        story_data = _read_json(story_path) if story_path.is_file() else None
        if (patch_raw := _read_json(root / "story_patches.json")) is not None:
            story_data = merge_story_data(story_data, patch_raw)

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
            read_original_lines=read_original_lines,
            gates=gates,
            bounty=bounty,
            stash=stash,
            quest_rewards=quest_rewards,
            far_fight=far_fight,
            svm_events=svm_events,
            prompts=prompts,
            voices_config=voices_config,
            ou_lines=ou_lines,
            story_data=story_data,
            has_data_ou=has_data_ou,
            ou_removed=frozenset(ou_removed),
            wraths=wraths,
            story_policy=story_policy,
            mod_tools=mod_tools,
            people=people,
        )
        return pack._with_shared_personas().with_overlays(overlays)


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
    locations = {int(k): str(v) for k, v in (data.get("locations") or {}).items()}
    communities: dict[str, Community] = {}
    for key, spec in (data.get("communities") or {}).items():
        if not isinstance(spec, Mapping):
            continue
        if spec.get("_op") in ("remove", "disable"):
            continue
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
    return LawRules(communities=communities, report_delays=delays, fines=fines, locations=locations)


@cache
def default_law_rules() -> LawRules:
    data = _read_json(COMMUNITIES_FILE)
    if data is None:
        raise RuntimeError(f"missing built-in communities file: {COMMUNITIES_FILE}")
    return parse_law_rules(data)


@cache
def _default_world_meta() -> WorldMeta:
    base = WorldMeta(
        game_id="gothic2",
        title="Gothic II: Night of the Raven (island of Khorinis)",
        setting="in the world of Gothic II: Night of the Raven (island of Khorinis)",
        hero_intro="You are speaking to the Nameless Hero.",
        resident_fallback="a resident of Khorinis",
        world_boundary="the world of Gothic",
        is_gothic_default=True,
        killer_guilds=(9,),
        plot_npcs=(),
        freed_dialogs=(),
        special_guides={},
    )
    return _merge_world_meta(base, GAMEDATA_DIR / "world.json")


def default_world_meta() -> WorldMeta:
    return _default_world_meta()


@cache
def default_wraths() -> dict[str, dict[str, Any]]:
    return _merge_wraths({}, _read_json(GAMEDATA_DIR / "wraths.json"))


@cache
def default_story_policy() -> dict[str, Any]:
    return _merge_dict_ops({}, _read_json(GAMEDATA_DIR / "story_policy.json"))


_ACTIVE_STORY_POLICY: ContextVar[Mapping[str, Any] | None] = ContextVar(
    "gothic_ai_active_story_policy", default=None
)


def set_active_story_policy(
    policy: Mapping[str, Any] | WorldPack | None,
) -> Token[Mapping[str, Any] | None]:
    """Bind the active session's `WorldPack.story_policy` for the current async/thread context."""
    resolved: Mapping[str, Any] | None
    if isinstance(policy, WorldPack):
        resolved = policy.story_policy
    else:
        resolved = policy
    return _ACTIVE_STORY_POLICY.set(resolved)


def reset_active_story_policy(token: Token[Mapping[str, Any] | None]) -> None:
    _ACTIVE_STORY_POLICY.reset(token)


def active_story_policy(
    override: Mapping[str, Any] | WorldPack | None = None,
) -> Mapping[str, Any]:
    """Return the active WorldPack's story policy, falling back to Gothic II defaults only when unset."""
    if isinstance(override, WorldPack):
        return override.story_policy
    if override is not None:
        return override
    bound = _ACTIVE_STORY_POLICY.get()
    if bound is not None:
        return bound
    return default_story_policy()


def active_currency_item(
    override: Mapping[str, Any] | WorldPack | None = None,
) -> str:
    return str(active_story_policy(override).get("currency_item", "GOLD"))


@cache
def default_gates() -> dict[str, Any]:
    return _merge_gates({}, _read_json(GAMEDATA_DIR / "gates.json"))


@cache
def default_prompts() -> dict[str, Any]:
    return _merge_prompts({}, _read_json(GAMEDATA_DIR / "prompts.json"))


@cache
def default_voices_raw() -> dict[str, Any]:
    return _read_json(GAMEDATA_DIR / "voices.json") or {}


@cache
def default_bounty() -> dict[str, Any]:
    return _merge_bounty({}, _read_json(GAMEDATA_DIR / "bandit_bounty.json"))


@cache
def _default_world_pack() -> WorldPack:
    from . import characters

    places_data = _read_json(GAMEDATA_DIR / "places.json")
    lore_data = _read_json(GAMEDATA_DIR / "lore.json")
    cards: dict[str, Card] = {}
    biographies: dict[str, str] = {}
    voices: dict[str, str] = {}
    traits: dict[str, str] = {}
    habits: dict[str, list[Habit]] = {}
    _merge_characters(GAMEDATA_DIR / "characters.json", cards, biographies, voices, traits, habits)
    if not cards:
        cards = characters.load(GAMEDATA_DIR / "characters.json")

    gates = _merge_gates({}, _read_json(GAMEDATA_DIR / "gates.json"))
    bounty = _merge_bounty({}, _read_json(GAMEDATA_DIR / "bandit_bounty.json"))
    stash = _merge_stash({}, _read_json(GAMEDATA_DIR / "stash.json"))
    quest_rewards = _merge_quest_rewards({}, _read_json(GAMEDATA_DIR / "quest_rewards.json"))
    far_fight = _merge_far_fight({}, _read_json(GAMEDATA_DIR / "far_fight.json"))
    svm_events = _merge_svm_events({}, _read_json(GAMEDATA_DIR / "svm_events.json"))
    prompts = _merge_prompts({}, _read_json(GAMEDATA_DIR / "prompts.json"))
    _extract_persona_extras(prompts, biographies, traits, habits)
    voices_config, voices = _merge_voices(
        VoicesConfig(hero_voice="15", female_indexes=("16", "17")),
        _read_json(GAMEDATA_DIR / "voices.json"),
        voices,
        biographies,
        traits,
        habits,
    )
    return WorldPack(
        meta=_default_world_meta(),
        root=GAMEDATA_DIR,
        places_data=places_data,
        cards=cards,
        biographies=biographies,
        voices=voices,
        traits=traits,
        habits=habits,
        lore_data=lore_data,
        law=default_law_rules(),
        story_graph_path=None,
        read_original_lines=True,
        gates=gates,
        bounty=bounty,
        stash=stash,
        quest_rewards=quest_rewards,
        far_fight=far_fight,
        svm_events=svm_events,
        prompts=prompts,
        voices_config=voices_config,
        ou_lines={},
        story_data=None,
        wraths=copy.deepcopy(default_wraths()),
        story_policy=copy.deepcopy(default_story_policy()),
        mod_tools=_merge_mod_tools((), _read_json_any(GAMEDATA_DIR / "tools.json")),
        people=_merge_people({}, _read_json(GAMEDATA_DIR / "people.json")),
    )


_PACK_JSON_FILES = (
    "world.json",
    "places.json",
    "characters.json",
    "lore.json",
    "communities.json",
    "gates.json",
    "bandit_bounty.json",
    "stash.json",
    "quest_rewards.json",
    "far_fight.json",
    "svm_events.json",
    "voices.json",
    "prompts.json",
    "wraths.json",
    "story_policy.json",
    "tools.json",
    "people.json",
    "ou.json",
    "story.json",
)


def _has_pack_files(ai_dir: Path) -> bool:
    target = (
        ai_dir / "ai"
        if (ai_dir / "ai").is_dir() and not any((ai_dir / f).is_file() for f in _PACK_JSON_FILES)
        else ai_dir
    )
    return any((target / f).is_file() for f in _PACK_JSON_FILES)


def resolve_session_pack(env_pack: WorldPack | None, hello: Hello | None) -> WorldPack:
    """Pick the active WorldPack for a connected game session."""
    overlays = [Path(p) for p in (hello.ai_overlays if hello is not None else ()) if p]
    game_id = (hello.game_id if hello is not None else "").strip()
    is_gothic_id = game_id.lower() in ("", *GOTHIC_GAME_IDS)

    if hello is not None and hello.ai_pack:
        ai_dir = Path(hello.ai_pack)
        if ai_dir.is_dir():
            if is_gothic_id and not _has_pack_files(ai_dir):
                log.warning(
                    "worldpack: empty base_gothic ai_pack (%s); falling back to built-in defaults",
                    ai_dir,
                )
            else:
                log.info(
                    "worldpack: using %s (game_id=%s, overlays=%d)",
                    ai_dir, game_id or "-", len(overlays),
                )
                return WorldPack.from_dir(ai_dir, overlays=overlays, game_id=game_id)
        else:
            log.warning("worldpack: hello.ai_pack directory missing: %s", ai_dir)

    if env_pack is not None:
        return env_pack.with_overlays(overlays) if overlays else env_pack

    if hello is not None and not is_gothic_id:
        # Standalone game without an ai/ directory: do NOT leak Khorinis cards, lore, or communities.
        title = game_id.replace("_", " ").replace("-", " ").strip().title() or game_id
        empty = WorldPack(
            meta=WorldMeta(
                game_id=game_id,
                title=title,
                setting=f"in the world of {title}",
                hero_intro="You are speaking to the hero.",
                resident_fallback=f"a resident of {title}",
                world_boundary=f"the world of {title}",
                is_gothic_default=False,
                killer_guilds=(),
                plot_npcs=(),
                freed_dialogs=(),
                special_guides={},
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
    from .persona import PersonaProvider
    from .places import PlaceBook

    pack = resolve_session_pack(env_pack, hello)
    if (
        env_pack is None
        and pack.is_gothic_default
        and not pack.overlays
        and not pack.ou_lines
        and pack.root == GAMEDATA_DIR
    ):
        return pack, default_graph, default_place_book, default_personas

    place_book = (
        PlaceBook(pack.places_data)
        if pack.places_data is not None
        else (default_place_book if pack.is_gothic_default else None)
    )
    personas = PersonaProvider(
        game_dir if pack.read_original_lines else None,
        world_pack=pack,
    )
    graph = pack.load_story_graph(default_graph)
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


def _read_json_any(path: Path) -> dict[str, Any] | list[Any] | None:
    if not path.is_file():
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as err:
        log.warning("worldpack: failed reading %s: %s", path, err)
        return None
    return data if isinstance(data, (dict, list)) else None


def _merge_wraths(
    base: dict[str, dict[str, Any]],
    overlay: Mapping[str, Any] | None,
) -> dict[str, dict[str, Any]]:
    if overlay is None:
        return copy.deepcopy(base)
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    out = copy.deepcopy(base)
    for npc, raw in overlay.items():
        if npc == "_op":
            continue
        key = str(npc).upper()
        if raw is None or (isinstance(raw, Mapping) and raw.get("_op") in ("remove", "disable")):
            out.pop(key, None)
            continue
        if isinstance(raw, Mapping):
            if raw.get("_op") == "merge" and key in out:
                out[key] = _merge_dict_ops(out[key], raw)
            else:
                out[key] = _strip_op(raw)
    return out


def _merge_mod_tools(
    base: tuple[dict[str, Any], ...],
    overlay: Mapping[str, Any] | list[Any] | None,
) -> tuple[dict[str, Any], ...]:
    if overlay is None:
        return tuple(copy.deepcopy(list(base)))
    if isinstance(overlay, Mapping):
        if overlay.get("_op") in ("remove", "disable"):
            return ()
        items = overlay.get("tools", ())
    else:
        items = overlay
    by_name: dict[str, dict[str, Any]] = {
        str(t["name"]): copy.deepcopy(t)
        for t in base
        if isinstance(t, Mapping) and t.get("name")
    }
    for raw in items:
        if not isinstance(raw, Mapping) or not raw.get("name"):
            continue
        name = str(raw["name"])
        op = raw.get("_op")
        if op in ("remove", "disable"):
            by_name.pop(name, None)
            continue
        cleaned = _strip_op(raw)
        if op == "merge" and name in by_name:
            by_name[name] = _merge_dict_ops(by_name[name], cleaned)
        else:
            by_name[name] = cleaned
    return tuple(by_name.values())


def _patch_str_tuple(base: tuple[str, ...], raw: Any) -> tuple[str, ...]:
    if isinstance(raw, list):
        return tuple(str(x).upper() for x in raw)
    if isinstance(raw, Mapping):
        if "add" in raw or "remove" in raw:
            remove_set = {str(x).upper() for x in (raw.get("remove") or ())}
            add_vals = [str(x).upper() for x in (raw.get("add") or ())]
            kept = [x for x in base if x not in remove_set]
            return tuple(dict.fromkeys([*kept, *add_vals]))
        op = raw.get("_op", "merge")
        values = [str(x).upper() for x in raw.get("values", raw.get("items", ()))]
        if op in ("remove", "disable"):
            remove_set = set(values)
            return tuple(x for x in base if x not in remove_set)
        if op == "merge":
            return tuple(dict.fromkeys([*base, *values]))
        return tuple(values)
    return base


def _patch_int_tuple(base: tuple[int, ...], raw: Any) -> tuple[int, ...]:
    if isinstance(raw, list):
        return tuple(int(x) for x in raw)
    if isinstance(raw, Mapping):
        if "add" in raw or "remove" in raw:
            remove_set = {int(x) for x in (raw.get("remove") or ())}
            add_vals = [int(x) for x in (raw.get("add") or ())]
            kept = [x for x in base if x not in remove_set]
            return tuple(dict.fromkeys([*kept, *add_vals]))
        op = raw.get("_op", "merge")
        values = [int(x) for x in raw.get("values", raw.get("items", ()))]
        if op in ("remove", "disable"):
            remove_set = set(values)
            return tuple(x for x in base if x not in remove_set)
        if op == "merge":
            return tuple(dict.fromkeys([*base, *values]))
        return tuple(values)
    return base


def _strip_op(val: Any) -> Any:
    if isinstance(val, Mapping):
        return {
            sk: _strip_op(sv)
            for sk, sv in val.items()
            if sk != "_op"
            and sv is not None
            and not (isinstance(sv, Mapping) and sv.get("_op") in ("remove", "disable"))
        }
    if isinstance(val, list):
        return [_strip_op(item) for item in val]
    return copy.deepcopy(val)


def _merge_dict_ops(base: dict[str, Any], overlay: Mapping[str, Any] | None) -> dict[str, Any]:
    """Generic deterministic dict overlay supporting ``_op``: ``remove | disable | merge``."""
    if overlay is None:
        return copy.deepcopy(base)
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    out = copy.deepcopy(base)
    for k, v in overlay.items():
        if k == "_op":
            continue
        if v is None:
            out.pop(k, None)
            continue
        if isinstance(v, Mapping):
            op = v.get("_op")
            if op in ("remove", "disable"):
                out.pop(k, None)
                continue
            if op == "merge" and isinstance(out.get(k), dict):
                out[k] = _merge_dict_ops(out[k], v)
                continue
            out[k] = _strip_op(v)
            continue
        out[k] = copy.deepcopy(v)
    return out


def _residents_by_persona(ai_dirs: Sequence[Path]) -> dict[str, tuple[str, ...]]:
    """The personas that several residents of the packages have, with their ids: the game sends these ids
    (ContentRegistry::npcAiKey). Reads the data files that the manifests list, as the engine does."""
    personas: dict[str, str] = {}
    for ai_dir in ai_dirs:
        if ai_dir.name != "ai":
            continue
        manifest = _read_json(ai_dir.parent / "mod.json") or {}
        files = manifest.get("data")
        for name in files if isinstance(files, list) else ():
            npcs = (_read_json(ai_dir.parent / str(name)) or {}).get("npcs")
            for raw in npcs if isinstance(npcs, list) else ():
                if isinstance(raw, Mapping) and raw.get("id"):  # a later package replaces the resident
                    persona = "" if raw.get("disabled") else str(raw.get("ai_persona") or "")
                    personas[str(raw["id"]).upper()] = persona.upper()
    sharing: dict[str, tuple[str, ...]] = {}
    for npc, persona in personas.items():
        if persona:
            sharing[persona] = (*sharing.get(persona, ()), npc)
    return {persona: ids for persona, ids in sharing.items() if len(ids) > 1}


def _merge_people(base: Mapping[str, Any], overlay: Mapping[str, Any] | None) -> dict[str, Any]:
    """`people.json`: {"people": {"<person>": ["<script name>", ...]}}; null takes a person away."""
    raw = (overlay or {}).get("people")
    if not isinstance(raw, Mapping):
        return dict(base)
    merged = _merge_dict_ops(dict(base), raw)
    for person in [p for p, names in merged.items() if not isinstance(names, list)]:
        log.warning("people.json: %s must be a list of script names, skipped", person)
        del merged[person]
    return merged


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

    story_rules = data.get("story_rules") if isinstance(data.get("story_rules"), Mapping) else {}
    killer_raw = data.get("killer_guilds", story_rules.get("killer_guilds"))
    plot_raw = data.get("plot_npcs", story_rules.get("plot_npcs"))
    freed_raw = data.get("freed_dialogs", story_rules.get("freed_dialogs"))
    guides_raw = data.get("special_guides", story_rules.get("special_guides"))

    killer_guilds = (
        _patch_int_tuple(base.killer_guilds, killer_raw)
        if killer_raw is not None
        else base.killer_guilds
    )
    plot_npcs = _patch_str_tuple(base.plot_npcs, plot_raw) if plot_raw is not None else base.plot_npcs
    freed_dialogs = (
        _patch_str_tuple(base.freed_dialogs, freed_raw)
        if freed_raw is not None
        else base.freed_dialogs
    )
    special_guides = copy.deepcopy(base.special_guides)
    if isinstance(guides_raw, Mapping):
        for gkey, gval in guides_raw.items():
            key = str(gkey).upper()
            if isinstance(gval, Mapping) and gval.get("_op") in ("remove", "disable"):
                special_guides.pop(key, None)
            elif isinstance(gval, Mapping) and gval.get("_op") == "merge" and key in special_guides:
                special_guides[key] = _merge_dict_ops(special_guides[key], gval)
            elif isinstance(gval, Mapping):
                special_guides[key] = {sk: copy.deepcopy(sv) for sk, sv in gval.items() if sk != "_op"}

    setting = str(
        data.get("setting_en") or data.get("setting_ru") or data.get("setting") or setting_default
    )
    hero_intro = str(
        data.get("hero_intro_en") or data.get("hero_intro_ru") or data.get("hero_intro") or base.hero_intro
    )
    return WorldMeta(
        game_id=game_id,
        title=title,
        setting=setting,
        hero_intro=hero_intro,
        resident_fallback=str(
            data.get("resident_fallback_en")
            or data.get("resident_fallback_ru")
            or data.get("resident_fallback")
            or resident_default
        ),
        world_boundary=str(
            data.get("world_boundary_en")
            or data.get("world_boundary_ru")
            or data.get("world_boundary")
            or boundary_default
        ),
        is_gothic_default=is_gothic,
        killer_guilds=killer_guilds,
        plot_npcs=plot_npcs,
        freed_dialogs=freed_dialogs,
        special_guides=special_guides,
    )


def _clone_places(data: dict[str, Any] | None) -> dict[str, Any] | None:
    if data is None:
        return None
    return {
        "version": data.get("version", 2),
        "world": data.get("world", ""),
        "places": [copy.deepcopy(p) for p in data.get("places", [])],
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
        op = place.pop("_op", None)
        pid = str(place["id"]).upper()
        place["id"] = pid
        if op in ("remove", "disable"):
            if pid in by_id:
                midx = by_id[pid]
                merged["places"][midx] = {
                    "id": pid,
                    "ru": "",
                    "where_ru": "",
                    "en": "",
                    "where_en": "",
                    "_removed": True,
                }
                for wp, idx in list(merged["points"].items()):
                    if idx == midx:
                        merged["points"].pop(wp, None)
            continue
        if op == "merge" and pid in by_id and not merged["places"][by_id[pid]].get("_removed"):
            midx = by_id[pid]
            existing = copy.deepcopy(merged["places"][midx])
            for k, v in place.items():
                if k == "waypoints":
                    existing[k] = list(dict.fromkeys([*existing.get("waypoints", ()), *v]))
                else:
                    existing[k] = v
            merged["places"][midx] = existing
        elif pid in by_id:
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
        op = raw.get("_op")
        if op in ("remove", "disable"):
            cards.pop(symbol, None)
            biographies.pop(symbol, None)
            voices.pop(symbol, None)
            traits.pop(symbol, None)
            habits.pop(symbol, None)
            continue
        existing = cards.get(symbol)
        if op == "merge" and existing is not None:
            payload = {
                "npc": symbol,
                "name": str(raw.get("name", existing.name)),
                "ru": str(raw.get("ru", existing.ru)),
                "en": str(raw.get("en", existing.en)),
                "greed": int(raw.get("greed", existing.greed)),
                "honesty": int(raw.get("honesty", existing.honesty)),
                "courage": int(raw.get("courage", existing.courage)),
                "talk": int(raw.get("talk", existing.talk)),
                "pushy": int(raw.get("pushy", existing.pushy)),
                "strangers": int(raw.get("strangers", existing.strangers)),
            }
            if "lie_skill" in raw:
                if raw["lie_skill"] is not None:
                    payload["lie_skill"] = float(raw["lie_skill"])
            elif hasattr(existing, "lie_skill") and existing.lie_skill is not None:
                payload["lie_skill"] = existing.lie_skill
        else:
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
        if isinstance(bio, Mapping) and bio.get("_op") in ("remove", "disable"):
            biographies.pop(str(npc).upper(), None)
        else:
            biographies[str(npc).upper()] = str(bio)
    for npc, voice in (data.get("voices") or {}).items():
        if isinstance(voice, Mapping) and voice.get("_op") in ("remove", "disable"):
            voices.pop(str(npc).upper(), None)
        else:
            voices[str(npc).upper()] = str(voice)
    for npc, trait in (data.get("traits") or {}).items():
        if isinstance(trait, Mapping) and trait.get("_op") in ("remove", "disable"):
            traits.pop(str(npc).upper(), None)
        else:
            traits[str(npc).upper()] = str(trait)
    for npc, raw_habits in (data.get("habits") or {}).items():
        if isinstance(raw_habits, Mapping) and raw_habits.get("_op") in ("remove", "disable"):
            habits.pop(str(npc).upper(), None)
        else:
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
        "npcs": {k: [copy.deepcopy(item) for item in items] for k, items in data.get("npcs", {}).items()},
        "names": dict(data.get("names", {})),
        "names_en": dict(data.get("names_en", {})),
        "world_facts": [copy.deepcopy(item) for item in data.get("world_facts", ())],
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
        if isinstance(items, Mapping) and items.get("_op") in ("remove", "disable"):
            merged["npcs"].pop(key, None)
            continue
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


def _merge_community_spec(base: Community, spec: Mapping[str, Any]) -> Community:
    return Community(
        name=str(spec.get("name", base.name)),
        helper=str(spec.get("helper", base.helper)),
        lawkeepers=tuple(
            dict.fromkeys([*base.lawkeepers, *(str(n).upper() for n in spec.get("lawkeepers", ()))])
        ),
        guilds=tuple(dict.fromkeys([*base.guilds, *(int(g) for g in spec.get("guilds", ()))])),
        guard_guilds=tuple(
            dict.fromkeys([*base.guard_guilds, *(int(g) for g in spec.get("guard_guilds", ()))])
        ),
        npctypes=tuple(dict.fromkeys([*base.npctypes, *(int(t) for t in spec.get("npctypes", ()))])),
        exclude_npctypes=tuple(
            dict.fromkeys([*base.exclude_npctypes, *(int(t) for t in spec.get("exclude_npctypes", ()))])
        ),
        members=tuple(dict.fromkeys([*base.members, *(str(n).upper() for n in spec.get("members", ()))])),
        requires_npctype=bool(spec.get("requires_npctype", base.requires_npctype)),
        solidarity=bool(spec.get("solidarity", base.solidarity)),
    )


def _merge_law_rules(base: LawRules, overlay: dict[str, Any] | None) -> LawRules:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return LawRules(communities={}, report_delays=dict(DEFAULT_REPORT_DELAYS), fines=FineSchedule())
    parsed = parse_law_rules(overlay)
    communities = dict(base.communities)
    for key, spec in (overlay.get("communities") or {}).items():
        k = str(key)
        if not isinstance(spec, Mapping):
            continue
        op = spec.get("_op")
        if op in ("remove", "disable"):
            communities.pop(k, None)
        elif op == "merge" and k in communities:
            communities[k] = _merge_community_spec(communities[k], spec)
        elif k in parsed.communities:
            communities[k] = parsed.communities[k]
    extra_delays = {str(k): int(v) for k, v in (overlay.get("report_delays") or {}).items()}
    delays = {**base.report_delays, **extra_delays}
    fines = parsed.fines if "fines" in overlay else base.fines
    locations = {**base.locations, **parsed.locations}
    return LawRules(communities=communities, report_delays=delays, fines=fines, locations=locations)


def _normalize_gates_payload(data: Mapping[str, Any]) -> dict[str, Any]:
    """Normalize legacy flat voucher map vs structured ``gates.json`` schema."""
    known_keys = {
        "community",
        "keepers",
        "city_gate_npcs",
        "upper_gate_npcs",
        "guards",
        "city_entry_suffixes",
        "apprentices",
        "grounds",
        "vouch_observers",
        "guard_guilds",
        "vouchers",
        "_op",
    }
    if any(k in data for k in known_keys - {"_op"}):
        return {k: copy.deepcopy(v) for k, v in data.items()}
    return {"vouchers": {k: copy.deepcopy(v) for k, v in data.items() if k != "_op"}}


def _merge_gates(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    norm = _normalize_gates_payload(overlay)
    out = copy.deepcopy(base)
    for key in ("keepers", "vouchers", "grounds", "guards"):
        if key in norm and isinstance(norm[key], Mapping):
            cur = out.get(key) if isinstance(out.get(key), dict) else {}
            out[key] = _merge_dict_ops(cur, norm[key])
    if "apprentices" in norm and isinstance(norm["apprentices"], Mapping):
        cur_app = out.get("apprentices") if isinstance(out.get("apprentices"), dict) else {}
        app_ov = norm["apprentices"]
        if app_ov.get("_op") in ("remove", "disable"):
            out["apprentices"] = {}
        else:
            if "var" in app_ov:
                cur_app["var"] = str(app_ov["var"])
            if "masters" in app_ov and isinstance(app_ov["masters"], Mapping):
                cur_masters = cur_app.get("masters") if isinstance(cur_app.get("masters"), dict) else {}
                cur_app["masters"] = _merge_dict_ops(cur_masters, app_ov["masters"])
            out["apprentices"] = cur_app
    for key in ("city_gate_npcs", "upper_gate_npcs", "city_entry_suffixes", "vouch_observers"):
        if key in norm:
            out[key] = list(_patch_str_tuple(tuple(out.get(key, ())), norm[key]))
    if "guard_guilds" in norm:
        out["guard_guilds"] = list(_patch_int_tuple(tuple(out.get("guard_guilds", ())), norm["guard_guilds"]))
    if "community" in norm:
        out["community"] = str(norm["community"])
    return out


def _merge_bounty(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    out = copy.deepcopy(base)
    for k, v in overlay.items():
        if k == "_op":
            continue
        if k in ("npcs", "client", "reward", "journal", "default") and isinstance(v, Mapping):
            cur = out.get(k) if isinstance(out.get(k), dict) else {}
            out[k] = _merge_dict_ops(cur, v)
        elif k == "bandit_guilds":
            out[k] = list(_patch_int_tuple(tuple(out.get(k, ())), v))
        else:
            out[k] = copy.deepcopy(v)
    return out


def _merge_stash(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    out = copy.deepcopy(base)
    if isinstance(overlay.get("purse"), Mapping):
        cur_purse = out.get("purse") if isinstance(out.get("purse"), dict) else {}
        out["purse"] = _merge_dict_ops(
            cur_purse,
            {str(k).upper() if k != "_op" else k: v for k, v in overlay["purse"].items()},
        )
    if isinstance(overlay.get("stash"), Mapping):
        cur_stash = out.get("stash") if isinstance(out.get("stash"), dict) else {}
        for npc_raw, spec in overlay["stash"].items():
            if npc_raw == "_op":
                if spec in ("remove", "disable"):
                    cur_stash.clear()
                continue
            npc = str(npc_raw).upper()
            if isinstance(spec, Mapping):
                op = spec.get("_op")
                if op in ("remove", "disable"):
                    cur_stash.pop(npc, None)
                    continue
                items = spec.get("items", ())
                if op == "merge":
                    merged_items: dict[str, int] = {}
                    for entry in cur_stash.get(npc, ()):
                        iid = str(entry["item"]).upper()
                        merged_items[iid] = merged_items.get(iid, 0) + int(entry["count"])
                    for entry in items:
                        iid = str(entry["item"]).upper()
                        if entry.get("_op") in ("remove", "disable"):
                            merged_items.pop(iid, None)
                        else:
                            merged_items[iid] = merged_items.get(iid, 0) + int(entry["count"])
                    cur_stash[npc] = [
                        {"item": iid, "count": cnt} for iid, cnt in merged_items.items() if cnt > 0
                    ]
                else:
                    cur_stash[npc] = [
                        {"item": str(e["item"]).upper(), "count": int(e["count"])} for e in items
                    ]
            elif isinstance(spec, list):
                cur_stash[npc] = [{"item": str(e["item"]).upper(), "count": int(e["count"])} for e in spec]
        out["stash"] = cur_stash
    return out


def _merge_quest_rewards(
    base: dict[str, dict[str, int]], overlay: dict[str, Any] | None
) -> dict[str, dict[str, int]]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    out = {k: dict(v) for k, v in base.items()}
    for qvar_raw, spec in overlay.items():
        if qvar_raw == "_op":
            continue
        qvar = str(qvar_raw).upper()
        if not isinstance(spec, Mapping):
            continue
        op = spec.get("_op")
        if op in ("remove", "disable"):
            out.pop(qvar, None)
        elif op == "merge":
            cur = dict(out.get(qvar, {}))
            for item_raw, cnt in spec.items():
                if item_raw == "_op":
                    continue
                item = str(item_raw).upper()
                if cnt is None or (isinstance(cnt, Mapping) and cnt.get("_op") in ("remove", "disable")):
                    cur.pop(item, None)
                else:
                    cur[item] = int(cnt)
            out[qvar] = cur
        else:
            out[qvar] = {str(k).upper(): int(v) for k, v in spec.items() if k != "_op"}
    return out


def _merge_far_fight(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    if overlay.get("_op") == "merge" and base:
        return _merge_dict_ops(base, overlay)
    return {k: copy.deepcopy(v) for k, v in overlay.items() if k != "_op"}


def _merge_svm_events(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    if overlay.get("_op") in ("remove", "disable"):
        return {}
    return _merge_dict_ops(base, {str(k).upper() if k != "_op" else k: v for k, v in overlay.items()})


def _merge_prompts(base: dict[str, Any], overlay: dict[str, Any] | None) -> dict[str, Any]:
    if overlay is None:
        return base
    return _merge_dict_ops(base, overlay)


def _extract_persona_extras(
    prompts: Mapping[str, Any],
    biographies: dict[str, str],
    traits: dict[str, str],
    habits: dict[str, list[Habit]],
) -> None:
    if isinstance(bios := prompts.get("biographies"), Mapping):
        for npc, text in bios.items():
            if npc == "_op":
                continue
            sym = str(npc).upper()
            if text is None or (isinstance(text, Mapping) and text.get("_op") in ("remove", "disable")):
                biographies.pop(sym, None)
            else:
                biographies[sym] = str(text)
    if isinstance(tr := prompts.get("traits"), Mapping):
        for npc, text in tr.items():
            if npc == "_op":
                continue
            sym = str(npc).upper()
            if text is None or (isinstance(text, Mapping) and text.get("_op") in ("remove", "disable")):
                traits.pop(sym, None)
            else:
                traits[sym] = str(text)
    if isinstance(hb := prompts.get("habits"), Mapping):
        for npc, raw_habits in hb.items():
            if npc == "_op":
                continue
            sym = str(npc).upper()
            if raw_habits is None or (
                isinstance(raw_habits, Mapping) and raw_habits.get("_op") in ("remove", "disable")
            ):
                habits.pop(sym, None)
            elif isinstance(raw_habits, list):
                habits[sym] = [
                    Habit(str(h["text"]), str(h["state"]), h.get("waypoint"))
                    for h in raw_habits
                    if isinstance(h, Mapping) and "text" in h and "state" in h
                ]


def _merge_voices(
    base: VoicesConfig,
    overlay: dict[str, Any] | None,
    voices_map: dict[str, str],
    biographies: dict[str, str],
    traits: dict[str, str],
    habits: dict[str, list[Habit]],
) -> tuple[VoicesConfig, dict[str, str]]:
    if overlay is None:
        merged_profiles = dict(voices_map)
        return (
            VoicesConfig(
                hero_voice=base.hero_voice,
                female_indexes=base.female_indexes,
                default_voice=base.default_voice,
                female_voice=base.female_voice,
                mood_delivery=dict(base.mood_delivery),
                npc_profiles=merged_profiles,
                guild_defaults=dict(base.guild_defaults),
                voice_catalog=dict(base.voice_catalog),
            ),
            merged_profiles,
        )

    hero_voice = (
        (str(overlay["hero_voice"]) if overlay["hero_voice"] is not None else None)
        if "hero_voice" in overlay
        else base.hero_voice
    )
    female_indexes = (
        tuple(str(x) for x in overlay["female_indexes"])
        if "female_indexes" in overlay
        else base.female_indexes
    )
    default_voice = str(overlay.get("default_voice") or base.default_voice)
    female_voice = str(overlay.get("female_voice") or base.female_voice)
    mood_delivery = dict(base.mood_delivery)
    if isinstance(md := overlay.get("mood_delivery"), Mapping):
        mood_delivery = _merge_dict_ops(mood_delivery, md)

    profiles = dict(voices_map)
    raw_profiles = overlay.get("npc_profiles") or overlay.get("voices")
    if isinstance(raw_profiles, Mapping):
        profiles = _merge_dict_ops(
            profiles, {str(k).upper() if k != "_op" else k: v for k, v in raw_profiles.items()}
        )

    guild_defaults = dict(base.guild_defaults)
    if isinstance(gd := overlay.get("guild_defaults"), Mapping):
        guild_defaults = _merge_dict_ops(
            guild_defaults, {str(k).upper() if k != "_op" else k: v for k, v in gd.items()}
        )

    voice_catalog = dict(base.voice_catalog)
    if isinstance(vc := overlay.get("voice_catalog"), Mapping):
        voice_catalog = _merge_dict_ops(voice_catalog, vc)

    _extract_persona_extras(overlay, biographies, traits, habits)
    return (
        VoicesConfig(
            hero_voice=hero_voice,
            female_indexes=female_indexes,
            default_voice=default_voice,
            female_voice=female_voice,
            mood_delivery=mood_delivery,
            npc_profiles=profiles,
            guild_defaults=guild_defaults,
            voice_catalog=voice_catalog,
        ),
        profiles,
    )


def _extract_ou_text(raw_text: Any) -> str:
    if isinstance(raw_text, Mapping):
        lang = session_language()
        if isinstance(raw_text.get(lang), str):
            return raw_text[lang].strip()
        if isinstance(raw_text.get("default"), str):
            return raw_text["default"].strip()
        for val in raw_text.values():
            if isinstance(val, str):
                return val.strip()
        return ""
    return str(raw_text or "").strip()


def _merge_ou_file(
    entries: dict[str, dict[str, str]],
    path: Path,
    *,
    removed: set[str] | None = None,
) -> bool:
    data = _read_json(path)
    if data is None:
        return False
    if data.get("_op") in ("remove", "disable"):
        if removed is not None:
            removed.update(entries.keys())
        entries.clear()
        return True

    if isinstance(ou_arr := data.get("ou"), list):
        for item in ou_arr:
            if not isinstance(item, Mapping):
                continue
            raw_id = str(item.get("id") or "").strip()
            audio = str(item.get("audio") or "").strip()
            if raw_id:
                key = raw_id.split(":", 1)[-1].upper()
            elif audio:
                stem = audio.rsplit(".", 1)[0] if audio.upper().endswith((".WAV", ".OGG")) else audio
                key = stem.upper()
            else:
                key = ""
            if not key:
                continue
            op = item.get("_op")
            if op in ("remove", "disable"):
                entries.pop(key, None)
                if removed is not None:
                    removed.add(key)
                continue
            if removed is not None:
                removed.discard(key)
            text = _extract_ou_text(item.get("text"))
            speaker = str(item.get("speaker") or "").upper()
            voice = str(item.get("voice") or "")
            if op == "merge" and key in entries:
                cur = dict(entries[key])
                if "text" in item:
                    cur["text"] = text
                if "speaker" in item:
                    cur["speaker"] = speaker
                if "voice" in item:
                    cur["voice"] = voice
                if "audio" in item:
                    cur["audio"] = audio
                entries[key] = cur
            else:
                entries[key] = {"text": text, "speaker": speaker, "voice": voice, "audio": audio}

    raw_map = (
        data.get("lines")
        if isinstance(data.get("lines"), Mapping)
        else {k: v for k, v in data.items() if k not in ("version", "format", "ou", "_op")}
    )
    for raw_key, val in raw_map.items():
        key = str(raw_key).upper()
        if val is None:
            entries.pop(key, None)
            if removed is not None:
                removed.add(key)
            continue
        if isinstance(val, Mapping):
            op = val.get("_op")
            if op in ("remove", "disable"):
                entries.pop(key, None)
                if removed is not None:
                    removed.add(key)
                continue
            if removed is not None:
                removed.discard(key)
            text = _extract_ou_text(val.get("text"))
            speaker = str(val.get("speaker") or "").upper()
            voice = str(val.get("voice") or "")
            audio = str(val.get("audio") or "")
            if op == "merge" and key in entries:
                cur = dict(entries[key])
                if "text" in val:
                    cur["text"] = text
                if "speaker" in val:
                    cur["speaker"] = speaker
                if "voice" in val:
                    cur["voice"] = voice
                if "audio" in val:
                    cur["audio"] = audio
                entries[key] = cur
            else:
                entries[key] = {"text": text, "speaker": speaker, "voice": voice, "audio": audio}
        elif isinstance(val, str):
            if removed is not None:
                removed.discard(key)
            entries[key] = {"text": val.strip(), "speaker": "", "voice": "", "audio": ""}
    return True


def _merge_ou_dir(
    entries: dict[str, dict[str, str]],
    dir_path: Path,
    *,
    removed: set[str] | None = None,
) -> bool:
    has_data_ou = False
    if dir_path.name == "ai":
        has_data_ou |= _merge_ou_file(entries, dir_path.parent / "data" / "ou.json", removed=removed)
    has_data_ou |= _merge_ou_file(entries, dir_path / "data" / "ou.json", removed=removed)
    _merge_ou_file(entries, dir_path / "ou.json", removed=removed)
    return has_data_ou


def merge_story_data(base: dict[str, Any] | None, overlay: Mapping[str, Any] | None) -> dict[str, Any]:
    """Merge base ``story.json`` with an overlay ``story.json`` or ``story_patches.json`` by ID."""
    if overlay is None:
        return copy.deepcopy(base) if base is not None else {
            "version": 1, "nodes": [], "functions": {}, "instances": {}, "vars": {}, "quests": [],
        }
    merged: dict[str, Any] = (
        copy.deepcopy(base)
        if base is not None
        else {
            "version": int(overlay.get("version", 1)),
            "nodes": [],
            "functions": {},
            "instances": {},
            "vars": {},
            "quests": [],
        }
    )
    if "version" in overlay:
        merged["version"] = int(overlay["version"])

    # 1. Nodes (list keyed by "id")
    nodes_by_id: dict[str, dict[str, Any]] = {
        str(n["id"]): dict(n) for n in merged.get("nodes", []) if isinstance(n, Mapping) and "id" in n
    }
    removed_nodes: set[str] = set()
    for raw in overlay.get("nodes") or ():
        if not isinstance(raw, Mapping) or "id" not in raw:
            continue
        nid = str(raw["id"])
        op = raw.get("_op")
        if op == "remove":
            nodes_by_id.pop(nid, None)
            removed_nodes.add(nid)
            continue
        if op == "disable":
            if nid in nodes_by_id:
                node = dict(nodes_by_id[nid])
                node["condition"] = ["int", 0]
                node["lifted"] = True
                nodes_by_id[nid] = node
            continue
        clean = {k: copy.deepcopy(v) for k, v in raw.items() if k != "_op"}
        if op == "merge" and nid in nodes_by_id:
            existing = dict(nodes_by_id[nid])
            for k, v in clean.items():
                if k in ("writes", "reads", "knows", "parents") and isinstance(v, list):
                    existing[k] = list(dict.fromkeys([*existing.get(k, ()), *v]))
                else:
                    existing[k] = v
            nodes_by_id[nid] = existing
        else:
            nodes_by_id[nid] = clean
    merged["nodes"] = list(nodes_by_id.values())

    # 2. Functions (dict keyed by function name; also tolerates list of {"name": ...})
    raw_funcs = merged.get("functions", {})
    if isinstance(raw_funcs, list):
        functions: dict[str, Any] = {
            str(item["name"]): {k: v for k, v in item.items() if k != "name"}
            for item in raw_funcs
            if isinstance(item, Mapping) and "name" in item
        }
    elif isinstance(raw_funcs, Mapping):
        functions = dict(raw_funcs)
    else:
        functions = {}
    ov_funcs = overlay.get("functions")
    if isinstance(ov_funcs, list):
        ov_funcs = {
            str(item["name"]): {k: v for k, v in item.items() if k != "name"}
            for item in ov_funcs
            if isinstance(item, Mapping) and "name" in item
        }
    merged["functions"] = _merge_dict_ops(functions, ov_funcs if isinstance(ov_funcs, Mapping) else None)

    # 3. Instances (dict keyed by instance symbol; also tolerates list of {"name": ...})
    raw_inst = merged.get("instances", {})
    if isinstance(raw_inst, list):
        instances: dict[str, Any] = {
            str(item["name"]): item.get("kind", "npc")
            for item in raw_inst
            if isinstance(item, Mapping) and "name" in item
        }
    elif isinstance(raw_inst, Mapping):
        instances = dict(raw_inst)
    else:
        instances = {}
    ov_inst = overlay.get("instances")
    if isinstance(ov_inst, list):
        ov_inst = {
            str(item["name"]): (
                {"_op": item["_op"]} if item.get("_op") in ("remove", "disable") else item.get("kind", "npc")
            )
            for item in ov_inst
            if isinstance(item, Mapping) and "name" in item
        }
    if isinstance(ov_inst, Mapping):
        for k, v in ov_inst.items():
            if v is None or (isinstance(v, Mapping) and v.get("_op") in ("remove", "disable")):
                instances.pop(str(k), None)
            else:
                instances[str(k)] = str(v)
    merged["instances"] = instances

    # 4. Vars (dict keyed by var name -> {readers, writers, others})
    vars_map: dict[str, dict[str, list[str]]] = {
        str(k): {
            "readers": [x for x in (v.get("readers") or ()) if x not in removed_nodes],
            "writers": [x for x in (v.get("writers") or ()) if x not in removed_nodes],
            "others": [x for x in (v.get("others") or ()) if x not in removed_nodes],
        }
        for k, v in (merged.get("vars") or {}).items()
    }
    for k, v in (overlay.get("vars") or {}).items():
        vname = str(k)
        if v is None or (isinstance(v, Mapping) and v.get("_op") in ("remove", "disable")):
            vars_map.pop(vname, None)
            continue
        if not isinstance(v, Mapping):
            continue
        op = v.get("_op", "merge")
        if op == "merge" and vname in vars_map:
            cur = vars_map[vname]
            for bucket in ("readers", "writers", "others"):
                cleaned = [x for x in (v.get(bucket) or ()) if x not in removed_nodes]
                cur[bucket] = list(dict.fromkeys([*cur.get(bucket, ()), *cleaned]))
        else:
            vars_map[vname] = {
                "readers": [x for x in (v.get("readers") or ()) if x not in removed_nodes],
                "writers": [x for x in (v.get("writers") or ()) if x not in removed_nodes],
                "others": [x for x in (v.get("others") or ()) if x not in removed_nodes],
            }
    merged["vars"] = vars_map

    # 5. Quests (list keyed by "var")
    quests_by_var: dict[str, dict[str, Any]] = {}
    for q in merged.get("quests") or ():
        if not isinstance(q, Mapping) or "var" not in q:
            continue
        qcopy = copy.deepcopy(dict(q))
        for bucket in ("running", "success", "failed", "obsolete", "other"):
            qcopy[bucket] = [x for x in (qcopy.get(bucket) or ()) if x not in removed_nodes]
        quests_by_var[str(q["var"])] = qcopy

    for raw_q in overlay.get("quests") or ():
        if not isinstance(raw_q, Mapping) or "var" not in raw_q:
            continue
        qvar = str(raw_q["var"])
        op = raw_q.get("_op")
        if op in ("remove", "disable"):
            quests_by_var.pop(qvar, None)
            continue
        if (op == "merge" or op is None) and qvar in quests_by_var:
            cur_q = quests_by_var[qvar]
            if "topics" in raw_q and isinstance(raw_q["topics"], list):
                topics_by_id = {
                    str(t["topic"]): dict(t) for t in (cur_q.get("topics") or ()) if isinstance(t, Mapping)
                }
                for t in raw_q["topics"]:
                    if isinstance(t, Mapping) and "topic" in t:
                        topics_by_id[str(t["topic"])] = dict(t)
                cur_q["topics"] = list(topics_by_id.values())
            for bucket in ("running", "success", "failed", "obsolete", "other"):
                if bucket in raw_q:
                    cleaned = [x for x in (raw_q.get(bucket) or ()) if x not in removed_nodes]
                    cur_q[bucket] = list(dict.fromkeys([*cur_q.get(bucket, ()), *cleaned]))
        else:
            quests_by_var[qvar] = {
                "var": qvar,
                "topics": copy.deepcopy(list(raw_q.get("topics") or ())),
                "running": [x for x in (raw_q.get("running") or ()) if x not in removed_nodes],
                "success": [x for x in (raw_q.get("success") or ()) if x not in removed_nodes],
                "failed": [x for x in (raw_q.get("failed") or ()) if x not in removed_nodes],
                "obsolete": [x for x in (raw_q.get("obsolete") or ()) if x not in removed_nodes],
                "other": [x for x in (raw_q.get("other") or ()) if x not in removed_nodes],
            }
    merged["quests"] = list(quests_by_var.values())
    return merged

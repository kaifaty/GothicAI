"""Core game <-> AI server protocol versions, base models, world state, and NPC actions.

Mirrors OpenGothic/ai_bridge. Positions are in Gothic units (centimetres).
Paired sessions use the shared Khorinis origin for AI snapshots and place commands.
"""

from __future__ import annotations

from typing import Any, Literal

from pydantic import BaseModel, ConfigDict, Field, model_validator

# v10: deals, v11: what npc's perceive, v12: when and where (memory of the seen), v13: the necromancer's
# answer (raise_dead), v14: sounds at once (say.filler), v15: npc to npc (say.to, give, arrival),
# v16: opt-in passive numeric body observations (independently versioned schema), v17: contracts (hero_kill),
# v18: what npc's see of whom (att, from_hero...), v20: an npc calls its fight off (story_effect calm),
# v21: wolves hear the hero (beasts, beast), v22: things lying about (npc_view items, take_item; follow has
# no time limit unless asked), v23: programs in the story graph (graph_patch program, add_node.program,
# story_program), v24: choices in the director's dialogs (steps choice, clear_choices; debug choices, talk,
# menu, menu_pick), v25: story_program.own (the scripts' program under the director's), v26: the director's
# lines in the npc's voice (line_voice).
PROTOCOL_VERSION = 69

WORLDPACK_PROTOCOL = 68  # hello.game_id, hello.ai_pack and hello.ai_overlays

MODKIT_PROTOCOL = 66  # mod_catalog, mod_fact and mod item metadata in snapshot

NOISE_PROTOCOL = 36  # npc_event noise and npc_act investigate

TRACE_PROTOCOL = 37  # visible physical traces and game time on noise events

PACE_PROTOCOL = 38  # go_to_waypoint.pace: a guide keeps the hero's pace; start_activity.place

ERRAND_PROTOCOL = 39  # inventory items' `mission`; story_effect give to another npc (errands.py)

BROKEN_TRACE_PROTOCOL = 40  # visible debris, with the time of breakage kept in the engine and save

BODY_CONTROL_PROTOCOL = 41  # shared body authority and combat API (body_acquire, body_action, ...)

CRIME_PROTOCOL = 42  # raw hero deeds, ownership, engine perception recipients and pickpocket evidence

FIGHT_REACTION_PROTOCOL = 43  # Look.combat_target/fighting, npc_threat, immediate fight/flee with own SVM

CRIME_REACT_PROTOCOL = 44  # independently held hero deeds, their ids, and vanilla fight reasons

CRIME_MEET_PROTOCOL = 46  # deeds switch also holds room entry; rule verdicts need no body action

NPC_CRIME_PROTOCOL = 47  # marked NPC theft/attack and separate npc_deed snapshots

NPC_FAR_PROTOCOL = 48  # story_effect chest_take: a checked chest-to-self transfer without a body action

BODY_TRACE_PROTOCOL = 58  # a dead person is a trace: npc_view.traces kind body with the dead npc's id

NPC_FAR_FIGHT_PROTOCOL = 59  # story_effect knockout/wound: nonlethal outcomes outside simulation

BLOOD_TRACE_PROTOCOL = 60  # blood on the ground is a trace: npc_view.traces kind blood (engine [GAME] blood)


# trace kinds newer than the traces themselves, and the protocol that brought each
TRACE_KINDS_SINCE = {
    "broken": BROKEN_TRACE_PROTOCOL,
    "body": BODY_TRACE_PROTOCOL,
    "blood": BLOOD_TRACE_PROTOCOL,
}


def trace_supported(kind: str, protocol: int | None) -> bool:
    """Whether a peer of this protocol (None: unknown, a test) sends traces of this kind."""
    return protocol is None or protocol >= TRACE_KINDS_SINCE.get(kind, TRACE_PROTOCOL)


class _GameMessage(BaseModel):
    model_config = ConfigDict(extra="ignore", frozen=True)


class BodyNet(_GameMessage):
    loaded: bool
    checkpoint_sha256: str | None = None
    error: str | None = None


class Hello(_GameMessage):
    type: Literal["hello"]
    protocol: int
    client: str
    codepage: str
    body_net: BodyNet | None = None
    game_id: str = ""
    ai_pack: str = ""
    ai_overlays: list[str] = Field(default_factory=list)


class SvmLine(_GameMessage):
    """A suppressed human SVM line, offered to the server without a required reply."""

    type: Literal["svm_line"]
    id: str
    npc: str
    svm: str
    text: str
    target: str | None = None
    overlay: bool


class CombatHit(_GameMessage):
    """Actual health lost in a nearby fight (v51), after damage and knockdown/death."""

    type: Literal["combat_hit"]
    npc: str
    by: str
    damage: int = Field(gt=0)
    hp: int
    hp_max: int
    down: bool
    dead: bool
    kind: Literal["melee", "ranged", "spell"]


class WorldLoaded(_GameMessage):
    type: Literal["world_loaded"]
    world: str


class Loading(_GameMessage):
    """A world is being loaded (new game, save game or a world change); npc's were released."""

    type: Literal["loading"]


SessionReason = Literal["new_game", "load", "connect"]


class Session(_GameMessage):
    """The line of play the game is on. A new game and every load start a new `branch`; a load
    branches off `parent` at `parent_seq` (the memory head written into the save)."""

    type: Literal["session"]
    branch: str
    parent: str | None = None
    parent_seq: int = 0
    reason: SessionReason = "connect"


class Saved(_GameMessage):
    """The game was saved with this memory head in it."""

    type: Literal["saved"]
    branch: str
    seq: int


class Attached(_GameMessage):
    type: Literal["attached"]
    npc: str
    name: str


class Detached(_GameMessage):
    type: Literal["detached"]
    npc: str
    reason: str


class Result(_GameMessage):
    type: Literal["result"]
    req: str
    ok: bool
    error: str | None = None
    value: Any = None  # debug commands: what was asked for (dialogs, a computed expression)


ActionStatus = Literal["done", "failed", "timeout", "cancelled", "rejected"]


class ActionResult(_GameMessage):
    type: Literal["action_result"]
    id: str
    npc: str
    status: ActionStatus
    detail: str | None = None
    distance: float | None = None

    @property
    def ok(self) -> bool:
        return self.status == "done"


class WorldInfo(_GameMessage):
    name: str
    day: int
    hour: int
    minute: int


class ItemPropsSnap(_GameMessage):
    """v66: per-instance mod item properties carried in inventory snapshots."""

    quality: float | None = None
    durability: float | None = None
    max_durability: float | None = None
    temperature: float | None = None
    unique: bool = False


class InventoryItem(_GameMessage):
    item: str  # script symbol or canonical item id
    name: str
    count: int
    value: int | None = None  # v67: base item value in gold per unit
    equipped: bool = False
    mission: bool = False  # v39: a mission item (ITEM_MISSION), never given from one npc to another
    canonical_id: str | None = None  # v66: canonical mod item id ("mod:item")
    uid: int | None = None  # v66: persistent ItemUid
    props: ItemPropsSnap | None = None  # v66: dynamic instance properties
    ai_tags: list[str] = Field(default_factory=list)  # v66: semantic AI tags from mod archetype


class NpcState(_GameMessage):
    id: str
    name: str
    pos: tuple[float, float, float]
    rot: float
    hp: int
    hp_max: int
    busy: bool
    animations: str = ""  # v52: native animation names, including transitions
    action: str | None = None
    following: bool = False
    gaze: str | None = None  # v27: whom its eyes are on (an npc id, PLAYER), none: nobody
    waypoint: str | None = None
    nearest_waypoint: str | None = None
    inventory: list[InventoryItem] = Field(default_factory=list)


class PlayerState(_GameMessage):
    name: str
    animations: str = ""
    kneeling: bool = False
    pos: tuple[float, float, float]
    # v32: where he faces on the ground (x, z), ahead of him and to his right as the screen shows it
    ahead: tuple[float, float] | None = None
    right: tuple[float, float] | None = None
    distance: float
    guild: int = 0
    hp: int | None = None
    hp_max: int | None = None
    armor: str | None = None
    melee: str | None = None
    ranged: str | None = None
    # v66: mod & custom-prop items carried by hero
    mod_items: list[InventoryItem] = Field(default_factory=list)


class NearbyNpc(_GameMessage):
    id: str
    name: str
    distance: float
    guild: int = 0
    dead: bool = False


class WaypointRef(_GameMessage):
    name: str
    distance: float


class Snapshot(_GameMessage):
    type: Literal["snapshot"]
    t: int
    world: WorldInfo
    region_changed: bool = False  # v69: seamless crossing, same session and roster
    npc: NpcState
    player: PlayerState | None = None
    nearby_waypoints: list[WaypointRef] = Field(default_factory=list)
    nearby_npcs: list[NearbyNpc] = Field(default_factory=list)


class Perception(_GameMessage):
    type: Literal["perception"]
    npc: str
    perc: str
    other: str
    distance: float
    victim: str | None = None


class Pong(_GameMessage):
    type: Literal["pong"]
    req: str = ""


class FollowEnded(_GameMessage):
    """The npc stopped following: `stopped`/`replaced` by a command, or on its own
    (`target_gone`, `target_too_far`, `timeout`); then the game hands it back to its routine."""

    type: Literal["follow_ended"]
    npc: str
    reason: str


BeastState = Literal["threaten", "attack", "listen", "calm", "flee", "fight", "routine"]


class BeastEntry(_GameMessage):
    id: str  # its symbol and a number of this session ("WOLF#3"): wolves share their symbols
    name: str
    distance: float  # to the hero, cm
    state: BeastState  # what it does about the hero; fight: with someone else
    hp: int = 0
    hp_max: int = 0
    focus: bool = False  # the hero looks at it
    sitting: bool = False  # calm and sure of him
    hit_ms: int | None = None  # since the hero hit it last
    tolerant: bool = False  # it lets him be (after a calm or a flight)


class Beasts(_GameMessage):
    """Wolves within 25 m of the hero, twice a second while there are any, one empty list after (v21,
    docs/beasts.md). `hero_weapon`: what he holds ready (none, fists, melee, ranged, magic)."""

    type: Literal["beasts"]
    t: int
    hero_weapon: str = "none"
    wolves: list[BeastEntry]


class BeastEvent(_GameMessage):
    """What the game ended itself (v21): `listen_over` (close: he came too near, it attacks; left; time)
    and `calm_over` (left, time: it lets him be a while) or `calm_broken` (close, hit: it attacks; dead)."""

    type: Literal["beast_event"]
    npc: str
    kind: Literal["listen_over", "calm_over", "calm_broken"]
    detail: str = ""


NpcActivity = Literal["routine", "attached", "dialog", "fight", "body", "down"]


class RosterEntry(_GameMessage):
    id: str
    name: str
    guild: int = 0
    distance: float  # to the player, cm
    in_view: bool = False  # on the player's screen
    # v30: how far the player's voice goes to it, cm: `distance` with nothing between them, else round the
    # rock or the wall along the waynet (never through it); 20000 when that is longer than 100 m
    heard: float | None = None
    activity: NpcActivity = "routine"
    state: str = ""  # v7: the script state it is in, e.g. ZS_SIT_BENCH
    moving: bool = False  # v7: walking or running

    @property
    def earshot(self) -> float:
        """How far the player's words go to it: `heard`, or `distance` from a bridge before v30."""
        return self.distance if self.heard is None else self.heard


class NpcRoster(_GameMessage):
    """People within ~60 m of the player, twice a second (v5). Npc's missing from a full roster are gone
    (out of range or out of the world); monsters are never listed."""

    type: Literal["npc_roster"]
    t: int
    npcs: list[RosterEntry]
    full: bool = True
    hour: int | None = None  # game time
    minute: int | None = None


class ItemRef(_GameMessage):
    item: str  # script symbol
    name: str


Attitude = Literal["hostile", "angry", "neutral", "friendly"]

Side = Literal["ahead", "left", "right", "behind"]


class Look(_GameMessage):
    """What an npc can tell of someone it sees (v11): who it is (shown name and guild, for the server to
    decide whether the npc knows it), what it does and looks like."""

    id: str
    name: str
    kind: Literal["human", "monster", "body"] = "human"
    guild: int = 0
    distance: float
    state: str = ""  # its script state, e.g. ZS_SIT_BENCH
    body: str = "stand"  # stand, walk, run, swim, sit, lie, mob, item, down, dead
    moving: bool = False
    weapon: str = "none"  # none, fists, melee, ranged, magic (drawn)
    faces_you: bool = False
    hurt: bool = False  # below half its health
    armor: ItemRef | None = None
    in_hands: ItemRef | None = None
    talking_to: str | None = None
    waypoint: str | None = None  # a person's nearest waypoint (v12): where it was seen
    # v18: how it treats the viewer and the hero (hostile, angry, neutral, friendly), where it is from the
    # hero as he faces (ahead, left, right, behind; left and right as on his screen) and how far from him
    att: Attitude | None = None
    att_hero: Attitude | None = None
    from_hero: Side | None = None
    hero_cm: float | None = None
    noticed: bool = False  # v18: close by, out of the viewer's field of view: it notices it all the same
    combat_target: str | None = None  # v43: native combat target, distinct from the hero's focus
    fighting: bool = False  # v43: native attack state, including approach before the first blow


class HeroLook(Look):
    seen: bool = False  # in its field of view and not behind a wall; it hears him anyway
    focus: str | None = None  # v18: whom the hero looks at (his focus), an npc id


class GroundItem(_GameMessage):
    """A thing lying about that the npc sees (v22): in its field of view and not behind a wall, or right by
    it; within 15 m."""

    item: str  # the scripts' instance, what take_item takes
    name: str
    count: int = 1
    distance: float = 0  # cm from the npc
    hero_cm: float | None = None
    from_hero: Side | None = None


class Trace(_GameMessage):
    """A visible physical trace (v37). Its originator remains private to the engine and save."""

    id: str  # stable across saves; identifies the trace, not its originator
    kind: Literal["arrow", "moved", "tilted", "broken", "body", "blood"]
    # arrow, table, barrel, ...; broken: a full description, e.g. «обломки ящика»; body: the dead's name;
    # blood (v60): «кровь» or «лужа крови», stains within 2 m of one another as one trace
    name: str
    waypoint: str | None = None  # nearest waypoint to the trace
    distance: float = 0  # cm from the npc
    hero_cm: float | None = None
    from_hero: Side | None = None
    # game minutes since appearance (body: since death; blood: since its freshest stain); unknown in
    # legacy saves
    age: int | None = Field(default=None, ge=0)
    npc: str | None = None  # v58 body: the dead npc's id, as `Look.id` has it; not who killed him


class NpcView(_GameMessage):
    """What an npc perceives (v11): where it is, what it does, the hero, whom it sees (the nearest first).
    Sight is the engine's own (the head's field of view and a ray), within the npc's senses range."""

    npc: str
    name: str
    waypoint: str | None = None
    nearest_waypoint: str | None = None
    indoors: bool = False
    room_guild: int | None = None  # whose room it is in (the scripts' guilds), indoors only
    state: str = ""
    senses_range: float = 0  # v52: native perception radius, cm
    theft_ready: bool | None = None  # v44: initialized native ASSESSTHEFT callback, for scene setup
    theft_range: float | None = None  # v48: native ASSESSTHEFT range, cm; also available outside AiNormal
    others_damage_ready: bool | None = None  # v47: initialized native ASSESSOTHERSDAMAGE callback
    others_damage_range: float | None = None  # v47: native range of that perception, cm
    body: str = "stand"
    mob: str | None = None  # what it uses: a bench, an anvil
    weapon: str = "none"
    in_hands: ItemRef | None = None
    hp: int = 0
    hp_max: int = 0
    time: int | None = None  # the game's clock (v12): minutes since the first day began
    hero: HeroLook | None = None
    sees: list[Look] = Field(default_factory=list)
    items: list[GroundItem] = Field(default_factory=list)  # v22: things lying about, the nearest first
    traces: list[Trace] = Field(default_factory=list)  # v37: visible physical traces, up to six within 15 m


class NpcViews(_GameMessage):
    """Once a second, what the npc's nearest to the player perceive (v11)."""

    type: Literal["npc_views"]
    t: int
    views: list[NpcView]


class NpcEvent(_GameMessage):
    """Something an npc that is not under control noticed (v5, threats from others since v6).

    About the player: came close, entered its room, gave an item, drew a weapon (`weapon_drawn`), aimed
    at it with a weapon (`threatened`), stole, cast a spell, attacked or killed (`detail`: whom).
    Threats from others (`other` is their script symbol, `other_name` the shown name): a monster it
    senses (`monster_near`), a monster attacking it or someone near (`monster_attack`, `detail`: "you"
    or the victim), an npc attacking it (`npc_attack`), someone attacking the hero (`hero_attacked`).
    v43: `npc_threat` — a hostile armed npc approaching it before contact, including a listening npc
    whose body the server must release before reacting; `other` identifies that attacker.
    The end of it: a monster killed (`monster_killed`; `other` is the killer, the npc itself too, `victim`
    the monster's symbol, `detail` its name).
    Noise (v36): `at` is the impact point in cm, `place` its nearest waypoint (named by the server's
    place book), `loudness` the source volume 0..1, `source` what struck. `distance` is to the impact,
    and `other`/`other_name` are supplied only when the npc saw the culprit before turning to the sound.
    Other events measure `distance` to `other`. The engine's own perceptions still run."""

    type: Literal["npc_event"]
    npc: str
    kind: str
    other: str = "PLAYER"
    other_name: str | None = None
    distance: float | None = None
    detail: str | None = None
    victim: str | None = None  # monster_killed: the dead monster's symbol
    at: tuple[float, float, float] | None = None  # noise: impact point, cm
    place: str | None = None  # noise: nearest waypoint, resolved through PlaceBook
    loudness: float | None = None  # noise: source volume, 0..1
    source: str | None = None  # noise: table, barrel, cup, body, ...
    time: int | None = None  # v37 noise: game minutes since the first day began

    @model_validator(mode="before")
    @classmethod
    def unknown_noise_culprit(cls, value: Any) -> Any:
        # Older events omit `other` to mean PLAYER. A sound never implies who made it.
        if isinstance(value, dict) and value.get("kind") == "noise" and "other" not in value:
            return {**value, "other": ""}
        return value


class NpcIdle(_GameMessage):
    """A soft action (`npc_act`) is over (v5): a good moment to decide what the npc does next.
    `reason`: done (its AI queue ran empty), gone (down, removed, taken over), timeout, arrived (v15: a
    `start_activity` with `arrive` got there) or failed (v15: a `give` that could not be done, `detail`
    says why); interrupted (v36: investigation gave way to combat or dialogue)."""

    type: Literal["npc_idle"]
    npc: str
    act: str | None = None
    reason: str | None = None
    detail: str | None = None  # v15: why it failed


class NpcActResult(_GameMessage):
    """Reply to `npc_act`: queued into the npc's AI queue, or rejected (busy, down, unknown...)."""

    type: Literal["npc_act_result"]
    id: str
    npc: str
    status: Literal["queued", "rejected"]
    detail: str | None = None
    action: str | None = None  # v36: identifies the command whose lifecycle this receipt starts


class PerceptionHeld(_GameMessage):
    """A held threat (v6), hero deed (v44), hero room entry (v46) or bandit sighting (v49).

    `deed` links deed rules to the subsequent HeroDeed; room entry has no deed id.
    `bandit_enemy`: a hostile human bandit sees the hero or a party member; `party_enemy`: an
    unowned party member sees a hostile human bandit. These kinds have no deed id.

    The server answers `hold_verdict`; without one the scripts get it after 0.6 s.
    A `parley` verdict swallows this sighting and repeats of the same npc/other pair for `ms`;
    after the lease expires, the next sighting creates a new hold.
    """

    type: Literal["perception_held"]
    hold: str
    npc: str
    kind: str
    other: str
    other_name: str | None = None
    distance: float | None = None
    detail: str | None = None
    deed: str | None = None


class RoutineEntry(_GameMessage):
    start: str  # "HH:MM" game time
    end: str
    state: str  # script state, e.g. ZS_SIT_BENCH
    waypoint: str


class RoutineInfo(_GameMessage):
    """An npc's daily routine (v6), the answer to `routine`: its entries, the routine variants the scripts
    have for it (`set_routine` names, e.g. START, GUIDE) and the script state it is in now."""

    type: Literal["routine"]
    req: str = ""
    npc: str
    current: str = ""
    entries: list[RoutineEntry] = Field(default_factory=list)
    routines: list[str] = Field(default_factory=list)
    event_activities: list[str] | None = None  # v65: missing on older bridges; empty when none are available
    error: str | None = None


ActionType = Literal[
    "go_to_waypoint",  # v38: args.pace run, walk or hero (keeps his: a guide ahead of him, guide.py)
    "go_to_npc",
    "turn_to",
    "play_ani",
    "wait",
    "stop",
    "follow",
    "give_item",
    "take_item",  # v22: walk up to the nearest thing of args.item lying about (within 20 m) and pick it up
    # v28: walk up to its chest args.chest, open it, take out args.take and put in args.put ([{item, count}]),
    # close it; `detail`: what moved, "took=ITEM:N,…;put=ITEM:N,…"
    "use_chest",
    "return_to_routine",
    "fight",  # v6: the game's own combat (ZS_ATTACK) against args.npc, then control comes back
    "flee",  # v6: the game's own fleeing (ZS_FLEE) from args.npc
    "draw_weapon",  # v6: args.kind melee|ranged (default: what the npc has)
    "remove_weapon",  # v6
    "say_svm",  # v6: the npc's own recorded line, args.svm; args.overlay: said on the move
    "debug_add_item",  # game must run with -devmode
]


class _Command(BaseModel):
    model_config = ConfigDict(extra="forbid", frozen=True)

    def to_json(self) -> str:
        return self.model_dump_json(exclude_none=True)


class SvmModeCmd(_Command):
    type: Literal["svm_mode"] = "svm_mode"
    replace: bool


class AttachCmd(_Command):
    type: Literal["attach"] = "attach"
    req: str
    npc: str


class DetachCmd(_Command):
    type: Literal["detach"] = "detach"
    req: str
    npc: str


class ActionCmd(_Command):
    type: Literal["action"] = "action"
    id: str
    npc: str
    action: ActionType
    args: dict[str, Any] = Field(default_factory=dict)


NpcActType = Literal[
    "say_svm",
    "turn_to",
    "look_at",
    "play_ani",
    "go_to_npc",
    "turn_away",
    "fight",  # v6: ZS_ATTACK against args.npc; npc_idle when the npc leaves that state
    "steal",  # v47: chest|item, what, count, deed=true; native walk/open/take, then npc_deed
    "flee",  # v6: ZS_FLEE from args.npc
    "draw_weapon",  # v6
    "remove_weapon",  # v6
    # v6: args.state (ZS_*), args.waypoint, args.minutes of game time; then the routine. v15: with
    # args.arrive npc_idle "arrived" once it is within args.radius (cm, 500) of the waypoint in that state.
    # v38: args.place puts it there at once (the clock leapt: the hero slept, meetings.py)
    "start_activity",
    "set_routine",  # v6: args.name, e.g. START (Rtn_START_<id>), effective at once
    "give",  # v15: args.npc, args.item, args.count: to another npc; npc_idle done or failed
    "investigate",  # v36: args.at xyz cm, args.ms scanning time; then back to the routine
]

BeastDo = Literal["listen", "calm", "flee", "attack", "resume"]


class BeastCmd(_Command):
    """The server's word on a wolf (v21): `listen` — it waits for the hero's words (`ms`, 6 s by default,
    15 s at most), `calm` — it lets him pass (`ms`, 2 min at most; `sit`: it sits down while he keeps his
    distance), `flee` — it runs from him, `attack` — it attacks him now, `resume` — back to its scripts.
    The game answers `result`."""

    type: Literal["beast"] = "beast"
    req: str
    npc: str
    do: BeastDo
    ms: int | None = None
    sit: bool | None = None


class RoutineCmd(_Command):
    """Ask for an npc's daily routine (v6); the game answers `routine`."""

    type: Literal["routine"] = "routine"
    req: str
    npc: str


class NpcActCmd(_Command):
    """A soft action for an npc that follows its routine (v5): queued the way scripts do it, the routine
    resumes by itself afterwards. `args.npc` is the target (default the player); say_svm takes `svm`
    (e.g. NOTNOW), play_ani `name`, look_at `ms`."""

    type: Literal["npc_act"] = "npc_act"
    id: str
    npc: str
    action: NpcActType
    args: dict[str, Any] = Field(default_factory=dict)


class PlayerPoseCmd(_Command):
    """v52: native hero kneeling until movement, attack or dialogue; result acknowledges the request."""

    type: Literal["player_pose"] = "player_pose"
    req: str
    pose: Literal["kneel", "none"]


class SnapshotCmd(_Command):
    type: Literal["snapshot"] = "snapshot"
    npc: str


class PingCmd(_Command):
    type: Literal["ping"] = "ping"
    req: str


class MemoryCmd(_Command):
    """The memory head of the branch: the game writes it into the next save."""

    type: Literal["memory"] = "memory"
    branch: str
    seq: int


DebugCommand = Literal[
    "save",
    "load",
    "spawn",
    "player_weapon",
    "player_goto",
    "ptt",
    "type",
    "dialogs",
    "choices",
    "choose",
    "talk",
    "menu",
    "menu_pick",
    "eval",
    "check",
    "kill",
    "teleport",
    "skip_important",
    "time",
    "deal",
    "deal_accept",
    "deal_decline",
    "player_equip",
    "waypoints",
    "npc_goto",
    "npc_los",
    "player_hp",
    "player_drop",
    "chest_take",
    "player_take",
    "npc_drop",  # v42: an npc drops its own item, retaining the native owner
    "player_hit",  # v42: the hero damages an npc through the native damage path
    "npc_hit",  # v43: confirmed npc melee contact, with native damage and attacker perceptions
    "spawn_item",  # v42: an unowned world item, without going through an npc inventory
    "own_npc",
    "triggers",
    "physics_noise",  # v36: native tavern fixture, devmode only
    "physics_traces",  # v37: physical traces fixture, devmode only
    "destruction_traces",  # v40: broken debris fixture, devmode only
    "blood",  # v60: a blood stain on the ground (engine [GAME] blood), devmode only
]


class DebugCmd(_Command):
    """Test helpers, the game must run with -devmode: save or load a slot (`save_slot_<slot>.sav`);
    spawn a creature (`instance`) `distance` cm in front of an npc (`near`, default the player); make the
    player draw (`state: "melee"`) or put away (`"none"`) a weapon; move the player to a `waypoint` (or to
    the nearest one at least `distance` cm from `near`, or one `distance` cm off the npc `to`); put the
    player on the ground `distance` cm in front of an npc (`teleport`, `near`), facing it; `kill` an `npc`
    (killed by no one; PLAYER: the hero, by `by` if given), or the living creature of an `instance` closest
    to `near` (default the player) by
    the hand of `by` (default the player, in melee: npc's around and the killer perceive it like a deadly
    hit); make an npc's important dialogs count as told (`skip_important`, `near`: it will not stop the
    player to talk); set the clock to `hour`:`minute` (`time`, the next day if that is earlier, like
    sleeping); press the talk key as the player does (`ptt`, `state`: start, stop, cancel; with the hero's
    own focus) or send a typed line (`type`, `text`); the deal window (v10): `deal` — what it shows
    (`value`: {deal, version, npc, npc_gives, hero_gives: the lines, missing: items the hero lacks, sent},
    null without a window), `deal_accept` — Y as the player
    presses it (`value`: "sent", or why not: "none", "waiting", "missing", "changed", "blocked"),
    `deal_decline` — N (`value`: "declined", "none", "blocked"); give the player an `item` and put it on
    (`player_equip`, v11); every waypoint and freepoint of the world (`waypoints`, `value`: [{name, x, y,
    z, fp}]); move an `npc` to a `waypoint` (or `distance` cm, default 300, in front of npc `to`) on the
    ground, facing npc `face` (`npc_goto`, v15: it stays free and goes on with what it does, so its
    routine may walk it back); set the player's health and its maximum to `hp` (`player_hp`, v21);
    `player_goto` to a point `pos` [x, y, z] on the ground there (v21); the player throws an `item` down, as
    with the game's own key (`player_drop`, v22: he is given it first if he has none); the player takes
    `count` of an `item` out of a `chest` (`chest_take`, v28, `value`: how many); the player picks up
    the nearest `item` lying within `distance` cm, default 500 (`player_take`, v29); an npc of the
    director's (`own_npc`, v33): a script symbol of ours `npc` (DIR_...) made like the script's npc `like`,
    put at a `waypoint` or `distance` cm (default 300) in front of the player; the save keeps both (`value`:
    {npc, index: its symbol, name}). v42: `npc_drop` (`npc`, `item`, `count`) uses the npc's native drop
    path, retaining ownership; `player_hit` (`npc`) uses the hero's native damage path. v43: `npc_hit`
    (`npc`, `by`) confirms one melee contact between distinct living npcs within 500 cm, bypassing only
    parry/backstep. It requires a drawn melee weapon and a mortal victim vulnerable to its damage;
    armour, damage calculation and perceptions stay native. `value` contains `attacker`, `victim`,
    `game_ms`, `hp_before`, `hp_after`; no HP loss is a failed command. v60: `blood` lays a blood stain
    on the ground at a `waypoint`, `distance` cm (default 300) in front of npc `near`, or under a dead
    `npc` as the pool of his body (`kind`: pool or splash, default pool under an npc, splash elsewhere;
    `radius` cm), as Marvin `blood` does (`value`: {id}).

    The story graph (v8): `dialogs` — the dialogs `npc` offers the player now (`value`: their ids, as the
    menu would list them); `choose` — plays dialog `node` of `npc` as if the player chose it in the menu;
    `eval` — computes `expr` (story graph expression) with self = `npc`, other = the hero (`value`);
    `check` — every npc of the world builds its dialog menu, each script condition is compared with its
    lifted form (`value`: {npcs, computed, differ, differences}); v24: `choices` — the choices dialog `node`
    of `npc` offers after its lines, as the dialog window asks (`value`: [{id, text}]); `choose` also takes
    one of them. The dialog window as the player has it: `talk` — the hero talks to `npc` as with the action
    key, `menu` — what the window offers now (`value`: the texts, none while a line plays), `menu_pick` —
    picks the entry `text` as the player does with the keys. v35: `triggers` — the director's triggers
    (`value`: [{id, on, npc, node, repeat, count, holds: a state trigger's condition now, null if it is not
    computed, broken?: why it can't run}])."""

    type: Literal["debug"] = "debug"
    req: str
    cmd: DebugCommand
    slot: int = 0
    instance: str | None = None
    near: str | None = None
    by: str | None = None
    distance: int | None = None
    state: str | None = None
    waypoint: str | None = None
    to: str | None = None
    hour: int | None = None
    minute: int | None = None
    text: str | None = None
    npc: str | None = None
    node: str | None = None
    expr: list[Any] | None = None
    item: str | None = None
    face: str | None = None  # npc_goto: the npc it turns to
    hp: int | None = None  # player_hp
    pos: tuple[float, float, float] | None = None  # player_goto: a point of the world (v21), on the ground
    chest: str | None = None  # chest_take: the chest's id (v28)
    count: int | None = None  # chest_take
    like: str | None = None  # own_npc: the script's npc it is made like (v33)
    kind: Literal["pool", "splash"] | None = None  # blood: what stain (v60)
    radius: int | None = None  # blood: its size, cm (v60)


class ChestItem(_GameMessage):
    item: str  # the scripts' instance
    name: str
    count: int = 1


class Chest(_GameMessage):
    """A chest the npc may call its own (v28): it owns it (`why` "owner", the world's data), carries its key
    ("key"), or nobody owns it and it stands by a point of the npc's routine ("home")."""

    id: str  # its name in the world (CHEST_LOBART), else where it stands (MOB_17950_3240_-21850)
    why: Literal["owner", "key", "home"]
    pos: tuple[float, float, float]
    distance: float  # cm from the npc
    waypoint: str | None = None  # the nearest
    locked: bool = False
    key: str | None = None  # the key's instance, if it has a lock with a key
    has_key: bool = False
    items: list[ChestItem] = Field(default_factory=list)
    start: list[ChestItem] = Field(default_factory=list)  # what the world's data put in it at the start


class NpcChestsCmd(_Command):
    """The npc's chests and what lies in them (v28); `result.value`: [Chest], nearest first."""

    type: Literal["npc_chests"] = "npc_chests"
    req: str
    npc: str

"""Tests for Phase R3: WorldPack loader, Khorinis decoupling, protocol v68 and standalone sessions."""

from __future__ import annotations

import argparse
import asyncio
import json
from pathlib import Path
from typing import Any

from websockets.asyncio.client import connect

from gothic_ai.budget import Budget
from gothic_ai.chronicle import Chronicle
from gothic_ai.crime_law import _GUARD_GUILDS, LAW_COMMUNITIES, REPORT_DELAYS, CrimeLaw
from gothic_ai.crimes import COMMUNITIES, Crimes
from gothic_ai.game import GameLink, GameServer
from gothic_ai.journal import Journal
from gothic_ai.llm.fake import FakeBackend, FakeStep
from gothic_ai.lore import Lore
from gothic_ai.memory import MemoryStore
from gothic_ai.persona import PersonaProvider
from gothic_ai.places import PlaceBook
from gothic_ai.protocol import (
    PROTOCOL_VERSION,
    WORLDPACK_PROTOCOL,
    DeedPosition,
    DeedWitness,
    Hello,
    HeroDeed,
    Session,
    parse_game_message,
)
from gothic_ai.session import ServerState, SessionEnv, run_session
from gothic_ai.worldpack import WorldPack, resolve_session_pack


def _write_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")


def _make_ashvale_pack(tmp_path: Path) -> tuple[Path, Path]:
    """Create a synthetic 3-NPC WorldPack (no story.json, no OU.BIN) + an addon overlay."""
    pack_dir = tmp_path / "ashvale" / "ai"
    _write_json(
        pack_dir / "world.json",
        {
            "id": "ashvale",
            "title": "Долина Эшвейл",
            "setting_ru": "в мире Долины Эшвейл",
            "hero_intro_ru": "С тобой говорит странник, недавно пришедший в долину.",
            "resident_fallback_ru": "житель Долины Эшвейл",
            "world_boundary_ru": "Долины Эшвейл",
        },
    )
    _write_json(
        pack_dir / "places.json",
        {
            "version": 2,
            "world": "ASHVALE.ZEN",
            "places": [
                {
                    "id": "ASH_SQUARE",
                    "ru": "площадь Эшвейла",
                    "where_ru": "на площади Эшвейла",
                    "en": "Ashvale Square",
                    "where_en": "at Ashvale Square",
                    "center": [0.0, 0.0, 0.0],
                    "kind": "street",
                    "waypoints": ["WP_ASH_SQUARE"],
                },
                {
                    "id": "ASH_FORGE",
                    "ru": "кузница Брана",
                    "where_ru": "у кузницы Брана",
                    "en": "Bran's Forge",
                    "where_en": "at Bran's Forge",
                    "center": [400.0, 0.0, 0.0],
                    "kind": "house",
                    "inside": True,
                    "waypoints": ["WP_ASH_FORGE"],
                },
                {
                    "id": "ASH_INN",
                    "ru": "трактир «Пепельный очаг»",
                    "where_ru": "в трактире «Пепельный очаг»",
                    "en": "Ashen Hearth Inn",
                    "where_en": "in the Ashen Hearth Inn",
                    "center": [-450.0, 0.0, 200.0],
                    "kind": "house",
                    "inside": True,
                    "waypoints": ["WP_ASH_INN"],
                },
            ],
        },
    )
    _write_json(
        pack_dir / "characters.json",
        {
            "version": 1,
            "cards": {
                "ASH_SMITH": {
                    "name": "Бран",
                    "ru": "Ты — Бран, угрюмый кузнец Эшвейла. Ценишь честный труд и крепкую сталь.",
                    "en": "Gruff village blacksmith who values honest work and good steel.",
                    "greed": 2,
                    "honesty": 5,
                    "courage": 4,
                    "talk": 3,
                    "pushy": 2,
                    "strangers": 3,
                    "voice": "A deep, raspy blacksmith voice, calm and steady",
                },
                "ASH_KEEPER": {
                    "name": "Мира",
                    "ru": "Ты — Мира, хозяйка трактира «Пепельный очаг». Знаешь все новости долины.",
                    "en": "Warm innkeeper who knows every rumor in the valley.",
                    "greed": 3,
                    "honesty": 4,
                    "courage": 2,
                    "talk": 5,
                    "pushy": 3,
                    "strangers": 4,
                    "voice": "A warm, lively woman's voice",
                },
                "ASH_GUARD": {
                    "name": "Вард",
                    "ru": "Ты — Вард, начальник стражи Эшвейла. Держишь порядок на площади.",
                    "en": "Strict watch captain keeping order in Ashvale.",
                    "greed": 1,
                    "honesty": 5,
                    "courage": 5,
                    "talk": 2,
                    "pushy": 4,
                    "strangers": 2,
                    "voice": "A firm, authoritative watch captain voice",
                },
            },
        },
    )
    _write_json(
        pack_dir / "lore.json",
        {
            "version": 1,
            "world": "ASHVALE.ZEN",
            "names": {"ASH_SMITH": "Бран", "ASH_KEEPER": "Мира", "ASH_GUARD": "Вард"},
            "world_facts": [
                {
                    "place": None,
                    "who": [],
                    "ru": "Старый тракт к северу от Эшвейла перекрыт обвалом после весенних ливней.",
                    "en": "The north road from Ashvale is blocked by a landslide.",
                }
            ],
            "npcs": {
                "ASH_SMITH": [
                    {
                        "place": "ASH_FORGE",
                        "who": ["ASH_KEEPER"],
                        "ru": "Уголь для кузницы Бран берёт у Миры из погреба трактира.",
                        "en": "Bran buys charcoal from Mira at the inn.",
                    }
                ],
                "ASH_KEEPER": [
                    {
                        "place": "ASH_INN",
                        "who": ["ASH_GUARD"],
                        "ru": "Вард каждый вечер заходит в «Пепельный очаг» проверять порядок.",
                        "en": "Vard checks the inn every evening.",
                    }
                ],
            },
        },
    )
    _write_json(
        pack_dir / "communities.json",
        {
            "version": 1,
            "world": "ASHVALE",
            "report_delays": {"theft": 60, "sheep": 60, "attack": 30, "murder": 15},
            "fines": {
                "per_crime": 75,
                "murder_bonus": 400,
                "surrender_bonus": 150,
                "sheep_only": 80,
                "cap": 900,
            },
            "communities": {
                "ashvale": {
                    "name": "Эшвейл",
                    "lawkeepers": ["ASH_GUARD"],
                    "guilds": [1, 2],
                    "guard_guilds": [1],
                    "members": ["ASH_SMITH", "ASH_KEEPER", "ASH_GUARD"],
                }
            },
        },
    )

    overlay_dir = tmp_path / "mods" / "ash_herbs" / "ai"
    _write_json(
        overlay_dir / "places.json",
        {
            "version": 2,
            "places": [
                {
                    "id": "ASH_GROVE",
                    "ru": "роща пепельных трав",
                    "where_ru": "в роще пепельных трав",
                    "en": "Ash Herb Grove",
                    "where_en": "in the Ash Herb Grove",
                    "center": [250.0, 0.0, 300.0],
                    "kind": "forest",
                    "waypoints": ["WP_ASH_GROVE"],
                }
            ],
        },
    )
    _write_json(
        overlay_dir / "lore.json",
        {
            "version": 1,
            "npcs": {
                "ASH_SMITH": [
                    {
                        "place": "ASH_GROVE",
                        "who": [],
                        "ru": "В роще пепельных трав растёт жароцвет, полезный для закалки клинков.",
                        "en": "Emberbloom grows in the Ash Herb Grove and tempers blades.",
                    }
                ]
            },
        },
    )
    return pack_dir, overlay_dir


class _StubLink:
    def __init__(self) -> None:
        self.listeners: list[Any] = []
        self.session: Session | None = None
        self.snapshots: dict[str, Any] = {}
        self.player: Any = None
        self.sent: list[Any] = []
        self.closed = asyncio.Event()

    async def send(self, cmd: Any) -> None:
        self.sent.append(cmd)


def test_default_worldpack_matches_gothic_khorinis() -> None:
    pack = WorldPack.default()
    assert pack.is_gothic_default is True
    assert pack.read_original_lines is True
    assert set(pack.law.communities) == {"city", "farm", "monastery", "oldcamp", "bl"}
    assert pack.law.communities == COMMUNITIES
    assert pack.law.law_communities == LAW_COMMUNITIES == ("city", "farm", "monastery", "oldcamp")
    assert _GUARD_GUILDS == {"city": {1, 2}, "oldcamp": {1, 2}, "farm": {7}, "monastery": {4}}
    assert REPORT_DELAYS == {"theft": 1440, "sheep": 1440, "attack": 720, "murder": 120}
    assert pack.law.fines.compute({"THEFT": 1, "ATTACK": 0, "MURDER": 0, "SHEEPKILLER": 0}) == 50
    assert pack.law.fines.compute({"THEFT": 0, "ATTACK": 0, "MURDER": 1, "SHEEPKILLER": 0}) == 550
    assert pack.law.fines.compute({"THEFT": 0, "ATTACK": 0, "MURDER": 0, "SHEEPKILLER": 2}) == 100
    assert pack.law.fines.compute({"THEFT": 30, "ATTACK": 0, "MURDER": 0, "SHEEPKILLER": 0}) == 1000
    assert pack.law.match_community(2, 0) == "city"
    assert pack.law.match_community(2, 3) == "oldcamp"
    assert pack.law.match_community(7, 0) == "farm"
    assert pack.law.match_community(4, 0) == "monastery"
    assert pack.law.match_community(9, 5) == "bl"

    personas = PersonaProvider(None, world_pack=pack)
    xardas = personas.get("NONE_100_XARDAS", "Ксардас")
    assert "Gothic II: Night of the Raven (island of Khorinis)" in xardas.instructions
    assert "the world of Gothic" in xardas.instructions


def test_hello_v68_protocol_fields_and_backwards_compat() -> None:
    assert PROTOCOL_VERSION >= WORLDPACK_PROTOCOL
    assert WORLDPACK_PROTOCOL == 68

    msg_v68 = parse_game_message(
        json.dumps(
            {
                "type": "hello",
                "protocol": 68,
                "client": "opengothic-ai-bridge",
                "codepage": "cp1251",
                "game_id": "ashvale",
                "ai_pack": "/games/ashvale/ai",
                "ai_overlays": ["/mods/ash_herbs/ai"],
            }
        )
    )
    assert isinstance(msg_v68, Hello)
    assert msg_v68.game_id == "ashvale"
    assert msg_v68.ai_pack == "/games/ashvale/ai"
    assert msg_v68.ai_overlays == ["/mods/ash_herbs/ai"]

    msg_v67 = parse_game_message(
        json.dumps(
            {
                "type": "hello",
                "protocol": 67,
                "client": "opengothic-ai-bridge",
                "codepage": "cp1251",
            }
        )
    )
    assert isinstance(msg_v67, Hello)
    assert msg_v67.game_id == ""
    assert msg_v67.ai_pack == ""
    assert msg_v67.ai_overlays == []


def test_standalone_worldpack_loader_overlay_and_zero_khorinis_leak(tmp_path: Path) -> None:
    pack_dir, overlay_dir = _make_ashvale_pack(tmp_path)
    pack = WorldPack.from_dir(pack_dir, overlays=[overlay_dir], game_id="ashvale")

    assert pack.is_gothic_default is False
    assert pack.read_original_lines is False
    assert pack.story_graph_path is None
    assert pack.meta.game_id == "ashvale"
    assert set(pack.cards) == {"ASH_SMITH", "ASH_KEEPER", "ASH_GUARD"}
    assert set(pack.law.communities) == {"ashvale"}
    assert "city" not in pack.law.communities

    book = PlaceBook(pack.places_data or {})
    assert book.of("WP_ASH_FORGE") is not None
    assert book.of("WP_ASH_FORGE").id == "ASH_FORGE"
    assert book.of("WP_ASH_GROVE") is not None
    assert book.of("WP_ASH_GROVE").ru == "роща пепельных трав"

    # Even if an invalid game_dir is passed, OU.BIN is never touched for standalone packs.
    personas = PersonaProvider(tmp_path / "no-gothic-here", world_pack=pack)
    assert personas.game_dir is None
    smith = personas.get("ASH_SMITH", "Бран")
    assert "Долины Эшвейл" in smith.instructions
    assert "Бран" in smith.instructions
    assert "Хоринис" not in smith.instructions
    assert "Готик" not in smith.instructions
    assert smith.voice == "A deep, raspy blacksmith voice, calm and steady"

    # Unconditional lore works cleanly when Knowledge/story.json is None.
    lore_ext = Lore(pack.lore_data or {}, book, knowledge=None)
    known = lore_ext.known("ASH_SMITH")
    texts = [f.ru for f in known]
    assert any("Уголь для кузницы" in t for t in texts)
    assert any("жароцвет" in t for t in texts)
    assert any("Старый тракт" in t for t in texts)
    assert lore_ext.recall("ASH_SMITH", "жароцвет") is not None

    # Standalone hello without an ai_pack still never leaks Khorinis defaults.
    empty = resolve_session_pack(
        None,
        Hello(type="hello", protocol=68, client="test", codepage="utf-8", game_id="empty_rpg"),
    )
    assert empty.is_gothic_default is False
    assert empty.cards == {}
    assert empty.law.communities == {}


async def test_standalone_worldpack_crime_witness_law_and_branch_rewind(tmp_path: Path) -> None:
    pack_dir, _ = _make_ashvale_pack(tmp_path)
    pack = WorldPack.from_dir(pack_dir, game_id="ashvale")
    memory = MemoryStore(tmp_path / "memory.db")
    try:
        link = _StubLink()
        chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
        book = PlaceBook(pack.places_data or {})
        crimes = Crimes(
            link,  # type: ignore[arg-type]
            chronicle,
            graph=None,
            places=book,
            names=lambda npc: pack.cards[npc].name if npc in pack.cards else npc,
            law_rules=pack.law,
        )
        law = CrimeLaw(crimes)

        sess1 = Session(type="session", branch="ash-1", reason="new_game")
        chronicle._on_session(sess1)

        # Theft from Mira (guild 2), witnessed by Bran (guild 2, ordinary member).
        deed1 = HeroDeed(
            type="hero_deed",
            id="deed-1",
            kind="take_item",
            position=DeedPosition(x=-450.0, y=0.0, z=200.0),
            item="ITMI_CHARCOAL",
            item_name="Мешок угля",
            count=1,
            owner="ASH_KEEPER",
            owner_npc_guild=2,
            owner_npctype=0,
            waypoint="WP_ASH_INN",
            day=1,
            hour=10,
            minute=0,
            witnesses=["ASH_SMITH"],
            witnesses_metadata=[DeedWitness(npc="ASH_SMITH", guild=2, npctype=0)],
        )
        fact1 = crimes.record(deed1)
        assert fact1 is not None
        assert fact1["community"] == "ashvale"
        assert law.is_guard("ASH_GUARD", "ashvale", {"guild": 1, "npctype": 0}) is True
        assert law.is_guard("ASH_SMITH", "ashvale", {"guild": 2, "npctype": 0}) is False

        # Report delay for theft in Ashvale is 60 minutes (not Gothic's 1440).
        base_min = 1 * 1440 + 10 * 60
        assert law.tick(base_min + 30) == []
        assert law.debt("ashvale") == 0
        arrived = law.tick(base_min + 60)
        assert len(arrived) == 1
        assert arrived[0]["via"] == "ASH_SMITH"
        assert law.debt("ashvale") == 75  # Ashvale custom per_crime=75

        save_seq = memory.head("ash-1")

        # Second crime after save: witnessed directly by guard Vard -> immediate report!
        deed2 = HeroDeed(
            type="hero_deed",
            id="deed-2",
            kind="attack",
            position=DeedPosition(x=0.0, y=0.0, z=0.0),
            victim="ASH_KEEPER",
            victim_guild=2,
            victim_npctype=0,
            waypoint="WP_ASH_SQUARE",
            day=1,
            hour=11,
            minute=30,
            witnesses=["ASH_GUARD"],
            witnesses_metadata=[DeedWitness(npc="ASH_GUARD", guild=1, npctype=0)],
        )
        fact2 = crimes.record(deed2)
        assert fact2 is not None and fact2["community"] == "ashvale"
        guard_arrived = law.tick(base_min + 90)
        assert len(guard_arrived) == 1
        assert guard_arrived[0]["how"] == "guard"
        assert law.debt("ashvale") == 150

        # Load earlier save branch -> deed-2 disappears, debt rewinds to 75.
        sess2 = Session(
            type="session", branch="ash-2", parent="ash-1", parent_seq=save_seq, reason="load"
        )
        chronicle._on_session(sess2)
        assert [f["id"] for f in crimes.facts()] == ["deed-1"]
        assert law.debt("ashvale") == 75

        # Paying fine clears Ashvale debt.
        law.absolve("ashvale")
        assert law.debt("ashvale") == 0
    finally:
        memory.close()


def _session_args() -> argparse.Namespace:
    return argparse.Namespace(
        llm="fake",
        scenario=None,
        no_svm_lines=True,
        no_combat_barks=True,
        no_mercy=True,
        free_bandits=True,
        no_crimes=False,
        no_npc_crimes=True,
        no_cover=False,
        no_npc_cheat=True,
        no_found_traces=True,
        apply_threats=False,
        no_name_fix=True,
        interject=False,
        beasts=False,
        no_mods=False,
        no_knowledge=False,
        no_identity=False,
        no_feats=True,
        no_feat_images=True,
        no_feat_fame=True,
        no_feat_challenges=True,
        no_fate_card=True,
        no_parley=True,
        no_bounty=True,
        no_gates=True,
        chests=False,
        wrath=True,
        lead=False,
        meet=False,
        errands=False,
        no_occasions=True,
        no_questlog=True,
        no_director=True,
        no_showrunner=True,
        no_hold_threats=True,
        apply_day=False,
        neural_body=False,
        body_policy="engine",
        body_url=None,
        neural_body_max=0,
        voice_files=False,
        no_player_face=True,
        a2f_emotion=[],
        debug_leak=None,
    )


async def test_full_session_with_standalone_worldpack_dialogue_modfact_and_rewind(tmp_path: Path) -> None:
    pack_dir, overlay_dir = _make_ashvale_pack(tmp_path)
    llm = FakeBackend(
        script=[
            FakeStep("[neutral] Добро пожаловать в Эшвейл, странник."),
            FakeStep("[friendly] Уголь у меня уже готов, заходи в кузницу."),
        ],
        delay=0,
    )
    memory = MemoryStore(tmp_path / "session.db")
    state = ServerState()
    done = asyncio.Event()
    exit_codes: list[int] = []
    env = SessionEnv(
        args=_session_args(),
        state=state,
        llm=llm,
        memory=memory,
        asr=None,
        tts=None,
        face=None,
        decider=None,
        quick=None,
        graph=None,
        place_book=PlaceBook.load(),  # Gothic default on env — must be replaced by hello.ai_pack!
        journal=Journal(None),
        trace=None,
        done=done,
        personas=PersonaProvider(None),
        budget=Budget(),
        tone_quick=None,
        source=None,
        set_exit_code=exit_codes.append,
    )

    async def on_link(link: GameLink) -> None:
        await run_session(env, link)

    server = GameServer(host="127.0.0.1", port=0, on_link=on_link)
    serve_task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        url = f"ws://127.0.0.1:{server.port}"
        async with connect(url) as ws:
            async def send(payload: dict[str, Any]) -> None:
                await ws.send(json.dumps(payload, ensure_ascii=False))

            async def recv_until(want_type: str) -> dict[str, Any]:
                while True:
                    raw = await asyncio.wait_for(ws.recv(), timeout=5.0)
                    msg = json.loads(raw)
                    if msg.get("type") == "attach":
                        await send({"type": "result", "req": msg["req"], "ok": True})
                        await send({"type": "attached", "npc": msg["npc"], "name": "Бран"})
                        await send(
                            {
                                "type": "snapshot",
                                "t": 1000,
                                "world": {"name": "ASHVALE.ZEN", "day": 1, "hour": 9, "minute": 0},
                                "npc": {
                                    "id": "ASH_SMITH",
                                    "name": "Бран",
                                    "pos": [400.0, 0.0, 0.0],
                                    "rot": 0.0,
                                    "hp": 100,
                                    "hp_max": 100,
                                    "busy": False,
                                    "action": None,
                                    "waypoint": "WP_ASH_FORGE",
                                    "nearest_waypoint": "WP_ASH_FORGE",
                                    "following": False,
                                    "inventory": [],
                                },
                                "player": {
                                    "name": "Странник",
                                    "pos": [350.0, 0.0, 0.0],
                                    "ahead": [1.0, 0.0],
                                    "right": [0.0, -1.0],
                                    "distance": 50.0,
                                    "guild": 0,
                                    "hp": 100,
                                    "hp_max": 100,
                                },
                                "nearby_npcs": [],
                                "nearby_waypoints": [{"name": "WP_ASH_FORGE", "distance": 0.0}],
                            }
                        )
                    elif msg.get("type") == "say":
                        await send(
                            {
                                "type": "line_started",
                                "npc": msg["npc"],
                                "line": msg["line"],
                                "voiced": False,
                            }
                        )
                        if want_type == "say":
                            return msg
                    elif msg.get("type") == want_type:
                        return msg

            await send(
                {
                    "type": "hello",
                    "protocol": 68,
                    "client": "test-standalone",
                    "codepage": "utf-8",
                    "game_id": "ashvale",
                    "ai_pack": str(pack_dir),
                    "ai_overlays": [str(overlay_dir)],
                }
            )
            await send({"type": "session", "branch": "ash-main", "reason": "new_game"})
            await send({"type": "world_loaded", "world": "ASHVALE.ZEN"})
            await send(
                {
                    "type": "mod_catalog",
                    "mods": [{"id": "ashvale", "version": "1.0.0"}],
                    "items": [],
                    "recipes": [],
                    "quests": [
                        {
                            "id": "ashvale:embers",
                            "title": "Угли для кузницы",
                            "status": "running",
                            "summary": "Принести Брану мешок угля.",
                            "entries": [],
                        }
                    ],
                    "factions": [{"id": "ashvale:villagers", "name": "Жители Эшвейла", "reputation": 10}],
                    "facts": [],
                }
            )
            await send(
                {
                    "type": "mod_fact",
                    "fact_id": "ash:forge_lit",
                    "mod": "ashvale",
                    "scope": "global",
                    "subject": "ASH_SMITH",
                    "text": "Горн кузницы Эшвейла снова разожжён.",
                    "tags": ["forge"],
                    "t": 1000,
                }
            )
            await send(
                {
                    "type": "npc_roster",
                    "t": 1000,
                    "hour": 9,
                    "minute": 0,
                    "full": True,
                    "npcs": [
                        {
                            "id": "ASH_SMITH",
                            "name": "Бран",
                            "distance": 120.0,
                            "guild": 2,
                            "in_view": True,
                            "activity": "routine",
                        }
                    ],
                }
            )
            # Wait for ThreatControlCmd so run_session setup is guaranteed finished.
            await recv_until("threat_control")

            assert state.world_pack is not None
            assert state.world_pack.meta.game_id == "ashvale"
            assert state.wrath is None
            assert state.crime_law is None  # no Daedalus story graph
            assert state.crime_react is not None
            assert state.crime_react.law.rules.law_communities == ("ashvale",)
            assert state.lore is not None
            assert len(state.lore.known("ASH_SMITH")) == 3  # base + overlay + world_fact

            # Turn 1: talk to Bran -> verify Ashvale prompt, lore, mod_fact, zero Khorinis.
            await send(
                {"type": "player_text", "text": "Привет, Бран! Как дела с углём?", "focus": "ASH_SMITH"}
            )
            say1 = await recv_until("say")
            assert "Эшвейл" in say1["text"]
            assert len(llm.calls) == 1
            instructions1, messages1, _ = llm.calls[0]
            assert "Долины Эшвейл" in instructions1
            assert "Хоринис" not in instructions1
            assert "Готик" not in instructions1
            context1 = "\n".join(str(getattr(m, "content", m)) for m in messages1)
            assert "Горн кузницы Эшвейла снова разожжён." in context1
            assert "Bran buys charcoal from Mira at the inn." in context1

            # Wait briefly for Turn 1 memory commit to finish, then save checkpoint.
            for _ in range(40):
                if len(memory.load("ash-main", "ASH_SMITH").entries) >= 2:
                    break
                await asyncio.sleep(0.025)
            saved_entries = len(memory.load("ash-main", "ASH_SMITH").entries)
            save_seq = memory.head("ash-main")
            assert saved_entries >= 2 and save_seq > 0
            await send({"type": "saved", "branch": "ash-main", "seq": save_seq})

            # Turn 2 + post-save mod_fact after save.
            await send(
                {
                    "type": "mod_fact",
                    "fact_id": "ash:stolen_hammer",
                    "mod": "ashvale",
                    "scope": "global",
                    "subject": "ASH_SMITH",
                    "text": "Кто-то унёс кузнечный молот.",
                    "tags": ["crime"],
                    "t": 2000,
                }
            )
            await send({"type": "player_text", "text": "Молот у меня.", "focus": "ASH_SMITH"})
            say2 = await recv_until("say")
            assert "кузницу" in say2["text"]
            for _ in range(40):
                if len(memory.load("ash-main", "ASH_SMITH").entries) >= saved_entries + 2:
                    break
                await asyncio.sleep(0.025)
            assert len(memory.load("ash-main", "ASH_SMITH").entries) >= saved_entries + 2
            assert state.mod_desk is not None
            assert len(state.mod_desk.facts) == 2

            # Load earlier save branch -> SQLite memory and ModDesk facts rewind to checkpoint!
            await send(
                {
                    "type": "session",
                    "branch": "ash-rewound",
                    "parent": "ash-main",
                    "parent_seq": save_seq,
                    "reason": "load",
                }
            )
            for _ in range(40):
                if state.dialogue is not None and state.dialogue.branch == "ash-rewound":
                    break
                await asyncio.sleep(0.025)
            assert state.dialogue is not None and state.dialogue.branch == "ash-rewound"
            assert len(memory.load("ash-rewound", "ASH_SMITH").entries) == saved_entries
            assert [f.fact_id for f in state.mod_desk.facts] == ["ash:forge_lit"]
    finally:
        serve_task.cancel()
        await asyncio.gather(serve_task, return_exceptions=True)
        memory.close()
        assert exit_codes == []


def test_real_ashvale_demo_worldpack_loads_cleanly() -> None:
    """Verify the repo's real mods/examples/ashvale_demo/ai/ WorldPack has 0 Gothic/Khorinis leaks."""
    repo_root = Path(__file__).resolve().parents[2]
    ai_dir = repo_root / "mods" / "examples" / "ashvale_demo" / "ai"
    assert ai_dir.is_dir()

    pack = WorldPack.from_dir(ai_dir, game_id="ashvale_demo")
    assert pack.meta.game_id == "ashvale_demo"
    assert not pack.is_gothic_default
    assert not pack.read_original_lines
    assert pack.story_graph_path is None

    assert set(pack.cards) == {"ASH_BRAN", "ASH_MIRA", "ASH_VARD", "ASH_KALE"}
    assert pack.law.law_communities == ("ashvale",)
    assert pack.law.communities["ashvale"].lawkeepers == ("ASH_VARD",)
    assert pack.law.match_community(guild=1, npc="ASH_VARD") == "ashvale"
    assert pack.law.match_community(guild=2, npc="ASH_KALE") == "ashvale"

    places = PlaceBook(pack.places_data or {})
    assert places.of("WP_ASH_FORGE") is not None
    assert places.of("WP_ASH_FOREST") is not None

    lore = Lore(pack.lore_data or {}, places, knowledge=None)
    for npc in ("ASH_BRAN", "ASH_MIRA", "ASH_VARD", "ASH_KALE"):
        facts = lore.known(npc)
        assert len(facts) >= 2
        joined = " ".join(f.ru for f in facts)
        assert "Хоринис" not in joined
        assert "Готик" not in joined

    personas = PersonaProvider(None, world_pack=pack)
    for npc, display in (
        ("ASH_BRAN", "Бран"),
        ("ASH_MIRA", "Мира"),
        ("ASH_VARD", "Вард"),
        ("ASH_KALE", "Кейл"),
    ):
        persona = personas.get(npc, display)
        assert "Эшвейл" in persona.instructions
        assert "Хоринис" not in persona.instructions
        assert "Готик" not in persona.instructions


def test_worldpack_unified_ou_json_and_zero_khorinis_leakage(tmp_path: Path) -> None:
    """Standalone packs read <pack>/data/ou.json + <pack>/ai/ou.json without OU.BIN or Khorinis data."""
    pack_dir = tmp_path / "standalone"
    data_dir = pack_dir / "data"
    ai_dir = pack_dir / "ai"
    data_dir.mkdir(parents=True)
    ai_dir.mkdir(parents=True)
    (ai_dir / "world.json").write_text(
        json.dumps({"id": "skyhaven", "title": "Skyhaven", "is_gothic_default": False}),
        encoding="utf-8",
    )
    (ai_dir / "voices.json").write_text(
        json.dumps({
            "hero_voice": None,
            "female_indexes": ["99"],
            "default_voice": "Neutral male storyteller voice",
            "female_voice": "Neutral female storyteller voice",
            "guild_defaults": {"7": "Rough dockworker voice"},
            "voice_catalog": {"cat_sage": "Wise elderly voice"},
        }),
        encoding="utf-8",
    )
    (data_dir / "ou.json").write_text(
        json.dumps({
            "ou": [
                {
                    "id": "DIA_SH_ALRIK_HI_16_01",
                    "audio": "hi.ogg",
                    "text": {"default": "Welcome to the docks!"},
                },
                {
                    "id": "DIA_SH_ALRIK_BYE_99_02",
                    "audio": "bye.ogg",
                    "text": {"default": "Watch the tide, friend."},
                },
            ]
        }),
        encoding="utf-8",
    )
    (ai_dir / "ou.json").write_text(
        json.dumps({
            "SH_MARA_GREET": {
                "speaker": "SH_MARA",
                "voice": "99",
                "text": "The lighthouse needs oil before dusk.",
            },
            "DIA_SH_ALRIK_BYE_99_02": {"_op": "remove"},
        }),
        encoding="utf-8",
    )

    pack = WorldPack.from_dir(pack_dir, game_id="skyhaven")
    assert not pack.is_gothic_default
    assert not pack.read_original_lines
    assert pack.gates == {}
    assert pack.bounty == {}
    assert pack.stash == {}
    assert pack.quest_rewards == {}
    assert pack.far_fight == {}
    assert pack.svm_events == {}
    assert pack.meta.killer_guilds == ()
    assert pack.meta.plot_npcs == ()
    assert pack.meta.freed_dialogs == ()
    assert pack.meta.special_guides == {}
    assert "DIA_SH_ALRIK_BYE_99_02" not in pack.ou_lines

    personas = PersonaProvider(None, world_pack=pack)
    alrik = personas.get("SH_ALRIK", "Алрик")
    # Index 16 must NOT trigger Khorinis female voice in a standalone pack (only index 99 is female here)
    assert alrik.voice == "Neutral male storyteller voice"
    assert "Welcome to the docks!" in alrik.instructions
    assert "Watch the tide" not in alrik.instructions
    assert "Khorinis" not in alrik.instructions
    mara = personas.get("SH_MARA", "Мара")
    assert mara.voice == "Neutral female storyteller voice"
    assert "lighthouse" in mara.instructions


def test_worldpack_story_json_and_section_op_overlays(tmp_path: Path) -> None:
    """Overlays merge story.json by ID and honor _op=merge|disable|remove across sections."""
    base_dir = tmp_path / "base" / "ai"
    mod_dir = tmp_path / "mod" / "ai"
    base_dir.mkdir(parents=True)
    mod_dir.mkdir(parents=True)

    (base_dir / "world.json").write_text(
        json.dumps({
            "id": "demo",
            "title": "Demo",
            "is_gothic_default": False,
            "killer_guilds": [9],
            "plot_npcs": ["DEMO_KING", "DEMO_OLD"],
        }),
        encoding="utf-8",
    )
    (base_dir / "story.json").write_text(
        json.dumps({
            "format": "gothic-story-graph",
            "version": 1,
            "source": {"path": "base", "sha256": "0" * 64},
            "nodes": [
                {
                    "id": "DIA_A_HELLO",
                    "kind": "info",
                    "npc": "DEMO_A",
                    "description": "Old greeting",
                    "writes": [],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
                {
                    "id": "DIA_A_OLD",
                    "kind": "info",
                    "npc": "DEMO_A",
                    "description": "Old node",
                    "writes": [],
                    "nr": 2,
                    "condition": ["int", 1],
                    "effects": [],
                },
                {
                    "id": "DIA_A_DISABLED",
                    "kind": "info",
                    "npc": "DEMO_A",
                    "description": "Disabled node",
                    "writes": [],
                    "nr": 3,
                    "condition": ["int", 1],
                    "effects": [],
                },
            ],
            "functions": {"F_OLD": {"params": [], "returns": "void"}},
            "instances": {"DEMO_A": "C_NPC"},
            "vars": {"MIS_DEMO": {"readers": ["DIA_A_OLD"], "writers": [], "others": []}},
            "quests": [
                {
                    "var": "MIS_DEMO",
                    "topics": [{"topic": "T", "title": "Demo"}],
                    "running": ["DIA_A_HELLO", "DIA_A_OLD"],
                    "success": [],
                    "failed": [],
                    "obsolete": [],
                    "other": [],
                }
            ],
        }),
        encoding="utf-8",
    )
    (base_dir / "quest_rewards.json").write_text(
        json.dumps({"MIS_DEMO": {"ITMI_GOLD": 50}, "MIS_DROP": {"ITMI_GOLD": 10}}),
        encoding="utf-8",
    )
    (base_dir / "stash.json").write_text(
        json.dumps({
            "stash": {"DEMO_A": [{"item": "ITMI_GOLD", "count": 5}, {"item": "ITFO_BREAD", "count": 2}]},
            "purse": {"DEMO_A": {"asked": True, "gift": 10, "loan": 20}},
        }),
        encoding="utf-8",
    )
    (mod_dir / "world.json").write_text(
        json.dumps({"plot_npcs": {"add": ["DEMO_HERO"], "remove": ["DEMO_OLD"]}}),
        encoding="utf-8",
    )
    (mod_dir / "story_patches.json").write_text(
        json.dumps({
            "nodes": [
                {"id": "DIA_A_OLD", "_op": "remove"},
                {"id": "DIA_A_DISABLED", "_op": "disable"},
                {"id": "DIA_A_HELLO", "_op": "merge", "description": "Greeting", "important": True},
                {
                    "id": "DIA_B_NEW",
                    "kind": "info",
                    "npc": "DEMO_B",
                    "description": "New node",
                    "writes": [],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
            ],
            "vars": {"MIS_DEMO": {"_op": "merge", "writers": ["DIA_B_NEW"]}},
        }),
        encoding="utf-8",
    )
    (mod_dir / "quest_rewards.json").write_text(
        json.dumps({
            "MIS_DEMO": {"_op": "merge", "ITMI_BREAD": 1},
            "MIS_DROP": {"_op": "remove"},
        }),
        encoding="utf-8",
    )
    (mod_dir / "stash.json").write_text(
        json.dumps({
            "stash": {
                "DEMO_A": {
                    "_op": "merge",
                    "items": [{"item": "ITMI_GOLD", "count": 3}, {"item": "ITFO_BREAD", "_op": "remove"}],
                }
            },
            "purse": {"DEMO_A": {"_op": "disable"}},
        }),
        encoding="utf-8",
    )

    pack = WorldPack.from_dir(base_dir, game_id="demo").with_overlays([mod_dir])
    assert pack.meta.plot_npcs == ("DEMO_KING", "DEMO_HERO")
    assert pack.quest_rewards == {"MIS_DEMO": {"ITMI_GOLD": 50, "ITMI_BREAD": 1}}
    assert pack.stash["stash"] == {"DEMO_A": [{"item": "ITMI_GOLD", "count": 8}]}
    assert pack.stash["purse"] == {}

    graph = pack.load_story_graph()
    assert graph is not None
    assert "DIA_A_OLD" not in graph.nodes
    assert graph.nodes["DIA_A_HELLO"].important is True
    assert graph.nodes["DIA_A_HELLO"].description == "Greeting"
    assert graph.nodes["DIA_A_DISABLED"].condition == ["int", 0]
    assert "DIA_B_NEW" in graph.nodes
    assert "DIA_A_OLD" not in graph.quests["MIS_DEMO"].running
    assert graph.vars["MIS_DEMO"].writers == {"DIA_B_NEW"}
    assert graph.vars["MIS_DEMO"].readers == set()


def test_resolve_session_pack_base_gothic_vs_standalone(tmp_path: Path) -> None:
    """base_gothic Hello resolves Khorinis defaults even without an on-disk ai/ pack."""
    from gothic_ai.protocol import Hello
    from gothic_ai.worldpack import resolve_session_pack

    hello_base = Hello(
        type="hello",
        protocol=68,
        client="test",
        codepage="utf-8",
        world="NEWWORLD.ZEN",
        game_id="base_gothic",
        mod_names=["base_gothic"],
    )
    resolved_base = resolve_session_pack(None, hello_base)
    assert resolved_base.is_gothic_default
    assert "BDT_1013_BANDIT_L" in (resolved_base.bounty.get("npcs") or {})
    assert "MIL_310_STADTWACHE" in (resolved_base.gates.get("keepers") or {})

    # base_gothic exported ai_pack dir preserves Khorinis default flag & files
    ai_export = tmp_path / "base_gothic" / "ai"
    ai_export.mkdir(parents=True)
    for name in ("world.json", "gates.json", "bandit_bounty.json", "voices.json", "prompts.json"):
        src = WorldPack.default().root / name
        (ai_export / name).write_text(src.read_text(encoding="utf-8"), encoding="utf-8")
    hello_exported = Hello(
        type="hello",
        protocol=68,
        client="test",
        codepage="utf-8",
        world="NEWWORLD.ZEN",
        game_id="base_gothic",
        mod_names=["base_gothic"],
        ai_pack=str(ai_export),
    )
    resolved_exported = resolve_session_pack(None, hello_exported)
    assert resolved_exported.is_gothic_default
    assert resolved_exported.voices_config.hero_voice == "15"
    assert "surrender_classifier" in resolved_exported.prompts

    # standalone without ai_pack stays cleanly isolated (zero Khorinis leakage)
    hello_solo = Hello(
        type="hello",
        protocol=68,
        client="test",
        codepage="utf-8",
        world="ISLAND.ZEN",
        game_id="my_custom_rpg",
    )
    resolved_solo = resolve_session_pack(None, hello_solo)
    assert not resolved_solo.is_gothic_default
    assert resolved_solo.gates == {}
    assert resolved_solo.bounty == {}
    assert resolved_solo.stash == {}
    assert resolved_solo.quest_rewards == {}
    assert resolved_solo.voices_config.hero_voice is None


async def test_zero_python_mod_overlay_e2e(tmp_path: Path) -> None:
    """Addon <mod>/ai/ with 0 Python changes overrides voice, community, world prompt, and storygraph."""
    from gothic_ai.crime_law import CrimeLaw
    from gothic_ai.worldpack import build_session_resources

    pack_dir, _ = _make_ashvale_pack(tmp_path)
    _write_json(
        pack_dir / "story.json",
        {
            "format": "gothic-story-graph",
            "version": 1,
            "source": {"path": "ashvale", "sha256": "0" * 64},
            "nodes": [
                {
                    "id": "DIA_ASH_SMITH_HELLO",
                    "kind": "info",
                    "npc": "ASH_SMITH",
                    "description": "Base greeting",
                    "writes": [],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
                {
                    "id": "DIA_ASH_SMITH_LEGACY",
                    "kind": "info",
                    "npc": "ASH_SMITH",
                    "description": "Legacy node",
                    "writes": [],
                    "nr": 2,
                    "condition": ["int", 1],
                    "effects": [],
                },
            ],
            "functions": {},
            "instances": {"ASH_SMITH": "C_NPC"},
            "vars": {"MIS_ASH_HERBS": {"readers": [], "writers": [], "others": []}},
            "quests": [
                {
                    "var": "MIS_ASH_HERBS",
                    "topics": [{"topic": "TOPIC_HERBS", "title": "Ashvale Herbs"}],
                    "running": ["DIA_ASH_SMITH_HELLO"],
                    "success": [],
                    "failed": [],
                    "obsolete": [],
                    "other": [],
                }
            ],
        },
    )

    # Zero-Python addon overlay (<mod>/ai/) overriding voice, community, prompts+world, and storygraph.
    mod_ai = tmp_path / "mods" / "ash_overhaul" / "ai"
    _write_json(
        mod_ai / "voices.json",
        {
            "npc_profiles": {"ASH_SMITH": "Overhaul: gravelly elder master-smith voice"},
            "voice_catalog": {"sage_voice": "Calm herbalist sage voice"},
            "guild_defaults": {"12": "Gentle grove-keeper voice"},
        },
    )
    _write_json(
        mod_ai / "ou.json",
        {
            "ASH_DRUID_HI": {
                "speaker": "ASH_DRUID",
                "voice": "sage_voice",
                "text": "The grove remembers every root.",
            }
        },
    )
    _write_json(
        mod_ai / "characters.json",
        {
            "version": 1,
            "cards": {
                "ASH_HERBALIST": {
                    "name": "Элина",
                    "ru": "Ты — Элина, травница из Пепельной рощи.",
                    "en": "Herbalist tending the Ash Herb Grove.",
                    "greed": 1,
                    "honesty": 5,
                    "courage": 3,
                    "talk": 4,
                    "pushy": 1,
                    "strangers": 4,
                    "voice": "Soft herbalist voice from characters.json",
                }
            },
        },
    )
    _write_json(
        mod_ai / "communities.json",
        {
            "version": 1,
            "report_delays": {"theft": 45},
            "communities": {
                "herbgrove": {
                    "name": "Пепельная роща",
                    "lawkeepers": ["ASH_DRUID"],
                    "guilds": [12, 13],
                    "guard_guilds": [13],
                    "members": ["ASH_HERBALIST", "ASH_HERB_ALLY", "ASH_DRUID"],
                }
            },
        },
    )
    _write_json(
        mod_ai / "world.json",
        {
            "title": "Эшвейл: Обновлённая долина",
            "setting_en": "in the Ember-Forged Valley of Ashvale",
            "hero_intro_en": "You speak with a seasoned wanderer.",
            "world_boundary_en": "the Ember-Forged Valley",
        },
    )
    _write_json(
        mod_ai / "prompts.json",
        {
            "persona_rules": "OVERLAY_RULES for {name} within {world_boundary}. {speech}",
            "quick_hint": "Overlay quick reply.",
        },
    )
    _write_json(
        mod_ai / "story_patches.json",
        {
            "nodes": [
                {"id": "DIA_ASH_SMITH_LEGACY", "_op": "remove"},
                {
                    "id": "DIA_ASH_SMITH_HELLO",
                    "_op": "merge",
                    "description": "Merged greeting",
                    "important": True,
                },
                {
                    "id": "DIA_ASH_HERB_QUEST",
                    "kind": "info",
                    "npc": "ASH_HERBALIST",
                    "description": "Gather emberbloom",
                    "writes": ["MIS_ASH_HERBS"],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
            ],
            "vars": {"MIS_ASH_HERBS": {"_op": "merge", "writers": ["DIA_ASH_HERB_QUEST"]}},
        },
    )

    hello = Hello(
        type="hello",
        protocol=68,
        client="test-overlay",
        codepage="utf-8",
        world="ASHVALE.ZEN",
        game_id="ashvale",
        ai_pack=str(pack_dir),
        ai_overlays=[str(mod_ai)],
    )
    pack, graph, place_book, personas = build_session_resources(
        None,
        hello,
        game_dir=None,
        default_graph=None,
        default_place_book=None,
        default_personas=PersonaProvider(None),
    )

    # 1. Voice override & TTS catalog/guild resolution via PersonaProvider
    smith_p = personas.get("ASH_SMITH", "Бран")
    assert smith_p.voice == "Overhaul: gravelly elder master-smith voice"
    herbalist_p = personas.get("ASH_HERBALIST", "Элина")
    assert herbalist_p.voice == "Soft herbalist voice from characters.json"
    druid_p = personas.get("ASH_DRUID", "Друид")
    assert druid_p.voice == "Calm herbalist sage voice"
    assert personas.get("ASH_NOVICE", "Новичок", guild=12).voice == "Gentle grove-keeper voice"

    # 2. Modified world prompt & persona_rules rendered in PersonaProvider
    assert "Ember-Forged Valley of Ashvale" in smith_p.instructions
    assert "seasoned wanderer" in smith_p.instructions
    assert "OVERLAY_RULES for Бран within the Ember-Forged Valley." in smith_p.instructions
    assert pack.prompts["quick_hint"] == "Overlay quick reply."

    # 3. Added community rule applied by LawRules / Crimes / CrimeLaw
    assert "herbgrove" in pack.law.communities
    assert pack.law.match_community(12, npc="ASH_HERBALIST") == "herbgrove"
    assert pack.law.report_delays["theft"] == 45
    mem = MemoryStore(tmp_path / "overlay_crime.db")
    try:
        stub_link = _StubLink()
        chronicle = Chronicle(stub_link, mem)  # type: ignore[arg-type]
        chronicle._on_session(Session(type="session", branch="ov-1", reason="new_game"))
        crimes = Crimes(stub_link, chronicle, graph=graph, places=place_book, law_rules=pack.law)  # type: ignore[arg-type]
        law = CrimeLaw(crimes)
        deed = HeroDeed(
            type="hero_deed",
            id="ov-deed-1",
            kind="take_item",
            position=DeedPosition(x=0.0, y=0.0, z=0.0),
            item="ITPL_HERB",
            item_name="Жароцвет",
            count=1,
            owner="ASH_HERBALIST",
            owner_npc_guild=12,
            owner_npctype=0,
            waypoint="WP_ASH_SQUARE",
            day=1,
            hour=8,
            minute=0,
            witnesses=["ASH_HERB_ALLY"],
            witnesses_metadata=[DeedWitness(npc="ASH_HERB_ALLY", guild=12, npctype=0)],
        )
        fact = crimes.record(deed)
        assert fact is not None and fact["community"] == "herbgrove"
        assert law.is_guard("ASH_DRUID", "herbgrove", {"guild": 13, "npctype": 0}) is True
        assert law.is_guard("ASH_HERB_ALLY", "herbgrove", {"guild": 12, "npctype": 0}) is False
        assert law.tick(1 * 1440 + 8 * 60 + 30) == []
        assert law.tick(1 * 1440 + 8 * 60 + 45) != []
        assert law.debt("herbgrove") == 75
    finally:
        mem.close()

    # 4. Storygraph overlay merged additively while removing/merging targeted nodes
    assert graph is not None
    assert "DIA_ASH_SMITH_HELLO" in graph.nodes
    assert graph.nodes["DIA_ASH_SMITH_HELLO"].important is True
    assert graph.nodes["DIA_ASH_SMITH_HELLO"].description == "Merged greeting"
    assert "DIA_ASH_SMITH_LEGACY" not in graph.nodes
    assert "DIA_ASH_HERB_QUEST" in graph.nodes
    assert graph.vars["MIS_ASH_HERBS"].writers == {"DIA_ASH_HERB_QUEST"}

    # 5. Live run_session E2E with the zero-Python overlay (no Khorinis leakage, gates/bounty stay off)
    llm = FakeBackend(script=[FakeStep("[neutral] Добро пожаловать в обновлённую долину.")], delay=0)
    memory = MemoryStore(tmp_path / "overlay_e2e.db")
    state = ServerState()
    done = asyncio.Event()
    exit_codes: list[int] = []
    args = _session_args()
    args.no_gates = False
    args.no_bounty = False
    env = SessionEnv(
        args=args,
        state=state,
        llm=llm,
        memory=memory,
        asr=None,
        tts=None,
        face=None,
        decider=None,
        quick=None,
        graph=None,
        place_book=None,
        journal=Journal(None),
        trace=None,
        done=done,
        personas=PersonaProvider(None),
        budget=Budget(),
        tone_quick=None,
        source=None,
        set_exit_code=exit_codes.append,
    )

    async def on_link(link: GameLink) -> None:
        await run_session(env, link)

    server = GameServer(host="127.0.0.1", port=0, on_link=on_link)
    serve_task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        async with connect(f"ws://127.0.0.1:{server.port}") as ws:
            async def send(payload: dict[str, Any]) -> None:
                await ws.send(json.dumps(payload, ensure_ascii=False))

            async def recv_until(want_type: str) -> dict[str, Any]:
                while True:
                    msg = json.loads(await asyncio.wait_for(ws.recv(), timeout=5.0))
                    if msg.get("type") == "attach":
                        await send({"type": "result", "req": msg["req"], "ok": True})
                        await send({"type": "attached", "npc": msg["npc"], "name": "Бран"})
                        await send(
                            {
                                "type": "snapshot",
                                "t": 1000,
                                "world": {"name": "ASHVALE.ZEN", "day": 1, "hour": 9, "minute": 0},
                                "npc": {
                                    "id": "ASH_SMITH",
                                    "name": "Бран",
                                    "pos": [400.0, 0.0, 0.0],
                                    "rot": 0.0,
                                    "hp": 100,
                                    "hp_max": 100,
                                    "busy": False,
                                    "action": None,
                                    "waypoint": "WP_ASH_FORGE",
                                    "nearest_waypoint": "WP_ASH_FORGE",
                                    "following": False,
                                    "inventory": [],
                                },
                                "player": {
                                    "name": "Странник",
                                    "pos": [350.0, 0.0, 0.0],
                                    "ahead": [1.0, 0.0],
                                    "right": [0.0, -1.0],
                                    "distance": 50.0,
                                    "guild": 0,
                                    "hp": 100,
                                    "hp_max": 100,
                                },
                                "nearby_npcs": [],
                                "nearby_waypoints": [{"name": "WP_ASH_FORGE", "distance": 0.0}],
                            }
                        )
                    elif msg.get("type") == "say":
                        await send(
                            {
                                "type": "line_started",
                                "npc": msg["npc"],
                                "line": msg["line"],
                                "voiced": False,
                            }
                        )
                        if want_type == "say":
                            return msg
                    elif msg.get("type") == want_type:
                        return msg

            await send(hello.model_dump())
            await send({"type": "session", "branch": "ov-e2e", "reason": "new_game"})
            await send({"type": "world_loaded", "world": "ASHVALE.ZEN"})
            await send(
                {
                    "type": "npc_roster",
                    "t": 1000,
                    "hour": 9,
                    "minute": 0,
                    "full": True,
                    "npcs": [
                        {
                            "id": "ASH_SMITH",
                            "name": "Бран",
                            "distance": 120.0,
                            "guild": 2,
                            "in_view": True,
                            "activity": "routine",
                        }
                    ],
                }
            )
            await recv_until("threat_control")
            assert state.gates is None
            assert state.bounty is None
            assert state.world_pack is not None
            assert "herbgrove" in state.world_pack.law.communities
            assert state.knowledge is not None
            assert "DIA_ASH_HERB_QUEST" in state.knowledge.graph.nodes

            await send({"type": "player_text", "text": "Здравствуй, Бран.", "focus": "ASH_SMITH"})
            await recv_until("say")
            instructions, _, _ = llm.calls[0]
            assert "OVERLAY_RULES for Бран within the Ember-Forged Valley." in instructions
            assert "Хоринис" not in instructions
    finally:
        serve_task.cancel()
        await asyncio.gather(serve_task, return_exceptions=True)
        memory.close()
        assert exit_codes == []


def test_khorinis_parity_base_gothic_worldpack(tmp_path: Path) -> None:
    """100% Khorinis parity across Gates, Bounty, Contracts, Vanilla, NpcFar, Persona, Validator, Story."""
    from gothic_ai.bounty import Bounty
    from gothic_ai.contracts import Give, Stash
    from gothic_ai.dialogue import DialogueManager
    from gothic_ai.dialogue_constants import (
        KILLERS,
        QUIET_STYLE,
        SUMMARY_INSTRUCTIONS,
        SURRENDER_CLASSIFIER,
        default_svm_events,
    )
    from gothic_ai.gamedata.storygraph import StoryGraph
    from gothic_ai.gates import Gates
    from gothic_ai.guide import Guide
    from gothic_ai.npc_far import FarWorld
    from gothic_ai.persona import VOICES
    from gothic_ai.purse import Purse
    from gothic_ai.story import FREED, freed
    from gothic_ai.storyguard import StoryGuard
    from gothic_ai.validator import PLOT_NPCS
    from gothic_ai.vanilla import VanillaQuests

    pack = WorldPack.default()
    gdata = pack.root

    # 1. Gates
    gates_raw = json.loads((gdata / "gates.json").read_text(encoding="utf-8"))
    assert pack.gates == gates_raw
    assert "MIL_310_STADTWACHE" in pack.gates["keepers"]
    assert "MIL_333_STADTWACHE" in pack.gates["keepers"]
    assert "PAL_200_HAGEN" in pack.gates["vouchers"]
    assert "VLK_412_HARAD" in pack.gates["apprentices"]["masters"]

    # 2. Bounty
    bounty_raw = json.loads((gdata / "bandit_bounty.json").read_text(encoding="utf-8"))
    assert pack.bounty == bounty_raw
    assert pack.bounty["lure_npc"] == "BDT_1013_BANDIT_L"
    assert pack.bounty["world"] == "NEWWORLD.ZEN"

    # 3. Contracts (stash) & Purse
    stash_raw = json.loads((gdata / "stash.json").read_text(encoding="utf-8"))
    assert pack.stash["stash"] == stash_raw["stash"]
    assert pack.stash["purse"] == stash_raw["purse"]

    # 4. Vanilla (quest_rewards)
    rewards_raw = json.loads((gdata / "quest_rewards.json").read_text(encoding="utf-8"))
    assert pack.quest_rewards == rewards_raw
    assert "MIS_ADDON_GREG_BRINGMETOTHECITY" in pack.quest_rewards

    # 5. NpcFar (far_fight)
    far_raw = json.loads((gdata / "far_fight.json").read_text(encoding="utf-8"))
    assert pack.far_fight == far_raw

    # 6. DialogueConstants (svm_events, prompts, killer_guilds)
    assert pack.svm_events == default_svm_events()
    assert pack.meta.killer_guilds == tuple(KILLERS) == (9,)
    assert pack.prompts["surrender_classifier"] == SURRENDER_CLASSIFIER
    assert pack.prompts["quiet_style"] == QUIET_STYLE
    assert pack.prompts["summary_instructions"] == SUMMARY_INSTRUCTIONS

    # 7. PersonaProvider (voices.json, resident_fallback)
    assert pack.voices_config.hero_voice == "15"
    assert pack.voices_config.female_indexes == ("16", "17")
    assert pack.meta.resident_fallback == "a resident of Khorinis"
    personas = PersonaProvider(None, world_pack=pack)
    assert personas.get("NONE_100_XARDAS", "Ксардас").voice == VOICES["NONE_100_XARDAS"]
    assert personas.get("BAU_950_LOBART", "Лобарт").voice == VOICES["BAU_950_LOBART"]
    assert "a resident of Khorinis" in personas.get("VLK_499_RESIDENT", "Горожанин").instructions

    # 8. Validator (plot_npcs) & Story (freed_dialogs) & Guide (special_guides)
    assert pack.meta.plot_npcs == PLOT_NPCS
    assert pack.meta.freed_dialogs == FREED
    assert "BDT_1014_BANDIT_L:CASTLEMINE_HUT" in pack.meta.special_guides
    assert pack.meta.special_guides["BDT_1014_BANDIT_L:CASTLEMINE_HUT"]["allow_outdoor_house"] is True

    freed_ops = freed(dialogs=pack.meta.freed_dialogs)
    assert len(freed_ops) == len(FREED)
    assert all(op["op"] == "disable" for op in freed_ops)

    # Instantiate subsystem classes with WorldPack.default() configs to verify runtime wiring parity
    empty_graph = StoryGraph(nodes={}, functions={}, instances={}, vars={}, quests={})
    mem = MemoryStore(tmp_path / "khorinis_parity.db")
    try:
        link = _StubLink()
        link.world = "NEWWORLD.ZEN"  # type: ignore[attr-defined]
        chronicle = Chronicle(link, mem)  # type: ignore[arg-type]
        chronicle._on_session(Session(type="session", branch="kp-1", reason="new_game"))
        dlg = DialogueManager(
            link,  # type: ignore[arg-type]
            FakeBackend(),
            personas,
            memory=mem,
            journal=Journal(None),
            world_pack=pack,
        )
        dlg.guild_of = lambda npc: 9 if npc.startswith("BDT_") else 0

        gates = Gates(link, dlg, chronicle, empty_graph, config=pack.gates)  # type: ignore[arg-type]
        assert gates.community == "city"
        assert "MIL_310_STADTWACHE" in gates.keepers
        assert "PAL_200_HAGEN" in gates.vouchers

        bounty = Bounty(link, dlg, chronicle, data=pack.bounty)  # type: ignore[arg-type]
        assert bounty.lure_npc == "BDT_1013_BANDIT_L"
        assert bounty.hideout_place == "CASTLEMINE_HUT"
        tier = bounty.tier("BDT_1013_BANDIT_L")
        assert tier is not None
        assert (
            bounty.validate_sale("BDT_1013_BANDIT_L", "client_name", [Give("ITMI_GOLD", 5, "Gold")], [])
            is not None
        )
        assert (
            bounty.validate_sale("BDT_1013_BANDIT_L", "client_name", [Give("ITMI_GOLD", 10, "Gold")], [])
            is None
        )

        stash = Stash(chronicle, data=pack.stash)
        assert stash.left("NONE_100_XARDAS").get("ITMI_GOLD", 0) > 0
        purse = Purse(chronicle, data=pack.stash)
        assert "NONE_100_XARDAS" in purse.rules

        vanilla = VanillaQuests(link, dlg, chronicle, empty_graph, quest_rewards=pack.quest_rewards)  # type: ignore[arg-type]
        assert vanilla.quest_rewards == pack.quest_rewards

        class _FakeWill:
            _generation = 1
            _now = 0
            roster: dict[str, Any] = {}
            rumors = None
            far_fight_data = pack.far_fight

            class npc_crimes:
                crimes = None

        far_world = FarWorld(_FakeWill(), far_fight_data=pack.far_fight)
        assert far_world._fight_coefficients is not None

        guard = StoryGuard(empty_graph, plot_npcs=pack.meta.plot_npcs)
        assert guard.plot("NONE_100_XARDAS") is True
        assert guard.plot("PAL_200_HAGEN") is True
        assert guard.plot("VLK_412_HARAD") is False

        guide = Guide(
            link,  # type: ignore[arg-type]
            dlg,
            None,  # type: ignore[arg-type]
            PlaceBook(pack.places_data or {}),
            guard,
            chronicle,
            special_guides=pack.meta.special_guides,
        )
        assert "BDT_1014_BANDIT_L:CASTLEMINE_HUT" in guide.special_guides
    finally:
        mem.close()


_ASHVALE_DEMO_AI_DIR = Path(__file__).resolve().parents[2] / "mods" / "examples" / "ashvale_demo" / "ai"


async def test_standalone_ashvale_demo_disables_gates_bounty_and_zero_leak(tmp_path: Path) -> None:
    """Standalone ashvale_demo runs with no_gates=False & no_bounty=False yet Gates & Bounty stay disabled."""
    ai_dir = _ASHVALE_DEMO_AI_DIR
    pack = WorldPack.from_dir(ai_dir, game_id="ashvale_demo")

    assert pack.gates == {}
    assert pack.bounty == {}
    assert pack.stash == {}
    assert pack.quest_rewards == {}
    assert pack.far_fight == {}
    assert pack.svm_events == {}
    assert pack.meta.killer_guilds == ()
    assert pack.meta.plot_npcs == ()
    assert pack.meta.freed_dialogs == ()
    assert pack.meta.special_guides == {}
    assert pack.voices_config.hero_voice is None
    assert pack.voices_config.female_indexes == ()
    for khorinis_npc in ("NONE_100_XARDAS", "BAU_950_LOBART", "PAL_200_HAGEN", "BDT_1060_DEXTER"):
        assert khorinis_npc not in pack.cards

    llm = FakeBackend(script=[FakeStep("[neutral] Добрый день.")], delay=0)
    memory = MemoryStore(tmp_path / "ashvale_solo.db")
    state = ServerState()
    done = asyncio.Event()
    exit_codes: list[int] = []
    args = _session_args()
    args.no_gates = False
    args.no_bounty = False
    args.free_bandits = True
    env = SessionEnv(
        args=args,
        state=state,
        llm=llm,
        memory=memory,
        asr=None,
        tts=None,
        face=None,
        decider=None,
        quick=None,
        graph=None,
        place_book=None,
        journal=Journal(None),
        trace=None,
        done=done,
        personas=PersonaProvider(None),
        budget=Budget(),
        tone_quick=None,
        source=None,
        set_exit_code=exit_codes.append,
    )

    async def on_link(link: GameLink) -> None:
        await run_session(env, link)

    server = GameServer(host="127.0.0.1", port=0, on_link=on_link)
    serve_task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        async with connect(f"ws://127.0.0.1:{server.port}") as ws:
            await ws.send(
                json.dumps(
                    {
                        "type": "hello",
                        "protocol": 68,
                        "client": "test-ashvale-solo",
                        "codepage": "utf-8",
                        "game_id": "ashvale_demo",
                        "ai_pack": str(ai_dir),
                    }
                )
            )
            await ws.send(json.dumps({"type": "session", "branch": "solo-1", "reason": "new_game"}))
            await ws.send(json.dumps({"type": "world_loaded", "world": "ASHVALE.ZEN"}))
            while True:
                msg = json.loads(await asyncio.wait_for(ws.recv(), timeout=5.0))
                if msg.get("type") == "threat_control":
                    break

        assert state.world_pack is not None
        assert state.gates is None
        assert state.bounty is None
        # M8e: Ashvale defines its own ai/wraths.json (ASH_VARD) and ai/tools.json (ashvale_bless_hearth)
        # with zero Khorinis/Xardas fallback.
        assert state.wrath is not None
        assert "ASH_VARD" in state.wrath.tempers
        assert "NONE_100_XARDAS" not in state.wrath.tempers
        assert state.mod_desk is not None
        assert [t.name for t in state.mod_desk.tools("ASH_MIRA")] == ["ashvale_bless_hearth"]
        assert state.story is not None and state.story.static == []
        assert state.guard is not None and state.guard.plot("NONE_100_XARDAS") is False
        assert state.dialogue is not None
        assert state.dialogue.personas.get("ASH_BRAN", "Бран").voice != ""
        assert "Khorinis" not in state.dialogue.personas.get("ASH_BRAN", "Бран").instructions
    finally:
        serve_task.cancel()
        await asyncio.gather(serve_task, return_exceptions=True)
        memory.close()
        assert exit_codes == []


def test_base_gothic_from_dir_matches_default_worldpack() -> None:
    """Loading gamedata/ via WorldPack.from_dir(..., game_id='base_gothic') matches WorldPack.default()."""
    default_pack = WorldPack.default()
    dir_pack = WorldPack.from_dir(default_pack.root, game_id="base_gothic")

    for attr in (
        "meta",
        "law",
        "gates",
        "bounty",
        "stash",
        "quest_rewards",
        "far_fight",
        "svm_events",
        "prompts",
        "voices_config",
        "cards",
        "biographies",
        "voices",
        "traits",
        "habits",
        "places_data",
        "read_original_lines",
        "ou_lines",
        "story_data",
        "story_patches",
    ):
        assert getattr(dir_pack, attr) == getattr(default_pack, attr), f"parity mismatch in {attr}"

    # Lore data should match semantically even if _merge_lore normalizes empty world_facts.
    assert (dir_pack.lore_data or {}).get("npcs") == (default_pack.lore_data or {}).get("npcs")
    assert (dir_pack.lore_data or {}).get("names") == (default_pack.lore_data or {}).get("names")
    assert (dir_pack.lore_data or {}).get("names_en") == (default_pack.lore_data or {}).get("names_en")
    assert ((dir_pack.lore_data or {}).get("world_facts") or []) == (
        (default_pack.lore_data or {}).get("world_facts") or []
    )


def test_regression_merge_dict_ops_nested_remove_and_disable(tmp_path: Path) -> None:
    """Nested _op='remove'/'disable' inside an _op='merge' block must delete keys, not re-insert _op."""
    base_dir = tmp_path / "base" / "ai"
    ov_dir = tmp_path / "ov" / "ai"
    _write_json(base_dir / "world.json", {"id": "dict_ops", "title": "DictOps"})
    _write_json(
        base_dir / "prompts.json",
        {
            "calm_attitudes": {
                "devoted": "ATT_FRIENDLY",
                "friendly": "ATT_FRIENDLY",
                "neutral": "ATT_NEUTRAL",
            },
            "nested": {"keep": 1, "drop_me": {"a": 1}, "disable_me": {"b": 2}},
        },
    )
    _write_json(
        ov_dir / "prompts.json",
        {
            "calm_attitudes": {"_op": "merge", "devoted": {"_op": "remove"}, "wary": "ATT_NEUTRAL"},
            "nested": {
                "_op": "merge",
                "drop_me": {"_op": "remove"},
                "disable_me": {"_op": "disable"},
                "added": 3,
            },
        },
    )

    pack = WorldPack.from_dir(base_dir, game_id="dict_ops").with_overlays([ov_dir])
    assert pack.prompts["calm_attitudes"] == {
        "friendly": "ATT_FRIENDLY",
        "neutral": "ATT_NEUTRAL",
        "wary": "ATT_NEUTRAL",
    }
    assert pack.prompts["nested"] == {"keep": 1, "added": 3}


def test_regression_standalone_gossip_instructions_no_gothic_leak() -> None:
    """Standalone WorldPacks without prompts.gossip_scene must not leak 'Gothic' into SceneModel."""
    from gothic_ai.dialogue import DialogueManager
    from gothic_ai.gossip import _scene_instructions

    solo = resolve_session_pack(
        None, Hello(type="hello", protocol=68, client="probe", codepage="utf-8", game_id="custom_rpg")
    )
    personas = PersonaProvider(None, world_pack=solo)
    dlg = DialogueManager(_StubLink(), FakeBackend(), personas, world_pack=solo)  # type: ignore[arg-type]
    instr = _scene_instructions(dlg, solo)
    assert "khorinis" not in instr.lower()
    assert "gothic" not in instr.lower()


async def test_regression_dialogue_voice_uses_worldpack_mood_delivery(tmp_path: Path) -> None:
    """DialogueManager._voice must use voices.json mood_delivery instead of global MOOD_DELIVERY."""
    from types import SimpleNamespace

    from gothic_ai.dialogue import DialogueManager

    class _RecordingTts:
        url = "http://fake-tts"
        timeout = 5.0

        def __init__(self) -> None:
            self.styles: list[str] = []

        async def stream(
            self,
            text: str,
            voice_id: str,
            voice: str,
            start: Any,
            chunk: Any,
            style: str = "",
            on_words: Any = None,
        ) -> Any:
            self.styles.append(style)
            await start(24000, "fake")
            await chunk(b"\x00\x00")
            return SimpleNamespace(first_chunk_s=0.01, audio_s=0.1, latency_s=0.01, provider="fake")

    ai_dir = tmp_path / "mood" / "ai"
    _write_json(ai_dir / "world.json", {"id": "mood_rpg", "title": "MoodRPG"})
    _write_json(ai_dir / "voices.json", {"mood_delivery": {"friendly": "CUSTOM_FRIENDLY_STYLE"}})
    pack = WorldPack.from_dir(ai_dir, game_id="mood_rpg")
    personas = PersonaProvider(None, world_pack=pack)
    tts = _RecordingTts()
    mem = MemoryStore(tmp_path / "mood.db")
    try:
        dlg = DialogueManager(
            _StubLink(),  # type: ignore[arg-type]
            FakeBackend(),
            personas,
            memory=mem,
            tts=tts,  # type: ignore[arg-type]
            world_pack=pack,
        )
        conv = dlg.open("NPC_1", "Bob", warm=False)
        await dlg._say(conv, "Hello there!", "R1", mood="friendly")
        assert conv.voice is not None
        await conv.voice.join()
        assert conv.voicing is not None
        conv.voicing.cancel()
        await asyncio.gather(conv.voicing, return_exceptions=True)
        assert tts.styles == ["CUSTOM_FRIENDLY_STYLE"]
    finally:
        mem.close()


def test_regression_story_remove_prunes_vars_others_and_overlay_quests(tmp_path: Path) -> None:
    """Removing a story node must prune it from vars.others and overlay quests so VanillaQuests loads."""
    from gothic_ai.vanilla import VanillaQuests

    base_dir = tmp_path / "story_base" / "ai"
    ov_dir = tmp_path / "story_ov" / "ai"
    _write_json(base_dir / "world.json", {"id": "story_rm", "title": "StoryRm"})
    _write_json(
        base_dir / "story.json",
        {
            "version": 1,
            "nodes": [
                {
                    "id": "N1",
                    "kind": "info",
                    "npc": "NPC_A",
                    "description": "N1",
                    "writes": ["V1"],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                }
            ],
            "functions": {},
            "instances": {"NPC_A": "C_NPC"},
            "vars": {"V1": {"readers": ["N1"], "writers": ["N1"], "others": ["N1"]}},
            "quests": [],
        },
    )
    _write_json(
        ov_dir / "story_patches.json",
        {
            "nodes": [{"id": "N1", "_op": "remove"}],
            "quests": [
                {
                    "var": "V1",
                    "topics": [],
                    "running": ["N1"],
                    "success": ["N1"],
                    "failed": [],
                    "obsolete": [],
                    "other": [],
                }
            ],
        },
    )

    pack = WorldPack.from_dir(base_dir, game_id="story_rm").with_overlays([ov_dir])
    graph = pack.load_story_graph()
    assert graph is not None
    assert "N1" not in graph.nodes
    assert "N1" not in graph.vars["V1"].others
    assert "N1" not in graph.quests["V1"].running
    assert "N1" not in graph.quests["V1"].success

    mem = MemoryStore(tmp_path / "story_rm.db")
    try:
        link = _StubLink()
        chronicle = Chronicle(link, mem)  # type: ignore[arg-type]
        personas = PersonaProvider(None, world_pack=pack)
        from gothic_ai.dialogue import DialogueManager

        dlg = DialogueManager(link, FakeBackend(), personas, memory=mem, world_pack=pack)  # type: ignore[arg-type]
        VanillaQuests(link, dlg, chronicle, graph, quest_rewards=pack.quest_rewards)  # type: ignore[arg-type]
    finally:
        mem.close()


def test_regression_places_remove_hides_stub_from_place_book_and_preserves_immutability(
    tmp_path: Path,
) -> None:
    """Removing a place via overlay must hide it from PlaceBook.get and keep base WorldPack immutable."""
    base_dir = tmp_path / "pl_base" / "ai"
    ov_dir = tmp_path / "pl_ov" / "ai"
    _write_json(base_dir / "world.json", {"id": "pl_rm", "title": "PlacesRm"})
    _write_json(
        base_dir / "places.json",
        {
            "version": 2,
            "world": "PL.ZEN",
            "places": [
                {
                    "id": "P1",
                    "ru": "п1",
                    "where_ru": "в п1",
                    "en": "p1",
                    "where_en": "in p1",
                    "center": [0, 0, 0],
                    "waypoints": ["WP1"],
                },
                {
                    "id": "P2",
                    "ru": "п2",
                    "where_ru": "в п2",
                    "en": "p2",
                    "where_en": "in p2",
                    "center": [100, 0, 0],
                    "waypoints": ["WP2"],
                },
            ],
        },
    )
    _write_json(
        base_dir / "lore.json",
        {
            "version": 1,
            "npcs": {"NPC_A": [{"place": "P2", "who": ["NPC_B"], "ru": "Факт"}]},
        },
    )
    _write_json(ov_dir / "places.json", {"places": [{"id": "P1", "_op": "remove"}]})

    p0 = WorldPack.from_dir(base_dir, game_id="pl_rm")
    p1 = p0.with_overlays([ov_dir])

    book = PlaceBook(p1.places_data or {})
    assert book.of("WP1") is None
    assert book.get("P1") is None
    p2 = book.of("WP2")
    assert p2 is not None and p2.id == "P2"

    # Mutating nested collections on overlaid pack must not mutate base pack.
    assert p1.places_data is not None and p0.places_data is not None
    p1.places_data["places"][1]["center"][0] = 999
    assert p0.places_data["places"][1]["center"][0] == 100
    assert p1.lore_data is not None and p0.lore_data is not None
    p1.lore_data["npcs"]["NPC_A"][0]["who"].append("NPC_C")
    assert p0.lore_data["npcs"]["NPC_A"][0]["who"] == ["NPC_B"]


def _ashvale_demo_ai_dir() -> Path:
    ai_dir = Path(__file__).resolve().parents[2] / "mods" / "examples" / "ashvale_demo" / "ai"
    assert ai_dir.is_dir()
    return ai_dir


async def test_regression_delayed_hello_past_half_second_resolves_ashvale_demo(
    tmp_path: Path,
) -> None:
    """Client sending Hello after >0.5s GPU/world init must still resolve ashvale_demo, not Khorinis."""
    ai_dir = _ashvale_demo_ai_dir()

    memory = MemoryStore(tmp_path / "delayed_hello.db")
    state = ServerState()
    done = asyncio.Event()
    exit_codes: list[int] = []
    seen_hello: list[Hello | None] = []
    env = SessionEnv(
        args=_session_args(),
        state=state,
        llm=FakeBackend(script=[], delay=0),
        memory=memory,
        asr=None,
        tts=None,
        face=None,
        decider=None,
        quick=None,
        graph=None,
        place_book=PlaceBook.load(),
        journal=Journal(None),
        trace=None,
        done=done,
        personas=PersonaProvider(None),
        budget=Budget(),
        tone_quick=None,
        source=None,
        set_exit_code=exit_codes.append,
    )

    async def on_link(link: GameLink) -> None:
        seen_hello.append(link.hello)
        await run_session(env, link)

    server = GameServer(host="127.0.0.1", port=0, on_link=on_link)
    serve_task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        url = f"ws://127.0.0.1:{server.port}"
        async with connect(url) as ws:
            # Simulate OpenGothic's ~850 ms cold GPU/world startup between WS connect and first onTick hello.
            await asyncio.sleep(0.8)
            await ws.send(
                json.dumps(
                    {
                        "type": "hello",
                        "protocol": PROTOCOL_VERSION,
                        "client": "opengothic-e2e",
                        "codepage": "utf-8",
                        "game_id": "ashvale_demo",
                        "ai_pack": str(ai_dir),
                        "ai_overlays": [],
                    }
                )
            )
            await ws.send(
                json.dumps({"type": "session", "branch": "ash-boot", "reason": "new_game"})
            )
            for _ in range(40):
                if state.world_pack is not None and state.dialogue is not None:
                    break
                await asyncio.sleep(0.025)
            assert seen_hello and seen_hello[0] is not None
            assert seen_hello[0].game_id == "ashvale_demo"
            assert state.world_pack is not None
            assert state.world_pack.meta.game_id == "ashvale_demo"
            assert not state.world_pack.is_gothic_default
    finally:
        serve_task.cancel()
        await asyncio.gather(serve_task, return_exceptions=True)
        memory.close()
        assert exit_codes == []


def test_addon_data_ou_overlay_preserves_original_ou_bin_lines(tmp_path: Path, monkeypatch: Any) -> None:
    """An addon <mod>/data/ou.json overlay on WorldPack.default() must preserve OU.BIN lines."""
    from gothic_ai.gamedata import ou

    game_dir = tmp_path / "game"
    game_dir.mkdir()
    monkeypatch.setattr(
        ou,
        "native_messages",
        lambda _game: [(b"DIA_EDDA_HI_17_00.WAV", "Проходи, не задерживайся на улице.")],
    )

    mod_dir = tmp_path / "mods" / "addon_lines"
    _write_json(
        mod_dir / "data" / "ou.json",
        {
            "ou": [
                {
                    "id": "DIA_ADDON_MAGE_GREET_01_00",
                    "speaker": "ADDON_MAGE",
                    "voice": "01",
                    "text": {"default": "The arcane seal holds for now."},
                }
            ]
        },
    )
    (mod_dir / "ai").mkdir(parents=True, exist_ok=True)

    pack = WorldPack.default().with_overlays([mod_dir / "ai"])
    assert not pack.has_data_ou
    assert "DIA_ADDON_MAGE_GREET_01_00" in pack.ou_lines

    personas = PersonaProvider(game_dir, world_pack=pack)
    edda = personas.get("VLK_471_EDDA", "Эдда")
    assert "Проходи, не задерживайся на улице." in edda.instructions
    mage = personas.get("ADDON_MAGE", "Маг")
    assert "The arcane seal holds for now." in mage.instructions


async def test_plot_npcs_propagates_to_story_validators_and_session(tmp_path: Path) -> None:
    """world.json plot_npcs must apply across StoryGuard and all story validators."""
    base_dir = tmp_path / "plot_base" / "ai"
    ov_dir = tmp_path / "plot_ov" / "ai"
    _write_json(
        base_dir / "world.json",
        {"id": "plot_demo", "title": "PlotDemo", "plot_npcs": ["BASE_PROTECTED", "OLD_GUARD"]},
    )
    _write_json(
        base_dir / "story.json",
        {
            "version": 1,
            "nodes": [
                {
                    "id": "DIA_CUSTOM_KING_HI",
                    "kind": "info",
                    "npc": "CUSTOM_KING",
                    "description": "King greeting",
                    "writes": [],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
                {
                    "id": "DIA_OLD_GUARD_HI",
                    "kind": "info",
                    "npc": "OLD_GUARD",
                    "description": "Guard greeting",
                    "writes": [],
                    "nr": 1,
                    "condition": ["int", 1],
                    "effects": [],
                },
            ],
            "functions": {},
            "instances": {"CUSTOM_KING": "C_NPC", "OLD_GUARD": "C_NPC"},
            "vars": {},
            "quests": [],
        },
    )
    _write_json(
        ov_dir / "world.json",
        {"plot_npcs": {"add": ["CUSTOM_KING"], "remove": ["OLD_GUARD"]}},
    )

    pack = WorldPack.from_dir(base_dir, game_id="plot_demo").with_overlays([ov_dir])
    assert pack.meta.plot_npcs == ("BASE_PROTECTED", "CUSTOM_KING")

    memory = MemoryStore(tmp_path / "plot_prop.db")
    state = ServerState()
    done = asyncio.Event()
    exit_codes: list[int] = []
    args = _session_args()
    args.no_director = False
    env = SessionEnv(
        args=args,
        state=state,
        llm=FakeBackend(script=[], delay=0),
        memory=memory,
        asr=None,
        tts=None,
        face=None,
        decider=None,
        quick=None,
        graph=None,
        place_book=None,
        journal=Journal(None),
        trace=None,
        done=done,
        personas=PersonaProvider(None),
        budget=Budget(),
        tone_quick=None,
        source=None,
        set_exit_code=exit_codes.append,
    )

    async def on_link(link: GameLink) -> None:
        await run_session(env, link)

    server = GameServer(host="127.0.0.1", port=0, on_link=on_link)
    serve_task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        url = f"ws://127.0.0.1:{server.port}"
        async with connect(url) as ws:
            await ws.send(
                json.dumps(
                    {
                        "type": "hello",
                        "protocol": PROTOCOL_VERSION,
                        "client": "plot-test",
                        "codepage": "utf-8",
                        "game_id": "plot_demo",
                        "ai_pack": str(base_dir),
                        "ai_overlays": [str(ov_dir)],
                    }
                )
            )
            await ws.send(json.dumps({"type": "session", "branch": "plot-1", "reason": "new_game"}))
            for _ in range(40):
                if state.consequences is not None and state.author is not None and state.book is not None:
                    break
                await asyncio.sleep(0.025)
            assert state.guard is not None and state.guard.rules is not None
            assert state.director is not None
            assert state.amends is not None
            assert state.book is not None
            assert state.author is not None
            assert state.consequences is not None
            for validator_rules in (
                state.guard.rules,
                state.director.rules,
                state.amends.rules,
                state.book.rules,
                state.author.rules,
                state.author.book.rules,
                state.consequences.rules,
            ):
                assert validator_rules.plot_npc("CUSTOM_KING") is True
                assert validator_rules.plot_npc("OLD_GUARD") is False
    finally:
        serve_task.cancel()
        await asyncio.gather(serve_task, return_exceptions=True)
        memory.close()
        assert exit_codes == []






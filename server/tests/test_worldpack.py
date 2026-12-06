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
    assert PROTOCOL_VERSION == 68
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



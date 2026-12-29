"""Tests for bounded-context subsystem facades and `ServerState` compatibility."""

from __future__ import annotations

import ast
import asyncio
import tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock, Mock

from gothic_ai.session import ServerState, _cleanup_session
from gothic_ai.subsystems import (
    CrimeSubsystem,
    DialogueSubsystem,
    StorySubsystem,
    VoiceSubsystem,
    WorldSubsystem,
)

FACADE_FIELDS: dict[str, tuple[str, ...]] = {
    "dialogue_ctx": (
        "dialogue", "talk", "combat_barks", "mercy", "interject", "beasts",
        "wrath", "parley", "bounty", "deals", "concerns", "gossip", "initiative",
    ),
    "voice_ctx": ("voice",),
    "crime_ctx": (
        "crimes", "npc_crimes", "blame", "npc_will", "npc_crime_law", "crime_law",
        "crime_memory", "crime_react", "crime_meet", "witnesses", "found_traces",
    ),
    "story_ctx": (
        "story", "chronicle", "quests", "director", "occasions", "questlog",
        "showrunner", "feats", "fates", "fate_cards", "feat_challenges", "vanilla",
        "gates", "amends", "author", "chains", "cast", "casting", "triggers", "book",
        "consequences", "knowledge", "guard", "rumors", "people_knowledge", "trust",
        "mod_desk",
    ),
    "world_ctx": (
        "world_pack", "brain", "incidents", "day", "perception", "sightings",
        "chests", "bodies", "whereabouts", "lore", "guide", "meetings", "errands",
    ),
}


def test_server_state_creates_five_facades_and_roundtrips_all_legacy_attributes():
    state = ServerState()
    assert isinstance(state.dialogue_ctx, DialogueSubsystem)
    assert isinstance(state.voice_ctx, VoiceSubsystem)
    assert isinstance(state.crime_ctx, CrimeSubsystem)
    assert isinstance(state.story_ctx, StorySubsystem)
    assert isinstance(state.world_ctx, WorldSubsystem)

    total = 0
    for ctx_name, fields in FACADE_FIELDS.items():
        facade = getattr(state, ctx_name)
        for field_name in fields:
            total += 1
            assert getattr(state, field_name) is None
            assert getattr(facade, field_name) is None
            sentinel = object()
            setattr(state, field_name, sentinel)
            assert getattr(state, field_name) is sentinel
            assert getattr(facade, field_name) is sentinel
            other = object()
            setattr(facade, field_name, other)
            assert getattr(state, field_name) is other
    assert total == 65


async def test_cleanup_session_handles_disabled_and_enabled_subsystems():
    # All optional subsystems disabled (None): teardown succeeds cleanly.
    empty = ServerState()
    await _cleanup_session(
        empty, bodypilot=None, body_task=None, tasks=[], feat_image_root=None, brain=None,
    )

    # Enabled subsystems are closed via their owning facades and temporary art root is cleaned up.
    state = ServerState()
    closed: list[str] = []

    def async_closer(name: str) -> SimpleNamespace:
        async def close() -> None:
            closed.append(name)

        return SimpleNamespace(close=close)

    state.feats = async_closer("feats")
    state.fates = async_closer("fates")
    state.fate_cards = async_closer("fate_cards")
    state.feat_challenges = SimpleNamespace(close=lambda: closed.append("feat_challenges"))
    state.questlog = async_closer("questlog")
    state.book = async_closer("book")
    state.consequences = async_closer("consequences")
    state.quests = async_closer("quests")
    state.amends = async_closer("amends")
    state.gates = async_closer("gates")
    state.vanilla = async_closer("vanilla")
    for name in (
        "crime_react", "npc_crime_law", "npc_will", "npc_crimes",
        "blame", "crime_meet", "crime_memory", "crimes", "crime_law",
    ):
        setattr(state, name, async_closer(name))
    state.witnesses = async_closer("witnesses")
    state.parley = async_closer("parley")
    state.deals = async_closer("deals")

    pilot = SimpleNamespace(aclose=AsyncMock(side_effect=lambda: closed.append("bodypilot")))
    task = SimpleNamespace(cancel=Mock())
    brain = SimpleNamespace(cancel=Mock())
    img_dir = tempfile.TemporaryDirectory(prefix="test-session-feat-")
    img_path = Path(img_dir.name)
    assert await asyncio.to_thread(img_path.is_dir)

    await _cleanup_session(
        state,
        bodypilot=pilot,
        body_task=None,
        tasks=[task],
        feat_image_root=img_dir,
        brain=brain,
    )
    task.cancel.assert_called_once_with()
    brain.cancel.assert_called_once_with()
    assert not await asyncio.to_thread(img_path.exists)
    assert closed == [
        "bodypilot",
        "feats", "fates", "fate_cards", "feat_challenges", "questlog", "book", "consequences",
        "quests", "amends", "gates", "vanilla",
        "crime_react", "npc_crime_law", "npc_will", "npc_crimes",
        "blame", "crime_meet", "crime_memory", "crimes", "crime_law", "witnesses", "parley", "deals",
    ]


def test_subsystems_modules_do_not_import_session_or_sibling_facades_at_runtime():
    import gothic_ai.subsystems as pkg

    pkg_dir = Path(pkg.__file__).resolve().parent
    facades = ("dialogue", "voice", "crime", "story", "world")
    for name in facades:
        source = (pkg_dir / f"{name}.py").read_text(encoding="utf-8")
        tree = ast.parse(source, filename=f"{name}.py")
        for node in tree.body:
            if isinstance(node, ast.ImportFrom):
                mod = node.module or ""
                assert mod != "session", f"subsystems.{name} must not import session.py"
                assert not (node.level == 1 and mod in facades), (
                    f"subsystems.{name} must not import sibling facade .{mod} at runtime"
                )


async def test_story_subsystem_close_closes_quests():
    empty = StorySubsystem()
    await empty.close()

    quests = SimpleNamespace(close=AsyncMock())
    amends = SimpleNamespace(close=AsyncMock())
    consequences = SimpleNamespace(close=AsyncMock())
    gates = SimpleNamespace(close=AsyncMock())
    vanilla = SimpleNamespace(close=AsyncMock())
    story = StorySubsystem(
        quests=quests, amends=amends, consequences=consequences, gates=gates, vanilla=vanilla,
    )
    await story.close()
    consequences.close.assert_awaited_once_with()
    quests.close.assert_awaited_once_with()
    amends.close.assert_awaited_once_with()
    gates.close.assert_awaited_once_with()
    vanilla.close.assert_awaited_once_with()


async def test_crime_subsystem_close_closes_witnesses():
    empty = CrimeSubsystem()
    await empty.close()

    witnesses = SimpleNamespace(close=AsyncMock())
    crime = CrimeSubsystem(witnesses=witnesses)
    await crime.close()
    witnesses.close.assert_awaited_once_with()


async def test_dialogue_subsystem_close_closes_parley():
    empty = DialogueSubsystem()
    await empty.close()

    parley = SimpleNamespace(close=AsyncMock())
    dialogue = DialogueSubsystem(parley=parley)
    await dialogue.close()
    parley.close.assert_awaited_once_with()


async def test_dialogue_subsystem_close_closes_deals():
    empty = DialogueSubsystem()
    await empty.close()

    deals = SimpleNamespace(close=AsyncMock(), end=lambda *_a: None)
    dialogue = DialogueSubsystem(deals=deals)
    await dialogue.close()
    deals.close.assert_awaited_once_with()

    other_cb = Mock()
    deals2 = SimpleNamespace(close=AsyncMock(), end=lambda *_a: None)
    talk = SimpleNamespace(on_talk_end=[other_cb, deals2.end])
    dialogue2 = DialogueSubsystem(talk=talk, deals=deals2)
    await dialogue2.close()
    deals2.close.assert_awaited_once_with()
    assert talk.on_talk_end == [other_cb]

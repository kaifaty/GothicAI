"""CLI defaults start the director only for ordinary play."""

import argparse
import asyncio
import importlib.util
import json
import pkgutil
from pathlib import Path
from types import ModuleType, SimpleNamespace
from unittest.mock import AsyncMock, Mock

import pytest

from gothic_ai import cli, scenarios, session
from gothic_ai.llm.off import ModelOff, OffBackend
from gothic_ai.scenarios import dispatch


@pytest.mark.parametrize(("scenario", "llm", "expected"), [
    ("m0", "auto", "off"),
    *[(scenario, "auto", "off") for scenario in (
        "deal", "contract", "debt", "xardas_money", "deal_demo",
        "bandit_parley", "bandit_bounty", "road_bandits", "calm", "companion", "neural-talk",
        "rescue", "rescue_self",
    )],
    ("haggle", "auto", "scenario haggle is live: set LLM=chatgpt|openai|local"),
    ("m0", "fake", "invalid choice: 'fake'"),
    ("m0", "chatgpt", "scenario m0 requires --llm off"),
    ("deal", "chatgpt", "scenario deal requires --llm off"),
    ("haggle", "off", "scenario haggle is live: set LLM=chatgpt|openai|local"),
    *[(scenario, llm, f"scenario {scenario} is live: set LLM=chatgpt|openai|local")
      for scenario in ("live_lies", "live_deals", "live_npc", "live_director")
      for llm in ("auto", "off")],
    *[(scenario, "chatgpt", "chatgpt") for scenario in ("live_npc", "live_director")],
    *[(suite, "fake", "invalid choice: 'fake'") for suite in ("live_lies", "live_deals")],
    (None, "auto", "--llm auto requires --scenario"),
    *[
        (scenario, llm, "off" if llm == "auto" else f"scenario {scenario} requires --llm off")
        for scenario in (
            "witness", "wrath", "amends", "amends_deal", "trace", "broken", "gate", "gate_vouch", "greg",
            "crime_ally", "crime_law", "crime_talk", "trace_crime", "cover", "cover_subject",
            "cheat", "frame", "crime_meet", "crime_director", "npc_director",
            "ground", "remembers", "cave", "seen", "group", "gossip", "gossip_demo", "face_cues_demo",
            "face_eyes_demo", "face_brows_demo", "face_listen_demo",
            "repair", "authored", "character", "chain", "own_amend", "own_repair",
            "showrunner", "vanilla_line", "feats", "feat_fame",
            "m1", "m2", "m3", "m5", "m5c", "m5e", "tts",
            "combat_barks", "mercy", "hero_yield", "humiliate",
        )
        for llm in ("auto", "chatgpt")
    ],
])
def test_scenario_llm_groups(monkeypatch, capsys, scenario, llm, expected):
    serve = AsyncMock(return_value=0)
    monkeypatch.setattr(cli, "serve", serve)
    flags = ["--scenario", scenario] if scenario else []
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--llm", llm, *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    if expected in {"off", "chatgpt"}:
        assert exit.value.code == 0
        assert serve.await_args.args[0].llm == expected
    else:
        assert exit.value.code == 2
        assert expected in capsys.readouterr().err
        serve.assert_not_awaited()


def test_scenario_groups_match_main_census():
    from gothic_ai.scenarios.groups import GIVEN, LIVE, OFF, RUN

    # Preserve groups and RUN settings from origin/main at 1591a1472ad5,
    # including the intentional exclusive display settings for body scenarios.
    # Omit new scenarios to avoid shared edits when adding them.
    # Update existing entries only for intentional changes to their group or RUN settings.
    expected = {
        "amends": ("GIVEN", {"save": True, "timeout": 240}),
        "amends_deal": ("GIVEN", {"save": True, "timeout": 240}),
        "authored": ("GIVEN", {"save": True, "timeout": 240}),
        "bandit_bounty": ("GIVEN", {"save": False, "timeout": 240}),
        "bandit_hold": ("OFF", {"save": False, "timeout": 240}),
        "bandit_parley": ("GIVEN", {"save": False, "timeout": 240}),
        "broken": ("GIVEN", {
            "save": True, "timeout": 240,
            "env": {"OPENGOTHIC_FRACTURE": "~/.local/share/gothic-ai/fracture"},
        }),
        "calm": ("GIVEN", {"save": False, "timeout": 240}),
        "cast": ("OFF", {"save": True, "timeout": 240}),
        "cave": ("GIVEN", {"save": False, "timeout": 240}),
        "chain": ("GIVEN", {"save": True, "timeout": 240}),
        "character": ("GIVEN", {"save": True, "timeout": 240}),
        "cheat": ("GIVEN", {"save": True, "timeout": 720}),
        "check_walk": ("OFF", {"save": False, "timeout": 240}),
        "chests": ("GIVEN", {"save": False, "timeout": 240}),
        "chests_lobart": ("LIVE", None),
        "combat_barks": ("GIVEN", {"save": False, "timeout": 240}),
        "companion": ("GIVEN", {"save": False, "timeout": 240, "exclusive": True}),
        "contract": ("GIVEN", {"save": False, "timeout": 240}),
        "cover": ("GIVEN", {"save": True, "timeout": 720}),
        "cover_subject": ("GIVEN", {"save": True, "timeout": 720}),
        "crime_ally": ("GIVEN", {"save": False, "timeout": 240}),
        "crime_director": ("GIVEN", {"save": True, "timeout": 900}),
        "crime_law": ("GIVEN", {"save": True, "timeout": 420}),
        "crime_meet": ("GIVEN", {"save": True, "timeout": 600}),
        "crime_react": ("OFF", {"save": True, "timeout": 420}),
        "crime_talk": ("GIVEN", {"save": True, "timeout": 600}),
        "crimes": ("OFF", {"save": True, "timeout": 420}),
        "day": ("GIVEN", {"save": True, "timeout": 480}),
        "deal": ("GIVEN", {"save": True, "timeout": 240}),
        "deal_demo": ("GIVEN", {"save": False, "timeout": 240}),
        "death_load": ("OFF", {"save": False, "timeout": 240}),
        "debt": ("GIVEN", {"save": True, "timeout": 240}),
        "errand": ("GIVEN", {"save": True, "timeout": 1500}),
        "errand_far": ("GIVEN", {"save": True, "timeout": 1500}),
        "errand_fork": ("GIVEN", {"save": True, "timeout": 1500}),
        "errand_give": ("GIVEN", {"save": True, "timeout": 240}),
        "face_cues_demo": ("GIVEN", {"save": False, "timeout": 240}),
        "face_eyes_demo": ("GIVEN", {"save": False, "timeout": 240}),
        "face_brows_demo": ("GIVEN", {"save": False, "timeout": 240}),
        "face_listen_demo": ("GIVEN", {"save": False, "timeout": 240}),
        "feat_fame": ("GIVEN", {"save": False, "timeout": 420}),
        "feats": ("GIVEN", {"save": False, "timeout": 240}),
        "fight_reactions_bandits": ("GIVEN", {"save": False, "timeout": 300, "exclusive": True}),
        "fight_reactions_flee": ("GIVEN", {"save": False, "timeout": 180, "exclusive": True}),
        "fight_reactions_sight": ("OFF", {"save": False, "timeout": 180, "exclusive": True}),
        "fight_reactions_wolf": ("GIVEN", {"save": False, "timeout": 180, "exclusive": True}),
        "follow_back": ("OFF", {"save": False, "timeout": 240}),
        "frame": ("GIVEN", {"save": True, "timeout": 900}),
        "gate": ("GIVEN", {"save": False, "timeout": 240}),
        "gate_vouch": ("GIVEN", {"save": False, "timeout": 240}),
        "gossip": ("GIVEN", {"save": True, "timeout": 420, "env": {"DECIDER_URL": ""}}),
        "gossip_demo": ("GIVEN", {"save": True, "timeout": 240}),
        "graph": ("OFF", {"save": False, "timeout": 240}),
        "greg": ("GIVEN", {"save": False, "timeout": 240}),
        "ground": ("GIVEN", {"save": False, "timeout": 240}),
        "group": ("GIVEN", {"save": False, "timeout": 240}),
        "haggle": ("LIVE", None),
        "hearing": ("OFF", {"save": False, "timeout": 240}),
        "hero_yield": ("GIVEN", {"save": False, "timeout": 240}),
        "humiliate": ("GIVEN", {"save": False, "timeout": 240}),
        "initiative": ("GIVEN", {"save": True, "timeout": 240}),
        "interject": ("LIVE", None),
        "knows": ("OFF", {"save": False, "timeout": 240}),
        "lead": ("GIVEN", {"save": True, "timeout": 540}),
        "lie": ("GIVEN", {"save": True, "timeout": 240}),
        "live_deals": ("LIVE", None),
        "live_director": ("LIVE", None),
        "live_lies": ("LIVE", None),
        "live_npc": ("LIVE", None),
        "load_rewind": ("OFF", {"save": False, "timeout": 240}),
        "m0": ("OFF", {"save": False, "timeout": 240}),
        "m1": ("GIVEN", {"save": False, "timeout": 240}),
        "m2": ("GIVEN", {"save": False, "timeout": 240}),
        "m3": ("GIVEN", {"save": False, "timeout": 240}),
        "m4": ("OFF", {"save": False, "timeout": 240}),
        "m5": ("GIVEN", {"save": False, "timeout": 240}),
        "m5b": ("OFF", {"save": False, "timeout": 240}),
        "m5c": ("GIVEN", {"save": False, "timeout": 240}),
        "m5e": ("GIVEN", {"save": False, "timeout": 240}),
        "m6": ("OFF", {"save": False, "timeout": 240}),
        "meet": ("GIVEN", {"save": True, "timeout": 600}),
        "meet_missed": ("GIVEN", {"save": True, "timeout": 700}),
        "memprobe": ("OFF", {
            "save": False, "timeout": 1200,
            "env": {"MEMPROBE_CYCLES": "8", "MEMPROBE_PHASES": "wave,save,load,spawn,teleport"},
        }),
        "mercy": ("GIVEN", {"save": False, "timeout": 240}),
        "neural": ("OFF", {"save": False, "timeout": 240, "exclusive": True}),
        "neural-companion": ("OFF", {"save": False, "timeout": 240, "exclusive": True}),
        "neural-group": ("OFF", {"save": False, "timeout": 240, "exclusive": True}),
        "neural-load": ("OFF", {"save": False, "timeout": 240, "exclusive": True}),
        "neural-soak": ("OFF", {
            "save": False, "timeout": 900, "exclusive": True,
            "env": {"GOTHIC_SOAK_SECONDS": "300", "BENCH_CLASS": "quiet"},
        }),
        "neural-still": ("OFF", {"save": False, "timeout": 1200, "exclusive": True}),
        "neural-talk": ("GIVEN", {"save": False, "timeout": 240, "exclusive": True}),
        "noise": ("GIVEN", {"save": True, "timeout": 240}),
        "npc_deeds": ("OFF", {"save": True, "timeout": 720}),
        "npc_director": ("GIVEN", {"save": True, "timeout": 720}),
        "npc_far": ("GIVEN", {"save": True, "timeout": 720}),
        "npc_will": ("OFF", {"save": True, "timeout": 240}),
        "occasions": ("OFF", {"save": True, "timeout": 240}),
        "orders": ("GIVEN", {"save": False, "timeout": 360}),
        "own": ("OFF", {"save": True, "timeout": 240}),
        "own_amend": ("GIVEN", {"save": True, "timeout": 240}),
        "own_repair": ("GIVEN", {"save": True, "timeout": 240}),
        "person": ("OFF", {"save": True, "timeout": 240}),
        "places": ("OFF", {"save": False, "timeout": 240}),
        "programs": ("OFF", {"save": False, "timeout": 240}),
        "quest_law": ("OFF", {"save": True, "timeout": 600}),
        "questlog": ("OFF", {"save": True, "timeout": 300}),
        "remembers": ("GIVEN", {"save": False, "timeout": 240}),
        "repair": ("GIVEN", {"save": False, "timeout": 240}),
        "requires": ("OFF", {"save": True, "timeout": 240}),
        "rescue": ("GIVEN", {"save": False, "timeout": 240, "exclusive": True}),
        "rescue_self": ("GIVEN", {"save": False, "timeout": 240, "exclusive": True}),
        "road_bandits": ("GIVEN", {"save": False, "timeout": 240}),
        "rumor": ("GIVEN", {"save": True, "timeout": 240}),
        "see": ("OFF", {"save": False, "timeout": 240}),
        "seen": ("GIVEN", {"save": True, "timeout": 240}),
        "showrunner": ("GIVEN", {"save": True, "timeout": 240}),
        "showrunner_live": ("LIVE", None),
        "stages": ("OFF", {"save": True, "timeout": 240}),
        "surrender_live": ("LIVE", None),
        "svm_lines": ("OFF", {"save": False, "timeout": 240}),
        "trace": ("GIVEN", {"save": True, "timeout": 240}),
        "trace_crime": ("GIVEN", {
            "save": True, "timeout": 240,
            "env": {"OPENGOTHIC_FRACTURE": "~/.local/share/gothic-ai/fracture"},
        }),
        "trigger": ("OFF", {"save": True, "timeout": 240}),
        "tts": ("GIVEN", {"save": False, "timeout": 240}),
        "vanilla_line": ("GIVEN", {"save": True, "timeout": 420}),
        "vanilla_line_live": ("LIVE", None),
        "vcheck": ("GIVEN", {"save": True, "timeout": 240}),
        "vgive": ("GIVEN", {"save": False, "timeout": 240}),
        "vlie": ("GIVEN", {"save": True, "timeout": 240}),
        "vspare": ("GIVEN", {"save": False, "timeout": 900}),
        "websocket": ("OFF", {"save": True, "timeout": 240}),
        "witness": ("GIVEN", {"save": True, "timeout": 240}),
        "wolf": ("OFF", {"save": False, "timeout": 240}),
        "wolf_load": ("OFF", {"save": False, "timeout": 240}),
        "wrath": ("GIVEN", {"save": False, "timeout": 240}),
        "xardas_money": ("GIVEN", {"save": False, "timeout": 240}),
    }
    for group, actual in (("OFF", OFF), ("GIVEN", GIVEN), ("LIVE", LIVE)):
        assert actual & expected.keys() == {
            name for name, (declared, _) in expected.items() if declared == group
        }
    assert {name: run for name, run in RUN.items() if name in expected} == {
        name: run for name, (_, run) in expected.items() if run is not None
    }


def test_scenario_groups_reject_duplicate_names(monkeypatch):
    from gothic_ai.scenarios import groups

    first = ModuleType("gothic_ai.scenarios.first")
    second = ModuleType("gothic_ai.scenarios.second")
    first.SCENARIOS = {"duplicate": ("OFF", {"save": False, "timeout": 240})}
    second.SCENARIOS = first.SCENARIOS
    modules = {module.__name__: module for module in (first, second)}
    monkeypatch.setattr(pkgutil, "iter_modules", Mock(return_value=[
        SimpleNamespace(name=name) for name in modules
    ]))
    monkeypatch.setattr(importlib, "import_module", modules.__getitem__)
    spec = importlib.util.spec_from_file_location(groups.__name__, groups.__file__)
    fresh = importlib.util.module_from_spec(spec)
    with pytest.raises(ValueError, match=(
        "scenario duplicate declared in both gothic_ai.scenarios.first and gothic_ai.scenarios.second"
    )):
        spec.loader.exec_module(fresh)


def test_every_cli_scenario_has_exactly_one_model_group(monkeypatch, capsys):
    groups = (cli.OFF, cli.GIVEN, cli.LIVE)
    parse_args = cli.argparse.ArgumentParser.parse_args
    choices = []

    def capture(parser, *args, **kwargs):
        if parser.prog == "gothic-ai":
            sub = next(action for action in parser._actions if action.dest == "command")
            serve = sub.choices["serve"]
            choices.extend(next(action.choices for action in serve._actions if action.dest == "scenario"))
        return parse_args(parser, *args, **kwargs)

    monkeypatch.setattr(cli.argparse.ArgumentParser, "parse_args", capture)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "--help"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0
    assert choices
    for scenario in choices:
        assert sum(scenario in group for group in groups) == 1, (
            f"scenario {scenario} must declare exactly one model group in its module"
        )
    assert set(choices) == set().union(*groups)

    monkeypatch.setattr(cli, "OFF", cli.OFF - {"m0"})
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--scenario", "m0", "--llm", "auto"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 2
    assert "scenario m0 has no model group (docs/e2e.md)" in capsys.readouterr().err


def test_cards_command_generates_from_the_connected_world(monkeypatch, capsys):
    graph = object()
    people = [{"npc": "BAU_950_LOBART", "name": "Lobart", "guild": 8, "routine": []}]
    link = SimpleNamespace(wait_world=AsyncMock(), story_people=AsyncMock(return_value=people))
    backend = SimpleNamespace(aclose=AsyncMock())
    subject = SimpleNamespace(npc="BAU_950_LOBART")
    card = object()

    class Server:
        def __init__(self, host, port):
            assert (host, port) == ("127.0.0.1", 47817)

        async def serve_forever(self):
            await asyncio.Future()

        async def wait_link(self):
            return link

    monkeypatch.setattr(cli, "GameServer", Server)
    monkeypatch.setattr(cli, "_story_graph", Mock(return_value=graph))
    monkeypatch.setattr(cli, "_backend", Mock(return_value=backend))
    monkeypatch.setattr(cli.characters, "load", Mock(return_value={subject.npc: object()}))
    subjects = Mock(return_value=[subject])
    monkeypatch.setattr(cli.characters, "subjects", subjects)
    write = AsyncMock(return_value=({subject.npc: card}, []))
    monkeypatch.setattr(cli.characters, "write", write)
    save = Mock()
    monkeypatch.setattr(cli.characters, "save", save)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "cards", "--only", " bau_950_lobart, "])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0
    subjects.assert_called_once_with(graph, people, {subject.npc})
    write.assert_awaited_once_with(backend, [subject])
    save.assert_called_once_with({subject.npc: card})
    backend.aclose.assert_awaited_once()
    assert "1 of 1 cards written" in capsys.readouterr().out

    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--scenario", "cards"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 2
    assert "invalid choice: 'cards'" in capsys.readouterr().err
    monkeypatch.setattr("sys.argv", ["gothic-ai", "cards", "--llm", "off"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 2
    assert "cards requires --llm chatgpt|openai|local" in capsys.readouterr().err


def test_story_graph_is_optional_before_the_game_publishes_its_base(tmp_path, monkeypatch, caplog):
    game = tmp_path / "game"
    game.mkdir()
    monkeypatch.delenv("OPENGOTHIC_BASE", raising=False)
    monkeypatch.setenv("OPENGOTHIC_BASE_CACHE", str(tmp_path / "cache"))
    assert cli._story_graph(SimpleNamespace(story_graph=None), game) is None
    assert f"no ready base for {game}" in caplog.text
    assert "prepare it with content-convert resolve or set OPENGOTHIC_BASE" in caplog.text


@pytest.mark.parametrize(("scenario", "backend_kind", "outcome", "code"), [
    (None, "off", "clean", 0),
    ("m0", "off", "clean", 0),
    ("m0", "off", "caught", 1),
    ("m0", "off", "uncaught", 1),
    ("m0", "off", "unused", 1),
    ("m0", "off", "used", 0),
])
def test_scenario_start_marker_waits_for_world_and_precedes_scenario(
    monkeypatch, caplog, tmp_path, scenario, backend_kind, outcome, code,
):
    real_serve = cli.serve
    captured = []

    async def capture_args(args):
        captured.append(args)
        return 0

    flags = [
        "--llm", backend_kind, "--no-voice", "--no-tts", "--no-brain", "--no-quick", "--no-neural-body",
        "--no-director", "--no-knowledge", "--no-questlog", "--no-crimes", "--no-gates",
        "--no-occasions", "--no-console", "--no-trace", "--memory-db", ":memory:",
        "--game-dir", str(tmp_path), "--exit-after",
    ]
    if scenario is not None:
        flags += ["--scenario", scenario]
    monkeypatch.delenv("GOTHIC_SOAK_CONTROL", raising=False)
    monkeypatch.setattr(cli, "serve", capture_args)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0
    backend = cli._backend(captured[0])
    monkeypatch.setattr(cli, "_backend", lambda args: backend)
    monkeypatch.setattr(cli.places.PlaceBook, "load", Mock(return_value=None))
    parley = Mock(wraps=session.Parley)
    monkeypatch.setattr(session, "Parley", parley)
    caplog.set_level("INFO", logger="gothic_ai")

    def markers():
        return [record.getMessage() for record in caplog.records if "checks started" in record.getMessage()]

    async def exercise():
        link = cli.GameLink(SimpleNamespace(send=AsyncMock()))
        wait_entered = asyncio.Event()
        scenario_entered = asyncio.Event()
        real_wait_world = link.wait_world

        async def wait_world():
            wait_entered.set()
            return await real_wait_world()

        link.wait_world = wait_world

        async def run_scenario(actual_link, npc):
            assert actual_link is link
            assert link.world == "NEWWORLD.ZEN"
            assert markers() == ["scenario m0: checks started"]
            scenario_entered.set()
            if isinstance(backend, OffBackend):
                if outcome in {"unused", "used"}:
                    backend.silent("Cavalorn stays quiet", who="CAVALORN")
                if outcome in {"caught", "uncaught", "used"}:
                    try:
                        async for _ in backend.stream(
                            instructions="", messages=[], cache_key="CAVALORN",
                        ):
                            pass
                    except ModelOff:
                        if outcome == "uncaught":
                            raise
            return []

        run_scenario_mock = AsyncMock(side_effect=run_scenario)
        monkeypatch.setattr(scenarios, "m0_smoke", run_scenario_mock)

        class FakeServer:
            def __init__(self, host, port, on_link):
                self.on_link = on_link

            async def serve_forever(self):
                session = asyncio.create_task(self.on_link(link))
                try:
                    if scenario is not None:
                        await wait_entered.wait()
                    else:
                        await asyncio.sleep(0)
                    assert markers() == []
                    run_scenario_mock.assert_not_awaited()
                    if scenario is not None:
                        link.world = "NEWWORLD.ZEN"
                        link._world_ready.set()
                        await scenario_entered.wait()
                    link.closed.set()
                    await session
                finally:
                    session.cancel()
                    await asyncio.gather(session, return_exceptions=True)

        monkeypatch.setattr(cli, "GameServer", FakeServer)
        assert await asyncio.wait_for(real_serve(captured[0]), timeout=5) == code
        assert parley.call_args.kwargs["hail"] is (scenario is None)
        assert markers() == (["scenario m0: checks started"] if scenario is not None else [])
        assert run_scenario_mock.await_count == int(scenario is not None)
        records = [record.getMessage() for record in caplog.records]
        checks = {key: next((line for line in records if f": {key}: " in line), "")
                  for key in ("model_off", "givens_used")}
        if backend_kind == "off" and scenario is not None:
            assert ("failed" in checks["model_off"]) == (outcome in {"caught", "uncaught"})
            assert ("failed" in checks["givens_used"]) == (outcome == "unused")
            assert all(checks.values())
            if outcome == "used":
                assert "scenario m0: given: Cavalorn stays quiet" in records
        else:
            assert not any(checks.values())

    asyncio.run(exercise())


@pytest.mark.parametrize(("flags", "websocket"), [([], True), (["--no-websocket"], False)])
def test_serve_arguments_select_responses_transport(monkeypatch, flags, websocket):
    monkeypatch.setenv("OPENAI_API_KEY", "e2e-placeholder")

    async def serve(args):
        backend = cli._backend(args)
        try:
            assert backend._websocket is websocket
        finally:
            await backend.aclose()
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--llm", "openai", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize(
    ("flags", "running"),
    [
        ([], True),
        (["--no-showrunner"], False),
        (["--scenario", "m0", "--llm", "off"], False),
        (["--scenario", "showrunner", "--llm", "off"], False),
        (["--scenario", "showrunner_live"], False),
    ],
)
def test_serve_arguments_control_showrunner_task(monkeypatch, flags, running):
    showrunner = SimpleNamespace(run=AsyncMock())

    async def serve(args):
        task = session._start_showrunner(args, showrunner)
        assert isinstance(task, asyncio.Task) is running
        if task is not None:
            await task
        assert showrunner.run.await_count == int(running)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


def test_showrunner_opt_in_flag_is_removed(monkeypatch, capsys):
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--showrunner"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 2
    assert "unrecognized arguments: --showrunner" in capsys.readouterr().err


@pytest.mark.parametrize("flags", [[], ["--no-feat-challenges"], ["--no-feats"], ["--no-fate-card"]])
def test_feat_challenge_flags(monkeypatch, flags):
    async def serve(args):
        assert args.no_feat_challenges == ("--no-feat-challenges" in flags)
        assert args.no_feats == ("--no-feats" in flags)
        assert args.no_fate_card == ("--no-fate-card" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("flags", [[], ["--scenario", "questlog", "--llm", "auto"], ["--no-questlog"]])
def test_questlog_is_enabled_by_default_including_scenarios(monkeypatch, flags):
    async def serve(args):
        assert args.no_questlog == ("--no-questlog" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("flags", [[], ["--no-combat-barks"]])
def test_combat_barks_are_enabled_by_default(monkeypatch, flags):
    async def serve(args):
        assert args.no_combat_barks == ("--no-combat-barks" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("flags", [[], ["--no-svm-lines"]])
def test_svm_lines_are_enabled_by_default(monkeypatch, flags):
    async def serve(args):
        assert args.no_svm_lines == ("--no-svm-lines" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize(
    "flags", [
        [], ["--scenario", "crimes", "--llm", "auto"],
        ["--scenario", "crime_meet", "--llm", "auto"], ["--no-crimes"],
    ]
)
def test_crimes_is_enabled_by_default_including_scenarios(monkeypatch, flags):
    async def serve(args):
        assert args.no_crimes == ("--no-crimes" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("crimes", [False, True])
@pytest.mark.parametrize("planner", [False, True])
@pytest.mark.parametrize("hold_threats", [False, True])
@pytest.mark.parametrize("parley", [False, True])
def test_deed_control_is_independent_of_the_planner_and_threat_switch(crimes, planner, hold_threats, parley):
    args = SimpleNamespace(no_crimes=not crimes, no_hold_threats=not hold_threats, no_parley=not parley)
    command = json.loads(session._perception_control(args, planner=planner).to_json())
    assert command["hold"] == (planner and hold_threats)
    assert command.get("deeds", False) == crimes
    assert ("deeds" in command) == crimes
    assert command["bandits"] == parley


@pytest.mark.parametrize("flags", [
    [], ["--no-cover"], ["--no-crimes"], ["--scenario", "cover", "--llm", "off"],
])
def test_cover_flag_defaults_and_scenario_are_available(monkeypatch, flags):
    async def serve(args):
        assert args.no_cover == ("--no-cover" in flags)
        assert args.no_crimes == ("--no-crimes" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("flags", [
    [], ["--no-npc-cheat"], ["--no-crimes"], ["--scenario", "cheat", "--llm", "auto"],
])
def test_npc_cheat_flag_and_scenario_are_available(monkeypatch, flags):
    async def serve(args):
        assert args.no_npc_cheat == ("--no-npc-cheat" in flags)
        assert args.no_crimes == ("--no-crimes" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


async def test_no_crimes_starts_no_encounter_worker_or_approach(monkeypatch):
    meeting, approach = Mock(), Mock()
    monkeypatch.setattr(session, "CrimeMeet", meeting)
    monkeypatch.setattr(session, "ImportantApproach", approach)
    state = cli.ServerState()
    assert session._start_crime_meet(state, Mock(), {}) is None
    assert state.crime_meet is None
    meeting.assert_not_called()
    approach.assert_not_called()


@pytest.mark.parametrize("flags", [
    [], ["--no-npc-crimes"], ["--no-crimes"], ["--scenario", "npc_deeds", "--llm", "auto"],
])
def test_npc_crimes_switch_and_scenario(monkeypatch, flags):
    async def serve(args):
        assert args.no_npc_crimes == ("--no-npc-crimes" in flags)
        assert args.no_crimes == ("--no-crimes" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


async def test_encounter_worker_starts_without_a_behavioral_planner(monkeypatch):
    meeting = Mock(return_value=SimpleNamespace(
        run=AsyncMock(), refuses=Mock(return_value=False), refusal=Mock(return_value=None)
    ))
    monkeypatch.setattr(session, "CrimeMeet", meeting)
    monkeypatch.setattr(session, "ImportantApproach", Mock())
    state = cli.ServerState()
    state.crimes = state.crime_react = state.crime_memory = Mock()
    state.bodies = state.talk = state.chronicle = Mock()
    assert state.brain is None
    task = session._start_crime_meet(state, Mock(), {})
    assert task is not None
    await task
    assert state.crime_meet is meeting.return_value
    assert state.talk.refuses is state.crime_meet.refuses
    assert state.talk.refusal is state.crime_meet.refusal
    state.crime_meet.run.assert_awaited_once()


@pytest.mark.parametrize(
    ("scenario", "control", "enabled", "url", "llm", "valid", "policy"),
    [
        ("neural-soak", "1", False, None, "off", True, "service"),
        ("neural-soak", "1", False, "tcp://policy:47835", "off", True, "service"),
        ("neural-soak", "1", True, "tcp://policy:47835", "off", False, "service"),
        ("neural-soak", "0", False, None, "off", False, "service"),
        ("neural-soak", "0", True, None, "off", True, "engine"),
        ("neural-soak", "0", True, None, "off", False, "service"),
        ("neural-soak", "0", True, "tcp://policy:47835", "off", True, "service"),
        ("neural-soak", "0", True, "tcp://policy:47835", "off", True, "engine"),
        ("neural-load", "1", False, None, "off", False, "service"),
        (None, "1", False, None, "off", False, "service"),
        ("neural", "0", True, None, "off", True, "engine"),
        ("neural", "0", True, None, "off", False, "service"),
        ("feats", "0", True, None, "off", True, "engine"),
    ],
)
async def test_serve_validates_scenario_backend_and_soak_control(
    monkeypatch, scenario, control, enabled, url, llm, valid, policy
):
    monkeypatch.setenv("GOTHIC_SOAK_CONTROL", control)
    args = SimpleNamespace(
        scenario=scenario, neural_body=enabled, body_url=url, llm=llm, body_policy=policy,
    )
    backend = Mock(side_effect=RuntimeError("passed launch validation"))
    monkeypatch.setattr(cli, "_backend", backend)
    if valid:
        with pytest.raises(RuntimeError, match="passed launch validation"):
            await cli.serve(args)
        backend.assert_called_once_with(args)
        assert args.body_policy == policy
    else:
        assert await cli.serve(args) == 2
        backend.assert_not_called()


@pytest.mark.parametrize(
    ("flags", "env_url", "enabled", "expected_url", "created"),
    [
        ([], None, False, None, False),
        ([], "tcp://policy:47835", False, "tcp://policy:47835", False),
        (["--no-neural-body"], "tcp://policy:47835", False, "tcp://policy:47835", False),
        (["--neural-body"], None, True, None, True),
        (["--neural-body", "--body-url", "tcp://explicit:47835"], None, True, "tcp://explicit:47835", True),
        (["--neural-body", "--body-url", "tcp://explicit:47835"], "tcp://policy:47835", True,
         "tcp://explicit:47835", True),
        (["--neural-body", "--body-url", ""], "tcp://policy:47835", True, "", True),
        (["--neural-body", "--body-policy", "service"], None, True, None, False),
        (["--neural-body", "--body-policy", "service"], "tcp://policy:47835", True,
         "tcp://policy:47835", True),
    ],
)
def test_serve_arguments_enable_pilot_only_with_neural_body(
    monkeypatch, flags, env_url, enabled, expected_url, created
):
    monkeypatch.delenv("GOTHIC_BODY_POLICY", raising=False)
    if env_url is None:
        monkeypatch.delenv("GOTHIC_BODY_URL", raising=False)
    else:
        monkeypatch.setenv("GOTHIC_BODY_URL", env_url)
    factory = Mock()
    monkeypatch.setattr(session, "BodyPilot", factory)
    link = SimpleNamespace(body_watch=AsyncMock(), body_acquire=AsyncMock())
    talk = SimpleNamespace(orders=SimpleNamespace(companion=Mock()), attached=set(), partner=None)

    async def serve(args):
        assert args.neural_body is enabled
        assert args.body_url == expected_url
        pilot = session._start_bodypilot(args, link, talk)
        if created:
            assert pilot is factory.return_value
            assert factory.call_args.args == (link, expected_url)
            assert factory.call_args.kwargs["body_policy"] == args.body_policy
            assert factory.call_args.kwargs["companion"] is talk.orders.companion
        else:
            assert pilot is None
            factory.assert_not_called()
        link.body_watch.assert_not_called()
        link.body_acquire.assert_not_called()
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


def test_bodypilot_distinguishes_conversation_partner_from_attached_npcs(monkeypatch):
    factory = Mock()
    monkeypatch.setattr(session, "BodyPilot", factory)
    talk = SimpleNamespace(orders=SimpleNamespace(companion=Mock()), attached=set(), partner=None)
    session._start_bodypilot(
        SimpleNamespace(neural_body=True, body_url="tcp://policy:47835", neural_body_max=4), Mock(), talk,
    )
    unavailable = factory.call_args.kwargs["unavailable"]
    talking = factory.call_args.kwargs["talking"]
    assert not unavailable("npc")
    assert not talking("npc")
    talk.partner = SimpleNamespace(npc="NPC")
    assert talking("npc")
    assert not unavailable("npc")
    talk.partner = None
    talk.attached.add("NPC")
    assert unavailable("npc")
    assert not talking("npc")
    talk.attached.clear()
    assert not unavailable("NPC")
    assert not talking("NPC")


@pytest.mark.parametrize("policy", ["engine", "service"])
def test_body_policy_environment_selects_default(monkeypatch, policy):
    monkeypatch.setenv("GOTHIC_BODY_POLICY", policy)

    async def serve(args):
        assert args.body_policy == policy
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve"])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("maximum", [1, 4])
def test_neural_body_max_passes_supported_limit_to_pilot(monkeypatch, maximum):
    factory = Mock()
    monkeypatch.setattr(session, "BodyPilot", factory)
    talk = SimpleNamespace(orders=SimpleNamespace(companion=Mock()), attached=set(), partner=None)

    async def serve(args):
        assert args.neural_body_max == maximum
        session._start_bodypilot(args, Mock(), talk)
        assert factory.call_args.kwargs["max_fights"] == maximum
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", [
        "gothic-ai", "serve", "--neural-body", "--body-url", "tcp://policy:47835",
        "--neural-body-max", str(maximum),
    ])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0


@pytest.mark.parametrize("maximum", [0, 5])
def test_neural_body_max_rejects_values_outside_engine_watch_limit(monkeypatch, maximum):
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", "--neural-body-max", str(maximum)])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 2


@pytest.mark.parametrize(("flags", "env_url", "expected"), [
    ([], None, None),
    (["--decider-url", "ws://gpu:47832"], None, "http://gpu:47837"),
    (["--decider-url", "ws://[::1]:47832"], None, "http://[::1]:47837"),
    ([], "http://env:47837", "http://env:47837"),
    (["--embed-url", "http://explicit:47837"], "http://env:47837", "http://explicit:47837"),
    (["--no-embeddings", "--decider-url", "ws://gpu:47832"], None, None),
    (["--no-embeddings"], "http://env:47837", None),
])
def test_serve_embedding_options_create_client_only_when_enabled(monkeypatch, flags, env_url, expected):
    real_serve = cli.serve
    if env_url is None:
        monkeypatch.delenv("GOTHIC_EMBED_URL", raising=False)
    else:
        monkeypatch.setenv("GOTHIC_EMBED_URL", env_url)
    monkeypatch.delenv("GOTHIC_DECIDER_URL", raising=False)
    monkeypatch.delenv("GOTHIC_SOAK_CONTROL", raising=False)
    captured = []

    async def capture(args):
        captured.append(args)
        return 0

    monkeypatch.setattr(cli, "serve", capture)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit:
        cli.main()
    assert exit.value.code == 0
    monkeypatch.setattr(cli, "_backend", Mock())
    monkeypatch.setattr(cli, "PersonaProvider", Mock())
    monkeypatch.setattr(cli.threading, "Thread", Mock())
    client = Mock()
    monkeypatch.setattr(cli, "EmbedClient", client)
    memory = Mock(side_effect=RuntimeError("memory configured"))
    monkeypatch.setattr(cli, "MemoryStore", memory)
    with pytest.raises(RuntimeError, match="memory configured"):
        asyncio.run(real_serve(captured[0]))
    if expected is None:
        client.assert_not_called()
        assert memory.call_args.kwargs["embeddings"] is None
    else:
        client.assert_called_once_with(expected)
        assert memory.call_args.kwargs["embeddings"] is client.return_value


def test_player_face_is_enabled_unless_explicitly_disabled():
    parser = argparse.ArgumentParser()
    cli._add_voice_args(parser)
    assert parser.parse_args([]).no_player_face is False
    assert parser.parse_args(["--no-player-face"]).no_player_face is True


def test_dispatch_evaluate_checks_logs_and_returns_exit_code(caplog):
    caplog.set_level("INFO", logger="gothic_ai")
    assert dispatch._evaluate_checks("demo", {"a": "done", "b": "done (2)"}) == 0
    assert dispatch._evaluate_checks("demo", {"a": "done", "b": "failed"}) == 1
    assert dispatch._evaluate_checks(
        "m4",
        {"unknown_npc": "rejected (ok)", "other": "done"},
        expected_prefixes={"unknown_npc": "rejected"},
    ) == 0
    assert dispatch._evaluate_checks(
        "m4",
        {"unknown_npc": "done", "other": "done"},
        expected_prefixes={"unknown_npc": "rejected"},
    ) == 1
    assert "scenario demo: 2 checks, 0 failed" in caplog.text
    assert "scenario demo: 2 checks, 1 failed" in caplog.text


def _scenario_ctx(tmp_path: Path, scenario: str | None, *, llm=None, exit_after: bool = False):
    args = SimpleNamespace(
        scenario=scenario,
        npc="NONE_100_XARDAS",
        trace_dir=str(tmp_path / "traces" / "t.jsonl"),
        memory_db=str(tmp_path / "memory.db"),
        body_url=None,
        exit_after=exit_after,
        no_hold_threats=False,
    )
    return dispatch.ScenarioContext(
        args=args,
        state=session.ServerState(),
        place_book=None,
        journal=SimpleNamespace(),
        trace=None,
        llm=llm if llm is not None else SimpleNamespace(),
        done=asyncio.Event(),
        native_combat_available=AsyncMock(return_value=True),
    )


async def test_run_scenario_dispatch_special_cases_and_fallbacks(tmp_path, monkeypatch, caplog):
    from gothic_ai import places

    caplog.set_level("INFO", logger="gothic_ai")
    link = SimpleNamespace(wait_world=AsyncMock())

    # scenario=None returns early without waiting for world or setting done.
    ctx_none = _scenario_ctx(tmp_path, None, exit_after=True)
    assert await dispatch.run_scenario(ctx_none, link, None) is None
    link.wait_world.assert_not_awaited()
    assert not ctx_none.done.is_set()

    # m0 step status handling.
    monkeypatch.setattr(
        scenarios,
        "m0_smoke",
        AsyncMock(return_value=[SimpleNamespace(result=SimpleNamespace(status="done"))]),
    )
    assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "m0"), link, None) == 0
    for bad_status in ("failed", "timeout"):
        monkeypatch.setattr(
            scenarios,
            "m0_smoke",
            AsyncMock(return_value=[
                SimpleNamespace(result=SimpleNamespace(status="done")),
                SimpleNamespace(result=SimpleNamespace(status=bad_status)),
            ]),
        )
        assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "m0"), link, None) == 1

    # m1 logs lines and returns None.
    monkeypatch.setattr(scenarios, "m1_chat", AsyncMock(return_value=["one", "two"]))
    assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "m1"), link, None) is None
    assert "scenario m1: line_delivery: done (2 lines)" in caplog.text

    # m4 uses expected_prefixes={"unknown_npc": "rejected", "attached_soft_act": "rejected"}.
    monkeypatch.setattr(
        scenarios,
        "m4_planner_bridge",
        AsyncMock(return_value={
            "unknown_npc": "rejected (ok)",
            "attached_soft_act": "rejected (ok)",
            "bridge": "done",
        }),
    )
    assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "m4"), link, None) == 0
    monkeypatch.setattr(
        scenarios,
        "m4_planner_bridge",
        AsyncMock(return_value={"unknown_npc": "done", "attached_soft_act": "rejected (ok)"}),
    )
    assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "m4"), link, None) == 1

    # fight_reactions_* prefix dispatch.
    captured_fr = {}

    async def fake_fight_reactions(
        actual_link, dialogue, talk, incidents, brain, variant, log_dir, *, native_body,
    ):
        captured_fr["variant"] = variant
        captured_fr["log_dir"] = log_dir
        captured_fr["native"] = await native_body("NPC")
        return {"cavalorn": "done"}

    monkeypatch.setattr(scenarios, "fight_reactions", fake_fight_reactions)
    ctx_fr = _scenario_ctx(tmp_path, "fight_reactions_wolf")
    ctx_fr.state.dialogue = object()
    ctx_fr.state.talk = object()
    ctx_fr.state.incidents = object()
    assert await dispatch.run_scenario(ctx_fr, link, None) == 0
    assert captured_fr == {"variant": "wolf", "log_dir": str(tmp_path), "native": True}

    # places dumps world_points.json under trace_dir parent.
    dumped_paths = []

    async def fake_dump(actual_link, path):
        dumped_paths.append(path)
        return {"points": [1, 2], "people": [3]}

    monkeypatch.setattr(places, "dump", fake_dump)
    assert await dispatch.run_scenario(_scenario_ctx(tmp_path, "places"), link, None) == 0
    assert dumped_paths == [tmp_path / "traces" / "world_points.json"]

    # Unknown scenario falls through to None while honoring OffBackend checks and exit_after.
    clean_off = OffBackend()
    ctx_unknown = _scenario_ctx(tmp_path, "unknown_scenario", llm=clean_off, exit_after=True)
    assert await dispatch.run_scenario(ctx_unknown, link, None) is None
    assert ctx_unknown.done.is_set()

    unused_off = OffBackend()
    unused_off.silent("unused given", who="XARDAS")
    ctx_unused = _scenario_ctx(tmp_path, "unknown_scenario", llm=unused_off, exit_after=True)
    assert await dispatch.run_scenario(ctx_unused, link, None) == 1
    assert ctx_unused.done.is_set()


def test_cli_validate_args_and_dispatch_command(monkeypatch, capsys):
    parser = cli._build_parser()
    assert parser.prog == "gothic-ai"

    args_auto = parser.parse_args(["serve", "--scenario", "m0", "--llm", "auto"])
    cli._validate_args(parser, args_auto)
    assert args_auto.llm == "off"

    for argv, msg in (
        (["serve", "--llm", "auto"], "--llm auto requires --scenario"),
        (["serve", "--scenario", "haggle", "--llm", "auto"], "scenario haggle is live"),
        (["serve", "--scenario", "m0", "--llm", "chatgpt"], "scenario m0 requires --llm off"),
        (["cards", "--llm", "off"], "cards requires --llm chatgpt|openai|local"),
    ):
        parsed = parser.parse_args(argv)
        with pytest.raises(SystemExit) as exc:
            cli._validate_args(parser, parsed)
        assert exc.value.code == 2
        assert msg in capsys.readouterr().err

    monkeypatch.setattr(cli, "OFF", cli.OFF - {"m0"})
    missing_group = parser.parse_args(["serve", "--scenario", "m0", "--llm", "auto"])
    with pytest.raises(SystemExit) as exc:
        cli._validate_args(parser, missing_group)
    assert exc.value.code == 2
    assert "scenario m0 has no model group" in capsys.readouterr().err

    async_handlers = (
        ("serve", "serve", 11),
        ("llm-test", "llm_test", 12),
        ("replay", "replay", 13),
        ("replay-first-words", "replay_first_words", 14),
        ("replay-svm-lines", "replay_svm_lines", 15),
        ("places", "places_cmd", 16),
        ("lore", "lore_cmd", 17),
        ("cards", "cards_cmd", 18),
        ("voice-test", "voice_test", 19),
        ("speech-test", "speech_test", 20),
    )
    for command, attr, code in async_handlers:
        stub = AsyncMock(return_value=code)
        monkeypatch.setattr(cli, attr, stub)
        ns = SimpleNamespace(command=command)
        assert cli._dispatch_command(ns) == code
        stub.assert_awaited_once_with(ns)

    login_stub = AsyncMock(return_value=21)
    monkeypatch.setattr(cli, "login_chatgpt", login_stub)
    assert cli._dispatch_command(SimpleNamespace(command="login")) == 21
    login_stub.assert_awaited_once_with()

    delete_stub = Mock()
    monkeypatch.setattr(cli, "TokenStore", lambda: SimpleNamespace(delete=delete_stub))
    assert cli._dispatch_command(SimpleNamespace(command="logout")) == 0
    delete_stub.assert_called_once_with()
    assert "ChatGPT credentials removed" in capsys.readouterr().out

    for command, attr, code in (
        ("lines", "lines", 22),
        ("voices", "voices", 23),
        ("mics", "mics", 24),
        ("memory", "show_memory", 25),
    ):
        stub = Mock(return_value=code)
        monkeypatch.setattr(cli, attr, stub)
        ns = SimpleNamespace(command=command)
        assert cli._dispatch_command(ns) == code
        stub.assert_called_once_with(ns)

    assert cli._dispatch_command(SimpleNamespace(command="unknown")) == 2


async def test_run_session_late_binds_bodypilot_for_game_applier(monkeypatch):
    state = session.ServerState()
    state.dialogue = SimpleNamespace(on_intent=None)
    state.talk = SimpleNamespace(planner=None, attached=set(), partner=None, orders=SimpleNamespace())
    state.perception = SimpleNamespace(english=Mock())
    state.concerns = SimpleNamespace(
        current=Mock(return_value=None), agenda=Mock(return_value=None), on_change=[],
    )
    state.incidents = SimpleNamespace(follow=Mock())
    state.gossip = SimpleNamespace(follow=Mock())
    state.day = SimpleNamespace(follow=Mock())
    state.guard = object()
    state.chronicle = object()

    args = SimpleNamespace(
        no_identity=False,
        world_pack=None,
        apply_day=False,
        no_hold_threats=False,
        no_crimes=True,
        no_parley=True,
        scenario=None,
        neural_body=True,
        body_policy="engine",
        body_url=None,
        neural_body_max=4,
    )
    personas = SimpleNamespace(game_dir=None, cards={}, habits_of=Mock())
    env = session.SessionEnv(
        args=args,
        state=state,
        llm=SimpleNamespace(),
        memory=SimpleNamespace(intent=Mock(return_value=None)),
        asr=None,
        tts=None,
        face=None,
        decider=object(),
        quick=None,
        graph=None,
        place_book=None,
        journal=SimpleNamespace(),
        trace=None,
        done=asyncio.Event(),
        personas=personas,
        budget=SimpleNamespace(),
        tone_quick=None,
        source=None,
        set_exit_code=Mock(),
    )

    captured_applier = []
    observations = {}
    pilot = SimpleNamespace(
        people={},
        _claimed_fights={"BANDIT"},
        handles=Mock(return_value=True),
        run=AsyncMock(),
        aclose=AsyncMock(),
    )

    class FakePlanner:
        def __init__(self, decider, applier, **_kwargs):
            captured_applier.append(applier)
            self.crime_rooms = False

        on_message = Mock()
        clear_body_intent = Mock()
        set_agenda = Mock()
        run = AsyncMock()

    async def fake_send(_cmd):
        observations["before_pilot"] = await captured_applier[0].native_body("BANDIT")

    link = SimpleNamespace(
        hello=None,
        listeners=[],
        routine=Mock(),
        send=AsyncMock(side_effect=fake_send),
        body_owned=Mock(return_value=False),
        closed=asyncio.Event(),
    )

    async def fake_run_scenario(ctx, actual_link, actual_bodypilot):
        assert actual_link is link
        assert actual_bodypilot is pilot
        observations["after_pilot"] = await captured_applier[0].native_body("BANDIT")
        link.closed.set()
        return None

    monkeypatch.setattr(session, "build_session_resources", lambda *a, **kw: (
        SimpleNamespace(people={"RANGER": ["WOODS", "TOWN"]}), None, None, personas,
    ))
    monkeypatch.setattr(session, "set_active_story_policy", Mock())
    monkeypatch.setattr(session, "_init_conversation_and_perception", lambda *a, **kw: (object(), Mock()))
    monkeypatch.setattr(session, "_init_chronicle_and_feats", lambda *a, **kw: None)
    monkeypatch.setattr(session, "_init_crimes_and_sightings", Mock())
    monkeypatch.setattr(session, "_init_social_and_deals", lambda *a, **kw: [])
    monkeypatch.setattr(session, "_init_director_and_world_state", lambda *a, **kw: [])
    monkeypatch.setattr(session, "SituationBuilder", Mock())
    monkeypatch.setattr(session, "Traits", Mock())
    monkeypatch.setattr(session, "InitiativeDesk", Mock())
    monkeypatch.setattr(session, "NpcPlanner", FakePlanner)
    monkeypatch.setattr(session, "_start_bodypilot", Mock(return_value=pilot))
    monkeypatch.setattr(session, "run_scenario", fake_run_scenario)

    await session.run_session(env, link)
    assert observations == {"before_pilot": True, "after_pilot": False}
    assert env.memory.identities.names("TOWN") == ("WOODS", "TOWN")
    pilot.aclose.assert_awaited_once_with()

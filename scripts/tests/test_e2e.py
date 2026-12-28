"""Run-local settings, startup guards, and fake-game process lifecycle."""
import configparser
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from shell_tools import bash_executable, path_with_python3

BASH = bash_executable()
SCRIPT = Path(__file__).resolve().parents[1] / "e2e.sh"


class GameExitTests(unittest.TestCase):
    def run_game(self, mode, *, checks_started=False, server_finishes=False):
        source = SCRIPT.read_text()
        lifecycle = source[source.index("report_game_exit() {"):source.index("trap cleanup EXIT")]
        monitor = source[source.index('for _ in $(seq 1 "$TIMEOUT"); do'):
                         source.index('if [[ "$rc" == 0 && "${GOTHIC_TTS_RECORD:-0}" == 1 ]]')]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "server.log").write_text(
                "INFO scenario m0: checks started\n" if checks_started else "")
            # Run the child in Bash so the monitor and the game use the same
            # signal semantics, including under Git Bash on Windows.
            (root / "game.sh").write_text("""
if [[ "$1" == cleanup ]]; then trap '' TERM; fi
touch "$LOG_DIR/game.ready"
until [[ -f "$LOG_DIR/game.go" ]]; do sleep 0.01; done
case "$1" in
    kill) kill -KILL "$$" ;;
    term) kill -TERM "$$" ;;
    failure) exit 3 ;;
    exited) exit 0 ;;
    cleanup) exec sleep 10 ;;
esac
""", encoding="utf-8", newline="\n")
            harness = '\n'.join([
                "set -euo pipefail",
                "GAME= ASR_PID= TTS_PID= SCENARIO=m0 TIMEOUT=20",
                # Keep the real lifecycle, with a shorter bounded cleanup wait.
                "sleep() { command sleep 0.01; }",
                lifecycle,
                "trap cleanup EXIT",
                '"$BASH" "$LOG_DIR/game.sh" "$GAME_MODE" &',
                "GAME=$!",
                'until [[ -f "$LOG_DIR/game.ready" ]]; do sleep 0.01; done',
                'touch "$LOG_DIR/game.go"',
            ])
            if mode != "cleanup":
                harness += '\nuntil ! kill -0 "$GAME" 2>/dev/null; do sleep 0.01; done'
            if server_finishes:
                harness += '\n(command exit 23) & SRV=$!\nuntil ! kill -0 "$SRV" 2>/dev/null; do sleep 0.01; done'
            else:
                harness += '\ncommand sleep 10 & SRV=$!'
            done = subprocess.run(
                [BASH, "-c", harness + '\n' + monitor + '\nexit "$rc"'],
                env=dict(os.environ, LOG_DIR=root.as_posix(), GAME_MODE=mode), check=False,
                capture_output=True, text=True, timeout=5)
            return done

    def test_sigkill_before_checks_records_one_utc_time(self):
        done = self.run_game("kill")
        self.assertEqual(done.returncode, 1, done.stderr)
        killed = [line for line in done.stdout.splitlines()
                  if line.startswith("game killed before checks at ")]
        self.assertEqual(len(killed), 1, done.stdout)
        self.assertRegex(killed[0], r"^game killed before checks at \d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$")
        self.assertIn("signal SIGKILL (9), status 137 (unexpected)", done.stdout)

    def test_sigkill_after_checks_and_other_early_failures_are_not_retriable(self):
        for mode, started in (("kill", True), ("failure", False), ("term", False)):
            with self.subTest(mode=mode, checks_started=started):
                done = self.run_game(mode, checks_started=started)
                self.assertEqual(done.returncode, 1, done.stderr)
                self.assertNotIn("game killed before checks", done.stdout)

    def test_server_and_game_exit_between_polls_still_records_early_sigkill(self):
        done = self.run_game("kill", server_finishes=True)
        self.assertEqual(done.returncode, 23, done.stderr)
        self.assertEqual(done.stdout.count("game killed before checks at "), 1, done.stdout)
        self.assertIn("status 137 (exited)", done.stdout)

    def test_game_already_exited_is_reported_without_unexpected(self):
        done = self.run_game("exited", server_finishes=True)
        self.assertEqual(done.returncode, 23, done.stderr)
        self.assertIn("game exited: code 0 (exited)", done.stdout)
        self.assertNotIn("unexpected", done.stdout)

    def test_cleanup_sigkill_is_not_retriable_and_preserves_server_status(self):
        done = self.run_game("cleanup", server_finishes=True)
        self.assertEqual(done.returncode, 23, done.stderr)
        self.assertIn("signal SIGKILL (9), status 137 (cleanup)", done.stdout)
        self.assertNotIn("game killed before checks", done.stdout)


class LocalCheckWaitTests(unittest.TestCase):
    def test_only_mac_waits_for_existing_pytest_or_game(self):
        source = SCRIPT.read_text()
        guard = source[source.index("# Recheck Mac contention"):source.index("GAME_ENV=(")]
        harness = r'''
uname() { printf '%s\n' "$TEST_PLATFORM"; }
pgrep() {
  echo pgrep >> "$CALLS"
  if [ ! -e "$SEEN" ]; then
    : > "$SEEN"
    printf '%s\n' "$BUSY_PROCESS" | grep -E "$2"
  else
    return 1
  fi
}
sleep() { printf 'sleep %s\n' "$1" >> "$CALLS"; }
'''
        for platform in ("Darwin", "Linux"):
            for process in (
                "/usr/bin/python3 /tmp/server/.venv/bin/pytest tests/test_protocol.py",
                "/tmp/build/Gothic2Notr -g /tmp/gothic",
            ):
                with self.subTest(platform=platform, process=process), tempfile.TemporaryDirectory() as temp:
                    calls = Path(temp) / "calls"
                    done = subprocess.run(
                        [BASH, "-ec", harness + guard + "echo ready"],
                        check=False,
                        env=dict(os.environ, TEST_PLATFORM=platform, BUSY_PROCESS=process,
                                 CALLS=str(calls), SEEN=str(Path(temp) / "seen")),
                        capture_output=True, text=True, timeout=5,
                    )
                    self.assertEqual(done.returncode, 0, done.stderr)
                    self.assertEqual(done.stdout, "ready\n")
                    observed = calls.read_text().splitlines() if calls.exists() else []
                    self.assertEqual(observed, ["pgrep", "sleep 5", "pgrep"] if platform == "Darwin" else [])


class SpeechQuotaTests(unittest.TestCase):
    def test_cloud_tts_requires_opt_in_before_starting_services(self):
        providers = ("inworld", "inworld:model=inworld-tts-2",
                     " \tinworld :model=inworld-tts-2", "openai", "codex:voice=spruce")
        for provider in providers:
            with self.subTest(provider=provider), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                uv = root / "uv"
                uv.write_text('#!/bin/sh\ntouch "$LOG_DIR/uv-started"\nexit 90\n', newline="\n")
                uv.chmod(0o755)
                env = {"PATH": os.pathsep.join((str(root), os.environ["PATH"])), "SCENARIO": "tts", "TIMEOUT": "1",
                       "SAVE": "", "LOG_DIR": temp, "ASR": "fake", "TTS": provider}
                done = subprocess.run([BASH, str(SCRIPT)], check=False, env=env,
                                      capture_output=True, text=True, timeout=5)
                self.assertEqual(done.returncode, 2, done.stderr)
                self.assertIn("use TTS=fake, or set PAID_TTS=1", done.stderr)
                self.assertEqual(list(root.iterdir()), [uv])


class SoakControlTests(unittest.TestCase):
    def test_off_and_default_auto_are_forwarded_and_removed_backend_is_rejected(self):
        source = SCRIPT.read_text()
        selection = source[source.index('SCENARIO="${SCENARIO:-m0}"'):source.index('ASR="${ASR:-fake}"')]
        launch = source[source.index('(cd "$ROOT/server" && exec uv run gothic-ai serve'):
                        source.index('GAME=""')]
        for llm in ("off", None):
            with self.subTest(llm=llm), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                (root / "server").mkdir()
                uv = root / "uv"
                uv.write_text('#!/bin/sh\nprintf \'%s\\n\' "$@"\n', newline="\n")
                uv.chmod(0o755)
                env = {"PATH": os.pathsep.join((str(root), os.environ["PATH"])), "ROOT": str(root), "LOG_DIR": str(root),
                       "PORT": "47827", "SCENARIO": "graph"}
                if llm is not None:
                    env["LLM"] = llm
                done = subprocess.run(
                    [BASH, "-euc", selection + '\nVOICE_ARGS=(--no-voice) TTS_ARGS=(--no-tts) '
                     'BRAIN_ARGS=(--no-brain) QUICK_ARGS=(--no-quick) SVM_ARGS=() FEAT_ARGS=()\n'
                     + launch + '\nwait "$SRV"'],
                    check=False, env=env, capture_output=True, text=True, timeout=5,
                )
                self.assertEqual(done.returncode, 0, done.stderr)
                args = (root / "server.log").read_text().splitlines()
                self.assertEqual(args[args.index("--llm") + 1], llm or "auto")
        rejected = subprocess.run(
            [BASH, "-euc", selection], check=False,
            env={"PATH": os.environ["PATH"], "SCENARIO": "graph", "LLM": "fake"},
            capture_output=True, text=True, timeout=5,
        )
        self.assertEqual(rejected.returncode, 2)
        self.assertIn("LLM=fake is gone: scenarios pick their group (docs/e2e.md)", rejected.stderr)

    def test_control_selects_native_body_without_relaxing_other_launch_requirements(self):
        source = SCRIPT.read_text()
        selection = source[source.index('SCENARIO="${SCENARIO:-m0}"'):source.index('ASR="${ASR:-fake}"')]
        cases = [
            ("memprobe", "0", "", "", "off", 0, "--no-neural-body", None),
            ("neural-soak", "1", "", "", "off", 0, "--no-neural-body", None),
            ("neural-soak", "1", "tcp://policy:47835", "", "off", 0, "--no-neural-body", None),
            ("neural-soak", "0", "tcp://policy:47835", "", "off", 0,
             "--neural-body--body-policyengine", None),
            ("neural-soak", "0", "", "", "off", 0, "--neural-body--body-policyengine", None),
            ("neural-soak", "0", "", "", "off", 2, None, "service"),
            ("neural-soak", "1", "", "/tmp/save.sav", "off", 2, None, None),
            ("neural-load", "1", "tcp://policy:47835", "", "off", 2, None, None),
            ("bandit_parley", "0", "", "", None, 0, "--no-neural-body", None),
            ("feats", "0", "", "", None, 0, "--no-neural-body", None),
            ("feat_fame", "0", "", "", None, 0, "--no-neural-body", None),
            ("feats", "0", "", "", "off", 0, "--no-neural-body", None),
            ("feat_fame", "0", "", "", "off", 0, "--no-neural-body", None),
            ("bandit_parley", "0", "", "", "off", 0, "--no-neural-body", None),
            ("bandit_bounty", "0", "", "", "off", 0, "--no-neural-body", None),
            ("bandit_parley", "0", "", "/tmp/save.sav", "off", 2, None, None),
            ("road_bandits", "0", "", "", None, 0, "--no-neural-body", None),
            ("road_bandits", "0", "", "", "off", 0, "--no-neural-body", None),
            ("road_bandits", "0", "", "/tmp/save.sav", "off", 2, None, None),
        ]
        cases += [
            (scenario, "0", "", "", "off", 0, "--neural-body--body-policyengine", None)
            for scenario in ("neural", "neural-companion", "neural-group", "neural-talk",
                             "neural-load", "neural-still")
        ]
        for scenario, control, url, save, llm, status, body_flag, policy in cases:
            with self.subTest(scenario=scenario, control=control, url=url, save=save, llm=llm, policy=policy):
                env = dict(os.environ, SCENARIO=scenario, GOTHIC_SOAK_CONTROL=control,
                           GOTHIC_BODY_URL=url, SAVE=save, GOTHIC_TTS_RECORD="0")
                if llm is None:
                    env.pop("LLM", None)
                else:
                    env["LLM"] = llm
                env.pop("GOTHIC_BODY_POLICY", None)
                if policy is not None:
                    env["GOTHIC_BODY_POLICY"] = policy
                result = subprocess.run(
                    [BASH, "-euc", selection + '\nprintf "%s" "${BODY_ARGS[@]}"'],
                    check=False,
                    capture_output=True, text=True, timeout=5, env=env,
                )
                self.assertEqual(result.returncode, status, result.stdout + result.stderr)
                if body_flag is not None:
                    self.assertEqual(result.stdout, body_flag)


class RunDefaultsTests(unittest.TestCase):
    def test_declared_timeout_and_save_fill_only_unset_values(self):
        source = SCRIPT.read_text()
        selection = source[source.index('source "$ROOT/scripts/e2e-services.sh"\n# Unset TIMEOUT'):
                           source.index('ASR="${ASR:-fake}"')]
        cases = [
            # scenario, environment, TIMEOUT, SAVE (None: unset), RUN queried
            ("errand", {}, "1500", "world-components/save_slot_1.sav", True),
            ("errand", {"TIMEOUT": "300", "SAVE": ""}, "300", "", False),
            ("check_walk", {}, "240", None, True),
            ("haggle", {}, "1200", None, True),
        ]
        for scenario, options, timeout, save, queried in cases:
            with self.subTest(scenario=scenario, options=options), tempfile.TemporaryDirectory() as temp:
                root = Path(temp).resolve()
                (root / "scripts").mkdir()
                (root / "server").mkdir()
                (root / "scripts/e2e-services.sh").write_text(SCRIPT.with_name("e2e-services.sh").read_text(), newline="\n")
                subprocess.run(["git", "init", "-q", str(root)], check=True)
                uv = root / "uv"
                # A stand-in for RUN: errand is declared with a save, check_walk without one, haggle is LIVE.
                uv.write_text('#!/bin/sh\nprintf \'%s\\n\' "$*" >>"$TEST_CALLS"\ncat >/dev/null\n'
                              'case "$4" in errand) echo "1500 1" ;; check_walk) echo "240 0" ;; esac\n', newline="\n")
                uv.chmod(0o755)
                env = {"PATH": os.pathsep.join((str(root), os.environ["PATH"])), "ROOT": str(root), "SCENARIO": scenario,
                       "TEST_CALLS": str(root / "calls"), **options}
                done = subprocess.run(
                    [BASH, "-euc", selection + '\nprintf "%s|%s" "$TIMEOUT" "${SAVE-<unset>}"'],
                    check=False, env=env, capture_output=True, text=True, timeout=10,
                )
                self.assertEqual(done.returncode, 0, done.stderr)
                expected = "<unset>" if save is None else (root / save).as_posix() if save else ""
                self.assertEqual(done.stdout, f"{timeout}|{expected}")
                calls = (root / "calls").read_text().splitlines() if (root / "calls").exists() else []
                self.assertEqual(calls, [f"run python - {scenario}"] if queried else [])


class SoakVideoTests(unittest.TestCase):
    def video_environment(self, *, cached=False, executable=True, profile="ryzen", cadence=None):
        source = SCRIPT.read_text()
        block = source[source.index("GAME_ENV=("):source.index('if [[ -n "${GAME_EXTRA_ENV:-}" ]]')]
        with tempfile.TemporaryDirectory() as temp:
            home = Path(temp)
            root = home / "task/source"
            run = home / "task/runs/run"
            root.mkdir(parents=True)
            run.mkdir(parents=True)
            if cached:
                runtime = home / "gothic-ai/engine-cache" / ("a" * 64) / "Gothic2Notr"
                runtime.parent.mkdir(parents=True)
                # Git Bash infers executability from the shebang on NTFS.
                runtime.write_text("#!/bin/sh\nexit 0\n" if executable else "data\n", newline="\n")
                runtime.chmod(0o755 if executable else 0o644)
                game = run / "game.sh"
                game.write_text('#!/bin/bash\nexec "$RYZEN_GAME_BIN" "$@" -window\n', newline="\n")
            else:
                runtime = None
                game = root / "Jivat/build/jivat/Gothic2Notr"
                game.parent.mkdir(parents=True)
                if cadence is not None:
                    (game.parent.parent / "CMakeCache.txt").write_text(
                        f"JIVAT_ENABLE_APP_CADENCE:BOOL={cadence}\n")
            env = dict(os.environ, HOME=str(home), ROOT=str(root), LOG_DIR=str(run),
                       GAME_BIN=str(game), SCENARIO="neural-soak", PORT="47817",
                       GQ_PROFILE=profile)
            env.pop("RYZEN_GAME_BIN", None)
            if runtime is not None:
                # Git Bash converts HOME to a Unix path at startup.
                env["CACHE_ENTRY"] = runtime.relative_to(home).as_posix()
                block = 'export RYZEN_GAME_BIN="$HOME/$CACHE_ENTRY"\n' + block
            done = subprocess.run(
                [BASH, "-euc", block + '\nprintf "%s\\n" "${GAME_ENV[@]}"'],
                check=False, env=env, capture_output=True, text=True, timeout=5)
            self.assertEqual(done.returncode, 0, done.stderr)
            return done.stdout.splitlines()

    def test_ryzen_cache_hit_records_without_a_worktree_build(self):
        observed = self.video_environment(cached=True)
        self.assertIn("JIVAT_BENCH_REALTIME=1", observed)
        self.assertTrue(any(line.endswith("/scripts/bench/neural-soak-e2e.bench")
                            for line in observed))
        self.assertFalse(any("video unavailable" in line for line in observed))

    def test_cache_hint_requires_ryzen_and_an_executable_runtime(self):
        for options in ({"profile": "local"}, {"executable": False}):
            with self.subTest(options=options):
                observed = self.video_environment(cached=True, **options)
                self.assertNotIn("JIVAT_BENCH_REALTIME=1", observed)
                self.assertTrue(any("video unavailable" in line for line in observed))

    def test_local_build_still_requires_cadence(self):
        for cadence in (None, "OFF", "ON"):
            with self.subTest(cadence=cadence):
                observed = self.video_environment(profile="local", cadence=cadence)
                self.assertEqual("JIVAT_BENCH_REALTIME=1" in observed, cadence == "ON")


class RunSettingsTests(unittest.TestCase):
    def run_settings(self, *, options=None, existing_ini="", scenario="stages",
                     exception=None, systempack=None):
        source = SCRIPT.read_text()
        block = source[source.index("# Per-scenario defaults"):source.index("START_ARGS=(-nomenu)")]
        if exception is not None:
            block = block.replace("E2E_FPS_EXCEPTIONS=(", f"E2E_FPS_EXCEPTIONS=(\n  {exception}", 1)
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            log_dir = root / "run"
            game_dir = root / "game"
            log_dir.mkdir()
            game_dir.mkdir()
            ini_path = log_dir / "Gothic.ini"
            if existing_ini:
                ini_path.write_text(existing_ini)
            systempack_path = None
            if systempack is not None:
                relative_path, content = systempack
                systempack_path = game_dir / relative_path
                systempack_path.parent.mkdir(parents=True)
                systempack_bytes = content if isinstance(content, bytes) else content.encode()
                systempack_path.write_bytes(systempack_bytes)
            env = dict(os.environ)
            for name in ("E2E_MAX_FPS", "CHARACTER_VIRTUAL", "NPC_CHARACTER_VIRTUAL",
                         "MONSTER_CHARACTER_VIRTUAL", "GOTHIC_TTS_RECORD", "JIVAT_FPS_LOG"):
                env.pop(name, None)
            env.update(LOG_DIR=str(log_dir), GOTHIC_DIR=str(game_dir), SCENARIO=scenario,
                       PATH=path_with_python3(root))
            env.update(options or {})
            done = subprocess.run([BASH, "-euc", block], check=False, env=env, capture_output=True,
                                  text=True, timeout=5)
            ini = configparser.ConfigParser(interpolation=None)
            ini.read(ini_path)
            if systempack_path is not None:
                self.assertEqual(systempack_path.read_bytes(), systempack_bytes)
            return done, ini

    def test_default_limit_is_30(self):
        done, ini = self.run_settings()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(ini.getint("ENGINE", "zMaxFps"), 30)
        self.assertIn("zMaxFps=30", done.stdout)
        self.assertIn("JIVAT_FPS_LOG=1", done.stdout)

    def test_explicit_limit_overrides_existing_ini(self):
        for value in ("0", "60"):
            with self.subTest(value=value):
                done, ini = self.run_settings(options={"E2E_MAX_FPS": value},
                                              existing_ini="[ENGINE]\nZMAXFPS=120\n")
                self.assertEqual(done.returncode, 0, done.stderr)
                # An explicit zero also overrides a cap inherited from the base game ini.
                self.assertEqual(ini.getint("ENGINE", "zMaxFps"), int(value))
                self.assertIn(f"zMaxFps={value}", done.stdout)

    def test_character_virtual_and_tts_settings_keep_engine_and_existing_sections(self):
        existing_ini = ("[ENGINE]\nviewDistance=2\n[GAME]\nragdoll=0\n"
                        "[INTERNAL]\nexistingInternal=yes\nvidResIndex=4\n"
                        "[SOUND]\nexistingSound=yes\nsoundVolume=0\nmusicVolume=1\n")
        done, ini = self.run_settings(
            scenario="tts", existing_ini=existing_ini,
            options={"CHARACTER_VIRTUAL": "1", "NPC_CHARACTER_VIRTUAL": "0",
                     "MONSTER_CHARACTER_VIRTUAL": "1", "GOTHIC_TTS_RECORD": "1"})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(ini.getint("ENGINE", "zMaxFps"), 30)
        self.assertEqual(ini.get("ENGINE", "viewDistance"), "2")
        self.assertEqual(dict(ini["GAME"]), {
            "ragdoll": "0", "character_virtual": "1", "npc_character_virtual": "0",
            "monster_character_virtual": "1"})
        self.assertEqual(dict(ini["INTERNAL"]), {"existinginternal": "yes", "vidresindex": "0"})
        self.assertEqual(dict(ini["SOUND"]), {
            "existingsound": "yes", "soundvolume": "1", "musicvolume": "0"})

    def test_scenario_exception_and_explicit_override(self):
        for exception_value in ("0", "60"):
            for explicit_value in (None, "0", "30"):
                with self.subTest(exception=exception_value, explicit=explicit_value):
                    options = {} if explicit_value is None else {"E2E_MAX_FPS": explicit_value}
                    done, ini = self.run_settings(
                        scenario="fps-test-fixture", exception=f"fps-test-fixture:{exception_value}",
                        options=options)
                    self.assertEqual(done.returncode, 0, done.stderr)
                    self.assertEqual(ini.getint("ENGINE", "zMaxFps"),
                                     int(explicit_value if explicit_value is not None else exception_value))
        done, ini = self.run_settings(exception="fps-test-fixture:60")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(ini.getint("ENGINE", "zMaxFps"), 30)

    def test_positive_systempack_limit_warns_with_case_insensitive_system_path(self):
        content = "[OTHER]\r\nFPS_Limit=100\r\n[PaRaMeTeRs]\r\n  fPs_LiMiT = 75\r\n"
        for folder in ("System", "system", "SyStEm"):
            with self.subTest(folder=folder):
                done, ini = self.run_settings(systempack=(f"{folder}/SyStEmPaCk.InI", content))
                self.assertEqual(done.returncode, 0, done.stderr)
                self.assertEqual(ini.getint("ENGINE", "zMaxFps"), 30)
                self.assertIn("WARNING:", done.stderr)
                self.assertIn("FPS_Limit=75 overrides e2e zMaxFps=30", done.stderr)

    def test_zero_systempack_limit_does_not_warn(self):
        done, _ = self.run_settings(systempack=(
            "System/SystemPack.ini", "[OTHER]\nFPS_Limit=100\n[PARAMETERS]\nFPS_Limit=0\n"))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn("WARNING:", done.stderr)

    def test_systempack_cp1251_comments_do_not_break_utf8_locale(self):
        # Real game installations have Cyrillic comments in Windows-1251.
        comment = "; Предел кадров\r\n".encode("cp1251")
        for value in (0, 75):
            with self.subTest(value=value):
                content = comment + f"[PARAMETERS]\r\nFPS_Limit={value}\r\n".encode("ascii")
                done, ini = self.run_settings(
                    options={"LC_ALL": "en_US.UTF-8"},
                    systempack=("System/SystemPack.ini", content))
                self.assertEqual(done.returncode, 0, done.stderr)
                self.assertEqual(ini.getint("ENGINE", "zMaxFps"), 30)
                self.assertIn("zMaxFps=30", done.stdout)
                if value:
                    self.assertIn("FPS_Limit=75 overrides e2e zMaxFps=30", done.stderr)
                else:
                    self.assertNotIn("WARNING:", done.stderr)

    def test_invalid_limit_is_rejected(self):
        for value in ("", "-1", "30.5", "no-limit"):
            with self.subTest(value=value):
                done, _ = self.run_settings(options={"E2E_MAX_FPS": value})
                self.assertEqual(done.returncode, 2, done.stderr)
                self.assertIn("E2E_MAX_FPS must be a nonnegative integer", done.stderr)

    def test_invalid_character_virtual_keeps_usage_error_status(self):
        for name in ("CHARACTER_VIRTUAL", "NPC_CHARACTER_VIRTUAL", "MONSTER_CHARACTER_VIRTUAL"):
            with self.subTest(name=name):
                done, _ = self.run_settings(options={name: "invalid"})
                self.assertEqual(done.returncode, 2, done.stderr)
                self.assertIn(f"{name} must be 0 or 1", done.stderr)


class RyzenOptionForwardingTests(unittest.TestCase):
    def test_explicit_zero_limit_is_forwarded_to_ryzen(self):
        source = SCRIPT.with_name("ryzen.sh").read_text()
        block = source[source.index("# Carry e2e options"):source.index('if [[ "$ACTION" == e2e &&')]
        done = subprocess.run(
            [BASH, "-euc", 'ENV_ARGS=()\n' + block + 'printf \'%s\\n\' "${ENV_ARGS[@]}"'],
            check=False, env={"PATH": os.environ["PATH"], "E2E_MAX_FPS": "0"},
            capture_output=True, text=True, timeout=5)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.splitlines(), ["E2E_MAX_FPS=0"])


if __name__ == "__main__":
    unittest.main()

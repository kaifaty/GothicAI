"""Personal install/config and queue boundaries, without SSH or a real game."""
import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import signal
import subprocess
import tempfile
import time
import tomllib
import unittest
from pathlib import Path, PurePosixPath
from unittest.mock import patch

if os.name != "nt":
    import fcntl

requires_posix = unittest.skipIf(os.name == "nt", "Linux play installation uses flock and POSIX executables")


def load(name, filename):
    path = Path(__file__).resolve().parents[1] / filename
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


install = load("ryzen_play", "ryzen-play.sh")
session = load("ryzen_play_session", "ryzen-play-session.sh")
GAME_HELPER = (Path(__file__).resolve().parents[1] / "ryzen_game.py").read_text()


def prepared_game(home):
    system = home / "gothic-ai/game-settings/system"
    system.mkdir(parents=True)
    for name in ("Gothic.ini", "SystemPack.ini"):
        (system / name).write_text("[GAME]\n")
    (home / "gothic-ai/game-base.json").write_text(json.dumps({"base": "a" * 64, "videos": ""}))


def payload():
    return {"origin": "origin", "settings": {}, "game_helper": GAME_HELPER}


def play_git(repo, *arguments):
    return subprocess.check_output(["git", "-C", str(repo), *arguments], text=True,
                                   stderr=subprocess.PIPE).strip()


def auto_checkout(home):
    upstream = home / "upstream"
    (upstream / "scripts").mkdir(parents=True)
    (upstream / "scripts/ryzen-play.sh").write_text("old installer\n")
    play_git(upstream, "init", "--initial-branch=main")
    play_git(upstream, "add", ".")
    play_git(upstream, "-c", "user.name=Test", "-c", "user.email=test@example.com",
             "commit", "-m", "Initial installation")
    repo = home / "gothic-ai/play"
    repo.parent.mkdir()
    play_git(home, "clone", str(upstream), str(repo))
    queue = home / "gothic-ai/bin/gq"
    queue.parent.mkdir()
    queue.write_text("#!/bin/sh\nprintf '%s\\n' '--interactive'\n")
    queue.chmod(0o755)
    uv = home / ".local/bin/uv"
    uv.parent.mkdir(parents=True)
    uv.touch()
    return repo, upstream


def advance_play(upstream, source):
    (upstream / "scripts/ryzen-play.sh").write_text(source)
    play_git(upstream, "add", ".")
    play_git(upstream, "-c", "user.name=Test", "-c", "user.email=test@example.com",
             "commit", "-m", "Update installation")
    return play_git(upstream, "rev-parse", "HEAD")


class RyzenPlayTests(unittest.TestCase):
    def test_arguments(self):
        self.assertEqual(install.arguments(["install"]).action, "install")
        self.assertEqual(install.arguments(["update"]).action, "update")
        with patch("sys.stderr"):
            for arguments in ([], ["setup"], ["install", "unexpected"]):
                with self.assertRaises(SystemExit) as error:
                    install.arguments(arguments)
                self.assertEqual(error.exception.code, 2)

    def test_settings_copy_without_secrets_or_mac_paths_and_without_overwrite(self):
        source = {
            "game": {"dir": "/Mac/Game", "dev_mode": False, "chat_scale": 1.25},
            "paths": {"repo": "/Mac/Repo", "uv": "/Mac/uv", "game_bin": "/Mac/Game.app",
                      "game_home": "/Mac/Saves"},
            "llm": {"backend": "chatgpt", "reasoning_effort": "medium", "decider_url": "ws://models:1",
                    "body_url": "tcp://body:2", "quick": True},
            "voice": {"provider": "voxtral", "voxtral_url": "http://models:3",
                      "mic_device": "MacBook Pro Microphone"},
            "tts": {"provider": "inworld", "voxcpm_url": "ws://models:4"},
            "secrets": {"openai_api_key": "must-not-copy"},
        }
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            path = home / ".config/gothic-ai/settings.toml"
            repo = home / "gothic-ai/play"
            self.assertTrue(install.create_settings(path, source, repo, home))
            content = path.read_text()
            result = tomllib.loads(content)
            self.assertEqual(result["game"]["dir"], str(home / "gothic-ai/game-settings"))
            self.assertEqual(result["paths"], {"repo": str(repo), "uv": str(home / ".local/bin/uv")})
            for section in ("llm", "tts"):
                self.assertEqual(result[section], source[section])
            self.assertEqual(result["voice"], {"provider": "voxtral", "voxtral_url": "http://models:3"})
            self.assertNotIn("mic_device", result["voice"])
            self.assertEqual(source["voice"]["mic_device"], "MacBook Pro Microphone")
            self.assertNotIn("must-not-copy", content)
            self.assertNotIn("/Mac/", content)
            self.assertEqual(list(path.parent.iterdir()), [path])
            path.write_text("# user's settings\n")
            self.assertFalse(install.create_settings(path, source, repo, home))
            self.assertEqual(path.read_text(), "# user's settings\n\n[game]\ndir = "
                             + json.dumps(str(home / "gothic-ai/game-settings")) + "\n")
            path.write_text('[game]\ndir = "/old/install"\ndev_mode = true\n'
                            '[paths]\ngame_home = "/personal/saves"\n')
            install.create_settings(path, source, repo, home)
            self.assertEqual(tomllib.loads(path.read_text()), {
                "game": {"dir": str(home / "gothic-ai/game-settings"), "dev_mode": True},
                "paths": {"game_home": "/personal/saves"},
            })

    @requires_posix
    def test_prepare_keeps_build_and_all_uv_sync_inside_the_queue(self):
        repo = Path("/tmp/play")
        command = install.build_command("prepare-source")
        separator = command.index("--")
        options = command[:separator]
        self.assertEqual(options[options.index("--class") + 1], "quick")
        self.assertNotIn("--display-exclusive", options)
        self.assertEqual(command[separator + 1:], [
            "bash", "-euc", 'source scripts/ryzen-build.sh; exec "$@"', "ryzen-play",
            install.sys.executable, "-c", "prepare-source", "__prepare",
        ])
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory) / "home"
            task_repo = home / "gothic-ai/play"
            (task_repo / "scripts").mkdir(parents=True)
            helper = Path(__file__).resolve().parents[1] / "ryzen-build.sh"
            shutil.copyfile(helper, task_repo / "scripts/ryzen-build.sh")
            binaries = Path(directory) / "bin"
            binaries.mkdir()
            for tool in ("bash", "mkdir"):
                (binaries / tool).symlink_to(shutil.which(tool))
            ccache = binaries / "ccache"
            ccache.write_text("#!/bin/sh\nexit 0\n")
            ccache.chmod(0o755)
            probe = ('import json, os; print(json.dumps({key: value '
                     'for key, value in os.environ.items() if key.startswith("CCACHE_")}))')
            queued = install.build_command(probe)
            result = subprocess.run(
                queued[queued.index("--") + 1:], cwd=task_repo,
                env={"HOME": str(home), "PATH": str(binaries)},
                capture_output=True, text=True, timeout=10,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout), {
                "CCACHE_DIR": str(home / ".cache/gothic-ai/ccache"),
                "CCACHE_MAXSIZE": "20G",
                "CCACHE_BASEDIR": str(home / "gothic-ai"),
                "CCACHE_NOHASHDIR": "true",
            })
        with patch.dict(install.os.environ), \
                patch.object(install.Path, "cwd", return_value=repo), \
                patch.object(install.shutil, "which", return_value="/tool"), \
                patch.object(install.Path, "is_file", return_value=True), \
                patch.object(install.subprocess, "check_output", return_value=b"thin-flags\0"), \
                patch.object(install, "run") as run:
            install.prepare()
        calls = [call.args[0] for call in run.call_args_list]
        self.assertIn("-DCMAKE_BUILD_TYPE=RelWithDebInfo", calls[0][-1])
        self.assertIn("ryzen_cmake --build OpenGothic/build --target Gothic2Notr", calls[0][-1])
        self.assertIn('ryzen_cmake --build "$graph/build" --target storygraph', calls[0][-1])
        self.assertEqual([call[-1] for call in calls[1:5]],
                         [repo / name for name in ("server", "asr-service", "tts-service", "launcher/core")])
        self.assertTrue(all("--locked" in call for call in calls[1:5]))
        self.assertEqual(calls[5], [repo / "scripts/build-launcher.sh", "--no-install"])

    def test_install_and_update_sync_only_play_content_before_ssh(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            settings = home / ".config/gothic-ai/settings.toml"
            settings.parent.mkdir(parents=True)
            settings.write_text("[game]\n")
            content = home / ".local/share/gothic-ai/content"
            content.mkdir(parents=True)
            for action in ("install", "update"):
                with self.subTest(action=action), patch.object(install.Path, "home", return_value=home), \
                        patch.object(install.subprocess, "check_output", side_effect=["ryzen", "origin\n"]), \
                        patch.object(install, "run") as sync, \
                        patch.object(install, "owned_process") as remote:
                    def after_sync(command, payload):
                        self.assertEqual(sync.call_count, 2)
                        self.assertEqual(command[-2], "ryzen")
                        return 0

                    remote.side_effect = after_sync
                    self.assertEqual(install.main([action]), 0)
                    self.assertIn("--check", sync.call_args_list[0].args[0][-1])
                    command = sync.call_args.args[0]
                    self.assertEqual(command[:4], ["rsync", "-a", "--delete", "--checksum"])
                    self.assertEqual([arg for arg in command if arg.startswith("--include=")],
                                     ["--include=/materials/***", "--include=/meshes/***", "--include=/enabled.json"])
                    self.assertIn("--exclude=*", command)
                    self.assertIn("--delete-excluded", command)
                    self.assertEqual(command[command.index("-e") + 1],
                                     "ssh -o BatchMode=yes -o ConnectTimeout=10")
                    self.assertEqual(command[-2], f"{content}/")
                    self.assertEqual(command[-1], "ryzen:.local/share/gothic-ai/play-content.incoming/")
                    self.assertNotIn(".local/share/gothic-ai/content", command[-1])
                    self.assertNotIn(".local/share/gothic-ai/content",
                                     next(arg for arg in command if arg.startswith("--rsync-path=")))

    @unittest.skipUnless(shutil.which("rsync"), "needs rsync")
    @requires_posix
    def test_content_sync_filters_deletes_checksums_and_handles_missing_source(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            content = home / ".local/share/gothic-ai/content"
            materials = content / "materials"
            materials.mkdir(parents=True)
            (materials / "materials.json").write_text("{}")
            texture = materials / "albedo.dds"
            texture.write_bytes(b"first")
            (content / "meshes").mkdir()
            (content / "meshes/meshes.json").write_text("{}")
            (content / "enabled.json").write_text("{}")
            (content / "staging").mkdir()
            (content / "staging/private.log").write_text("not active content")
            (content / "build.log").touch()
            incoming = home / "remote/play-content.incoming"
            (incoming / "materials").mkdir(parents=True)
            (incoming / "materials/removed.dds").touch()
            (incoming / "stale.log").touch()

            def local_sync(command):
                # The remote mkdir command is not a local rsync executable.
                local = [arg for arg in command[:-1] if not arg.startswith("--rsync-path=")]
                result = subprocess.run([*local, f"{incoming}/"], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)

            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install, "run", side_effect=local_sync):
                install.sync_content("test-runner")
                self.assertEqual({str(path.relative_to(incoming)) for path in incoming.rglob("*") if path.is_file()},
                                 {"materials/materials.json", "materials/albedo.dds", "meshes/meshes.json", "enabled.json"})
                previous = texture.stat()
                texture.write_bytes(b"other")
                os.utime(texture, ns=(previous.st_atime_ns, previous.st_mtime_ns))
                install.sync_content("test-runner")
                self.assertEqual((incoming / "materials/albedo.dds").read_bytes(), b"other")
                shutil.rmtree(materials)
                shutil.rmtree(content / "meshes")
                (content / "enabled.json").unlink()
                install.sync_content("test-runner")
                self.assertEqual(list(incoming.iterdir()), [])
                (incoming / "stale.log").touch()
                shutil.rmtree(content)
                install.sync_content("test-runner")
                self.assertEqual(list(incoming.iterdir()), [])

    @requires_posix
    def test_remote_install_preserves_shared_queue_and_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo = home / "gothic-ai/play"
            repo.mkdir(parents=True)
            binary = repo / "launcher/app/src-tauri/target/release/gothic-launcher"
            binary.parent.mkdir(parents=True)
            binary.touch(mode=0o755)
            prepared_game(home)
            uv = home / ".local/bin/uv"
            uv.parent.mkdir(parents=True)
            uv.touch()
            queue = home / "gothic-ai/bin/gq"
            queue.parent.mkdir()
            queue.write_text("#!/bin/sh\n# marker from another session\nprintf '%s\\n' '--interactive'\n")
            queue.chmod(0o755)
            profile = queue.parent / "gq.profile"
            profile.write_bytes(b"ryzen\n")
            before = [(path.read_bytes(), path.stat().st_mtime_ns) for path in (queue, profile)]
            content = home / ".local/share/gothic-ai/play-content"
            content.mkdir(parents=True)
            default = content.with_name("content")
            default.mkdir()
            (default / "other-session").write_text("untouched")
            incoming = content.with_name("play-content.incoming")
            old = content.with_name("play-content.old")
            old.mkdir()
            (old / "interrupted-update").touch()
            rename = Path.rename
            atomic_write = install.atomic_write
            built_path = home / "gothic-ai/play.built"
            failed_path = home / "gothic-ai/play.failed"

            def write_under_lock(path, text):
                if path in (built_path, failed_path):
                    with (home / "gothic-ai/play.install.lock").open("a") as lock:
                        with self.assertRaises(BlockingIOError):
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return atomic_write(path, text)

            def rename_under_lock(path, target):
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    with self.assertRaises(BlockingIOError):
                        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                self.assertEqual(json.loads(built_path.read_text()), {"good": "current", "built": "current"})
                return rename(path, target)

            for action, result in (("install", 0), ("update", 0), ("update", 3)):
                (content / "old-file").touch()
                incoming.mkdir()
                if result == 0:
                    (incoming / "enabled.json").write_text(action)
                state_path = home / "gothic-ai/play-update.json"
                state_path.write_text('{"result": "busy", "old_commit": "outdated"}\n')
                report_before = (state_path.read_bytes(), state_path.stat().st_mtime_ns)
                built_path.write_text('{"good": "previous", "built": "previous"}\n')
                failed_path.write_text("failed\n")
                metadata = ["main\n", "origin\n", "", "previous\n", "current\n"]

                def build_with_pending_marker(command):
                    self.assertEqual(json.loads(built_path.read_text()), {"good": "previous", "built": None})
                    return result

                with self.subTest(action=action, result=result), patch.dict(install.os.environ), \
                        patch.object(install.Path, "home", return_value=home), \
                        patch.object(install.Path, "rename", autospec=True, side_effect=rename_under_lock) as swap, \
                        patch.object(install, "atomic_write", side_effect=write_under_lock), \
                        patch.object(install.os, "chdir"), \
                        patch.object(install, "run") as run, \
                        patch.object(install.subprocess, "check_output", side_effect=metadata), \
                        patch.object(install, "owned_process", side_effect=build_with_pending_marker) as build:
                    self.assertEqual(install.remote_install(action, payload(), "source"), result)
                    run.assert_called_once_with(["git", "-C", repo, "pull", "--ff-only"])
                    build.assert_called_once()
                    entry = (home / ".local/share/applications/gothic-ai.desktop").read_text()
                    self.assertEqual("Exec=ptyxis" in entry, result == 3)
                    self.assertEqual([call.args for call in swap.call_args_list], [(content, old), (incoming, content)])
                    self.assertEqual((state_path.read_bytes(), state_path.stat().st_mtime_ns), report_before)
                    self.assertEqual(json.loads(built_path.read_text()), {"good": "current", "built": "current"})
                    self.assertFalse(failed_path.exists())
                self.assertEqual(list(content.iterdir()), [content / "enabled.json"] if result == 0 else [])
                if result == 0:
                    self.assertEqual((content / "enabled.json").read_text(), action)
                self.assertFalse(incoming.exists())
                self.assertFalse(old.exists())
                self.assertEqual((default / "other-session").read_text(), "untouched")
                self.assertEqual([(path.read_bytes(), path.stat().st_mtime_ns) for path in (queue, profile)], before)

    @requires_posix
    def test_remote_install_requires_interactive_queue_before_git(self):
        for queue_source in (None, "#!/bin/sh\nprintf '%s\\n' '--display'\n", "#!/bin/sh\nexit 1\n"):
            with self.subTest(queue_source=queue_source), tempfile.TemporaryDirectory() as directory:
                home = Path(directory)
                prepared_game(home)
                uv = home / ".local/bin/uv"
                uv.parent.mkdir(parents=True)
                uv.touch()
                queue = home / "gothic-ai/bin/gq"
                if queue_source is not None:
                    queue.parent.mkdir()
                    queue.write_text(queue_source)
                    queue.chmod(0o755)
                with patch.object(install.Path, "home", return_value=home), \
                        patch.object(install, "run") as run, \
                        patch.object(install.subprocess, "check_output") as metadata, \
                        patch.object(install, "owned_process") as build:
                    with self.assertRaisesRegex(ValueError, "scripts/gq install ryzen"):
                        install.remote_install("install", payload(), "source")
                    run.assert_not_called()
                    metadata.assert_not_called()
                    build.assert_not_called()
                self.assertFalse((home / "gothic-ai/play").exists())

    @requires_posix
    def test_update_refuses_active_session_before_touching_checkout(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            prepared_game(home)
            lock_path = home / "gothic-ai/play.install.lock"
            lock_path.parent.mkdir(parents=True, exist_ok=True)
            content = home / ".local/share/gothic-ai/play-content"
            content.mkdir(parents=True)
            (content / "old-file").write_text("still playing")
            incoming = content.with_name("play-content.incoming")
            incoming.mkdir()
            (incoming / "new-file").write_text("waiting")
            with lock_path.open("w") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                with patch.object(install.Path, "home", return_value=home), \
                        patch.object(install, "run") as run, \
                        patch.object(install.subprocess, "check_output") as metadata, \
                        patch.object(install, "owned_process") as build:
                    with self.assertRaisesRegex(ValueError, "playing"):
                        install.remote_install("update", payload(), "source")
                    run.assert_not_called()
                    metadata.assert_not_called()
                    build.assert_not_called()
            self.assertEqual((content / "old-file").read_text(), "still playing")
            self.assertEqual(list(content.iterdir()), [content / "old-file"])
            self.assertEqual((incoming / "new-file").read_text(), "waiting")
            self.assertFalse(content.with_name("play-content.old").exists())

    @requires_posix
    def test_status_reads_commits_build_and_report_without_fetch_writes_or_lock(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo, upstream = auto_checkout(home)
            head = play_git(repo, "rev-parse", "HEAD")
            built = repo.parent / "play.built"
            failed = repo.parent / "play.failed"
            report = repo.parent / "play-update.json"
            lock_path = repo.parent / "play.install.lock"

            def status():
                before = {path: (path.read_bytes(), path.stat().st_mtime_ns) if path.exists() else None
                          for path in (built, failed, report)}
                result = subprocess.run(
                    [install.sys.executable, install.__file__, "__status"],
                    env={**os.environ, "HOME": str(home)}, capture_output=True, text=True, timeout=10)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(len(result.stdout.splitlines()), 1)
                self.assertEqual(before, {
                    path: (path.read_bytes(), path.stat().st_mtime_ns) if path.exists() else None
                    for path in (built, failed, report)})
                return json.loads(result.stdout)

            with lock_path.open("a") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                current = status()  # status also works while the launcher owns the lock
            with lock_path.open("a") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.assertEqual(current, {
                "head": head, "latest": head, "target": head, "good": head, "built": head,
                "failed": "", "current": True, "latest_failed": False,
                "behind": 0, "changes": [], "report": None,
            })
            for number, title in ((101, "First PR title"), (102, "Second PR title")):
                play_git(upstream, "checkout", "-b", f"feature-{number}")
                play_git(upstream, "-c", "user.name=Test", "-c", "user.email=test@example.com",
                         "commit", "--allow-empty", "-m", f"Change {number}")
                play_git(upstream, "checkout", "main")
                play_git(upstream, "-c", "user.name=Test", "-c", "user.email=test@example.com",
                         "merge", "--no-ff", f"feature-{number}",
                         "-m", f"Merge pull request #{number} from test/feature-{number}",
                         "-m", f"\n{title}\n\nFurther details")
            self.assertTrue(status()["current"])  # it must not fetch the upstream changes
            play_git(repo, "fetch", "origin")
            latest = play_git(repo, "rev-parse", "origin/main")
            built.write_text(json.dumps({"good": head, "built": head}))
            failed.write_text("another-failed-commit\n")
            report_value = {"result": "busy", "time": "2026-11-01T12:00:00+00:00"}
            report.write_text(json.dumps(report_value))
            ahead = status()
            self.assertFalse(ahead["current"])
            self.assertEqual(ahead["behind"], 2)
            self.assertEqual(ahead["latest"], latest)
            self.assertEqual(ahead["changes"], [
                {"pr": 102, "title": "Second PR title"}, {"pr": 101, "title": "First PR title"}])
            self.assertEqual(ahead["report"], report_value)
            failed.write_text(latest + "\n")
            rejected = status()
            self.assertEqual(rejected["target"], head)
            self.assertTrue(rejected["latest_failed"])
            self.assertTrue(rejected["current"])
            built.write_text(json.dumps({"good": head, "built": None}))
            unfinished = status()
            self.assertIsNone(unfinished["built"])
            self.assertFalse(unfinished["current"])
            report.write_text("unreadable JSON")
            self.assertIsNone(status()["report"])
            with lock_path.open("a") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)

    def test_status_reports_missing_clone_and_git_errors_on_stderr(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            for cloned in (False, True):
                with self.subTest(cloned=cloned):
                    if cloned:
                        repo, _ = auto_checkout(home)
                        play_git(repo, "update-ref", "-d", "refs/remotes/origin/main")
                    result = subprocess.run(
                        [install.sys.executable, install.__file__, "__status"],
                        env={**os.environ, "HOME": str(home), "USERPROFILE": str(home)},
                        capture_output=True, text=True, timeout=10)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, "")
                    self.assertIn("ryzen-play:", result.stderr)

    @requires_posix
    def test_auto_update_skips_current_head_and_busy_installation(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo, upstream = auto_checkout(home)
            old = play_git(repo, "rev-parse", "HEAD")
            state_path = home / "gothic-ai/play-update.json"
            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install.os, "chdir"), patch.dict(install.os.environ), \
                    patch.object(install, "owned_process") as queued, \
                    patch.object(install, "run", wraps=install.run) as run:
                self.assertEqual(install.auto_update(str(upstream)), 0)
                queued.assert_not_called()
                state = json.loads(state_path.read_text())
                self.assertEqual(state["result"], "up_to_date")
                self.assertEqual((state["old_commit"], state["new_commit"]), (old, old))
                self.assertTrue(state["time"])
                target = advance_play(upstream, "new installer\n")

                def admitted(command, *, keep_stdin=False):
                    self.assertTrue(keep_stdin)
                    self.assertEqual(play_git(repo, "rev-parse", "HEAD"), old)
                    return install.main(command[-2:])

                queued.side_effect = admitted
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.assertEqual(install.auto_update(str(upstream)), 0)
                state = json.loads(state_path.read_text())
                self.assertEqual(state["result"], "busy")
                self.assertEqual((state["old_commit"], state["new_commit"]), (old, target))
                self.assertFalse(any("pull" in call.args[0] for call in run.call_args_list))
                queued.assert_called_once()
            self.assertEqual(play_git(repo, "rev-parse", "HEAD"), old)
        probe = "import select, sys; sys.exit(bool(select.select([sys.stdin], [], [], 0)[0]))"
        self.assertEqual(install.owned_process([install.sys.executable, "-c", probe], keep_stdin=True), 0)

    @requires_posix
    def test_auto_update_rolls_back_once_and_keeps_content_and_settings(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo, upstream = auto_checkout(home)
            old = play_git(repo, "rev-parse", "HEAD")
            target = advance_play(upstream, "failed installer\n")
            binary = repo / "launcher/app/src-tauri/target/release/gothic-launcher"
            binary.parent.mkdir(parents=True)
            binary.touch(mode=0o755)
            (repo / ".git/info/exclude").write_text("/launcher/\n")
            protected = [home / ".config/gothic-ai/settings.toml"]
            for name in ("play-content", "play-content.incoming", "play-content.old"):
                protected.append(home / ".local/share/gothic-ai" / name / "enabled.json")
            for path in protected:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(f"personal data: {path.name}\n")
            before = {path: (path.read_bytes(), path.stat().st_mtime_ns) for path in protected}
            state_path = home / "gothic-ai/play-update.json"
            builds = []
            in_job = False
            lock_busy = False
            real_run = subprocess.run
            installer_run = install.run
            atomic_write = install.atomic_write
            built_path = home / "gothic-ai/play.built"
            failed_path = home / "gothic-ai/play.failed"

            def write_under_lock(path, text):
                if path in (built_path, failed_path):
                    with (home / "gothic-ai/play.install.lock").open("a") as lock:
                        with self.assertRaises(BlockingIOError):
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return atomic_write(path, text)

            def admitted(command, *, keep_stdin=False):
                nonlocal in_job
                self.assertTrue(keep_stdin)
                separator = command.index("--")
                expected = install.build_command("")
                self.assertEqual(command[:separator], expected[:expected.index("--")])
                self.assertEqual(command[separator + 1:], [
                    install.sys.executable, str(repo / "scripts/ryzen-play.sh"), "__auto_build", str(upstream),
                ])
                self.assertEqual(play_git(repo, "rev-parse", "HEAD"), old)
                self.assertEqual((repo / "scripts/ryzen-play.sh").read_text(), "old installer\n")
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    if lock_busy:
                        with self.assertRaises(BlockingIOError):
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    else:
                        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                in_job = True
                try:
                    return install.main(command[-2:])
                finally:
                    in_job = False

            def build(command, *args, **kwargs):
                if command[0] != "bash" or command[-1] != "__prepare":
                    return real_run(command, *args, **kwargs)
                self.assertTrue(in_job)
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    with self.assertRaises(BlockingIOError):
                        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                builds.append((play_git(repo, "rev-parse", "HEAD"), command))
                return subprocess.CompletedProcess(command, 1 if len(builds) == 1 else 3)

            def run_inside_queue(command, **kwargs):
                if command[0] == "git" and "reset" in command:
                    self.assertTrue(in_job)
                    self.assertIsNone(json.loads(built_path.read_text())["built"])
                return installer_run(command, **kwargs)

            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install.os, "chdir"), patch.dict(install.os.environ), \
                    patch.object(install, "owned_process", side_effect=admitted) as queued, \
                    patch.object(install, "atomic_write", side_effect=write_under_lock), \
                    patch.object(install.subprocess, "run", side_effect=build), \
                    patch.object(install, "run", side_effect=run_inside_queue) as run, \
                    patch.object(install.sys, "stdout", new_callable=io.StringIO) as journal:
                self.assertNotEqual(install.auto_update(str(upstream)), 0)
                queued.assert_called_once()
                self.assertEqual([commit for commit, _ in builds], [target, old])
                self.assertEqual([command[-2] for _, command in builds],
                                 ["failed installer\n", "old installer\n"])
                self.assertTrue(all(command[0] == "bash" and "gq" not in command for _, command in builds))
                self.assertEqual(play_git(repo, "rev-parse", "HEAD"), old)
                self.assertEqual(play_git(repo, "branch", "--show-current"), "main")
                self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": old})
                self.assertEqual(failed_path.read_text().strip(), target)
                state = json.loads(state_path.read_text())
                self.assertEqual(state["result"], "build_failed_rolled_back")
                self.assertEqual((state["old_commit"], state["new_commit"], state["failed_commit"]),
                                 (old, target, target))
                self.assertIn('"result": "build_failed_rolled_back"', journal.getvalue())
                desktop = home / ".local/share/applications/gothic-ai.desktop"
                self.assertIn("Exec=ptyxis", desktop.read_text())
                run.reset_mock()
                self.assertEqual(install.auto_update(str(upstream)), 0)
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.assertEqual(install.auto_update(str(upstream)), 0)
                self.assertEqual(json.loads(state_path.read_text())["result"], "up_to_date")
                self.assertEqual(install.auto_update(str(upstream)), 0)
                self.assertEqual(queued.call_count, 1)
                self.assertFalse(any("pull" in call.args[0] for call in run.call_args_list))
                self.assertEqual(json.loads(state_path.read_text())["failed_commit"], target)
                latest = advance_play(upstream, "fixed installer\n")
                lock_busy = True
                with (home / "gothic-ai/play.install.lock").open("a") as lock:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.assertEqual(install.auto_update(str(upstream)), 0)
                self.assertEqual(json.loads(state_path.read_text())["result"], "busy")
                self.assertEqual(json.loads(state_path.read_text())["failed_commit"], target)
                self.assertEqual(queued.call_count, 2)
                self.assertEqual(len(builds), 2)
                lock_busy = False
                self.assertEqual(install.auto_update(str(upstream)), 0)
                self.assertEqual(queued.call_count, 3)
                self.assertEqual(play_git(repo, "rev-parse", "HEAD"), latest)
                self.assertEqual(json.loads(built_path.read_text()), {"good": latest, "built": latest})
                self.assertFalse(failed_path.exists())
                self.assertEqual(json.loads(state_path.read_text())["result"], "updated")
                self.assertIn("Exec=ptyxis", desktop.read_text())
            self.assertEqual({path: (path.read_bytes(), path.stat().st_mtime_ns) for path in protected}, before)
            for path in protected:
                self.assertEqual(list(path.parent.iterdir()), [path])

    @requires_posix
    def test_auto_update_recovers_interrupted_build_and_failed_rollback(self):
        for failure in ("terminated", "rollback_failed"):
            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as directory:
                home = Path(directory)
                repo, upstream = auto_checkout(home)
                old = play_git(repo, "rev-parse", "HEAD")
                target = advance_play(upstream, "new installer\n")
                state_path = home / "gothic-ai/play-update.json"
                built_path = home / "gothic-ai/play.built"
                failed_path = home / "gothic-ai/play.failed"
                builds = []
                real_run = subprocess.run
                atomic_write = install.atomic_write

                def write_under_lock(path, text):
                    if path in (built_path, failed_path):
                        with (home / "gothic-ai/play.install.lock").open("a") as lock:
                            with self.assertRaises(BlockingIOError):
                                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    return atomic_write(path, text)

                def build(command, *args, **kwargs):
                    if command[0] != "bash" or command[-1] != "__prepare":
                        return real_run(command, *args, **kwargs)
                    self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": None})
                    builds.append((play_git(repo, "rev-parse", "HEAD"), command[-2]))
                    code = 1 if failure == "rollback_failed" and len(builds) <= 2 else 3
                    return subprocess.CompletedProcess(command, code)

                def admitted(command, *, keep_stdin=False):
                    self.assertTrue(keep_stdin)
                    if queued.call_count > 1:
                        state = json.loads(state_path.read_text())
                        self.assertEqual(state["result"], "error")
                        self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": None})
                        self.assertTrue(state["error"])
                    if failure != "terminated" or queued.call_count > 1:
                        return install.main(command[-2:])
                    ready = home / "prepare-ready"
                    probe = (
                        "import sys, time; from pathlib import Path; "
                        "Path(sys.argv[1]).touch(); time.sleep(60)"
                    )
                    worker = """import sys
from pathlib import Path
from unittest.mock import patch
namespace = {"__name__": "test_worker", "__file__": sys.argv[1]}
exec(compile(Path(sys.argv[1]).read_text(), sys.argv[1], "exec"), namespace)
namespace["prepare_command"] = lambda source: [sys.executable, "-c", sys.argv[4], sys.argv[5]]
with patch.object(Path, "home", return_value=Path(sys.argv[2])):
    sys.exit(namespace["auto_update"](sys.argv[3], admitted=True))
"""
                    child = subprocess.Popen(
                        [install.sys.executable, "-c", worker, install.__file__, str(home), str(upstream),
                         probe, str(ready)], start_new_session=True,
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                    )
                    try:
                        deadline = time.monotonic() + 10
                        while not ready.exists() and child.poll() is None and time.monotonic() < deadline:
                            time.sleep(0.01)
                        self.assertTrue(ready.exists(), "Worker did not reach prepare")
                        self.assertEqual(play_git(repo, "rev-parse", "HEAD"), target)
                        self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": None})
                        os.killpg(child.pid, signal.SIGTERM)
                        child.communicate(timeout=5)
                        self.assertEqual(child.returncode, -signal.SIGTERM)
                        return 128 + signal.SIGTERM
                    finally:
                        try:
                            os.killpg(child.pid, signal.SIGKILL)
                        except ProcessLookupError:
                            pass
                        child.wait(timeout=5)
                        child.stdout.close()

                with patch.object(install.Path, "home", return_value=home), \
                        patch.object(install.os, "chdir"), patch.dict(install.os.environ), \
                        patch.object(install, "owned_process", side_effect=admitted) as queued, \
                        patch.object(install, "atomic_write", side_effect=write_under_lock), \
                        patch.object(install.subprocess, "run", side_effect=build), \
                        patch.object(install.sys, "stdout", new_callable=io.StringIO):
                    self.assertNotEqual(install.auto_update(str(upstream)), 0)
                    state = json.loads(state_path.read_text())
                    self.assertEqual(state["result"], "error")
                    self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": None})
                    if failure == "rollback_failed":
                        self.assertEqual(state["rollback_exit"], 1)
                    self.assertEqual(install.auto_update(str(upstream)), 0)
                    self.assertEqual(queued.call_count, 2)
                    repaired = target if failure == "terminated" else old
                    self.assertEqual(play_git(repo, "rev-parse", "HEAD"), repaired)
                    self.assertEqual(json.loads(built_path.read_text()), {"good": repaired, "built": repaired})
                    state = json.loads(state_path.read_text())
                    self.assertEqual(state["result"], "updated")
                    if failure == "rollback_failed":
                        self.assertEqual(failed_path.read_text().strip(), target)
                    else:
                        self.assertFalse(failed_path.exists())
                    self.assertNotIn("error", state)
                    expected = [(target, "new installer\n"), (old, "old installer\n")] \
                        if failure == "rollback_failed" else []
                    repaired_source = "new installer\n" if failure == "terminated" else "old installer\n"
                    self.assertEqual(builds, [*expected, (repaired, repaired_source)])
                    self.assertEqual(install.auto_update(str(upstream)), 0)
                    self.assertEqual(queued.call_count, 2)

    @requires_posix
    def test_auto_update_ignores_stale_report_after_manual_update(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo, upstream = auto_checkout(home)
            old = play_git(repo, "rev-parse", "HEAD")
            target = advance_play(upstream, "manual installer\n")
            prepared_game(home)
            incoming = home / ".local/share/gothic-ai/play-content.incoming"
            incoming.mkdir(parents=True)
            state_path = home / "gothic-ai/play-update.json"
            stale_report = json.dumps({"result": "busy", "old_commit": old, "new_commit": old})
            state_path.write_text(stale_report)
            built_path = home / "gothic-ai/play.built"
            (home / "gothic-ai/play.failed").write_text(target)
            atomic_write = install.atomic_write

            def write_under_lock(path, text):
                if path.name in ("play.built", "play.failed"):
                    with (home / "gothic-ai/play.install.lock").open("a") as lock:
                        with self.assertRaises(BlockingIOError):
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return atomic_write(path, text)

            def build(command):
                self.assertEqual(json.loads(built_path.read_text()), {"good": old, "built": None})
                return 3

            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install.os, "chdir"), patch.dict(install.os.environ), \
                    patch.object(install, "atomic_write", side_effect=write_under_lock), \
                    patch.object(install, "owned_process", side_effect=build) as queued, \
                    patch.object(install, "run", wraps=install.run) as run:
                settings = {**payload(), "origin": str(upstream)}
                self.assertEqual(install.remote_install("update", settings, "source"), 3)
                self.assertEqual(state_path.read_text(), stale_report)
                self.assertEqual(json.loads(built_path.read_text()), {"good": target, "built": target})
                self.assertFalse((home / "gothic-ai/play.failed").exists())
                # A delayed busy report must not undo the successfully built checkout.
                state_path.write_text(stale_report)
                queued.reset_mock()
                run.reset_mock()
                self.assertEqual(install.auto_update(str(upstream)), 0)
                queued.assert_not_called()
                self.assertFalse(any("reset" in call.args[0] for call in run.call_args_list))
                self.assertEqual(play_git(repo, "rev-parse", "HEAD"), target)

    def test_autoupdate_units_use_installed_code_every_fifteen_minutes(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            repo, upstream = auto_checkout(home)
            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install, "run") as systemctl:
                with self.assertRaisesRegex(ValueError, "scripts/ryzen-play.sh update first"):
                    install.manage_autoupdate("install", str(upstream))
                systemctl.assert_not_called()
                (repo / "scripts/ryzen-play.sh").write_text(Path(install.__file__).read_text())
                install.manage_autoupdate("install", str(upstream))
                units = home / ".config/systemd/user"
                service = units / "gothic-play-update.service"
                timer = units / "gothic-play-update.timer"
                self.assertIn("ExecStart=/usr/bin/python3 %h/gothic-ai/play/scripts/ryzen-play.sh __auto",
                              service.read_text())
                self.assertIn(json.dumps(str(upstream).replace("%", "%%")), service.read_text())
                self.assertIn("OnCalendar=*:0/15\n", timer.read_text())
                self.assertIn("Persistent=true\n", timer.read_text())
                self.assertEqual({path.name for path in units.iterdir()}, {service.name, timer.name})
                self.assertIn(["systemctl", "--user", "enable", "--now", timer.name],
                              [call.args[0] for call in systemctl.call_args_list])
                install.manage_autoupdate("uninstall")
                self.assertFalse(service.exists())
                self.assertFalse(timer.exists())
                self.assertIn(["systemctl", "--user", "disable", "--now", timer.name],
                              [call.args[0] for call in systemctl.call_args_list])
                head = play_git(repo, "rev-parse", "HEAD")
                (home / "gothic-ai/play-update.json").write_text('{"result": "busy"}\n')
                with patch.object(install.subprocess, "run") as timer_status, \
                        patch.object(install.subprocess, "check_output", side_effect=[head, head]), \
                        patch.object(install.sys, "stdout", new_callable=io.StringIO) as output:
                    self.assertEqual(install.manage_autoupdate("status"), 0)
                    timer_status.assert_called_once_with(
                        ["systemctl", "--user", "status", timer.name, "--no-pager"], check=False)
                    self.assertIn(f"HEAD: {head}", output.getvalue())
                    self.assertIn(f"origin/main: {head}", output.getvalue())
                    self.assertIn('"result": "busy"', output.getvalue())
                self.assertIn(["systemctl", "--user", "list-timers", timer.name, "--all", "--no-pager"],
                              [call.args[0] for call in systemctl.call_args_list])
            with patch.object(install.Path, "home", return_value=home), \
                    patch.object(install.subprocess, "check_output", side_effect=["ryzen", str(upstream), "ryzen", "ryzen"]), \
                    patch.object(install, "sync_content") as sync, \
                    patch.object(install, "owned_process", return_value=0) as remote:
                for action in ("install", "uninstall", "status"):
                    with self.subTest(action=action):
                        self.assertEqual(install.main(["autoupdate", action]), 0)
                        command, data = remote.call_args.args
                        self.assertEqual(command[-2], "ryzen")
                        self.assertEqual(install.shlex.split(command[-1])[-2:], ["__autoupdate", action])
                        self.assertEqual(data, {"origin": str(upstream)} if action == "install" else {})
                sync.assert_not_called()
                self.assertFalse((home / ".config/gothic-ai/settings.toml").exists())

    def test_terminal_wrapper_delegates_to_the_same_linux_core_session(self):
        with patch.object(session.os, "execv") as execute:
            self.assertIsNone(session.main(["--smoke"]))
        command = execute.call_args.args[1]
        self.assertEqual(command[-3:], ["gothic-launcher", "play", "--smoke"])
        self.assertIn("--locked", command)
        self.assertEqual(Path(command[command.index("--project") + 1]).name, "core")

    def test_terminal_wrapper_keeps_startup_errors_visible(self):
        with patch.object(session.os, "execv", side_effect=OSError("uv not found")), \
                patch.object(session.sys.stdin, "isatty", return_value=True), \
                patch("builtins.input") as wait_for_enter, \
                patch.object(session.sys, "stderr", new_callable=io.StringIO) as error:
            self.assertEqual(session.main([]), 2)
            self.assertIn("uv not found", error.getvalue())
            wait_for_enter.assert_called_once_with("Press Enter to close this terminal.")

    def test_bun_checksum_mismatch_does_not_install_or_replace_binary(self):
        script = Path(__file__).resolve().parents[1] / "build-launcher.sh"
        bootstrap = script.read_text().split("python3 - <<'PY'\n", 1)[1].split("\nPY", 1)[0]
        for existing in (False, True):
            with self.subTest(existing=existing), tempfile.TemporaryDirectory() as directory:
                home = Path(directory)
                binary = home / ".local/bin/bun"
                if existing:
                    binary.parent.mkdir(parents=True)
                    binary.write_bytes(b"existing bun")
                response = io.BytesIO(b"corrupt download")
                with patch("urllib.request.urlopen", return_value=response) as download, \
                        patch.object(Path, "home", return_value=home):
                    with self.assertRaisesRegex(SystemExit, "SHA-256 verification; nothing was installed"):
                        exec(compile(bootstrap, str(script), "exec"), {})
                download.assert_called_once_with(
                    "https://github.com/oven-sh/bun/releases/download/bun-v1.4.3/bun-linux-x64.zip")
                if existing:
                    self.assertEqual(binary.read_bytes(), b"existing bun")
                    self.assertEqual(list(binary.parent.iterdir()), [binary])
                else:
                    self.assertFalse((home / ".local").exists())

    def test_desktop_opens_visible_terminal_with_game_icon(self):
        entry = install.desktop_entry(PurePosixPath("/home/player/gothic-ai/play"))
        self.assertIn("Name=Gothic AI\n", entry)
        self.assertIn("Exec=ptyxis --new-window", entry)
        self.assertIn("scripts/ryzen-play-session.sh", entry)
        self.assertIn("Icon=/home/player/gothic-ai/play/launcher/app/src-tauri/icons/128x128.png", entry)

    @requires_posix
    def test_desktop_uses_window_only_after_a_successful_executable_build(self):
        with tempfile.TemporaryDirectory() as directory:
            repo = Path(directory) / "play"
            binary = repo / "launcher/app/src-tauri/target/release/gothic-launcher"
            binary.parent.mkdir(parents=True)
            binary.touch()
            self.assertIn("Exec=ptyxis", install.desktop_entry(repo))
            binary.chmod(0o755)
            entry = install.desktop_entry(repo)
            self.assertIn(f'Exec="{binary}"\n', entry)
            self.assertNotIn("ptyxis", entry)
            self.assertIn("Exec=ptyxis", install.desktop_entry(repo, launcher_ready=False))


if __name__ == "__main__":
    unittest.main()

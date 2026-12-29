"""One private world or guest per launcher. Invitations travel only over the helper's pipes."""

import asyncio
import hashlib
import ipaddress
import json
import re
import sys
import uuid
from collections.abc import Callable
from pathlib import Path
from typing import Any

from .commands import GAME_HOME, child_env, default_game_bin, repo_dir
from .settings import Config

type Status = dict[str, Any]


def _endpoint(address: str) -> str:
    if isinstance(address, str):
        host, _, port = address.partition(":")
        if re.fullmatch(r"[0-9]{1,5}", port) and 0 < int(port) <= 65535:
            ip = ipaddress.IPv4Address(host)
            if not ip.is_unspecified and not ip.is_multicast and int(ip) != 0xFFFFFFFF:
                return f"{ip}:{int(port)}"
    raise ValueError("Expected an IPv4 address and UDP port")


def _slot(character: int) -> int:
    if type(character) is not int or not 1 <= character <= 4:
        raise ValueError("Expected character 1–4")
    return character


def _package_hash(package: Path) -> str:
    if not (package / "mod.json").is_file():
        raise FileNotFoundError("Missing co-op package")
    digest = hashlib.sha256()
    for path in sorted(package.rglob("*"), key=lambda p: p.relative_to(package).as_posix()):
        if path.is_file():
            digest.update(path.relative_to(package).as_posix().encode("utf-8") + b"\0")
            with path.open("rb") as stream:
                digest.update(hashlib.file_digest(stream, "sha256").digest())
    return digest.hexdigest()


class Coop:
    def __init__(self, config: Callable[[], Config], write: Callable[[Status], None]) -> None:
        self.write = write
        self.config = config
        self.current: Status = {"state": "idle"}
        self.task: asyncio.Task[None] | None = None
        self.proc: asyncio.subprocess.Process | None = None
        self.reply: asyncio.Future[Status] | None = None
        self.request_id = 0
        self.closing = False
        self.leaving = False

    @property
    def active(self) -> bool:
        return self.task is not None and not self.task.done()

    async def status(self) -> Status:
        return self.current

    async def host(self, address: str, character: int, public: str = "") -> Status:
        return self._start(f"HOST {_endpoint(address)} {_slot(character)} {_endpoint(public or address)}")

    async def join(self, address: str, invitation: str) -> Status:
        if not isinstance(invitation, str) or not re.fullmatch(r"[A-Za-z0-9._:-]{1,5000}", invitation):
            if self.active:
                raise ValueError("Co-op is already running")
            self.current = {"state": "error", "reason": "invalid"}
            return self.current
        return self._start(f"JOIN {_endpoint(address)} {invitation}")

    def _start(self, command: str) -> Status:
        if self.active:
            raise ValueError("Co-op is already running")
        config = self.config()
        self.closing = False
        self.current = {"state": "starting" if command.startswith("HOST ") else "joining"}
        self.leaving = False
        self.task = asyncio.create_task(self._run(config, command))
        self.task.add_done_callback(self._finished)
        self.write({"event": "coop", "data": {"state": "running"}})
        return self.current

    def _finished(self, task: asyncio.Task[None]) -> None:
        if task is not self.task:
            return
        self.write({"event": "coop", "data": {"state": "stopped"}})
        if not task.cancelled() and task.exception():
            self.current = {"state": "error", "reason": "failed"}
        if self.reply and not self.reply.done():
            self.reply.set_result(self.current)

    async def _run(self, config: Config, command: str) -> None:
        repo = repo_dir(config)
        if repo is None:
            self.current = {"state": "error", "reason": "unavailable"}
            return
        paths = config.settings.paths
        engine = paths.game_bin or default_game_bin(repo)
        helper = engine.resolve().with_name("jivat-coop.exe" if sys.platform == "win32" else "jivat-coop")
        package = helper.parent / "coop-game"
        save = (paths.game_home or GAME_HOME) / "coop" / f"{uuid.uuid4().hex}.sav"
        try:
            digest = await asyncio.to_thread(_package_hash, package)
            save.parent.mkdir(parents=True, exist_ok=True)
            self.proc = await asyncio.create_subprocess_exec(
                helper.resolve(), package.resolve(), save.resolve(), digest,
                cwd=repo, env=child_env({}), stdin=asyncio.subprocess.PIPE,
                stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL,
                creationflags=0x08000000 if sys.platform == "win32" else 0,  # CREATE_NO_WINDOW
            )
        except OSError:
            self.current = {"state": "error", "reason": "unavailable"}
            return
        proc = self.proc
        assert proc.stdin and proc.stdout
        try:
            proc.stdin.write((command + "\n").encode("ascii"))
            if self.closing:
                proc.stdin.close()
            elif self.leaving:
                proc.stdin.write(b"LEAVE\n")
            async for line in proc.stdout:
                if line.startswith(b"COOP "):
                    data = json.loads(line[5:])
                    if isinstance(data, dict) and isinstance(data.get("state"), str):
                        if data.get("reason") == "saved":
                            data["save"] = str(save.resolve())
                        # Only the pending invite request may receive a private code.
                        code = data.pop("invitation", None)
                        request = data.pop("request", 0)
                        if request and (self.leaving or request != self.request_id):
                            continue
                        reason = data.get("reason")
                        if (data["state"] == "hosting" and not data.get("reason") and not request
                                and self.current.get("reason") == "save_failed"):
                            data["reason"] = "save_failed"
                        self.current = data
                        if self.reply and not self.reply.done():
                            if data["state"] in ("closed", "error") or (reason and (request or self.leaving)):
                                self.reply.set_result(data)
                            elif code and request == self.request_id and not self.leaving:
                                self.reply.set_result({**data, "invitation": code})
        except (ValueError, OSError):
            pass
        finally:
            proc.stdin.close()
            await proc.wait()
            self.proc = None
            if self.current["state"] not in ("closed", "error"):
                self.current = {"state": "error", "reason": "failed"}

    async def _request(self, command: str, timeout: int) -> Status:
        if self.reply or self.closing:
            raise ValueError("A co-op request is pending")
        self.reply = asyncio.get_running_loop().create_future()
        self.leaving = command == "LEAVE"
        if not self.leaving:
            self.request_id += 1
            command += f" {self.request_id}"
        try:
            if self.proc and self.proc.stdin:
                self.proc.stdin.write((command + "\n").encode("ascii"))
            # A leave during startup is sent as soon as the process has opened its pipes.
            async with asyncio.timeout(timeout):
                return await self.reply
        except (TimeoutError, OSError):
            return {**self.current, "reason": "timeout"}
        finally:
            self.reply = None
            self.leaving = False

    async def invite(self, character: int) -> Status:
        if not self.proc or self.current["state"] != "hosting":
            raise ValueError("No active host")
        return await self._request(f"INVITE {_slot(character)}", 4)

    async def leave(self) -> Status:
        if self.active:
            return await self._request("LEAVE", 12)
        return self.current

    async def shutdown(self) -> None:
        self.closing = True
        if self.proc and self.proc.stdin:
            self.proc.stdin.close()
        if self.active and self.task:
            await asyncio.shield(self.task)

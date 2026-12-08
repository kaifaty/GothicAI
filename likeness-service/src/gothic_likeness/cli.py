"""Command-line entry point for the character likeness HTTP service."""
from __future__ import annotations

import argparse
import asyncio
import logging
import os

from aiohttp import web

from .service import LikenessService, create_app

log = logging.getLogger("gothic_likeness")


async def serve(args: argparse.Namespace, service: LikenessService) -> None:
    runner = web.AppRunner(create_app(service))
    try:
        await runner.setup()
        await web.TCPSite(runner, args.host, args.port).start()
        await service.load()
        log.info("listening on %s:%s info=%s", args.host, args.port, service.info)
        await asyncio.Event().wait()
    finally:
        await runner.cleanup()


def main() -> None:
    parser = argparse.ArgumentParser(prog="gothic-likeness")
    sub = parser.add_subparsers(dest="command", required=True)
    command = sub.add_parser("serve", help="run the character likeness HTTP service")
    command.add_argument("--host", default=os.environ.get("LIKENESS_HOST", "127.0.0.1"))
    command.add_argument("--port", type=int, default=int(os.environ.get("LIKENESS_PORT", "47836")))
    command.add_argument("--device", choices=("cuda", "cpu"), default="cuda")
    command.add_argument("--threads", type=int, default=4, help="CPU threads for ONNX Runtime")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    try:
        service = LikenessService(device=args.device, threads=args.threads)
    except ValueError as exc:
        parser.error(str(exc))
    try:
        asyncio.run(serve(args, service))
    except KeyboardInterrupt:
        pass

"""HTTP contract with one worker thread for model loading, warmup, and GPU inference."""
from __future__ import annotations

import asyncio
import logging
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Any

from aiohttp import web

from .engine import DEFAULT_CACHE_DIR, LikenessEngine
from .metrics import decode_image_b64

log = logging.getLogger(__name__)
MAX_BODY_BYTES = 32 * 1024 * 1024


class LikenessService:
    def __init__(
        self,
        device: str = "cuda",
        cache_dir: Path = DEFAULT_CACHE_DIR,
        threads: int = 4,
        *,
        engine_factory=LikenessEngine,
    ) -> None:
        if device not in ("cuda", "cpu"):
            raise ValueError("device must be cuda or cpu")
        if threads < 1:
            raise ValueError("threads must be positive")
        self.device = device
        self.cache_dir = Path(cache_dir).expanduser()
        self.threads = threads
        self._engine_factory = engine_factory
        self.engine = None
        self.info: dict[str, Any] | None = None
        self._worker = ThreadPoolExecutor(max_workers=1, thread_name_prefix="gothic-likeness")

    async def load(self) -> None:
        self.engine, self.info = await asyncio.get_running_loop().run_in_executor(
            self._worker, self._load,
        )

    def _load(self):
        engine = self._engine_factory(device=self.device, cache_dir=self.cache_dir, threads=self.threads)
        info = engine.load()
        return engine, info

    async def health(self, request: web.Request) -> web.Response:
        if self.engine is None or self.info is None:
            return web.json_response({"error": "loading"}, status=503)
        return web.json_response({"status": "ok", **self.info})

    async def compare(self, request: web.Request) -> web.Response:
        if self.engine is None:
            return web.json_response({"error": "loading"}, status=503)
        try:
            payload = await request.json()
        except Exception:
            return web.json_response({"error": "Expected JSON body"}, status=400)
        if not isinstance(payload, dict):
            return web.json_response({"error": "Expected JSON object"}, status=400)
        c_b64 = payload.get("concept_b64")
        r_b64 = payload.get("render_b64")
        if not isinstance(c_b64, str) or not c_b64 or not isinstance(r_b64, str) or not r_b64:
            return web.json_response({"error": "concept_b64 and render_b64 are required"}, status=400)
        return_overlays = bool(payload.get("return_overlays", False))
        try:
            concept_rgb = decode_image_b64(c_b64)
            render_rgb = decode_image_b64(r_b64)
        except Exception:
            return web.json_response({"error": "Invalid base64 image"}, status=400)

        t0 = time.perf_counter()
        try:
            res = await asyncio.get_running_loop().run_in_executor(
                self._worker,
                lambda: self.engine.compare(concept_rgb, render_rgb, return_overlays=return_overlays),
            )
        except ValueError as exc:
            return web.json_response({"error": str(exc)}, status=422)
        except Exception:
            log.exception("Likeness comparison failed")
            return web.json_response({"error": "Likeness comparison failed"}, status=500)
        res["elapsed_ms"] = round((time.perf_counter() - t0) * 1000.0, 1)
        return web.json_response(res)

    async def analyze(self, request: web.Request) -> web.Response:
        if self.engine is None:
            return web.json_response({"error": "loading"}, status=503)
        try:
            payload = await request.json()
        except Exception:
            return web.json_response({"error": "Expected JSON body"}, status=400)
        if (
            not isinstance(payload, dict)
            or not isinstance(payload.get("image_b64"), str)
            or not payload["image_b64"]
        ):
            return web.json_response({"error": "image_b64 is required"}, status=400)
        try:
            rgb = decode_image_b64(payload["image_b64"])
        except Exception:
            return web.json_response({"error": "Invalid base64 image"}, status=400)
        t0 = time.perf_counter()
        try:
            res = await asyncio.get_running_loop().run_in_executor(self._worker, self.engine.analyze, rgb)
        except ValueError as exc:
            return web.json_response({"error": str(exc)}, status=422)
        except Exception:
            log.exception("Face analysis failed")
            return web.json_response({"error": "Face analysis failed"}, status=500)
        res["elapsed_ms"] = round((time.perf_counter() - t0) * 1000.0, 1)
        return web.json_response(res)

    async def compare_dino(self, request: web.Request) -> web.Response:
        if self.engine is None:
            return web.json_response({"error": "loading"}, status=503)
        try:
            payload = await request.json()
        except Exception:
            return web.json_response({"error": "Expected JSON body"}, status=400)
        if not isinstance(payload, dict):
            return web.json_response({"error": "Expected JSON object"}, status=400)
        c_b64 = payload.get("concept_b64")
        r_b64 = payload.get("render_b64")
        if not isinstance(c_b64, str) or not c_b64 or not isinstance(r_b64, str) or not r_b64:
            return web.json_response({"error": "concept_b64 and render_b64 are required"}, status=400)
        try:
            concept_rgb = decode_image_b64(c_b64)
            render_rgb = decode_image_b64(r_b64)
        except Exception:
            return web.json_response({"error": "Invalid base64 image"}, status=400)
        t0 = time.perf_counter()
        try:
            res = await asyncio.get_running_loop().run_in_executor(
                self._worker,
                lambda: self.engine.compare_dino(concept_rgb, render_rgb),
            )
        except Exception:
            log.exception("DINOv2 comparison failed")
            return web.json_response({"error": "DINOv2 comparison failed"}, status=500)
        res["elapsed_ms"] = round((time.perf_counter() - t0) * 1000.0, 1)
        return web.json_response(res)

    async def close(self, app: web.Application) -> None:
        await asyncio.to_thread(self._worker.shutdown, wait=True)


def create_app(service: LikenessService) -> web.Application:
    app = web.Application(client_max_size=MAX_BODY_BYTES)
    app.router.add_get("/health", service.health)
    app.router.add_post("/compare", service.compare)
    app.router.add_post("/compare-dino", service.compare_dino)
    app.router.add_post("/analyze", service.analyze)
    app.on_cleanup.append(service.close)
    return app

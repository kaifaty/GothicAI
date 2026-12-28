from __future__ import annotations

import hashlib
import json
from pathlib import Path

import pytest

from gothic_common.base import Base, resolve


def _make_base(base_dir: Path, *, fingerprint: str, files: dict[str, bytes]) -> None:
    base_dir.mkdir(parents=True, exist_ok=True)
    manifest_entries = []
    for rel, raw in files.items():
        target = base_dir / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(raw)
        manifest_entries.append({
            "path": rel,
            "size": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
        })
    manifest_raw = json.dumps({
        "format": "gothic-base-files",
        "version": 1,
        "files": manifest_entries,
    }).encode("utf-8")
    (base_dir / "base-files.json").write_bytes(manifest_raw)
    meta = {
        "format": "gothic-base",
        "version": 2,
        "fingerprint": fingerprint,
        "manifest": {
            "path": "base-files.json",
            "size": len(manifest_raw),
            "sha256": hashlib.sha256(manifest_raw).hexdigest(),
        },
    }
    (base_dir / "base.json").write_text(json.dumps(meta), encoding="utf-8")


def test_resolve_explicit_and_pointer_base(tmp_path: Path) -> None:
    fp = "a" * 64
    cache = tmp_path / "cache"
    base_dir = cache / fp
    _make_base(base_dir, fingerprint=fp, files={"data/sample.json": b'{"ok": true}'})

    game_dir = tmp_path / "Gothic II"
    game_dir.mkdir()
    pointer_dir = cache / "current"
    pointer_dir.mkdir(parents=True, exist_ok=True)
    pointer_name = hashlib.sha256(str(game_dir.resolve()).encode()).hexdigest() + ".json"
    (pointer_dir / pointer_name).write_text(
        json.dumps({
            "version": 1,
            "gothic": str(game_dir.resolve()),
            "base": {"path": str(base_dir.resolve()), "fingerprint": fp},
        }),
        encoding="utf-8",
    )

    with resolve(game_dir, environ={"JIVAT_BASE_CACHE": str(cache)}) as selected:
        assert isinstance(selected, Base)
        assert selected.fingerprint == fp
        assert selected.has_file("data/sample.json")
        assert selected.json("data/sample.json") == {"ok": True}
        assert (cache / f"{fp}.use").is_file()

    env = {"JIVAT_BASE": str(base_dir), "JIVAT_BASE_CACHE": str(cache)}
    with resolve(game_dir, environ=env) as selected:
        assert selected.read("data/sample.json") == b'{"ok": true}'


def test_base_rejects_corrupted_file(tmp_path: Path) -> None:
    fp = "b" * 64
    cache = tmp_path / "cache"
    base_dir = cache / fp
    _make_base(base_dir, fingerprint=fp, files={"data/x.bin": b"hello"})
    (base_dir / "data/x.bin").write_bytes(b"world")

    env = {"JIVAT_BASE": str(base_dir), "JIVAT_BASE_CACHE": str(cache)}
    with resolve(tmp_path, environ=env) as selected:
        with pytest.raises(RuntimeError, match="SHA-256 differs"):
            selected.read("data/x.bin")


def test_resolve_closes_base_when_verify_native_fails(tmp_path: Path) -> None:
    fp = "c" * 64
    cache = tmp_path / "cache"
    base_dir = cache / fp
    _make_base(base_dir, fingerprint=fp, files={"data/x.bin": b"ok"})

    def reject(_base: Base) -> None:
        raise ValueError("incompatible native catalog")

    with pytest.raises(RuntimeError, match="incompatible native catalog"):
        resolve(
            tmp_path,
            verify_native=reject,
            environ={"JIVAT_BASE": str(base_dir), "JIVAT_BASE_CACHE": str(cache)},
        )

"""Publish or read the private Steam Classic RU development package."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import sys
import uuid


# Trust the reviewed projection, not a checksum supplied by the package itself.
WORLD_HASH = "678025270a4dc281c1aa18f51983216fe84d4a24af06c07082ac04597f6e095f"
# Diagnostic ordinals for model attachments and an identical duplicate line
# differ across standard libraries. Neither ordinal is a game key.
AUDIT_GRAPHS = {
    "efebf4207a3649bdfc39322cc20e019c38b6e053d51b7c081e2a5545986ca9c4",  # Windows
    "f8a0bd94885dc29142dc33217b465e8262a71979d4700a063a0b8dc0070b5ee6",  # Linux
}
GAME = dict(id="gothic1", kind="game", version="0.1.0", sdk_api="^4.0", dependencies=[],
            title="Gothic I (development)", state_schema=1, data=["worlds.json"],
            game=dict(entry_world="world", player_archetype="PC_HERO"))
# Every catalog row inherits its category's disposition. Unknown kinds block publication.
USES = {
    "Mod Kit world definitions and navigation graph": "world waypoint route",
    "Import provenance only": "archive ancillary outputLocation",
    "Requires native rules and state": (
        "program script constant variable rule chapter dialogue mission quest guild routine npc item spell"),
    "Requires scene assembly and transitions": (
        "zen terrain collision placement trigger interaction transition worldTarget worldDestination"),
    "Requires visual and animation bindings": (
        "model skeleton skin mesh staticMesh animation animationEvent animationScript morph morphAnimation "
        "texture effect flareBinding material materialTexture"),
    "Requires dialogue, media or UI bindings": "font interface splash library ou speech sound music video",
    "Unresolved source calls are diagnostics": "script_binding",
}


def encode(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()


def manifests():
    mod = encode(GAME)
    resources = [dict(id="gothic1:game", path="mod.json", codec="modkit-game-v4",
                      sha256=hashlib.sha256(mod).hexdigest()),
                 dict(id="gothic1:worlds", path="worlds.json", codec="modkit-worlds-v4", sha256=WORLD_HASH)]
    return {"mod.json": mod, "manifest.json": encode(dict(
        schema=1, profile="gothic1-steam-classic-ru-v1", ready=False, locales=["ru"],
        coordinates="right-handed-y-up-cm", resources=resources, templates=[], instances=[], extensions=[]))}


def read(root):
    expected = manifests()
    if root.is_symlink() or {p.name for p in root.iterdir()} != set(expected) | {"worlds.json"}:
        raise ValueError("unexpected game package layout")
    for path in root.iterdir():
        if path.is_symlink() or not path.is_file():
            raise ValueError("expected regular package files")
    for name, content in expected.items():
        if (root / name).read_bytes() != content:
            raise ValueError(f"incompatible {name}")
    payload = (root / "worlds.json").read_bytes()
    if hashlib.sha256(payload).hexdigest() != WORLD_HASH:
        raise ValueError("unrecognized world data")
    return json.loads(payload)["worlds"]


def publish(dest, payload):
    dest.mkdir(mode=0o700, parents=True, exist_ok=True)
    pointer = dest / "current"
    if dest.is_symlink() or (dest / "mod.json").exists() or pointer.is_symlink():
        raise ValueError("expected a dedicated development directory")
    if pointer.exists():
        token = pointer.read_bytes()
        if len(token) != 32 or token.strip(b"0123456789abcdef"):
            raise ValueError("invalid generation pointer")
        read(dest / token.decode())
    elif any(dest.iterdir()):
        raise ValueError("expected an empty directory")
    generation = dest / uuid.uuid4().hex
    generation.mkdir(mode=0o700)
    try:
        for name, content in {**manifests(), "worlds.json": payload}.items():
            (generation / name).write_bytes(content)
        read(generation)
        pending = generation / "pending"
        with pending.open("xb") as stream:
            stream.write(generation.name.encode())
        pending.replace(pointer)
    except Exception:
        shutil.rmtree(generation)
        raise
    return generation


def vector(values):
    # Match the SDK scene basis used by geometry.cpp for the Old Camp sample.
    x, y, z = values
    return [-x, y, z]


def project(base, rows):
    worlds = []
    for key, row in sorted(rows.items()):
        if row["kind"] != "world":
            continue
        name = row["source"].removesuffix(".ZEN").lower()
        path = (base / row["path"]).with_name("waynet.json")
        net = json.loads(path.read_bytes())["waynet"]
        points = [dict(name=p["name"].upper(), pos=vector(p["position"]),
                       dir=vector(p["direction"]),
                       free_point=p["free_point"], links=[]) for p in net["points"]]
        names = {p["name"] for p in points}
        if len(names) != len(points) or "" in names:
            raise ValueError(f"ambiguous waypoints in {key}")
        for a, b in net["edges"]:
            points[a]["links"].append(points[b]["name"])
        worlds.append(dict(id="gothic1:" + name, world_file=name, waypoints=points))
    return encode(dict(worlds=worlds))


def build(install, audit, dest):
    # Keep the independent reader usable without the converter or the source installation.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import full

    rows, report = full.inspect(audit)
    if report != json.loads((audit / "audit.json").read_bytes()) or report["graph"] not in AUDIT_GRAPHS:
        raise ValueError("unrecognized import or modified audit")
    counts = report["counts"]
    uses = {kind: reason for reason, kinds in USES.items() for kind in kinds.split()}
    if set(counts) - set(uses) or any(c["written"] != c["reread"] for c in counts.values()):
        raise ValueError("unknown category or incomplete readback")
    base = audit / "base"
    sources = full.check_sources(base, full.source_names(install, rows), rows, report["losses"])
    generation = publish(dest, project(base, rows))
    return dict(generation=generation.name, ready=False, graph=report["graph"], sources=sources,
                keys=len(rows), links=sum(len(row["links"]) for row in rows.values()),
                coverage={k: dict(c, disposition=uses[k]) for k, c in counts.items()},
                losses=Counter(r["kind"] for r in report["losses"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    stage = commands.add_parser("build")
    stage.add_argument("install", type=Path)
    stage.add_argument("audit", type=Path)
    stage.add_argument("dest", type=Path)
    commands.add_parser("check").add_argument("generation", type=Path)
    args = parser.parse_args()
    if args.action == "build":
        print(json.dumps(build(args.install, args.audit, args.dest)))
    else:
        worlds = read(args.generation)
        points = [p for w in worlds for p in w["waypoints"]]
        print(json.dumps(dict(ready=False, worlds=len(worlds), waypoints=len(points),
                              routes=sum(len(p["links"]) for p in points))))


if __name__ == "__main__":
    main()

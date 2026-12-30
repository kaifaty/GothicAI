#!/usr/bin/env python3
"""Engine layers: includes and member definitions across the engine/Gothic boundary.

Every source file of Jivat and the native content SDK under SCAN_DIRS gets a
layer from LAYER_RULES (first matching rule wins). An include edge is a violation when the
included file's layer is not in ALLOWED[layer of the including file].

    python3 scripts/engine_layers.py                       # markdown report of the working tree
    python3 scripts/engine_layers.py report --json         # the same numbers as JSON
    python3 scripts/engine_layers.py check --base origin/main

`check` compares the committed HEAD with its merge-base and warns about every forbidden
include or foreign member definition that HEAD adds. Use --strict to fail on violations. See
reports/engine/2026-11-10-engine-layers/README.md.
"""
from __future__ import annotations

import argparse
import fnmatch
import io
import json
import os
import posixpath
import re
import subprocess
import sys
import tarfile
import tempfile
from collections import Counter, defaultdict
from pathlib import Path, PurePosixPath

SCAN_DIRS = ("common", "game", "ai_bridge", "island", "application")
EXTS = {".h", ".cpp", ".c", ".mm"}
EXTS_TUPLE = tuple(EXTS)
CONTENT_ROOT = "sdk/content/native"
CONTENT_PREFIX = f"../{CONTENT_ROOT}/"
INCLUDE_ROOTS = ("common", ".", "ai_bridge", CONTENT_PREFIX + "common", CONTENT_PREFIX + "ai_bridge")

# Layers, bottom to top.
LAYERS = ("platform", "modkit", "rpg", "gothic", "import", "bridge", "island", "tools")
TITLES = {
    "platform": "Платформа",
    "modkit": "Общий Mod Kit",
    "rpg": "Каркас RPG",
    "gothic": "Готика",
    "import": "Импорт Готики",
    "bridge": "Мост ИИ",
    "island": "Остров",
    "tools": "Стенды и инструменты",
}
ALLOWED = {
    "platform": {"platform"},
    "modkit": {"platform", "modkit"},
    "rpg": {"platform", "modkit", "rpg"},
    "gothic": {"platform", "modkit", "rpg", "gothic"},
    "import": {"platform", "modkit", "rpg", "gothic", "import"},
    "bridge": {"platform", "modkit", "rpg", "bridge"},
    "island": {"platform", "island"},
    "tools": set(LAYERS),
}

# (glob relative to Jivat/, layer); first match wins. Paths without extension
# match every extension of that name.
# Jivat/cmake/EngineLayerGuard.cmake reads this list line by line: keep one
# ("glob", "layer") tuple per line, globs of letters, digits, `_`, `-`, `.`, `/` and `*`.
LAYER_RULES: list[tuple[str, str]] = [
    # Import of the original install into our formats (ZenKit, DirectMusic, Bink).
    ("common/import/*", "import"),
    ("common/baseimport", "import"),
    ("common/basestoreimport", "import"),
    ("common/basemusic", "import"),
    ("common/musicnative", "import"),
    ("common/musicnativeimport", "import"),
    ("common/dmusic/*", "import"),
    ("common/bink/*", "import"),
    ("ai_bridge/storygraph/main", "tools"),
    ("ai_bridge/storygraph/scan", "tools"),
    ("ai_bridge/storygraph/check", "tools"),
    ("ai_bridge/storygraph/fuzz", "tools"),
    ("ai_bridge/storygraph/saveworld", "tools"),
    ("ai_bridge/storygraph/effects", "tools"),
    ("ai_bridge/storygraph/execcheck", "tools"),
    ("ai_bridge/storygraph/snapshot", "tools"),
    ("ai_bridge/storygraph/program.h", "rpg"),
    ("ai_bridge/storygraph/expr", "rpg"),
    ("ai_bridge/storygraph/exprjson", "rpg"),
    ("ai_bridge/storygraph/exprjsonwrite", "rpg"),
    ("ai_bridge/storygraph/predicates", "rpg"),
    ("ai_bridge/storygraph/nativeexec", "rpg"),
    ("ai_bridge/storygraph/execcore", "rpg"),
    ("ai_bridge/storygraph/vocab", "rpg"),
    ("ai_bridge/storygraph/bytecode", "import"),
    ("ai_bridge/storygraph/lifter", "import"),
    ("ai_bridge/storygraph/program", "import"),
    ("ai_bridge/storygraph/model", "import"),
    ("ai_bridge/storygraph/graphjson", "import"),
    ("ai_bridge/storygraph/*", "tools"),
    # Benches, training tools and side executables.
    ("common/testbench*", "tools"),
    ("common/navbench", "tools"),
    ("common/navdemo*", "tools"),
    ("common/navkeyteacher", "tools"),
    ("common/navmemoryteacher", "tools"),
    ("common/navlive*", "tools"),
    ("common/navmemorycosttrace", "tools"),
    ("common/navpolicy", "tools"),
    ("common/navreward", "tools"),
    ("common/navsimpackage", "tools"),
    ("common/navtransitions", "tools"),
    ("common/npcdayjournal", "tools"),
    ("common/npcdaymeasurement", "tools"),
    ("common/game/*bench", "tools"),
    ("common/game/navperceptionsafety", "tools"),
    ("common/game/bodyarena*", "tools"),
    ("common/game/bodyreplay", "tools"),
    ("common/game/bodytrajectory", "tools"),
    ("game/bodyrunner", "tools"),
    ("game/society*", "tools"),
    # The AI bridge and the independent society simulation used by the RPG world.
    ("ai_bridge/*", "bridge"),
    ("common/society/*", "rpg"),
    # Shared package metadata and script runtime. RPG bindings stay in the framework.
    ("common/modkit/manifest", "modkit"),
    ("common/modkit/modversion", "modkit"),
    ("common/modkit/hotkey", "modkit"),
    ("common/modkit/modkit_text", "modkit"),
    ("common/modkit/packagecommand", "modkit"),
    ("common/modkit/packagehost", "modkit"),
    ("common/modkit/packagestate", "modkit"),
    ("common/modkit/scalarvalue", "modkit"),
    ("common/modkit/scriptpaths", "modkit"),
    ("common/modkit/scriptvalue", "modkit"),
    ("common/modkit/scriptvm", "modkit"),
    ("common/modkit/*", "rpg"),
    # Offline Daedalus VM and import-only definition codecs (never linked into the game runtime).
    ("common/daedalus/*", "import"),
    ("common/game/gamescript_daystats", "tools"),
    ("common/game/gamescript_nativecall", "rpg"),
    ("common/game/gamescript*", "gothic"),
    ("common/game/itemdefinitionruntime", "import"),
    ("common/game/itemdefinitionresolve", "import"),
    ("common/game/npcdefinitionruntime", "import"),
    ("common/game/npchelperruntime", "import"),
    ("common/game/placementdefinitionruntime", "import"),
    ("common/game/activitydefinitionruntime", "import"),
    ("common/game/routinedefinitionruntime", "import"),
    ("common/game/gamesession", "rpg"),
    ("common/game/definitions/menudefinitions", "import"),
    ("common/game/definitions/definitiontypes", "import"),
    ("common/game/definitions/fightdefinitioncapture", "import"),
    ("common/game/definitions/runtimebindings", "import"),
    ("common/game/definitions/baseprogram", "import"),
    ("common/game/definitions/deathtrophydefinitions", "import"),
    ("common/game/definitions/questclosuredata", "import"),
    ("common/game/definitions/symbolcatalog", "import"),
    ("common/game/definitions/tradeinventorydata", "import"),
    ("common/game/definitions/cameradefinitiondata", "rpg"),
    ("common/game/definitions/cameradefinitions", "rpg"),
    ("common/game/definitions/sfxdefinitiondata", "rpg"),
    ("common/game/definitions/sounddefinitions", "rpg"),
    ("common/game/definitions/musicdefinitiondata", "rpg"),
    ("common/game/definitions/musicdefinitions", "rpg"),
    ("common/game/definitions/effectdefinitiondata", "rpg"),
    ("common/game/definitions/particlesdefinitions", "rpg"),
    ("common/game/definitions/particlecontent", "rpg"),
    ("common/game/definitions/visualfxcontent", "rpg"),
    ("common/game/definitions/visualfxdefinitions", "rpg"),
    ("common/game/definitions/fightdefinitiondata", "rpg"),
    ("common/game/definitions/fightaidefinitions", "rpg"),
    ("common/game/definitions/gameplaydefinitions", "rpg"),
    ("common/game/definitions/spelldefinitions", "rpg"),
    ("common/game/definitions/svmdefinitions", "rpg"),
    ("common/game/definitions/menurecord", "rpg"),
    ("common/game/definitions/stockstoryprograms", "rpg"),
    ("common/game/definitions/nativebasecatalog", "rpg"),
    ("common/game/definitions/scriptvars", "rpg"),
    ("common/game/definitions/dialoginfodata", "rpg"),
    ("common/game/definitions/npcworlddata", "rpg"),
    ("common/game/definitions/nativeworldplacement", "rpg"),
    ("common/game/definitions/basescripts", "rpg"),
    ("common/game/definitions/*", "gothic"),
    # Pure mesh packing over our asset types, independent of Gothic.
    ("common/game/compatibility/phoenix", "platform"),
    ("common/game/compatibility/*", "import"),
    ("common/game/constants", "tools"),
    ("common/game/gothicguildtraits", "tools"),
    ("common/game/ownsymbols", "rpg"),
    ("common/game/fightalgo", "rpg"),
    ("common/game/damagecalculator", "rpg"),
    ("common/game/aistate", "rpg"),
    ("common/game/aiouputpipe", "rpg"),
    ("common/game/questlog", "rpg"),
    ("common/game/globaleffects", "rpg"),
    ("common/game/savegameheader", "rpg"),
    ("common/game/chronicle", "rpg"),
    ("common/world/triggers/*", "rpg"),
    ("common/ui/consolewidget", "rpg"),
    ("common/ui/*", "rpg"),
    ("common/gothic", "rpg"),
    ("common/gothichost", "rpg"),
    ("common/marvin", "rpg"),
    ("common/mainwindow", "rpg"),
    # The entry point assembles all layers, including the bench and AI bridge.
    ("game/main", "tools"),
    ("common/gamemusic", "rpg"),
    ("common/programdata", "import"),
    ("common/programdatajson", "import"),
    ("common/itemdefinitions", "rpg"),
    ("common/placementdefinitions", "rpg"),
    ("common/itemloadprobe", "platform"),
    ("common/npcloadprobe", "platform"),
    ("common/outputunits", "rpg"),
    # Our own GLB format reader and writer, independent of Gothic rules.
    ("common/gothicglb", "platform"),
    # Our world format and object layers belong to the RPG framework.
    ("common/worldbase", "rpg"),
    # An action-RPG frame any such game needs: NPCs, items, fights, navigation, saves.
    # Game-object visuals depend on NPCs, interactives and damage despite living in graphics/.
    ("common/graphics/mdlvisual*", "rpg"),
    ("common/graphics/objvisual*", "rpg"),
    ("common/graphics/effect", "rpg"),
    # An item's mesh with its own effect (reports/engine/2026-11-19-item-effects): built of World and ItemRecord.
    ("common/graphics/itemview", "rpg"),
    # Pure camera math, independent of game objects despite living in game/.
    ("common/game/aimcamera", "platform"),
    # Pure impact math and transform validation, independent of game objects.
    ("common/game/meleeimpact", "platform"),
    ("common/game/physicssave", "platform"),
    ("common/game/traversalsignal", "platform"),
    ("common/game/*", "rpg"),
    # Pure chunk residency and lookahead logic, independent of game objects.
    ("common/world/chunkresidency", "platform"),
    ("common/world/*", "rpg"),
    ("common/nav*", "rpg"),
    # The platform: resources of our formats, render, animation, physics, sound, nets.
    # Installation identity and ready-base validation use file I/O only.
    ("common/baseidentity", "platform"),
    # The NPC, activity and routine definition readers are codecs over asset types and file I/O only.
    ("common/npcdefinitions", "platform"),
    ("common/activitydefinitions", "platform"),
    ("common/routinedefinitions", "platform"),
    ("common/asset/*", "platform"),
    ("common/graphics/*", "platform"),
    ("common/physics/*", "platform"),
    ("common/sound/*", "platform"),
    ("common/nets/*", "platform"),
    ("common/utils/*", "platform"),
    ("common/*", "platform"),
    # A new side executable is a tool until it gets its own rule.
    ("game/*", "tools"),
    # The empty island (reports/engine/2026-11-13-empty-island/README.md): a program of the platform alone.
    ("island/*", "island"),
    ("application/*", "modkit"),
]

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)
SCRIPT_VM = ("common/daedalus/", CONTENT_PREFIX + "common/daedalus/")
OWN_ANGLE = ("game/", "world/", "graphics/", "daedalus/", "modkit/")

# Keep line numbers while hiding tokens that cannot introduce C++ scopes.
HIDDEN_RE = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|R"([^ ()\\\t\r\n]{0,16})\([\s\S]*?\)\1"'
                       r'|"(?:\\[\s\S]|[^"\\])*"|(?<!\w)\'(?:\\[\s\S]|[^\'\\])*\''
                       r'|^[ \t]*\#(?:\\\n|[^\n])*', re.M)
NAME = r"[A-Za-z_]\w*"
QUALIFIED = rf"(?:::)?{NAME}(?:\s*::\s*{NAME})*"
NAMESPACE_RE = re.compile(rf"^\s*(?:inline\s+)?namespace\s*({QUALIFIED})?\s*$")
CLASS_RE = re.compile(rf"(?:^|:)\s*(?:class|struct|union)\s+({QUALIFIED})\b[^{{}};()]*$")
MEMBER_RE = re.compile(rf"(?P<owner>{QUALIFIED})\s*::\s*"
                       rf"(?P<member>operator\s*(?:\(\)|\[\]|[^\w\s(]+|(?:{QUALIFIED}[\s*&]*)+)"
                       rf"|~?{NAME})\s*\(")


def cpp_declarations(text: str) -> tuple[list[str], list[tuple[tuple[str, ...], str, str, int]]]:
    """Class bodies and out-of-class member bodies; no preprocessing or template parsing."""
    code = HIDDEN_RE.sub(lambda m: " " + "\n" * m.group().count("\n"), text)
    classes = []
    definitions = []
    scope: tuple[str, ...] = ()
    stack: list[tuple[str, tuple[str, ...]]] = []
    skipped = 0
    start = 0
    for token in re.finditer(r"[{};]", code):
        mark = token.group()
        if skipped:
            skipped += (mark == "{") - (mark == "}")
            start = token.end()
            continue
        if mark == "{":
            prefix = code[start:token.start()]
            namespace = NAMESPACE_RE.fullmatch(prefix)
            cls = CLASS_RE.search(prefix)
            if namespace or cls:
                stack.append(("namespace" if namespace else "class", scope))
                name = (namespace or cls).group(1) or "(anonymous)"
                parts = tuple(re.sub(r"\s", "", name).split("::"))
                scope = parts[1:] if parts[0] == "" else scope + parts
                if cls:
                    classes.append("::".join(scope))
            else:
                if not any(kind == "class" for kind, _ in stack):
                    member = MEMBER_RE.search(prefix) if "::" in prefix else None
                    # Calls in namespace-scope initializers are not definitions.
                    if member and not re.search(r"[=(]", prefix[:member.start()]):
                        owner = re.sub(r"\s", "", member.group("owner"))
                        name = re.sub(r"\s+", " ", member.group("member").strip())
                        line = code.count("\n", 0, start + member.start()) + 1
                        definitions.append((scope, owner, name, line))
                skipped = 1
        elif mark == "}" and stack:
            _, scope = stack.pop()
        start = token.end()
    return classes, definitions


def foreign_definitions(
    text: dict[str, str],
    edges: dict[str, set[str]],
    layer: dict[str, str],
    *,
    decl_cache: dict[str, tuple[tuple[str, ...], tuple[tuple[tuple[str, ...], str, str, int], ...]]] | None = None,
) -> list[dict]:
    all_nodes = sorted(set(text) | set(edges) | {t for targets in edges.values() for t in targets})
    idx = {f: i for i, f in enumerate(all_nodes)}
    class_masks: dict[str, int] = defaultdict(int)
    definitions: dict[str, list | tuple] = {}
    for file, source in text.items():
        if decl_cache is not None:
            cached = decl_cache.get(source)
            if cached is None:
                raw_declared, raw_defs = cpp_declarations(source)
                cached = (tuple(raw_declared), tuple(raw_defs))
                decl_cache[source] = cached
            declared, defs = cached
        else:
            declared, defs = cpp_declarations(source)
        definitions[file] = defs
        # Forward declarations do not establish ownership of a class.
        bit = 1 << idx[file]
        for name in declared:
            class_masks[name] |= bit

    if not any(definitions.values()):
        return []

    n = len(all_nodes)
    adj = [[idx[v] for v in edges.get(u, ())] for u in all_nodes]
    index = [-1] * n
    lowlink = [0] * n
    on_stack = [False] * n
    tarjan_stack: list[int] = []
    scc_id = [-1] * n
    sccs: list[list[int]] = []
    next_index = 0
    call_stack: list[list[int]] = []

    for start in range(n):
        if index[start] != -1:
            continue
        index[start] = lowlink[start] = next_index
        next_index += 1
        tarjan_stack.append(start)
        on_stack[start] = True
        call_stack.append([start, 0])
        while call_stack:
            frame = call_stack[-1]
            v = frame[0]
            pos = frame[1]
            neighbors = adj[v]
            if pos < len(neighbors):
                w = neighbors[pos]
                frame[1] = pos + 1
                if index[w] == -1:
                    index[w] = lowlink[w] = next_index
                    next_index += 1
                    tarjan_stack.append(w)
                    on_stack[w] = True
                    call_stack.append([w, 0])
                elif on_stack[w] and index[w] < lowlink[v]:
                    lowlink[v] = index[w]
            else:
                call_stack.pop()
                if call_stack:
                    parent = call_stack[-1][0]
                    if lowlink[v] < lowlink[parent]:
                        lowlink[parent] = lowlink[v]
                if lowlink[v] == index[v]:
                    cid = len(sccs)
                    comp: list[int] = []
                    while True:
                        w = tarjan_stack.pop()
                        on_stack[w] = False
                        scc_id[w] = cid
                        comp.append(w)
                        if w == v:
                            break
                    sccs.append(comp)

    scc_reach = [0] * len(sccs)
    for cid, comp in enumerate(sccs):
        mask = 0
        for w in comp:
            mask |= 1 << w
        for w in comp:
            for v in adj[w]:
                vcid = scc_id[v]
                if vcid != cid:
                    mask |= scc_reach[vcid]
        scc_reach[cid] = mask

    result = []
    for file, members in definitions.items():
        if not members:
            continue
        visible_mask = scc_reach[scc_id[idx[file]]]
        for scope, owner, member, line in members:
            parts = tuple(owner.lstrip(":").split("::"))
            prefixes = [()] if owner.startswith("::") else [scope[:k] for k in range(len(scope), -1, -1)]
            for prefix in prefixes:
                full = "::".join(prefix + parts)
                matched = class_masks.get(full, 0) & visible_mask
                if not matched:
                    continue
                while matched:
                    lsb = matched & -matched
                    header = all_nodes[lsb.bit_length() - 1]
                    matched ^= lsb
                    if layer[file] != layer[header] and layer[file] not in ALLOWED[layer[header]]:
                        result.append({"file": file, "line": line, "member": full + "::" + member, "header": header})
                break
    return sorted(result, key=lambda d: (d["file"], d["line"], d["member"], d["header"]))


def repo_root() -> Path:
    try:
        out = subprocess.run(["git", "rev-parse", "--show-toplevel"], capture_output=True, text=True, check=True)
        return Path(out.stdout.strip())
    except (OSError, subprocess.CalledProcessError):
        return Path(__file__).resolve().parents[1]


def layer_of(path: str) -> str:
    path = path.removeprefix(CONTENT_PREFIX)
    stem = re.sub(r"\.(h|cpp|c|mm)$", "", path)
    for pattern, layer in LAYER_RULES:
        if fnmatch.fnmatch(path, pattern) or fnmatch.fnmatch(stem, pattern):
            return layer
    raise SystemExit(f"no layer rule for {path}")


def project_source(path: Path, engine: Path, build: Path) -> str | None:
    """Keep distinct physical paths for forwarding headers and their SDK sources."""
    if path.is_relative_to(build) or path.is_relative_to(engine / "lib"):
        return None
    if path.is_relative_to(engine):
        return path.relative_to(engine).as_posix()
    sdk = engine.parent / CONTENT_ROOT
    if path.is_relative_to(sdk):
        rel = path.relative_to(sdk)
        if rel.parts and rel.parts[0] in SCAN_DIRS:
            return CONTENT_PREFIX + rel.as_posix()
    return None


def standalone_graph(nodes: set[str], compiled: dict[str, str], engine: Path, build: Path) -> Counter:
    """Check all build inputs, even order-only dependencies and unreferenced archive members."""
    forbidden = {
        "Jivat", "Gothic2Notr", "engine-rpg", "AiBridge", "StoryGraph", "StoryGraphRuntime",
        "StoryGraphLift", "society-core", "gothic-base-import", "gothic-video-import", "gothic-rpg-runtime",
        "gothic-import-runtime", "gothic-daedalus", "gothic-program-index", "gothic-program-codec", "gothic-script-data",
        "gothic-script-state", "gothic-npc-snapshot", "gothic-offline-bindings",
        "gothic-story-import", "gothic-record-codecs",
    }
    counts = Counter()
    for node in sorted(nodes):
        name = Path(node).name
        if name.removeprefix("lib").removesuffix(".a") in forbidden:
            raise SystemExit(f"engine-game: forbidden build dependency {node}")
        if not node.endswith((".o", ".obj")):
            continue
        if node not in compiled:
            raise SystemExit(f"engine-game: missing compile input for {node}")
        path = Path(compiled[node]).resolve()
        source = project_source(path, engine, build)
        if source is None:
            continue  # Generated and third-party inputs.
        layer = layer_of(source)
        if layer not in ALLOWED["modkit"]:
            raise SystemExit(f"engine-game: {node} compiles [{layer}] {source}")
        counts[layer] += 1
    for layer in ("platform", "modkit"):
        if not counts[layer]:
            raise SystemExit(f"engine-game: no {layer} objects in Ninja graph")
    return counts


def _scan_sources(engine: Path) -> tuple[list[Path], bool]:
    out: list[Path] = []
    has_symlinks = False
    sdk_parent = engine.parent
    cur = sdk_parent
    for part in PurePosixPath(CONTENT_ROOT).parts:
        cur = cur / part
        if cur.is_symlink():
            has_symlinks = True
    sdk_root = sdk_parent / CONTENT_ROOT
    if not has_symlinks:
        for root in (engine, sdk_root):
            if root.is_dir():
                with os.scandir(root) as it:
                    for entry in it:
                        if entry.is_symlink():
                            has_symlinks = True
                            break
            if has_symlinks:
                break
    for root in (engine, sdk_root):
        for d in SCAN_DIRS:
            scan_root = root / d
            if scan_root.is_symlink():
                has_symlinks = True
            if not scan_root.is_dir():
                continue
            dirs: list[str | os.PathLike[str]] = [scan_root]
            while dirs:
                with os.scandir(dirs.pop()) as it:
                    for entry in it:
                        if entry.is_symlink():
                            has_symlinks = True
                        if entry.is_dir(follow_symlinks=False):
                            dirs.append(entry.path)
                        elif (
                            entry.is_file(follow_symlinks=True)
                            and entry.name.endswith(EXTS_TUPLE)
                            and PurePosixPath(entry.name).suffix in EXTS
                        ):
                            out.append(Path(entry.path))
    return sorted(out), has_symlinks


def sources(engine: Path) -> list[Path]:
    return _scan_sources(engine)[0]


_DEFAULT_SOURCES = sources


def census(
    engine: Path,
    *,
    decl_cache: dict[str, tuple[tuple[str, ...], tuple[tuple[tuple[str, ...], str, str, int], ...]]] | None = None,
) -> dict:
    """Layers, include edges and violations of the engine tree at `engine` (a Jivat dir)."""
    engine = engine.resolve()

    def rel(path: Path) -> str:
        if path.is_relative_to(engine):
            return path.relative_to(engine).as_posix()
        return CONTENT_PREFIX + path.relative_to(engine.parent / CONTENT_ROOT).as_posix()

    files, has_symlinks = _scan_sources(engine) if sources is _DEFAULT_SOURCES else (sources(engine), True)
    known_list = [rel(p) for p in files]
    known = set(known_list)
    layer = {f: layer_of(f) for f in known}
    text = {f: p.read_text(errors="replace") for f, p in zip(known_list, files)}
    lines = {f: t.count("\n") for f, t in text.items()}

    if not has_symlinks and os.name == "posix":
        engine_posix = engine.as_posix()
        known_abs = {p.as_posix(): f for p, f in zip(files, known_list)}
        src_dirs = {f: posixpath.dirname(p.as_posix()) for p, f in zip(files, known_list)}
        root_dirs = tuple(posixpath.normpath(posixpath.join(engine_posix, r)) for r in INCLUDE_ROOTS)

        def resolve(src: str, name: str) -> str | None:
            for base in (src_dirs[src], *root_dirs):
                if name.startswith("/"):
                    cand = posixpath.normpath("/" + name.lstrip("/"))
                else:
                    cand = posixpath.normpath(posixpath.join(base, name))
                if (hit := known_abs.get(cand)) is not None:
                    return hit
            return None
    else:
        def resolve(src: str, name: str) -> str | None:
            candidates = ((engine / src).parent / name, *(engine / r / name for r in INCLUDE_ROOTS))
            for c in candidates:
                try:
                    r = rel(c.resolve())
                except ValueError:
                    continue
                if r in known:
                    return r
            return None

    edges: dict[str, set[str]] = defaultdict(set)
    zenkit: set[str] = set()
    for f, t in text.items():
        for kind, name in INCLUDE_RE.findall(t):
            if name.startswith(("zenkit/", "phoenix/")):
                zenkit.add(f)
            if kind != '"' and not name.startswith(OWN_ANGLE):
                continue
            target = resolve(f, name)
            if target and target != f:
                edges[f].add(target)

    # Transitive reach of the script VM: walk the include graph backwards from its files.
    included_by: dict[str, set[str]] = defaultdict(set)
    for f, targets in edges.items():
        for t in targets:
            included_by[t].add(f)
    reach_vm = {f for f in known if f.startswith(SCRIPT_VM)}
    queue = list(reach_vm)
    while queue:
        for f in included_by.get(queue.pop(), ()):
            if f not in reach_vm:
                reach_vm.add(f)
                queue.append(f)

    per_layer = {l: {"files": 0, "lines": 0, "vm_direct": 0, "vm_transitive": 0, "zenkit": 0} for l in LAYERS}
    for f in known:
        s = per_layer[layer[f]]
        s["files"] += 1
        s["lines"] += lines[f]
        s["vm_direct"] += any(t.startswith(SCRIPT_VM) for t in edges.get(f, ()))
        s["vm_transitive"] += f in reach_vm
        s["zenkit"] += f in zenkit

    matrix: Counter = Counter()
    violations: list[tuple[str, str]] = []
    for f, targets in edges.items():
        for t in targets:
            matrix[(layer[f], layer[t])] += 1
            if layer[t] not in ALLOWED[layer[f]]:
                violations.append((f, t))
    violations.sort()
    foreign = foreign_definitions(text, edges, layer, decl_cache=decl_cache)

    hubs: dict[str, Counter] = defaultdict(Counter)
    offenders: dict[str, Counter] = defaultdict(Counter)
    for f, t in violations:
        hubs[layer[f]][t] += 1
        offenders[layer[f]][f] += 1

    return {
        "per_layer": per_layer,
        "matrix": {f"{a}->{b}": n for (a, b), n in sorted(matrix.items())},
        "violations": len(violations),
        "foreign_definitions": len(foreign),
        "foreign_definitions_by_layer": {l: sum(layer[d["header"]] == l for d in foreign) for l in LAYERS},
        "foreign_definition_list": foreign,
        "violations_by_layer": {l: sum(offenders[l].values()) for l in LAYERS},
        "violating_files_by_layer": {l: len(offenders[l]) for l in LAYERS},
        "hubs": {l: hubs[l].most_common() for l in LAYERS if hubs[l]},
        "offenders": {l: offenders[l].most_common() for l in LAYERS if offenders[l]},
        "zenkit_outside_import": sorted(f for f in zenkit if layer[f] not in ("import", "tools")),
        "violation_edges": [list(v) for v in violations],
        "layer_of": layer,
    }


def markdown(c: dict, top: int) -> str:
    out = ["# Перепись слоёв движка", "", "Создано `scripts/engine_layers.py`; правила слоёв — в нём же.", ""]
    out += ["## Слои", "", "| Слой | Файлов | Строк | Включают VM скриптов прямо | Достают до VM через включения | ZenKit |",
            "|---|---:|---:|---:|---:|---:|"]
    for l in LAYERS:
        s = c["per_layer"][l]
        out.append(f"| {TITLES[l]} (`{l}`) | {s['files']} | {s['lines']} | {s['vm_direct']} | {s['vm_transitive']} | {s['zenkit']} |")
    out += ["", "## Связи между слоями", "", "Строка — кто включает, столбец — кого. Жирное — запрещено правилом.", "",
            "| | " + " | ".join(f"`{l}`" for l in LAYERS) + " |", "|---|" + "---:|" * len(LAYERS)]
    for a in LAYERS:
        row = []
        for b in LAYERS:
            n = c["matrix"].get(f"{a}->{b}", 0)
            row.append(f"**{n}**" if n and b not in ALLOWED[a] else str(n))
        out.append(f"| `{a}` | " + " | ".join(row) + " |")
    out += ["", f"Всего нарушений: **{c['violations']}**.", ""]
    out += ["## Чужие определения членов классов", "", f"Всего: **{c['foreign_definitions']}**.", "",
            "| Файл | Строка | Член | Заголовок класса |", "|---|---:|---|---|"]
    for d in c["foreign_definition_list"]:
        out.append(f"| `{d['file']}` | {d['line']} | `{d['member']}` | `{d['header']}` |")
    out.append("")
    for l in LAYERS:
        if l not in c["hubs"]:
            continue
        lay = c["layer_of"]
        out += [f"## {TITLES[l]}: куда тянутся нарушения", "",
                f"{c['violations_by_layer'][l]} включений из {c['violating_files_by_layer'][l]} файлов.", "",
                "| Включаемый файл | Его слой | Сколько файлов слоя его включают |", "|---|---|---:|"]
        for t, n in c["hubs"][l][:top]:
            out.append(f"| `{t}` | `{lay[t]}` | {n} |")
        out += ["", "| Файл слоя с нарушениями | Запрещённых включений |", "|---|---:|"]
        for f, n in c["offenders"][l][:top]:
            out.append(f"| `{f}` | {n} |")
        out.append("")
    if c["zenkit_outside_import"]:
        out += ["## ZenKit вне импорта", ""] + [f"- `{f}`" for f in c["zenkit_outside_import"]] + [""]
    return "\n".join(out)


def tree_at(root: Path, revision: str, dest: Path) -> Path:
    """Read the engine at a revision, including merge bases before the rename."""
    paths = [f"{engine}/{d}" for engine in ("Jivat", "OpenGothic", CONTENT_ROOT) for d in SCAN_DIRS]
    present = subprocess.run(["git", "-C", str(root), "ls-tree", "--name-only", revision, *paths],
                             capture_output=True, text=True, check=True).stdout.split()
    if present:
        blob = subprocess.run(["git", "-C", str(root), "archive", "--format=tar", revision, *present],
                              capture_output=True, check=True).stdout
        with tarfile.open(fileobj=io.BytesIO(blob)) as tar:
            tar.extractall(dest, filter="data")
    if (dest / "OpenGothic").is_dir() and not (dest / "Jivat").is_dir():
        return dest / "OpenGothic"
    (dest / "Jivat").mkdir(parents=True, exist_ok=True)
    return dest / "Jivat"


def escape(text: str, *, prop: bool = False) -> str:
    text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    return text.replace(":", "%3A").replace(",", "%2C") if prop else text


def source_object_leaks(engine: Path) -> list[str]:
    """The game may only see compiled placements, even through a shared header."""
    names = {"VirtualObject", "VirtualObjectType", "VobTree", "Vob"}
    for root in (engine, engine.parent / CONTENT_ROOT):
        original = root / "common/import/worldsource.h"
        if original.is_file():
            names.update(re.findall(r"^struct (V[A-Z]\w+)\b", original.read_text(), re.M))
    forbidden = re.compile(r"\b(?:" + "|".join(sorted(names)) + r")\b")
    leaks = []
    for path in sources(engine):
        name = Path(os.path.relpath(path, engine)).as_posix()
        # The offline save reader imports original Gothic II archives for storygraph.
        if layer_of(name) == "import" or name in {"ai_bridge/storygraph/saveworld.cpp", "ai_bridge/storygraph/saveworld.h"}:
            continue
        text = path.read_text(errors="replace")
        for _, include in INCLUDE_RE.findall(text):
            if include.endswith(("worldsource.h", "fromzenkit.h", "objects/vob.h")):
                leaks.append(f"{name} includes {include}")
        code = HIDDEN_RE.sub(" ", text)
        if match := forbidden.search(code):
            leaks.append(f"{name} uses {match.group()}")
    return leaks


def check(root: Path, base: str, *, strict: bool = False) -> int:
    leaks = source_object_leaks(root / "Jivat")
    for leak in leaks:
        print(f"::error::Original world objects are import-only. {escape(leak)}")
    if leaks:
        return 1
    merge_base = subprocess.run(["git", "-C", str(root), "merge-base", base, "HEAD"],
                                capture_output=True, text=True, check=True).stdout.strip()
    with tempfile.TemporaryDirectory() as tmp:
        decl_cache: dict[str, tuple[tuple[str, ...], tuple[tuple[tuple[str, ...], str, str, int], ...]]] = {}
        before = census(tree_at(root, merge_base, Path(tmp) / "base"), decl_cache=decl_cache)
        after = census(tree_at(root, "HEAD", Path(tmp) / "head"), decl_cache=decl_cache)
    old = {tuple(e) for e in before["violation_edges"]}
    new = {tuple(e) for e in after["violation_edges"]}
    added, removed = sorted(new - old), sorted(old - new)
    lay = after["layer_of"]
    title = "Слои движка: новое включение через границу"
    for f, t in added:
        message = (f"{TITLES[lay[f]]} (`{lay[f]}`) включает `{t}` из слоя {TITLES[lay[t]]} (`{lay[t]}`). "
                   "Правила слоёв — scripts/engine_layers.py, замысел — reports/engine/2026-11-10-engine-layers. "
                   "Пока это только предупреждение.")
        print(f"::warning file={escape('Jivat/' + f, prop=True)},title={escape(title, prop=True)}::{escape(message)}")
    # Ignore line shifts, but count overloads of the same member in each file.
    old_members = Counter((d["file"], d["member"]) for d in before["foreign_definition_list"])
    new_members = Counter((d["file"], d["member"]) for d in after["foreign_definition_list"])
    added_members = new_members - old_members
    pending = added_members.copy()
    for d in after["foreign_definition_list"]:
        key = (d["file"], d["member"])
        if not pending[key]:
            continue
        pending[key] -= 1
        title = "Слои движка: новое чужое определение"
        message = (f"`{d['member']}` объявлен в `{d['header']}` (`{lay[d['header']]}`), "
                   f"но определён в слое `{lay[d['file']]}`. "
                   "Правила слоёв — scripts/engine_layers.py, замысел — reports/engine/2026-11-10-engine-layers. "
                   "Пока это только предупреждение.")
        print(f"::warning file={escape('Jivat/' + d['file'], prop=True)},line={d['line']},"
              f"title={escape(title, prop=True)}::{escape(message)}")
    totals = f"{before['violations']} → {after['violations']}"
    vm_before = before["per_layer"]["platform"]["vm_transitive"]
    vm_after = after["per_layer"]["platform"]["vm_transitive"]
    lines = ["### Слои движка", "",
             f"Включений против слоёв: {totals} (новых {len(added)}, убранных {len(removed)}). "
             f"Файлов платформы, достающих до VM скриптов: {vm_before} → {vm_after}.", "",
             f"Чужих определений: {before['foreign_definitions']} → {after['foreign_definitions']} "
             f"(новых {sum(added_members.values())}, убранных {sum((old_members - new_members).values())}).", ""]
    if added:
        lines += ["| Файл | Включает | Слои |", "|---|---|---|"]
        lines += [f"| `{f}` | `{t}` | `{lay[f]}` → `{lay[t]}` |" for f, t in added]
        lines += ["", "Пока это только предупреждение."]
    summary = "\n".join(lines)
    print(summary)
    if path := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(path, "a", encoding="utf-8") as stream:
            stream.write(summary + "\n")
    if strict and (after["violations"] > 0 or after["foreign_definitions"] > 0 or added or sum(added_members.values()) > 0):
        return 1
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="command")
    rep = sub.add_parser("report", help="markdown or JSON census of the working tree (default)")
    rep.add_argument("--json", action="store_true", help="print the numbers as JSON")
    rep.add_argument("--top", type=int, default=15, help="rows per hub/offender table")
    chk = sub.add_parser("check", help="warn about forbidden includes and foreign definitions HEAD adds over its merge-base")
    chk.add_argument("--base", required=True, help="compare with the merge-base of this revision and HEAD")
    chk.add_argument("--strict", action="store_true", help="exit non-zero on any violations or foreign definitions")
    args = ap.parse_args(argv)
    root = repo_root()
    if args.command == "check":
        return check(root, args.base, strict=args.strict)
    c = census(root / "Jivat")
    if getattr(args, "json", False):
        json.dump({k: v for k, v in c.items() if k not in ("layer_of", "violation_edges")},
                  sys.stdout, ensure_ascii=False, indent=1)
        print()
    else:
        print(markdown(c, getattr(args, "top", 15)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

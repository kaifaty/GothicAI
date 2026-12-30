"""Engine layer census and its PR ratchet on a tiny synthetic engine tree."""

import importlib.util
import os
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("gothic_engine_layers", ROOT / "scripts/engine_layers.py")
layers = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = layers
SPEC.loader.exec_module(layers)


def write(root: Path, path: str, text: str) -> None:
    target = root / "Jivat" / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text)


def git(root: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True, check=True).stdout


@pytest.fixture
def repo(tmp_path):
    git(tmp_path, "init", "-q")
    git(tmp_path, "config", "user.email", "agent@example.invalid")
    git(tmp_path, "config", "user.name", "agent")
    write(tmp_path, "common/daedalus/vm.h", "#pragma once\n")
    write(tmp_path, "common/import/loader.h", '#pragma once\n#include "daedalus/vm.h"\n')
    write(tmp_path, "common/game/gamescript.h", "#pragma once\n")
    write(tmp_path, "common/graphics/mesh.h", "#pragma once\n")
    write(tmp_path, "common/graphics/mesh.cpp", '#include "mesh.h"\n')
    write(tmp_path, "common/world/world.h", '#pragma once\n#include "graphics/mesh.h"\n#include "game/gamescript.h"\n')
    git(tmp_path, "add", "-A")
    git(tmp_path, "commit", "-qm", "base")
    return tmp_path


def test_layers_follow_rules():
    assert layers.layer_of("common/graphics/renderer.cpp") == "platform"
    assert layers.layer_of("common/modkit/manifest.cpp") == "modkit"
    assert layers.layer_of("common/modkit/manifest.h") == "modkit"
    assert layers.layer_of("common/modkit/contentregistry.h") == "rpg"
    assert layers.layer_of("common/world/objects/npc.h") == "rpg"
    assert layers.layer_of("common/game/gamescript.h") == "gothic"
    assert layers.layer_of("common/import/worldsource.h") == "import"
    assert layers.layer_of("ai_bridge/aibridge.cpp") == "bridge"
    assert layers.layer_of("common/testbench_water.cpp") == "tools"
    assert layers.layer_of("game/newtool.cpp") == "tools"


def test_modkit_dependencies(repo):
    write(repo, "common/modkit/manifest.h", '#include "graphics/mesh.h"\n')
    write(repo, "common/modkit/manifest.cpp", '#include "manifest.h"\n#include "contentregistry.h"\n')
    write(repo, "common/modkit/contentregistry.h", '#include <modkit/manifest.h>\n')
    write(repo, "common/graphics/mesh.cpp", '#include <modkit/manifest.h>\n')
    write(repo, "common/world/world.h", '#include "modkit/manifest.h"\n')
    assert layers.census(repo / "Jivat")["violation_edges"] == [
        ["common/graphics/mesh.cpp", "common/modkit/manifest.h"],
        ["common/modkit/manifest.cpp", "common/modkit/contentregistry.h"],
    ]


def test_census_counts_violations_and_vm_reach(repo):
    write(repo, "common/world/world.h", '#pragma once\n#include "graphics/mesh.h"\n#include "import/loader.h"\n')
    write(repo, "common/graphics/mesh.cpp", '#include "mesh.h"\n#include "world/world.h"\n')
    c = layers.census(repo / "Jivat")
    assert c["violation_edges"] == [["common/graphics/mesh.cpp", "common/world/world.h"],
                                    ["common/world/world.h", "common/import/loader.h"]]
    assert c["per_layer"]["platform"]["vm_transitive"] == 1
    assert c["per_layer"]["platform"]["vm_direct"] == 0

    # A forwarding header cannot mask a transitive dependency on the SDK's VM.
    write(repo, "common/daedalus/vm.h", '#include "../../../sdk/content/native/common/daedalus/vm.h"\n')
    native = repo / "sdk/content/native/common/daedalus/vm.h"
    native.parent.mkdir(parents=True)
    native.write_text("#pragma once\n")
    moved = layers.census(repo / "Jivat")
    assert moved["layer_of"]["../sdk/content/native/common/daedalus/vm.h"] == "import"
    assert moved["per_layer"]["platform"]["vm_transitive"] == 1


def test_check_warns_only_about_added_edges(repo, monkeypatch, capsys):
    monkeypatch.chdir(repo)
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    git(repo, "mv", "Jivat", "OpenGothic")
    git(repo, "commit", "-qm", "Legacy layout")
    git(repo, "checkout", "-qb", "pr")
    git(repo, "mv", "OpenGothic", "Jivat")
    write(repo, "common/graphics/mesh.cpp", '#include "mesh.h"\n#include "world/world.h"\n#include "import/loader.h"\n')
    git(repo, "commit", "-qam", "cross the boundary")
    base = git(repo, "rev-parse", "HEAD~1").strip()

    assert layers.check(repo, base) == 0
    out = capsys.readouterr().out
    warnings = [line for line in out.splitlines() if line.startswith("::warning")]
    assert len(warnings) == 2
    assert any("common/world/world.h" in w for w in warnings)
    assert any("common/import/loader.h" in w for w in warnings)
    assert "1 → 3 (новых 2, убранных 0)" in out
    assert "до VM скриптов: 0 → 1" in out


def test_check_is_quiet_when_nothing_is_added(repo, monkeypatch, capsys):
    monkeypatch.chdir(repo)
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    base = git(repo, "rev-parse", "HEAD").strip()
    assert layers.check(repo, base) == 0
    assert "::warning" not in capsys.readouterr().out


def test_foreign_definitions_resolve_scopes_and_visible_headers(repo):
    write(repo, "common/graphics/foo.h", """
class Foo { public: void m(); };
namespace X {
class Foo {
 public:
  Foo(); ~Foo(); void m(); int operator()(int); operator bool() const;
  struct Nested { void m(); };
};
}
""")
    write(repo, "common/game/foo.h", """
#include "graphics/foo.h"
namespace Other { class Foo { public: void m(); }; }
inline void X::Foo::Nested::m() {}
""")
    write(repo, "common/game/foo.cpp", """
#include "foo.h"
void X::Foo::m() {}
void Other::Foo::m() {}
namespace X {
Foo::Foo() {}
Foo::~Foo() {}
int Foo::operator()(int v) { return v; }
Foo::operator bool() const { return true; }
namespace Deep { void Foo::m() {} }
}
namespace Other { void Foo::m() {} }
void declaration(X::Foo&);
// void X::Foo::comment() {}
const char* text = "void X::Foo::string() {}";
const char* raw = R"code(void X::Foo::raw() {})code";
void function() { X::Foo::m(); struct Local { void m() {} }; }
struct Local { void m() { X::Foo::m(); } };
""")
    # The same short name without an include path must not bind to platform Foo.
    write(repo, "common/world/unrelated.cpp", "void Foo::m() {}\nvoid X::Foo::m() {}\n")
    c = layers.census(repo / "Jivat")
    definitions = c["foreign_definition_list"]
    assert [d["member"] for d in definitions] == [
        "X::Foo::m", "X::Foo::Foo", "X::Foo::~Foo", "X::Foo::operator()", "X::Foo::operator bool",
        "X::Foo::m", "X::Foo::Nested::m",
    ]
    assert all(d["header"] == "common/graphics/foo.h" for d in definitions)
    assert definitions[0]["file"] == "common/game/foo.cpp"
    assert definitions[0]["line"] == 3
    assert c["foreign_definitions"] == 7
    assert c["foreign_definitions_by_layer"] == dict.fromkeys(layers.LAYERS, 0) | {"platform": 7}
    assert "`X::Foo::Nested::m`" in layers.markdown(c, 15)


def test_check_counts_new_foreign_overloads_without_line_shift_warnings(repo, monkeypatch, capsys):
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    write(repo, "common/graphics/foo.h", "class Foo { public: void m(); void m(int); void n(); };\n")
    original = '#include "graphics/foo.h"\nvoid Foo::m() {}\n'
    write(repo, "common/game/foo.cpp", original)
    git(repo, "add", "-A")
    git(repo, "commit", "-qm", "existing foreign definition")
    base = git(repo, "rev-parse", "HEAD").strip()
    write(repo, "common/game/foo.cpp", "\n\n" + original)
    git(repo, "commit", "-qam", "shift lines")
    assert layers.check(repo, base) == 0
    assert "::warning" not in capsys.readouterr().out

    write(repo, "common/game/foo.cpp", "\n\n" + original + "void Foo::m(int) {}\nvoid Foo::n() {}\n")
    git(repo, "commit", "-qam", "add foreign members")
    assert layers.check(repo, base) == 0
    warnings = [line for line in capsys.readouterr().out.splitlines() if line.startswith("::warning")]
    assert len(warnings) == 2
    assert all("file=Jivat/common/game/foo.cpp" in warning for warning in warnings)
    assert all("common/graphics/foo.h" in warning for warning in warnings)
    assert sum("Foo::m" in warning for warning in warnings) == 1
    assert sum("Foo::n" in warning for warning in warnings) == 1


def test_bridge_cannot_include_gothic(repo):
    write(repo, "ai_bridge/bridge.cpp", '#include "game/gamescript.h"\n')
    c = layers.census(repo / "Jivat")
    assert ["ai_bridge/bridge.cpp", "common/game/gamescript.h"] in c["violation_edges"]


def test_bridge_storygraph_program_h_vs_program_cpp_and_gothic(repo):
    write(repo, "ai_bridge/storygraph/program.h", "#pragma once\n")
    write(repo, "ai_bridge/storygraph/program.cpp", '#include "program.h"\n')
    write(repo, "common/game/definitions/stockstoryprograms.h", "#pragma once\n")
    write(repo, "common/gothic.h", "#pragma once\n")
    write(
        repo,
        "ai_bridge/bridge_ok.cpp",
        '#include "storygraph/program.h"\n#include "game/definitions/stockstoryprograms.h"\n',
    )
    assert layers.layer_of("ai_bridge/storygraph/program.h") == "rpg"
    assert layers.layer_of("ai_bridge/storygraph/program.cpp") == "import"
    assert layers.layer_of("common/daedalus/vm.h") == "import"
    assert layers.layer_of("common/game/definitions/stockstoryprograms.h") == "rpg"
    assert layers.layer_of("common/gothic.h") == "rpg"
    c_ok = layers.census(repo / "Jivat")
    assert all(edge[0] != "ai_bridge/bridge_ok.cpp" for edge in c_ok["violation_edges"])

    write(repo, "common/game/gamescript_legacy.h", "#pragma once\n")
    write(repo, "ai_bridge/bridge_bad.cpp", '#include "game/gamescript_legacy.h"\n')
    c_bad = layers.census(repo / "Jivat")
    assert ["ai_bridge/bridge_bad.cpp", "common/game/gamescript_legacy.h"] in c_bad["violation_edges"]

    # M8d invariant: working tree has zero residual files in the retired `gothic` layer.
    real = layers.census(ROOT / "Jivat")
    assert real["per_layer"]["gothic"]["files"] == 0, f"expected 0 files in gothic layer, got {real['per_layer']['gothic']['files']}"


def test_check_strict_fails_on_violations_and_foreign_definitions(repo, monkeypatch):
    monkeypatch.chdir(repo)
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    # Remove the pre-existing fixture violation so base is clean.
    write(repo, "common/world/world.h", '#pragma once\n#include "graphics/mesh.h"\n')
    write(repo, "ai_bridge/bridge.cpp", '#include "graphics/mesh.h"\n')
    git(repo, "add", "-A")
    git(repo, "commit", "-qm", "clean base")
    base = git(repo, "rev-parse", "HEAD").strip()

    assert layers.check(repo, base, strict=True) == 0
    assert layers.main(["check", "--base", base, "--strict"]) == 0

    git(repo, "checkout", "-qb", "bad-bridge")
    write(repo, "ai_bridge/bridge.cpp", '#include "game/gamescript.h"\n')
    git(repo, "commit", "-qam", "bridge includes gothic")
    assert layers.check(repo, base, strict=False) == 0
    assert layers.check(repo, base, strict=True) == 1
    assert layers.main(["check", "--base", base, "--strict"]) == 1

    git(repo, "checkout", "-qb", "bad-foreign", base)
    write(repo, "common/graphics/foo.h", "class Foo { public: void m(); };\n")
    write(repo, "common/game/foo.cpp", '#include "graphics/foo.h"\nvoid Foo::m() {}\n')
    git(repo, "add", "-A")
    git(repo, "commit", "-qm", "foreign member definition")
    assert layers.check(repo, base, strict=False) == 0
    assert layers.check(repo, base, strict=True) == 1
    assert layers.main(["check", "--base", base, "--strict"]) == 1


def _bfs_foreign_definitions(
    text: dict[str, str],
    edges: dict[str, set[str]],
    layer: dict[str, str],
) -> list[dict]:
    """Reference BFS oracle matching the original foreign_definitions contract."""
    classes: dict[str, set[str]] = defaultdict(set)
    definitions: dict[str, list[tuple[tuple[str, ...], str, str, int]]] = {}
    for file, source in text.items():
        declared, defs = layers.cpp_declarations(source)
        definitions[file] = defs
        for name in declared:
            classes[name].add(file)

    result = []
    for file, members in definitions.items():
        if not members:
            continue
        visible = {file}
        queue = [file]
        while queue:
            for nxt in edges.get(queue.pop(), ()):
                if nxt not in visible:
                    visible.add(nxt)
                    queue.append(nxt)
        for scope, owner, member, line in members:
            parts = tuple(owner.lstrip(":").split("::"))
            prefixes = [()] if owner.startswith("::") else [scope[:k] for k in range(len(scope), -1, -1)]
            for prefix in prefixes:
                full = "::".join(prefix + parts)
                headers = sorted(h for h in classes.get(full, ()) if h in visible)
                if headers:
                    for header in headers:
                        if layer[file] != layer[header] and layer[file] not in layers.ALLOWED[layer[header]]:
                            result.append({"file": file, "line": line, "member": full + "::" + member, "header": header})
                    break
    return sorted(result, key=lambda d: (d["file"], d["line"], d["member"], d["header"]))


def _try_symlink(target: Path, link: Path, *, is_dir: bool = False) -> None:
    link.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.symlink(target, link, target_is_directory=is_dir)
    except (OSError, NotImplementedError) as exc:
        pytest.skip(f"symlinks unavailable: {exc}")


@pytest.mark.parametrize(
    ("name", "text", "edges", "layer", "expected_headers"),
    [
        (
            "disconnected_and_self_loops",
            {
                "a.h": "class DiscA { public: void m(); };\n",
                "b.cpp": "void DiscA::m() {}\n",
                "self.h": "class SelfH { public: void m(); };\n",
                "self_user.cpp": "void SelfH::m() {}\nvoid LocalSelf::m() {}\nclass LocalSelf { public: void m(); };\n",
            },
            {
                "a.h": set(),
                "b.cpp": set(),
                "self.h": {"self.h"},
                "self_user.cpp": {"self_user.cpp", "self.h"},
            },
            {"a.h": "platform", "b.cpp": "rpg", "self.h": "platform", "self_user.cpp": "rpg"},
            ["self.h"],
        ),
        (
            "two_cycle",
            {
                "a.h": "class ClassA { public: void m(); };\n",
                "b.h": "class ClassB { public: void m(); };\nvoid ClassA::m() {}\n",
                "a.cpp": "void ClassA::m() {}\nvoid ClassB::m() {}\n",
                "b.cpp": "void ClassA::m() {}\n",
            },
            {"a.h": {"b.h"}, "b.h": {"a.h"}, "a.cpp": {"a.h"}, "b.cpp": {"b.h"}},
            {"a.h": "rpg", "b.h": "island", "a.cpp": "rpg", "b.cpp": "island"},
            ["a.h", "a.h", "b.h"],
        ),
        (
            "three_cycle",
            {
                "a.h": "class A { public: void m(); };\n",
                "b.h": "class B { public: void m(); };\n",
                "c.h": "class C { public: void m(); };\n",
                "a.cpp": "void B::m() {}\nvoid C::m() {}\n",
                "c.cpp": "void A::m() {}\nvoid B::m() {}\nvoid C::m() {}\n",
            },
            {"a.h": {"b.h"}, "b.h": {"c.h"}, "c.h": {"a.h"}, "a.cpp": {"a.h"}, "c.cpp": {"c.h"}},
            {"a.h": "island", "b.h": "bridge", "c.h": "import", "a.cpp": "island", "c.cpp": "import"},
            ["b.h", "c.h", "a.h", "b.h"],
        ),
        (
            "diamond_cycle_and_multiple_visible_headers",
            {
                "top.cpp": "void Shared::m() {}\n",
                "left.h": "",
                "right.h": "",
                "cyc1.h": "",
                "cyc2.h": "",
                "shared_a.h": "class Shared { public: void m(); };\n",
                "shared_b.h": "class Shared { public: void m(); };\n",
                "shared_c.h": "class Shared { public: void m(); };\n",
                "shared_allowed.h": "class Shared { public: void m(); };\n",
            },
            {
                "top.cpp": {"left.h", "right.h", "shared_allowed.h"},
                "left.h": {"shared_a.h", "cyc1.h"},
                "right.h": {"shared_b.h", "cyc2.h"},
                "cyc1.h": {"cyc2.h"},
                "cyc2.h": {"cyc1.h", "shared_c.h"},
            },
            {
                "top.cpp": "rpg",
                "left.h": "platform",
                "right.h": "modkit",
                "cyc1.h": "platform",
                "cyc2.h": "import",
                "shared_a.h": "platform",
                "shared_b.h": "modkit",
                "shared_c.h": "platform",
                "shared_allowed.h": "rpg",
            },
            ["shared_a.h", "shared_b.h", "shared_c.h"],
        ),
        (
            "intermediate_edge_node_absent_from_text",
            {
                "user.cpp": "void BridgeTarget::f() {}\n",
                "target.h": "class BridgeTarget { public: void f(); };\n",
            },
            {"user.cpp": {"ghost_mid.h"}, "ghost_mid.h": {"target.h"}},
            {"user.cpp": "rpg", "target.h": "platform"},
            ["target.h"],
        ),
    ],
)
def test_foreign_definitions_cycles_match_bfs_oracle(name, text, edges, layer, expected_headers):
    actual = layers.foreign_definitions(text, edges, layer)
    expected = _bfs_foreign_definitions(text, edges, layer)
    assert actual == expected, name
    assert sorted(d["header"] for d in actual) == sorted(expected_headers), name


def test_foreign_definitions_deep_chain_exceeds_recursion_limit():
    depth = sys.getrecursionlimit() + 200
    nodes = [f"n_{i}.h" for i in range(depth)]
    nodes[0] = "n_0.cpp"
    text = {node: "" for node in nodes}
    text[nodes[0]] = "void DeepTarget::ping() {}\n"
    text[nodes[-1]] = "class DeepTarget { public: void ping(); };\n"
    edges = {nodes[i]: {nodes[i + 1]} for i in range(depth - 1)}
    edges[nodes[-1]] = {nodes[depth // 2]}
    layer = {node: "rpg" for node in nodes}
    layer[nodes[-1]] = "platform"

    actual = layers.foreign_definitions(text, edges, layer)
    expected = _bfs_foreign_definitions(text, edges, layer)
    assert actual == expected
    assert actual == [{"file": "n_0.cpp", "line": 1, "member": "DeepTarget::ping", "header": nodes[-1]}]


def test_in_memory_include_resolution_edges_and_resolve_spy(tmp_path, monkeypatch):
    repo = tmp_path / "repo"
    repo.mkdir()
    outside = tmp_path / "outside.h"
    outside.write_text("#pragma once\n")
    (repo / "outside.h").write_text("#pragma once\n")

    write(repo, "common/game/gamescript.h", "#pragma once\n")
    write(repo, "common/game/.h", "#pragma once\n")
    write(repo, "common/game/..h", "#pragma once\n")
    write(repo, "common/game/reenter_a.h", "#pragma once\n")
    write(repo, "common/game/reenter_b.h", "#pragma once\n")
    write(repo, "common/game/abs_single.h", "#pragma once\n")
    write(repo, "common/game/abs_double.h", "#pragma once\n")
    write(repo, "common/daedalus/vm.h", '#include "../../../sdk/content/native/common/daedalus/vm.h"\n')

    sdk_root = repo / "sdk/content/native"
    for rel_path, content in [
        ("common/daedalus/helper.h", "#pragma once\n"),
        ("common/daedalus/sub/detail.h", '#pragma once\n#include "../helper.h"\n'),
        ("common/game/sdkgame.h", "#pragma once\n"),
        ("common/daedalus/vm.h", '#pragma once\n#include "sub/detail.h"\n#include "../game/sdkgame.h"\n'),
        (
            "common/graphics/sdkmesh.cpp",
            '#include "../game/sdkgame.h"\n'
            '#include "../../../../../Jivat/common/game/gamescript.h"\n',
        ),
    ]:
        p = sdk_root / rel_path
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content)

    abs_single = (repo / "Jivat/common/game/abs_single.h").resolve().as_posix()
    abs_double = "/" + (repo / "Jivat/common/game/abs_double.h").resolve().as_posix()
    write(
        repo,
        "common/graphics/mesh.cpp",
        '#include "daedalus/vm.h"\n'
        '#include "..h"\n'
        '#include "game/.h"\n'
        '#include "game/..h"\n'
        '#include "../../outside.h"\n'
        '#include "../../../outside.h"\n'
        '#include "../../../../outside.h"\n'
        '#include "/nonexistent/outside.h"\n'
        '#include "//nonexistent/outside.h"\n'
        '#include "../../../Jivat/common/game/reenter_a.h"\n'
        '#include "../Jivat/common/game/reenter_b.h"\n'
        f'#include "{abs_single}"\n'
        f'#include "{abs_double}"\n',
    )

    orig_resolve = Path.resolve
    resolve_calls: list[Path] = []

    def spy_resolve(self: Path, strict: bool = False) -> Path:
        resolve_calls.append(self)
        return orig_resolve(self, strict=strict)

    monkeypatch.setattr(Path, "resolve", spy_resolve)
    c = layers.census(repo / "Jivat")

    if os.name == "posix":
        assert len(resolve_calls) == 1
        assert orig_resolve(resolve_calls[0]) == orig_resolve(repo / "Jivat")

    dotdot_included = Path("..h").suffix in layers.EXTS
    assert "common/game/.h" not in c["layer_of"]
    assert ("common/game/..h" in c["layer_of"]) is dotdot_included
    if dotdot_included:
        assert c["layer_of"]["common/game/..h"] == "rpg"
    assert c["per_layer"]["platform"]["vm_transitive"] == 1
    expected_edges = [
        ["../sdk/content/native/common/graphics/sdkmesh.cpp", "../sdk/content/native/common/game/sdkgame.h"],
        ["../sdk/content/native/common/graphics/sdkmesh.cpp", "common/game/gamescript.h"],
        ["common/graphics/mesh.cpp", "common/daedalus/vm.h"],
        ["common/graphics/mesh.cpp", "common/game/abs_double.h"],
        ["common/graphics/mesh.cpp", "common/game/abs_single.h"],
        ["common/graphics/mesh.cpp", "common/game/reenter_a.h"],
        ["common/graphics/mesh.cpp", "common/game/reenter_b.h"],
    ]
    if dotdot_included:
        expected_edges.append(["common/graphics/mesh.cpp", "common/game/..h"])
    assert c["violation_edges"] == sorted(expected_edges)


@pytest.mark.parametrize("mode", ["file", "dir", "sdk_native", "sdk_root", "top_level"])
def test_symlink_fallback_resolves_targets(tmp_path, monkeypatch, mode):
    repo = tmp_path / "repo"
    write(repo, "common/game/gamescript.h", "#pragma once\n")

    expected_edges: list[list[str]] = []
    if mode == "file":
        _try_symlink(repo / "Jivat/common/game/gamescript.h", repo / "Jivat/common/graphics/link_game.h")
        write(repo, "common/graphics/mesh.cpp", '#include "link_game.h"\n')
        expected_edges = [["common/graphics/mesh.cpp", "common/game/gamescript.h"]]
    elif mode == "dir":
        _try_symlink(repo / "Jivat/common/game", repo / "Jivat/common/graphics/linked_dir", is_dir=True)
        write(repo, "common/graphics/mesh.cpp", '#include "linked_dir/gamescript.h"\n')
        expected_edges = [["common/graphics/mesh.cpp", "common/game/gamescript.h"]]
    elif mode == "sdk_native":
        _try_symlink(repo / "Jivat", repo / "sdk/content/native", is_dir=True)
        write(repo, "common/graphics/mesh.cpp", '#include "../../../sdk/content/native/common/game/gamescript.h"\n')
        expected_edges = [
            ["../sdk/content/native/common/graphics/mesh.cpp", "common/game/gamescript.h"],
            ["common/graphics/mesh.cpp", "common/game/gamescript.h"],
        ]
    elif mode == "sdk_root":
        real_sdk = tmp_path / "real_sdk"
        native_vm = real_sdk / "content/native/common/daedalus/vm.h"
        native_vm.parent.mkdir(parents=True)
        native_vm.write_text("#pragma once\n")
        _try_symlink(real_sdk, repo / "sdk", is_dir=True)
        write(repo, "common/graphics/mesh.cpp", '#include "../../../sdk/content/native/common/daedalus/vm.h"\n')
        expected_edges = []
    elif mode == "top_level":
        _try_symlink(repo / "Jivat/common", repo / "Jivat/alias", is_dir=True)
        write(repo, "common/graphics/mesh.cpp", '#include "alias/game/gamescript.h"\n')
        expected_edges = [["common/graphics/mesh.cpp", "common/game/gamescript.h"]]

    orig_resolve = Path.resolve
    resolve_calls: list[Path] = []

    def spy_resolve(self: Path, strict: bool = False) -> Path:
        resolve_calls.append(self)
        return orig_resolve(self, strict=strict)

    monkeypatch.setattr(Path, "resolve", spy_resolve)
    c = layers.census(repo / "Jivat")
    assert len(resolve_calls) > 1
    assert c["violation_edges"] == expected_edges


def test_decl_cache_equivalence_and_immutability(repo):
    write(repo, "common/graphics/foo.h", "class Foo { public: void m(); };\n")
    write(repo, "common/game/foo.cpp", '#include "graphics/foo.h"\nvoid Foo::m() {}\n')
    expected = layers.census(repo / "Jivat")

    cache: dict = {}
    cold = layers.census(repo / "Jivat", decl_cache=cache)
    assert cold == expected
    assert cache
    for val in cache.values():
        assert isinstance(val, tuple) and len(val) == 2
        assert isinstance(val[0], tuple) and isinstance(val[1], tuple)

    cold["foreign_definition_list"][0]["line"] = 999
    cold["foreign_definition_list"].clear()

    warm = layers.census(repo / "Jivat", decl_cache=cache)
    assert warm == expected


def test_check_reuses_decl_cache_across_revisions(tmp_path, monkeypatch, capsys):
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    git(tmp_path, "init", "-q")
    git(tmp_path, "config", "user.email", "agent@example.invalid")
    git(tmp_path, "config", "user.name", "agent")

    unchanged = {
        "common/daedalus/vm.h": "#pragma once\n// unique vm.h\n",
        "common/import/loader.h": '#pragma once\n// unique loader.h\n#include "daedalus/vm.h"\n',
        "common/game/gamescript.h": "#pragma once\n// unique gamescript.h\n",
        "common/graphics/mesh.h": "#pragma once\n// unique mesh.h\n",
        "common/world/world.h": '#pragma once\n// unique world.h\n#include "graphics/mesh.h"\n',
    }
    for path, content in unchanged.items():
        write(tmp_path, path, content)
    mesh_v1 = '// unique mesh.cpp v1\n#include "mesh.h"\n'
    write(tmp_path, "common/graphics/mesh.cpp", mesh_v1)
    git(tmp_path, "add", "-A")
    git(tmp_path, "commit", "-qm", "base")
    base = git(tmp_path, "rev-parse", "HEAD").strip()

    mesh_v2 = '// unique mesh.cpp v2\n#include "mesh.h"\n'
    extra_h = "#pragma once\n// unique extra.h\n"
    write(tmp_path, "common/graphics/mesh.cpp", mesh_v2)
    write(tmp_path, "common/graphics/extra.h", extra_h)
    git(tmp_path, "add", "-A")
    git(tmp_path, "commit", "-qm", "modify one add one")

    seen: list[str] = []
    orig_cpp_decl = layers.cpp_declarations

    def spy_cpp_decl(text: str):
        seen.append(text)
        return orig_cpp_decl(text)

    monkeypatch.setattr(layers, "cpp_declarations", spy_cpp_decl)
    assert layers.check(tmp_path, base) == 0
    capsys.readouterr()

    counts = Counter(seen)
    for content in unchanged.values():
        assert counts[content] == 1
    assert counts[mesh_v1] == 1
    assert counts[mesh_v2] == 1
    assert counts[extra_h] == 1
    assert len(seen) == len(unchanged) + 3


@pytest.mark.parametrize(
    ("rel_path", "content", "detail"),
    [
        ("common/game/leak.cpp", "void leak() { VirtualObject v; }\n", "uses VirtualObject"),
        ("common/graphics/leak_inc.cpp", '#include "import/worldsource.h"\n', "includes import/worldsource.h"),
    ],
)
def test_check_preserves_working_tree_source_object_leaks(tmp_path, monkeypatch, capsys, rel_path, content, detail):
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    git(tmp_path, "init", "-q")
    git(tmp_path, "config", "user.email", "agent@example.invalid")
    git(tmp_path, "config", "user.name", "agent")
    write(tmp_path, "common/graphics/mesh.h", "#pragma once\n")
    write(tmp_path, "common/graphics/mesh.cpp", '#include "mesh.h"\n')
    git(tmp_path, "add", "-A")
    git(tmp_path, "commit", "-qm", "clean base")
    base = git(tmp_path, "rev-parse", "HEAD").strip()
    assert layers.check(tmp_path, base) == 0
    capsys.readouterr()

    # Uncommitted working-tree leak must never be masked by clean git revisions.
    write(tmp_path, rel_path, content)
    assert layers.check(tmp_path, base) == 1
    out = capsys.readouterr().out
    assert "::error::Original world objects are import-only." in out
    assert f"{rel_path} {detail}" in out

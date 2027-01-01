"""Exercise the standalone content validator outside the source tree."""
import json
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


CONTENT = Path(__file__).resolve().parents[2] / "sdk" / "content"


@pytest.fixture
def package(tmp_path):
    shutil.copy(CONTENT / "validate.py", tmp_path)
    return shutil.copytree(CONTENT / "example", tmp_path / "package")


def validate(package):
    return subprocess.run(
        [sys.executable, "-I", "validate.py", package.name],
        cwd=package.parent, capture_output=True, text=True,
    )


def test_author_package(package):
    result = validate(package)
    assert result.returncode == 0, result.stderr


def test_corrupt_resource(package):
    manifest = json.loads((package / "manifest.json").read_text(encoding="utf-8"))
    resource = manifest["resources"][0]
    (package / resource["path"]).write_bytes(b"changed")
    result = validate(package)
    assert result.returncode != 0
    assert resource["id"] in result.stderr


@pytest.mark.parametrize("change", ["duplicate", "dangling", "cycle", "required", "optional"])
def test_manifest_compatibility(package, change):
    path = package / "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if change == "duplicate":
        record = manifest["templates"][0]
        manifest["templates"].append(record)
    elif change == "dangling":
        record = manifest["instances"][0]
        record["template"] = "sample:missing"
    elif change == "cycle":
        record = manifest["instances"][0]
        record["parent"] = record["id"]
    else:
        record = {"id": "sample:extra", "version": 1, "required": change == "required", "resources": []}
        manifest["extensions"].append(record)
        manifest["instances"][0]["futureField"] = 42
    path.write_text(json.dumps(manifest), encoding="utf-8")
    result = validate(package)
    if change == "optional":
        assert result.returncode == 0, result.stderr
    else:
        assert result.returncode != 0
        assert record["id"] in result.stderr


def test_gothic2_package(tmp_path):
    import hashlib
    import runpy

    module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic2/package.py"))
    root = tmp_path / "output"
    base = root / "base"
    files = []

    def store(name, data):
        path = base / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data), encoding="utf-8")
        files.append(dict(path=name, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))

    store("programs/programs.json", dict(programs={}, sources=[]))
    store("outputunits/outputunits.json", dict(records={}, sources=[]))
    store("content/audio/audio.json", dict(sounds={}))
    store("content/textures/test file.json", {})
    store("data/quests.json", dict(quests=[]))
    store("storygraph/story.json", dict(nodes=[]))
    rotation = [[0, 0, 1], [0, 1, 0], [-1, 0, 0]]
    store("content/worlds/DEMO/scene.json", dict(source=dict(world="DEMO.ZEN"), placements=[
        dict(key="DEMO.ZEN/test/17", parent=0xffffffff, position=[2, 0, 7], rotation=rotation),
        dict(key="DEMO.ZEN/test/41", parent=0, position=[2, 0, 5], rotation=rotation),
    ]))
    (base / "base.json").write_text("{}")
    (base / "base-files.json").write_text(json.dumps(dict(files=files)))
    (root / "videos").mkdir()
    (root / "videos/videos.json").write_text('{"videos":[]}')
    report = module["write_package"](root, "gothic2-notr-pl", 0)
    runpy.run_path(str(CONTENT / "validate.py"))["validate"](root)
    manifest = json.loads((root / "manifest.json").read_bytes())
    assert report["resources"] == len(manifest["resources"])
    parent, child = manifest["instances"]
    assert child["parent"] == parent["id"] == "gothic2:demo.zen/test/17"
    assert parent["transform"][12:15] == [-2, 0, 7]
    assert child["transform"][12:15] == [-2, 0, 0]


def check_providers(binary, root):
    """Run directly with a built content-convert. Only the importers are synthetic."""
    from concurrent.futures import ThreadPoolExecutor
    import os

    tools = root / "Утилиты SDK"
    tools.mkdir()
    converter = shutil.copy(binary, tools / "content-convert")
    shutil.copy(binary.with_name("content-validate.py"), tools)
    cache = root / "Кэш"
    env = {k: v for k, v in os.environ.items() if not k.startswith("JIVAT_")}
    env["JIVAT_BASE_CACHE"] = str(cache)

    def resolve(source, *options, command="resolve", error=None):
        result = subprocess.run(
            [converter, command, source, *options], cwd=root, env=env,
            capture_output=True, encoding="utf-8", timeout=30,
        )
        if error is not None:
            assert result.returncode == 1 and not result.stdout, result
            assert error in result.stderr, result.stderr
            return
        assert result.returncode == 0, result.stderr
        path = Path(result.stdout.rstrip("\n"))
        assert path.is_absolute() and result.stdout == f"{path}\n", result.stdout
        return path

    first = root / "Старый лагерь & башня"
    (first / "System").mkdir(parents=True)
    (first / "System/Gothic.exe").touch()
    third = root / "Trelis"
    third.mkdir()
    (third / "Gothic3.exe").touch()
    author = shutil.copytree(CONTENT / "example", root / "Author")
    (author / "card.txt").rename(author / "report.json")
    manifest = author / "manifest.json"
    manifest.write_text(manifest.read_text().replace("card.txt", "report.json"))
    assert resolve(author) == author
    resolve(first, error="gothic1-import")

    for game in ("gothic1", "gothic3"):
        importer = tools / (game + "-import")
        importer.write_text("""#!/usr/bin/env python3
import hashlib, json, os, signal, sys
from pathlib import Path

program, kind, source, stage = sys.argv
assert kind == "package" and Path(source).is_dir()
out = Path(stage)
assert out.is_dir() and not any(out.iterdir())
mode = os.environ.get("TEST_RESULT", "complete")
game = Path(program).name.split("-")[0]
report = json.dumps(dict(schema=1, game=game, kind=kind, status="complete")).encode()
(out / "report.json").write_bytes(report)
print("preparing", file=sys.stderr)
if mode == "interrupt":
    os.kill(os.getpid(), signal.SIGTERM)
if mode == "fail":
    sys.exit(9)
digest = hashlib.sha256(report).hexdigest() if mode != "corrupt" else "0" * 64
resource = dict(id="sample:report", path="report.json", codec="application/json", sha256=digest)
manifest = dict(schema=1, coordinates="right-handed-y-up-cm", locales=[], resources=[resource],
                templates=[], instances=[], extensions=[])
(out / "manifest.json").write_text(json.dumps(manifest))
print(json.dumps(dict(schema=1, game=game, kind=kind, status="diagnostic")) if mode == "diagnostic"
      else report.decode())
""", encoding="utf-8")
        importer.chmod(0o755)

    with ThreadPoolExecutor(max_workers=2) as workers:
        package, other = workers.map(resolve, [first, first])
    assert package == other == resolve(first, command="resolve-base")
    assert package.parent == cache / "packages/gothic1"
    assert resolve(third).parent == cache / "packages/gothic3"
    (first / "Gothic3.exe").touch()
    resolve(first, error="ambiguous")
    assert resolve(first, "--game", "gothic1") == package
    resolve(first, "--game", "gothic1", command="resolve-videos", error="Gothic II")

    for mode, error in (("interrupt", "interrupted"), ("fail", "code 9"),
                        ("diagnostic", "diagnostic"), ("corrupt", "manifest.json")):
        env["TEST_RESULT"] = mode
        resolve(first, "--game", "gothic1", error=error)
        assert list(package.parent.iterdir()) == [package]
        assert resolve(package) == package  # validates without running a provider
    resolve(package, "--game", "gothic3", error="incompatible")


if __name__ == "__main__":
    from tempfile import TemporaryDirectory

    with TemporaryDirectory() as directory:
        check_providers(Path(sys.argv[1]).resolve(), Path(directory).resolve())

def test_gothic1_offline_audit(tmp_path, monkeypatch):
    import runpy

    monkeypatch.setattr(sys, "path", sys.path.copy())
    audit_module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic1/full.py"))
    select = audit_module["select"]

    def row(kind, key, *links, path="", **data):
        return dict(kind=kind, source="fixture", key=key, links=links, path=path, data=data)

    entries = [
        row("world", "world:CAMP.ZEN"),
        row("waypoint", "waypoint:CAMP.ZEN/GATE"),
        row("rule", "script:STARTUP_CAMP", "script:HELPER", "waypoint:CAMP.ZEN/GATE",
            events=[dict(call="HELPER"), dict(call="WLD_INSERTNPC", routinePoint="waypoint:CAMP.ZEN/GATE")]),
        row("rule", "script:HELPER", "script:STARTUP_CAMP", events=[dict(call="STARTUP_CAMP")]),
        row("rule", "script:STARTUP_TEST"), row("routine", "script:RTN_WALK"),
        row("item", "coat", "parent", "weight", prototype="parent"),
        row("script", "parent", "shape", events=[dict(visualField="VISUAL", resource="shape")]),
        row("item", "hat", "parent", "cap", prototype="parent",
            events=[dict(visualField="VISUAL", resource="cap")]),
        row("mesh", "cap"), row("mesh", "shape", "fabric"),
        row("zen", "zen:LENSFLARE.ZEN", presets=[{"name": "spark"}]),
        row("placement", "lamp", "zen:LENSFLARE.ZEN", lensFlare="Spark", lensFlareIndex=0),
        row("ou", "ou:test"), row("outputLocation", "site", "ou:test", script="test.d", line=3, offset=24),
        row("material", "fabric", "wool", fallbackTexture="wool"), row("texture", "wool", path="absent"),
        row("constant", "weight"), row("animation", "walk", "rig", "step"), row("model", "rig"),
        row("animationEvent", "step", "walk"),
        row("quest", "delivery", "offer"), row("dialogue", "offer", "giver", "effect"),
        row("npc", "giver", "unrelated"), row("rule", "effect", "line", "coat", "prior"),
        row("quest", "prior", "unrelated"),
        row("ou", "line", "voice"), row("speech", "voice"), row("quest", "unrelated"),
        row("animation", "orphan", "unknown"), row("model", "bad", binary="missing.bin"),
        dict(kind="category", source="video", reason="no input"),
    ]
    catalog = tmp_path / "catalog.jsonl"
    catalog.write_text("".join(json.dumps(r) + "\n" for r in entries))
    rows, report = audit_module["audit"](tmp_path, {})
    assert report["counts"]["video"] == dict(found=0, written=0, reread=0)
    assert report["counts"]["model"] == dict(found=2, written=2, reread=1)
    assert {e["source"] for e in report["losses"]} == {"wool", "orphan", "bad", "video"}

    missing = [dict(kind="script_binding", source="script:" + source, reason="unresolved waypoint: POST")
               for source in ("HELPER", "STARTUP_TEST", "RTN_WALK", "ABSENT")]
    missing.extend([dict(kind="script_binding", source="script:HELPER", reason="missing resource: BELL.WAV")] * 2)
    assert audit_module["binding_summary"](rows, missing) == {
        ".WAV": dict(requests=2, distinct=1),
        "unknownSource": dict(requests=1, distinct=1),
        "routine": dict(requests=1, distinct=1, byAssignment={"noDirectOwner": dict(requests=1, distinct=1)}),
        "worldStartup": dict(requests=1, distinct=1),
        "outsideStartupGraph": dict(requests=1, distinct=1),
    }

    rows["script:RTN_WALK"]["data"]["index"] = 42
    rows["script:WORKER"] = row("npc", "script:WORKER", "script:RTN_WALK", events=[
        dict(target="C_NPC.DAILY_ROUTINE", when="1", value="42")])
    helper = rows["script:HELPER"]
    helper["links"] = [*helper["links"], "script:WORKER"]
    helper["data"]["events"].append(dict(call="WLD_INSERTNPC", args=["worker", '"POST"']))

    def assignments():
        return audit_module["binding_summary"](rows, missing)["routine"]["byAssignment"]

    assert assignments() == {"startupNpc": dict(requests=1, distinct=1)}
    helper["data"]["events"].pop()
    assert assignments() == {"otherNpc": dict(requests=1, distinct=1)}
    rows["script:WORKER"]["source"] = "other program"
    assert assignments() == {"noDirectOwner": dict(requests=1, distinct=1)}

    opening = dict(lines=[])
    story = dict(librarySha256="library", quest=dict(state="STATE", opening=opening, choices=[],
                                                      success=dict(lines=[]), failure=dict(lines=[])))
    events, blocks = [], {}
    records = {"script:STATE": row("quest", "script:STATE", "repay")}
    guards = ["1", "NPC_HASITEMS(other, ITMINUGGET) >= 100", "NPC_HASITEMS(other, ITMINUGGET) < 100"]
    for index in [*range(16), 1833, 1831, 1832]:
        name = f"TEST_{index}"
        line = dict(name=name, text="test", audio=name + ".WAV", block=index)
        voice = "sound:" + line["audio"]
        records[voice] = row("speech", voice)
        records["ou:" + name] = row("ou", "ou:" + name, voice, library="library", **line)
        if index < 16:
            opening["lines"].append(line)
        else:
            blocks[index] = dict(name=name, block=dict(message=dict(text="test", name=line["audio"])))
            pair = ["self", "other"] if events else ["other", "self"]
            events.append(dict(call="AI_OUTPUT", when=guards[len(events)], args=[*pair, f'"{name}"']))
    events.insert(2, dict(target="STATE", when=guards[1], value="LOG_OBSOLETE"))
    records["repay"] = row("rule", "repay", *("ou:TEST_" + str(i) for i in blocks), index=11579, events=events)
    verify = audit_module["check_quest_outputs"]
    verify(records, story, blocks)
    events[-1]["when"] = guards[1]
    with pytest.raises(ValueError, match="repayment outputs"):
        verify(records, story, blocks)
    events[-1]["when"] = guards[2]
    records["ou:TEST_1831"]["links"] = ["sound:TEST_1832.WAV"]
    with pytest.raises(ValueError, match="quest output differs"):
        verify(records, story, blocks)

    trace = dict.fromkeys(("failure", "broken", "progress", "firstRead", "repeatRead"), [])
    trace.update(unlock=[dict(symbol="BELL", file="BELL.WAV")],
                 placements=[dict(placement="yard", sound="WIND")])
    audio = [dict(kind="script_binding", source="script:SFX.DAT/" + name,
                  reason="missing resource: " + name + ".WAV") for name in ("BELL", "WIND", "RAIN", "WIND_A1", "WIND_A2", "WIND_A4")]
    voice = "script:SVM_7"
    rows[voice] = row("script", voice, **{"class": "C_SVM"}, events=[
        dict(target="C_SVM.HELLO", when="1", value='"Greeting"')])
    rows["ou:GREETING"] = row("ou", "ou:GREETING", "sound:WELCOME.WAV")
    rows["sound:WELCOME.WAV"] = row("speech", "sound:WELCOME.WAV")
    rows["script:GUARD"] = row("npc", "script:GUARD", events=[
        dict(target="C_NPC.VOICE", value="7"),
        dict(call="B_SAY", args=["self", "other", '"$Bye"'], pc=12)])
    audio.append(dict(kind="script_binding", source="script:SFX.DAT/SVM_7_BYE",
                      reason="missing resource: SVM_7_BYE.WAV"))
    result = audit_module["resource_usage"](tmp_path, rows, audio, trace)
    table = result["voiceTables"][voice]
    assert table["linkedToSound"] == 1 and table["npcs"] == ["script:GUARD"]
    assert table["candidates"]["SVM_7_BYE.WAV"] == dict(
        field=False, output=False, literalSites=[dict(script="script:GUARD", pc=12, token="$Bye")])
    usage = result["files"]
    assert not usage["SVM_7_BYE.WAV"]["calls"] and not usage["SVM_7_BYE.WAV"]["references"]
    assert usage["BELL.WAV"]["calls"] == [dict(case="unlock", source="script:SFX.DAT/BELL")]
    assert not usage["WIND.WAV"]["calls"] and usage["WIND.WAV"]["references"] == trace["placements"]
    assert usage["WIND_A1.WAV"]["references"] == [dict(trace["placements"][0], variantOf="script:SFX.DAT/WIND")]
    assert usage["WIND_A2.WAV"]["references"] == usage["WIND_A1.WAV"]["references"]
    assert not usage["WIND_A4.WAV"]["references"]
    assert not usage["RAIN.WAV"]["calls"] and not usage["RAIN.WAV"]["references"]
    with pytest.raises(ValueError, match="unaccounted sound"):
        audit_module["resource_usage"](tmp_path, rows, audio[1:], trace)

    failures = audit_module["client_failures"]
    rows["script:CAMP"] = row("rule", "script:CAMP", events=[
        dict(pc=pc, call="WLD_INSERTNPC", args=[npc, '"POST"']) for pc, npc in
        ((7, "GUARD"), (9, "GUARD"), (11, "TRADER"))])
    rows["script:SPARK"] = row("effect", "script:SPARK", events=[
        dict(pc=23, target="C_PARTICLEFX.SHPMESH_S", value='"Orb.3ds"')])
    losses = [dict(kind="script_binding", source="script:CAMP", reason="unresolved waypoint: POST")] * 2
    losses.append(dict(kind="script_binding", source="script:SPARK", reason="missing resource: ORB.MRM"))
    warning = "-3- 00:01 Warn:  0 U: SPAWN: Spawnpoint POST not found. Npc GUARD cannot be spawned. .... <oSpawn.cpp,#1>"
    mesh = "-3- 00:02 Warn:  0 D: z3d(zCMesh::Load): Could not load Mesh: orb.3DS .... <zMesh.cpp,#2>"
    client = failures(rows, losses, [warning, "info POST", warning, mesh, mesh.replace("orb", "other")])
    assert client["spawns"] == [dict(point="POST", npc="GUARD", lines=[1, 3],
                                     sites=[dict(script="script:CAMP", pc=i) for i in (7, 9)])]
    assert client["meshes"][0]["sites"] == [dict(script="script:SPARK", pc=23, resource="ORB.MRM")]
    assert not client["meshes"][1]["sites"]
    progressive = "-3- 00:01 Warn: 0 D: zProgMeshProto(::Load): Could not load Mesh: Cam.3DS .... <zProgMeshProto.cpp,#2>"
    wave = "-3- 00:02 Warn: 0 C: zSndMSS.h(zCWaveData::zCWaveData): Wave not found: Wind.wav .... <zSndMSS.cpp,#3>"
    model = "-2- 00:03 Fault: 0 D: zModel(zCModelProto::LoadModelScript): MDS not found: Run.mds .... <zModelProto.cpp,#4>"
    texture = "-3- 00:04 Warn: 0 D: Texture not found 'Fog.tga', using default-texture .... <zTexture.cpp,#6>"
    segment = ("-3- 00:05 Warn: 0 C: zCMusicSys_DirectMusic :: LoadThemeByScript(): "
               "could not load segment: Day.sgt, using default segment .... <zMusic_DM.cpp,#5>")
    rows["script:TOOL"] = row("item", "script:TOOL", events=[dict(pc=9, target="C_ITEM.VISUAL", value='"CAM.3DS"')])
    rows["script:SFX.DAT/WIND"] = row("script", "script:SFX.DAT/WIND")
    bindings = [audio[1], dict(kind="script_binding", source="script:TOOL", reason="missing resource: CAM.MRM"),
                dict(kind="script_binding", source="script:CAMP", reason="missing resource: RUN.MDS"),
                dict(kind="script_binding", source="script:SPARK", reason="missing resource: FOG.TGA"),
                dict(kind="script_binding", source="script:CAMP", reason="missing resource: DAY.SGT")]
    rows["texture:DEFAULT-C.TEX"] = row("texture", "texture:DEFAULT-C.TEX", path="default.dds")
    rows["music:DEFAULT.SGT"] = row("music", "music:DEFAULT.SGT", path="missing.wav")
    bindings.append(dict(kind="music", source="music:DEFAULT.SGT", reason="missing payload missing.wav"))
    rows["script:SPARK"]["data"]["events"].append(dict(pc=24, target="C_PARTICLEFX.VISNAME_S", value='"Fog.TGA"'))
    rows["script:TRAIL"] = row("effect", "script:TRAIL", "texture:DEFAULT-C.TEX", events=[
        dict(pc=25, target="C_PARTICLEFX.TRLTEXTURE_S", value='"fx/fog.tga"')])
    rows["script:CAMP"]["data"]["events"].append(dict(pc=26, target="C_MUSICTHEME.FILE", value='"day.sgt"'))
    observed = failures(rows, bindings, [wave, progressive, wave.upper(), wave.replace("Wind", "Other"), model, texture, segment])
    assert observed["waves"] == [dict(file="WIND.WAV", lines=[1, 3], sources=["script:SFX.DAT/WIND"]),
                                 dict(file="OTHER.WAV", lines=[4], sources=[])]
    assert observed["meshes"][0]["sites"] == [dict(script="script:TOOL", pc=9, resource="CAM.MRM")]
    assert observed["models"] == [dict(file="RUN.MDS", lines=[5], sources=["script:CAMP"])]
    assert observed["textures"] == [dict(file="FOG.TGA", lines=[6], sources=["script:SPARK"],
        defaultCandidate="texture:DEFAULT-C.TEX", sites=[
            dict(script="script:SPARK", pc=24, field="C_PARTICLEFX.VISNAME_S", reported=True, scriptLinksDefault=False),
            dict(script="script:TRAIL", pc=25, field="C_PARTICLEFX.TRLTEXTURE_S", reported=False, scriptLinksDefault=True)])]
    rows["script:TRAIL"]["data"]["events"].append(dict(pc=27, target="C_PARTICLEFX.MRKTEXTURE_S", value='"Fog.TGA"',
                                                      fallbackTextureCandidate="texture:DEFAULT-C.TEX"))
    bindings.append(dict(kind="script_binding", source="script:TRAIL", reason="missing resource: FOG.TGA"))
    sites = failures(rows, bindings, [texture])["textures"][0]["sites"]
    assert [(site["field"], site["reported"]) for site in sites if site["script"] == "script:TRAIL"] == [
        ("C_PARTICLEFX.TRLTEXTURE_S", True), ("C_PARTICLEFX.MRKTEXTURE_S", True)]
    assert "fallbackTextureCandidate" not in sites[-2]
    assert sites[-1]["fallbackTextureCandidate"] == "texture:DEFAULT-C.TEX"
    assert observed["music"] == [dict(file="DAY.SGT", lines=[7], sources=["script:CAMP"],
        defaultCandidate=None, sites=[
            dict(script="script:CAMP", pc=26, field="C_MUSICTHEME.FILE", reported=True, scriptLinksDefault=False)])]
    fatal = "-1- 00:04 Fatal:-1 D: Default Texture 'Base.tga' not found! .... <zTexture.cpp,#9>"
    failed = failures(rows, bindings, [fatal.replace("zTexture", "Other"), fatal])
    assert failed["defaultTextureFailures"] == [dict(file="BASE.TGA", line=2)]
    assert not failed["textures"] and not observed["defaultTextureFailures"]
    with pytest.raises(ValueError, match="no supported"):
        failures(rows, losses, ["POST GUARD orb.3DS"])

    def keys(key):
        return {r["key"] for r in select(rows, key)}

    assert keys("coat") == {"coat", "parent", "shape", "fabric", "wool"}
    assert keys("hat") == {"hat", "parent", "cap"}
    assert keys("walk") == {"walk", "rig", "step"}
    assert keys("delivery") == {"delivery", "offer", "giver", "effect", "line", "voice", "coat", "prior"}
    with pytest.raises(KeyError):
        keys("orphan")
    with catalog.open("a") as stream:
        for record in (rows["texture:DEFAULT-C.TEX"], rows["script:TRAIL"], bindings[-1]):
            stream.write(json.dumps(record) + "\n")
    audit_module["audit"](tmp_path, {"default.dds": "verified"})
    with pytest.raises(ValueError, match="particle texture candidate"):
        audit_module["audit"](tmp_path, {})
    default = "music:DEFAULT.SGT"
    theme = row("script", "script:THEME", default, events=[
        dict(pc=27, target="C_MUSICTHEME.FILE", value='"Day.sgt"', fallbackSegmentCandidate=default)])
    with catalog.open("a") as stream:
        for record in (row("music", default, path="default.wav"), theme,
                       dict(kind="script_binding", source="script:THEME", reason="missing resource: DAY.SGT")):
            stream.write(json.dumps(record) + "\n")
    verified, report = audit_module["audit"](tmp_path, {"default.dds": "verified", "default.wav": "verified"})
    assert failures(verified, report["losses"], [segment])["music"][0]["sites"] == [
        dict(script="script:THEME", pc=27, field="C_MUSICTHEME.FILE", reported=True,
             scriptLinksDefault=True, fallbackSegmentCandidate=default)]
    with pytest.raises(ValueError, match="music segment candidate"):
        audit_module["audit"](tmp_path, {"default.dds": "verified"})
    with catalog.open("a") as stream:
        stream.write(json.dumps(entries[0]))
    with pytest.raises(ValueError, match="duplicate"):
        audit_module["audit"](tmp_path, {})
    for bad, message in (
        (row("rule", "script:STARTUP_OTHER", "waypoint:CAMP.ZEN/GATE",
             events=[dict(call="WLD_INSERTNPC", routinePoint="waypoint:CAMP.ZEN/GATE")]), "routine destination"),
        (row("placement", "lamp", "zen:LENSFLARE.ZEN", lensFlare="other", lensFlareIndex=0), "flare"),
        (row("material", "cloth", "cap", fallbackTexture="cap"), "texture fallback"),
        (row("outputLocation", "loc", "cap", script="test.d", line=3, offset=24), "output location"),
    ):
        sample = [entry for entry in entries if entry.get("key") != bad["key"]]
        catalog.write_text("".join(json.dumps(r) + "\n" for r in [*sample, bad]))
        with pytest.raises(ValueError, match=message):
            audit_module["audit"](tmp_path, {})

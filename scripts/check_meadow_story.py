"""Exercise an isolated Mod Kit RPG quest across two real client processes."""
import argparse
import json
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
HERB = "empty_game:meadow_herb"


def prepare(builder, package):
    subprocess.run([builder, "--write-world", package], check=True)
    manifest = package / "mod.json"
    mod = json.loads(manifest.read_text(encoding="utf-8"))
    data = {
        "worlds": [{
            "id": "empty_game:meadow", "world_file": "meadow.zen", "content_dir": "content/worlds/meadow",
            "start_waypoint": "START", "start_point": [0, 100, 0],
            "waypoints": [{"name": "START", "pos": [0, 100, 0], "dir": [0, 0, 1]},
                          {"name": "GATE", "pos": [0, 100, 150], "dir": [0, 0, -1]}],
            "spawns": [{"npc_id": "empty_game:guide", "waypoint": "GATE", "pos": [0, 100, 150],
                        "yaw": 180, "count": 1}],
        }],
        "npcs": [{"id": "empty_game:guide", "name": "Guide", "ai_persona": "GUIDE",
                  "guild": 2, "attrs": {"hp": 100, "hp_max": 100}}],
        "quests": [{"id": "empty_game:lesson", "title": "Field lesson", "section": "mission"}],
        "dialogs": [
            {"id": "empty_game:borrow", "npc": "GUIDE", "title": "May I see the herb?",
             "requires_quest": "empty_game:lesson", "requires_quest_status": "none",
             "lines": [{"speaker": "npc", "text": "Here. Notice the shape of the leaves."}]},
            {"id": "empty_game:return", "npc": "GUIDE", "title": "Here is your herb.",
             "requires_quest": "empty_game:lesson", "requires_quest_status": "running",
             "lines": [{"speaker": "npc", "text": "Good. Now you can find it yourself."}]},
        ],
    }
    for domain, entries in data.items():
        name = f"data/{domain}.json"
        mod["data"].append(name)
        (package / name).write_text(json.dumps({domain: entries}), encoding="utf-8")
    manifest.write_text(json.dumps(mod, indent=2), encoding="utf-8")
    with (package / "scripts/main.luau").open("a", encoding="utf-8") as script:
        script.write("""
events.on("modkit:dialog_chosen", function(event)
  if event.dialog_id == "empty_game:borrow" then
    world.transaction(function(tx)
      tx:quest_start("empty_game:lesson")
      tx:give_item(query.hero_id(), "empty_game:meadow_herb", 1)
    end)
  elseif event.dialog_id == "empty_game:return" then
    world.transaction(function(tx)
      tx:consume_item(query.hero_id(), "empty_game:meadow_herb", 1)
      tx:quest_status("empty_game:lesson", "success")
    end)
  end
end)
""")


def play(binary, root, *, resume):
    out = root / ("resume" if resume else "start")
    out.mkdir()
    scenario = out / "story.bench"
    before, after = (1, 0) if resume else (0, 1)
    commands = ["wait 1000", f"modui assert-item {HERB} {before}", "watch nearest",
                "choose 1", "wait 2000", f"modui assert-item {HERB} {after}"]
    if not resume:
        commands += ["modui save 7", "wait 2000"]
    scenario.write_text("\n".join(commands) + "\n", encoding="utf-8")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("GOTHIC_", "JIVAT_", "OPENGOTHIC_", "XDG_"))}
    env.update(HOME=str(root), XDG_DATA_HOME=str(root / "data"), XDG_CONFIG_HOME=str(root / "config"),
               JIVAT_BENCH=str(scenario), JIVAT_BENCH_OUT=str(out))
    cmd = [binary, "-window", "--game", root / "game", "--engine-core", ROOT / "assets/engine-core",
           "-nomenu", "-nointro"]
    if resume:
        cmd += ["-save", "7"]
    with (out / "game.log").open("wb") as log:
        subprocess.run(cmd, cwd=root, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=120)
    bench = (out / "bench.log").read_text(encoding="utf-8", errors="replace").splitlines()
    if not any(line.startswith("watch empty_game:guide dist=") for line in bench):
        raise SystemExit(f"{out}: missing guide")
    for marker in (f"modui assert-item {HERB} have={before} want={before}", "choose 1 of 1",
                   f"modui assert-item {HERB} have={after} want={after}"):
        if marker not in bench:
            raise SystemExit(f"{out}: missing {marker}")
    # A windowed Windows build writes engine messages to log.txt instead of stdout.
    (root / "log.txt").rename(out / "log.txt")
    game = (out / "log.txt").read_text(encoding="utf-8", errors="replace")
    operation = "restore" if resume else "save"
    if "done" not in bench or f"[bench] slot {operation} ms=" not in game:
        raise SystemExit(f"{out}: incomplete run")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path, help="directory with Gothic2Notr and gothic-standalone-game-contract")
    parser.add_argument("out", type=Path, help="new directory for the game, save and logs")
    args = parser.parse_args()
    root = args.out.resolve()
    root.mkdir(parents=True)
    directory = args.bin.resolve()
    prepare(directory / "gothic-standalone-game-contract", root / "game")
    play(directory / "Gothic2Notr", root, resume=False)
    if not (root / "world-components/save_slot_7.sav").is_file():
        raise SystemExit("Missing standalone save")
    play(directory / "Gothic2Notr", root, resume=True)
    print("Standalone dialogue and restart passed")


if __name__ == "__main__":
    main()

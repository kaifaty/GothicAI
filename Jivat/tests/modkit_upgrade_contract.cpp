// An update of two dependent mods on a save of the previous versions (#2291), on mods/upgrade_example: what
// `gothic-mod check-upgrade` tells the author is what a GameSession does with the same save.

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modversion.h"
#include "resources.h"
#include "tools/mod_upgrade.h"
#include "world/entitysimulation.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const std::string& where, const std::string& what) {
  if(ok)
    return;
  std::fprintf(stderr, "FAIL: %s: %s\n", where.c_str(), what.c_str());
  ++failures;
  }

std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

void replace(const fs::path& path, std::string_view from, std::string_view to) {
  auto text = read(path);
  const auto at = text.find(from);
  if(at == std::string::npos)
    throw std::runtime_error("nothing to replace in " + path.string());
  text.replace(at, from.size(), to);
  std::ofstream(path, std::ios::binary) << text;
  }

bool has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

void versions() {
  struct Case final { const char* version; const char* range; bool ok; };
  // The same table is in launcher/core/tests/test_mods.py.
  const Case cases[] = {
    {"1.2.3", "*", true},       {"nightly", "*", true},      {"1.2.3", "1.2.3", true},   {"1.2.4", "1.2.3", false},
    {"4.0.0", "4.0", true},     {"1.2.0", "^1.2", true},     {"1.9.9", "^1.2", true},    {"1.1.9", "^1.2", false},
    {"2.0.0", "^1.2", false},   {"0.2.7", "^0.2.3", true},   {"0.3.0", "^0.2.3", false}, {"0.0.3", "^0.0.3", true},
    {"0.0.4", "^0.0.3", false}, {"0.9.0", "^0", true},       {"1.0.0", "^0", false},     {"3.0.0", ">=1.2", true},
    {"1.1.0", ">=1.2", false},  {"1.10.0", ">=1.9", true},   {"1.2.0-beta", "^1.2", true}, {"nightly", "^1.0", false},
    };
  for(const auto& c : cases)
    check(modkit::versionSatisfies(c.version, c.range) == c.ok, c.version, c.range);
  for(const char* bad : {"", "^", "1.", "1.2.3.4", "~1.2", "^1.x", "1.2 ", "-1", "99999999999"})
    check(!modkit::isVersionRange(bad), "range", bad);

  modkit::ModManifest m;
  std::string         err;
  const auto parse = [&](const std::string& deps) {
    err.clear();
    return modkit::ContentRegistry::parseManifestJson(
      R"({"id":"a","version":"1.0.0","sdk_api":"^4.0","dependencies":)" + deps + "}", m, err);
    };
  check(parse(R"({"b":"^1.2","c":"*"})") && m.dependencies.size() == 2 && m.dependencyRanges.at("b") == "^1.2", "manifest", err);
  check(parse(R"(["b"])") && m.dependencies.size() == 1 && m.dependencyRanges.empty(), "manifest list", err);
  check(!parse(R"({"b":"~1"})") && has(err, "'~1'") && has(err, "'b'"), "bad range", err);
  check(!parse(R"({"b":1})") && has(err, "'b'"), "number as a range", err);
  check(parse(R"({"b":"^1.2"})"), "manifest", err);
  std::vector<modkit::ModManifest> ordered;
  check(!modkit::ContentRegistry::resolveLoadOrder({m}, ordered, err) &&
        err == "Mod 'a' requires missing dependency 'b' version ^1.2", "missing package", err);
  }

// Every case starts from its own copy of one save and of the new pair, changed by `edit`.
struct Bench final {
  fs::path root, pair, save;
  int      number = 0;

  fs::path mods(const std::function<void(const fs::path&)>& edit) {
    const auto dir = root / ("case" + std::to_string(++number));
    fs::copy(pair / "new", dir, fs::copy_options::recursive);
    if(edit)
      edit(dir);
    return dir;
    }
  };

using Edit = std::function<void(const fs::path&)>;

struct Rejected final { const char* name; Edit edit; std::vector<std::string> says; };

std::vector<Rejected> rejections(const fs::path& pair) {
  return {
    {"mismatch", [pair](const fs::path& d) {
      fs::remove_all(d / "upgrade_core");
      fs::copy(pair / "mismatch" / "upgrade_core", d / "upgrade_core", fs::copy_options::recursive); },
     {"Mod 'upgrade_addon' 1.1.0 requires 'upgrade_core' version ^1.1, installed version is 1.0.0"}},
    {"no migration", [](const fs::path& d) { fs::remove(d / "upgrade_addon/scripts/migrations.luau"); },
     {"upgrade_addon"}},
    {"same schema", [](const fs::path& d) { replace(d / "upgrade_addon/mod.json", R"("state_schema": 2)", R"("state_schema": 1)"); },
     {"data/upgrade_addon"}},
    {"lower schema", [](const fs::path& d) { replace(d / "upgrade_addon/mod.json", R"("state_schema": 2)", R"("state_schema": 0)"); },
     {"package/upgrade_addon"}},
    {"next major", [](const fs::path& d) {
      replace(d / "upgrade_core/mod.json", R"("version": "1.1.0")", R"("version": "2.0.0")");
      replace(d / "upgrade_addon/mod.json", "^1.1", ">=1.1"); },
     {"package/upgrade_core"}},
    {"removed", [](const fs::path& d) { fs::remove_all(d / "upgrade_addon"); }, {"package/upgrade_addon"}},
    {"new geometry", [](const fs::path& d) {
      fs::create_directories(d / "upgrade_core/content/meshes");
      std::ofstream(d / "upgrade_core/content/meshes/crate.glb") << "hull"; },
     {"asset/meshes/crate.glb"}},
    {"broken migration", [](const fs::path& d) { replace(d / "upgrade_addon/scripts/migrations.luau", "return data", "error('no way')"); },
     {"no way"}},
    };
  }

void tool(Bench& b) {
  const auto original = read(b.save);
  auto       out      = b.root / "converted.sav";
  auto       report   = checkModUpgrade(b.save, b.mods({}), out);
  auto       text     = report.text();
  check(report.ok, "compatible", text);
  for(const char* line : {"upgrade_core 1.0.0 -> 1.1.0, state schema 1 -> 2, migrated", "rep: 30 -> none",
                          "standing: none -> 30", "orders: none -> 7", "orders_small: 5 -> none",
                          "migrations: none -> 1", "no migration ran again", "The save was not changed, sha256 "})
    check(has(text, line), "compatible report", line);
  report = checkModUpgrade(out, b.mods({}));
  check(report.ok && has(report.text(), "nothing changed") && !has(report.text(), "migrated"), "converted copy", report.text());
  report = checkModUpgrade(b.save, b.mods({}), b.save);
  check(!report.ok && has(report.text(), "already exists") && read(b.save) == original, "out over the save", report.text());

  report = checkModUpgrade(b.save, b.pair / "old");
  check(report.ok && has(report.text(), "nothing changed"), "same versions", report.text());
  report = checkModUpgrade(b.save, b.pair / "mismatch");
  check(!report.ok && has(report.text(), "installed version is 1.0.0"), "mismatch of the example", report.text());
  report = checkModUpgrade(b.root / "none.sav", b.pair / "new");
  check(!report.ok && has(report.text(), "cannot read"), "no save", report.text());

  for(const auto& r : rejections(b.pair)) {
    report = checkModUpgrade(b.save, b.mods(r.edit));
    text   = report.text();
    check(!report.ok && has(text, "The save was not changed"), r.name, text);
    for(const auto& s : r.says)
      check(has(text, s), r.name, text);
    }
  // What a script writes while it starts gives way to the saved state, so it does not count as a second migration.
  report = checkModUpgrade(b.save, b.mods([](const fs::path& d) {
    replace(d / "upgrade_addon/scripts/main.luau", "events.on(", "state.set(\"starts\", (state.get(\"starts\") or 0) + 1)\nevents.on("); }));
  check(report.ok, "state written at start", report.text());
  report = checkModUpgrade(b.save, b.mods([](const fs::path& d) {
    replace(d / "upgrade_addon/scripts/main.luau", "events.on(", "error(\"typo\")\nevents.on("); }));
  check(!report.ok && has(report.text(), "upgrade_addon") && has(report.text(), "typo"), "script that does not start", report.text());
  check(read(b.save) == original, "save", "changed by the checks");
  }

std::vector<uint8_t> saved(GameSession& session) {
  std::vector<uint8_t> bytes;
  Tempest::MemWriter   out(bytes);
  Serialize            archive(out);
  Tempest::Pixmap      preview;
  session.save(archive, "upgrade", preview);
  return bytes;
  }

int64_t number(const GameSession& session, const char* mod, const char* key) {
  const auto v = session.modHost().stateStore().get(mod, key);
  return v && std::holds_alternative<int64_t>(*v) ? std::get<int64_t>(*v) : -1;
  }

void game(Bench& b, Gothic& gothic, const fs::path& installed) {
  const auto install = [&](const fs::path& from) {
    fs::remove_all(installed);
    fs::copy(from, installed, fs::copy_options::recursive);
    };
  const auto load = [&](const std::vector<uint8_t>& bytes) {
    Tempest::MemReader in(bytes);
    Serialize          archive(in);
    return std::make_unique<GameSession>(archive, gothic.createStandaloneRules());
    };
  install(b.pair / "old");
  auto       session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  const auto old     = saved(*session);
  check(number(*session, "upgrade_core", "rep") == 30 && number(*session, "upgrade_addon", "orders_small") == 5, "old game", "state");

  install(b.pair / "new");
  session = load(old);
  check(number(*session, "upgrade_core", "standing") == 30 && number(*session, "upgrade_core", "rep") == -1 &&
        number(*session, "upgrade_addon", "orders") == 7 && number(*session, "upgrade_addon", "migrations") == 1,
        "updated game", "state");
  const auto updated = saved(*session);
  session = load(updated);
  check(number(*session, "upgrade_addon", "orders") == 7 && number(*session, "upgrade_addon", "migrations") == 1,
        "second load", "the migration ran again");

  // The author can check a save of the game itself.
  const auto file = b.root / "game.sav";
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(old.data()), std::streamsize(old.size()));
  const auto report = checkModUpgrade(file, b.pair / "new");
  check(report.ok && has(report.text(), "orders: none -> 7"), "save of the game", report.text());

  for(const auto& r : rejections(b.pair)) {
    install(b.mods(r.edit));
    std::string error;
    try {
      load(old);
      }
    catch(const std::runtime_error& e) {
      error = e.what();
      }
    for(const auto& s : r.says)
      check(has(error, s), std::string("game, ") + r.name, error.empty() ? "loaded" : error);
    }
  }

// The core mod of both versions owns a crate with a component and a mesh.
void addCrate(const fs::path& mods) {
  const auto core = mods / "upgrade_core";
  fs::create_directories(core / "data");
  fs::create_directories(core / "content/meshes");
  std::ofstream(core / "content/meshes/crate.glb") << "hull";
  std::ofstream(core / "data/placements.json") <<
    R"({"placements":[{"id":"upgrade_core:crate","kind":"entity","world_id":"meadow.zen","pos":[0,0,0],"components":{"model":"CRATE"}}]})";
  std::ofstream(core / "data/meadow.json") <<
    R"({"mobs":[{"id":"upgrade_core:press","name":"Press","scheme":"PRESS","visual":"press.glb"},
                {"id":"upgrade_core:well","name":"Well","scheme":"WELL","visual":"well.glb"}],
        "worlds":[{"id":"upgrade_core:meadow","world_file":"meadow.zen","mobs":[
          {"mob_id":"upgrade_core:press","pos":[300,0,0]},{"mob_id":"upgrade_core:press","pos":[600,0,0]},{"mob_id":"upgrade_core:well","pos":[0,0,600]}]}]})";
  replace(core / "mod.json", R"("state_schema")", R"("data": ["data/placements.json", "data/meadow.json"], "state_schema")");
  std::ofstream(core / "scripts/main.luau", std::ios::app) << R"(
components.define("upgrade_core:lock", {version=1, placements={["MEADOW.ZEN/upgrade_core/crate"]={}}, state={open=0},
  events={trigger=function(ctx) end}})
components.define("upgrade_core:sign", {version=1, placements={["MEADOW.ZEN/empty_game/sign"]={}},
  events={trigger=function(ctx) end}})
)";
  }

struct Update final {
  const char*              name;
  Edit                     was, now;  // on top of the example pair with the crate
  const char*              game;      // what the game says, "" if it loads the save
  std::vector<std::string> tool;      // what the tool says with the game named
  };

std::vector<Update> updates() {
  const auto script = [](std::string from, std::string to) {
    return [=](const fs::path& d) { replace(d / "upgrade_core/scripts/main.luau", from, to); };
    };
  const Edit needsGame = [](const fs::path& d) {
    replace(d / "upgrade_core/mod.json", R"("state_schema")", R"("dependencies": {"empty_game": "^0.1"}, "state_schema")");
    };
  const std::string second = "\ncomponents.define(\"upgrade_core:lock2\", {version=1, placements={"
                             "[\"MEADOW.ZEN/upgrade_core/crate\"]={}}, events={trigger=function(ctx) end}})\n";
  return {
    {"same components", {}, {}, "", {"standing: none -> 30"}},
    {"mod of this very game", needsGame, needsGame, "", {"standing: none -> 30"}},
    {"component version", {}, script("lock\", {version=1", "lock\", {version=2"), "component",
     {"upgrade_core:lock on MEADOW.ZEN/upgrade_core/crate has another version", "no migration"}},
    {"component defaults", {}, script("open=0", "open=1"), "component", {"upgrade_core:lock on ", "has another version"}},
    {"component gone", {}, script("components.define(", "local _ = select('#', "), "component", {"upgrade_core:lock on ", " is gone"}},
    {"component added", {}, script("components.define(", second + "components.define("), "component",
     {"upgrade_core:lock2 on ", " is new in a world"}},
    {"entity gone", {}, [](const fs::path& d) { replace(d / "upgrade_core/data/placements.json", "upgrade_core:crate", "upgrade_core:box"); },
     "component identity mismatch", {"upgrade_core:lock on MEADOW.ZEN/upgrade_core/crate has lost its entity"}},
    {"entity disabled", {}, [](const fs::path& d) {
      replace(d / "upgrade_core/data/placements.json", R"("kind":"entity",)", R"("kind":"entity","disabled":true,)"); },
     "component identity mismatch", {"has lost its entity"}},
    {"mob moved", {}, [](const fs::path& d) { replace(d / "upgrade_core/data/meadow.json", "[600,0,0]", "[700,0,0]"); },
     "", {"standing: none -> 30"}},
    {"mob gone", {}, [](const fs::path& d) {
      replace(d / "upgrade_core/data/meadow.json", R"(,{"mob_id":"upgrade_core:press","pos":[600,0,0]})", ""); },
     "World entity count mismatch", {"no longer places MEADOW.ZEN/authored/upgrade_core:press"}},
    {"mob disabled", {}, [](const fs::path& d) {
      replace(d / "upgrade_core/data/meadow.json", R"("scheme")", R"("disabled":true,"scheme")"); },
     "World entity count mismatch", {"no longer places MEADOW.ZEN/authored/upgrade_core:press"}},
    {"mob added", {}, [](const fs::path& d) {
      replace(d / "upgrade_core/data/meadow.json", R"("mobs":[
          )", R"("mobs":[{"mob_id":"upgrade_core:press","pos":[900,0,0]},)"); },
     "World entity count mismatch", {"MEADOW.ZEN/authored/upgrade_core:press", " is new in a world"}},
    {"mobs reordered", {}, [](const fs::path& d) {
      replace(d / "upgrade_core/data/meadow.json", R"({"mob_id":"upgrade_core:press","pos":[600,0,0]},{"mob_id":"upgrade_core:well","pos":[0,0,600]})",
              R"({"mob_id":"upgrade_core:well","pos":[0,0,600]},{"mob_id":"upgrade_core:press","pos":[600,0,0]})"); },
     "Interactive placement mismatch", {"the mobs of MEADOW.ZEN in another order"}},
    {"mesh gone", {}, [](const fs::path& d) { fs::remove(d / "upgrade_core/content/meshes/crate.glb"); },
     "asset/meshes/crate.glb", {"asset/meshes/crate.glb"}},
    {"schema zero", [](const fs::path& d) { replace(d / "upgrade_core/mod.json", R"("state_schema": 1)", R"("state_schema": 0)"); },
     {}, "package/upgrade_core", {"package/upgrade_core"}},
    };
  }

void sameVerdict(Bench& b, Gothic& gothic, const fs::path& installed, const fs::path& gameDir) {
  for(const auto& u : updates()) {
    const auto dir = b.root / ("update" + std::to_string(++b.number));
    for(const char* side : {"old", "new"}) {
      fs::create_directories(dir);
      fs::copy(b.pair / side, dir / side, fs::copy_options::recursive);
      addCrate(dir / side);
      }
    if(u.was)
      u.was(dir / "old");
    if(u.now)
      u.now(dir / "new");

    const auto file = dir / "game.sav";
    std::string error;
    try {
      fs::remove_all(installed);
      fs::copy(dir / "old", installed, fs::copy_options::recursive);
      const auto bytes = saved(*std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules()));
      std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
      fs::remove_all(installed);
      fs::copy(dir / "new", installed, fs::copy_options::recursive);
      Tempest::MemReader in(bytes);
      Serialize          archive(in);
      GameSession        updated(archive, gothic.createStandaloneRules());
      }
    catch(const std::exception& e) {
      error = e.what();
      }
    const bool loads = *u.game == 0;
    check(loads ? error.empty() : has(error, u.game), std::string("game, ") + u.name, error.empty() ? "loaded" : error);
    const auto report = checkModUpgrade(file, dir / "new", {}, gameDir);
    check(report.ok == loads, u.name, report.text());
    for(const auto& s : u.tool)
      check(has(report.text(), s), u.name, report.text());
    check(!has(report.text(), "[warn] asset"), u.name, "warned about a resource with the game named");

    // Without the game the owner of a missing mesh is unknown.
    if(std::string(u.name) == "mesh gone") {
      const auto blind = checkModUpgrade(file, dir / "new");
      check(blind.ok && has(blind.text(), "[warn] asset/meshes/crate.glb") &&
            has(blind.text(), "[warn] component upgrade_core:sign on MEADOW.ZEN/empty_game/sign") &&
            !has(blind.text(), "[warn] component upgrade_core:lock"), "mesh gone, no game named", blind.text());
      }
    if(std::string(u.name) == "mod of this very game") {
      const auto blind = checkModUpgrade(file, dir / "new");
      check(!blind.ok && has(blind.text(), "'empty_game'") && has(blind.text(), "--game"), "game needed, not named", blind.text());
      const auto empty = checkModUpgrade(file, b.mods([](const fs::path& d) {
        fs::remove_all(d / "upgrade_core");
        fs::remove_all(d / "upgrade_addon"); }), {}, gameDir);
      check(!empty.ok && has(empty.text(), "no mods in"), "game without mods", empty.text());
      }
    }
  }

// A save made in the original game, whose own resources are never in it.
void original(Bench& b) {
  const auto dir = b.mods([](const fs::path& d) { addCrate(d); });
  for(const auto& [key, kept] : {std::pair<std::string, bool>{"data/base_gothic", true},
                                 {"collision/base_gothic:barrel", true},
                                 {"collision/upgrade_core:crate", false},
                                 {"asset/meshes/gone.glb", false}}) {
    auto required = WorldEntities::packageRequirements(dir);
    required["package/base_gothic"] = "1.x schema 1";
    required[key] = "was";
    const auto file = b.root / ("original" + std::to_string(++b.number) + ".sav");
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter out(bytes);
      Serialize          archive(out);
      WorldEntities::saveRequirements(archive, required);
      archive.setEntry("mods/manifest.json");
      archive.write(std::string(R"({"format":1,"registry_map":{},"game_id":"base_gothic","mods":[{"id":"base_gothic","version":"1.0.0"},)"
                                R"({"id":"upgrade_core","version":"1.1.0","state_schema":2},)"
                                R"({"id":"upgrade_addon","version":"1.1.0","state_schema":2}]})"));
      }
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    const auto report = checkModUpgrade(file, dir);
    check(report.ok == kept && (kept || has(report.text(), key)), "original game, " + key, report.text());
    check(has(report.text(), "no worlds to compare") == kept, "original game, " + key, report.text());
    }
  }

// A migration converts the state of a mod, not where the saved bodies stand.
void collisions(Bench& b) {
  using WorldEntities::Requirements;
  const auto required = [&](const char* side, const char* place, std::set<std::string>* migrations) {
    const auto dir = b.root / ("collision" + std::to_string(++b.number));
    fs::copy(b.pair / side, dir, fs::copy_options::recursive);
    addCrate(dir);
    replace(dir / "upgrade_core/data/placements.json", R"("pos":[0,0,0],"components":{)",
            std::string(place) + R"(,"components":{"collision":"CRATE",)");
    return WorldEntities::packageRequirements(dir, {}, migrations);
    };
  const auto refusal = [](const Requirements& saved, const Requirements& active, const std::set<std::string>& migrations) {
    try {
      WorldEntities::requireCompatible(saved, active, migrations);
      }
    catch(const std::exception& e) {
      return std::string(e.what());
      }
    return std::string();
    };
  const char* here = R"("pos":[100,0,0.1],"yaw":90)";
  const std::string key = "collision/upgrade_core:crate";
  std::set<std::string> migrations;
  const auto old   = required("old", here, nullptr);
  const auto fresh = required("new", here, &migrations);
  check(old.contains(key) && old.at(key) == fresh.at(key), "collision", old.contains(key) ? old.at(key) : "none");
  check(refusal(old, fresh, migrations).empty(), "collision in place", refusal(old, fresh, migrations));
  for(const char* moved : {R"("pos":[101,0,0.1],"yaw":90)", R"("pos":[100,1,0.1],"yaw":90)", R"("pos":[100,0,0.10001],"yaw":90)",
                           R"("pos":[100,0,0.1],"yaw":91)"})
    check(has(refusal(old, required("new", moved, &migrations), migrations), key), "collision moved", moved);

  // Saves written before the place was recorded.
  auto earlier = old;
  auto& value  = earlier.at(key);
  value.resize(value.find(" at "));
  check(value == "meadow.zen/CRATE mass=0.000000 kg", "earlier save", value);
  check(refusal(earlier, old, {}).empty(), "earlier save, same mods", refusal(earlier, old, {}));
  check(has(refusal(earlier, fresh, migrations), key), "earlier save, updated mods", "loads with an unknown place");
  value.insert(value.find(" mass"), "2");
  check(has(refusal(earlier, old, {}), key), "earlier save, another mesh", "loads");
  }

asset::WorldMesh floorMesh() {
  constexpr float R = 3200;
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].name    = "FLOOR";
  mesh.materials[0].group   = asset::MaterialGroup::EARTH;
  mesh.materials[0].texture = "DEFAULT.TGA";
  mesh.vertices = {{-R,0,-R},{R,0,-R},{-R,0,R},{R,0,R}};
  mesh.bbox     = {{-R,0,-R},{R,0,R}};
  mesh.features.resize(4);
  for(auto& f:mesh.features) {
    f.light  = 0xFFFFFFFFu;
    f.normal = {0,1,0};
    }
  mesh.polygons.vertex_indices   = {0,3,2,0,1,3};
  mesh.polygons.feature_indices  = {0,3,2,0,1,3};
  mesh.polygons.material_indices = {0,0};
  mesh.polygons.lightmap_indices = {-1,-1};
  asset::PolygonFlagSet flags{};
  flags.is_outdoor   = 1;
  flags.sector_index = -1;
  mesh.polygons.flags = {flags,flags};
  return mesh;
  }

} // namespace

int main() {
  const fs::path repo(MODKIT_REPO_ROOT);
  const auto     root = fs::temp_directory_path() / ("gothic_modkit_upgrade_" +
                        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  int rc = 1;
  try {
    fs::create_directories(root);
    versions();
    Bench b{root, repo / "mods" / "upgrade_example", root / "old.sav"};
    writeStateSave(b.pair / "old", b.save);
    tool(b);
    collisions(b);

    const auto gameDir = root / "game", installed = root / "installed";
    fs::copy(repo / "mods" / "examples" / "empty_game", gameDir, fs::copy_options::recursive);
    fs::create_directories(installed);
    if(writeWorldChunks(floorMesh(), WorldChunkSource{"MEADOW.ZEN",0,0}, gameDir / "content" / "worlds" / "meadow", 6400).chunks.empty())
      throw std::runtime_error("no world chunks");
    replace(gameDir / "content/worlds/meadow/world.json", "\"format\"", R"("provider": "empty_game", "start_point": [0,0,0],
  "objects": [{"key": "sign", "pos": [0,0,0], "model": "SIGN"}], "format")");
    const std::string dir = gameDir.string(), core = (repo / "assets" / "engine-core").string(), mods = installed.string();
    const char* argv[] = {"gothic-modkit-upgrade-contract", "--game", dir.c_str(), "--engine-core", core.c_str(),
                          "--mods", mods.c_str(), "-nomenu", "-nointro"};
    CommandLine cmd(int(std::size(argv)), argv);
    Resources   resources;
    Gothic      gothic;
    gothic.setupGlobalScripts();
    game(b, gothic, installed);
    // The game has a component of its own: it is not the mods' to keep.
    std::ofstream(gameDir / "scripts/main.luau", std::ios::app) << R"(
components.define("empty_game:bell", {version=1, placements={["MEADOW.ZEN/upgrade_core/crate"]={}},
  events={trigger=function(ctx) end}})
)";
    sameVerdict(b, gothic, installed, gameDir);
    original(b);
    rc = failures == 0 ? 0 : 1;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    }
  std::error_code ignore;
  fs::remove_all(root, ignore);
  std::puts(rc == 0 ? "MOD UPGRADE CONTRACT PASSED" : "MOD UPGRADE CONTRACT FAILED");
  return rc;
  }

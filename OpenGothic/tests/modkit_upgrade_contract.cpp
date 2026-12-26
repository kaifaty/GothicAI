// An update of two dependent mods on a save of the previous versions (#2291), on mods/upgrade_example: what
// `gothic-mod check-upgrade` tells the author is what a GameSession does with the same save.

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modversion.h"
#include "resources.h"
#include "tools/mod_upgrade.h"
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

    const auto gameDir = root / "game", installed = root / "installed";
    fs::copy(repo / "mods" / "examples" / "empty_game", gameDir, fs::copy_options::recursive);
    fs::create_directories(installed);
    if(writeWorldChunks(floorMesh(), WorldChunkSource{"MEADOW.ZEN",0,0}, gameDir / "content" / "worlds" / "meadow", 6400).chunks.empty())
      throw std::runtime_error("no world chunks");
    const std::string dir = gameDir.string(), core = (repo / "assets" / "engine-core").string(), mods = installed.string();
    const char* argv[] = {"gothic-modkit-upgrade-contract", "--game", dir.c_str(), "--engine-core", core.c_str(),
                          "--mods", mods.c_str(), "-nomenu", "-nointro"};
    CommandLine cmd(int(std::size(argv)), argv);
    Resources   resources;
    Gothic      gothic;
    gothic.setupGlobalScripts();
    game(b, gothic, installed);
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

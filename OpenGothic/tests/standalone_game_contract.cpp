// Phase R1 contract test: standalone Action-RPG boot, UTF-8 GthFont, ModManifest kind="game",
// ModGameRules, GameSession world load + player movement + v58 save/load with game_id, and
// StandaloneMenu — with ZERO Gothic II files, ZERO GOTHIC_DIR, ZERO OPENGOTHIC_BASE.
//
// Optional helper mode:
//   gothic-standalone-game-contract --write-world <out_dir>
//   Copies mods/examples/empty_game into <out_dir> and generates content/worlds/meadow.zen
//   chunks via writeWorldChunks() so Gothic2Notr --game <out_dir> can be launched interactively.

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "resources.h"
#include "ui/standalonemenu.h"
#include "utils/gthfont.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name            = "MEADOW_GRASS";
  grass.group           = asset::MaterialGroup::EARTH;
  grass.color           = asset::Color{76, 118, 62, 255};
  grass.texture         = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  // 128 x 128 m gently undulating meadow ([-6400..6400] cm), 32 x 32 grid -> 2048 triangles across 4 chunks.
  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);

      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      // Upward-facing winding in Gothic left-handed world coordinates
      // (PhysicVbo::addIndex swaps indices 1 and 2 when feeding Jolt).
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }

  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto mesh = buildMeadowMesh();
  const auto manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

void testUtf8Font(const fs::path& repoRoot) {
  const fs::path jsonPath = repoRoot / "assets" / "engine-core" / "fonts" / "engine_font.json";
  uint32_t height = 0;
  std::string texName;
  std::vector<GthFont::UnicodeGlyph> glyphs;
  std::string err;
  CHECK(GthFont::readUtf8FontJson(jsonPath, height, texName, glyphs, err));
  CHECK(height >= 16 && height <= 48);
  CHECK(texName == "engine_font.png");
  CHECK(glyphs.size() >= 280);

  GthFont font(height, std::move(glyphs), nullptr, Tempest::Color(1.f));
  CHECK(font.isUnicode());
  CHECK(font.pixelSize() == int(height));

  const auto szAscii = font.textSize("Hello World");
  const auto szCyr   = font.textSize("Привет, мир! Готика");
  const auto szLat1  = font.textSize("Überraschung — ✓");
  const auto szBad   = font.textSize(std::string_view("\xFF\xFE" "OK", 4));
  CHECK(szAscii.w > 40 && szAscii.h == int(height));
  CHECK(szCyr.w > 60 && szCyr.h == int(height));
  CHECK(szLat1.w > 50 && szLat1.h == int(height));
  CHECK(szBad.w > 10);

  const int32_t lines = font.lineCount(80, "Привет мир добро пожаловать в открытый движок");
  CHECK(lines >= 2);
  }

void testManifestAndLoadOrder(const fs::path& repoRoot) {
  const fs::path gameJson = repoRoot / "mods" / "examples" / "empty_game" / "mod.json";
  std::ifstream in(gameJson, std::ios::binary);
  CHECK(bool(in));
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};

  modkit::ModManifest gm;
  std::string err;
  CHECK(modkit::ContentRegistry::parseManifestJson(text, gm, err));
  CHECK(gm.id == "empty_game");
  CHECK(gm.kind == modkit::ModKind::Game);
  CHECK(gm.game.has_value());
  CHECK(gm.game->entryWorld == "meadow.zen");
  CHECK(gm.game->playerArchetype == "PC_HERO");

  // Game package always sorts before regular addon mods regardless of alphabetical order.
  modkit::ModManifest addon;
  addon.id = "aaa_addon";
  addon.version = "1.0.0";
  addon.kind = modkit::ModKind::Mod;
  std::vector<modkit::ModManifest> ordered;
  CHECK(modkit::ContentRegistry::resolveLoadOrder({addon, gm}, ordered, err));
  CHECK(ordered.size() == 2);
  CHECK(ordered[0].id == "empty_game");
  CHECK(ordered[1].id == "aaa_addon");

  // Two simultaneous kind="game" packages must be rejected.
  modkit::ModManifest gm2 = gm;
  gm2.id = "second_game";
  CHECK(!modkit::ContentRegistry::resolveLoadOrder({gm, gm2}, ordered, err));

  // Normal Gothic discovery (`includeGames=false`) skips kind="game" packages in mods/examples.
  std::map<std::string, fs::path> dirs;
  CHECK(modkit::discoverMods(repoRoot / "mods" / "examples", {}, ordered, dirs, err, false));
  for(const auto& m : ordered)
    CHECK(m.id != "empty_game");
  }

void testStandaloneMenu() {
  const auto mainSpec = StandaloneMenu::buildPanel("Empty RPG Template", "empty_game", false, false, false);
  CHECK(mainSpec.id == StandaloneMenu::PanelId);
  CHECK(mainSpec.title == "Empty RPG Template");
  CHECK(!mainSpec.body.empty());

  bool newGameCalled = false;
  bool quitCalled    = false;
  StandaloneMenu::Callbacks cb;
  cb.onNewGame = [&]() { newGameCalled = true; };
  cb.onQuit    = [&]() { quitCalled = true; };
  CHECK(StandaloneMenu::handleAction(StandaloneMenu::PanelId, "engine:new_game", cb));
  CHECK(StandaloneMenu::handleAction(StandaloneMenu::PanelId, "engine:quit", cb));
  CHECK(!StandaloneMenu::handleAction("other:panel", "engine:quit", cb));
  CHECK(newGameCalled && quitCalled);
  }

void testStandaloneSessionAndSave(const fs::path& repoRoot, const fs::path& tmpGameDir) {
  const std::string gameArg = tmpGameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-standalone-game-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty()); // InstallDetect::detectG2() was NOT run!

  Resources resources; // headless (no GPU/window needed)
  Gothic gothic;
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(Resources::isStandaloneMode());
  CHECK(Resources::baseDir().empty());
  CHECK(Resources::contentDir().empty()); // no ~/.local/share/gothic-ai/content leak
  CHECK(Resources::hasWorld("meadow.zen"));

  // Boot GameSession with ModGameRules — zero Gothic II files!
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->script() == nullptr);
  CHECK(session->rules() != nullptr);
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  CHECK(session->modHost().hasMods());
  CHECK(session->modHost().activeGameId() == "empty_game");

  auto* player = session->player();
  const auto startPos = player->position();
  CHECK(std::isfinite(startPos.x) && std::isfinite(startPos.y) && std::isfinite(startPos.z));

  // Walk forward for 90 ticks (~1.44 s at 16 ms/tick, holding Move each frame as PlayerControl does)
  // so the player lands on the Jolt meadow terrain and walks forward.
  for(int i = 0; i < 90; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  const auto movedPos = player->position();
  const float horizDist = std::hypot(movedPos.x - startPos.x, movedPos.z - startPos.z);
  CHECK(horizDist > 100.f);
  CHECK(movedPos.y > -100.f && movedPos.y < 100.f); // supported on meadow terrain (y in [-40..40])

  // Save v58+ archive to memory and verify game_id + round-trip reload.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize fout(writer);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "Standalone Quick Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  // Inspect saved mods/manifest.json directly for game_id.
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    CHECK(fin.setEntry("mods/manifest.json"));
    std::string manifestJson;
    fin.read(manifestJson);
    std::string savedGameId;
    CHECK(modkit::parseSavedGameId(manifestJson, savedGameId));
    CHECK(savedGameId == "empty_game");
  }

  // Reload into a brand-new standalone GameSession and verify state preserved.
  const uint64_t savedTicks = session->tickCount();
  session.reset();
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->script() == nullptr);
    CHECK(reloaded->player() != nullptr);
    CHECK(reloaded->tickCount() == savedTicks);
    const auto reloadedPos = reloaded->player()->position();
    CHECK(std::hypot(reloadedPos.x - movedPos.x, reloadedPos.z - movedPos.z) < 5.f);
    CHECK(std::fabs(reloadedPos.y - movedPos.y) < 5.f);
  }
  }

} // namespace

int main(int argc, char** argv) {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  if(argc == 3 && std::string_view(argv[1]) == "--write-world") {
    try {
      prepareStandalonePackage(repoRoot, fs::path(argv[2]));
      std::printf("Prepared standalone game at %s\n", argv[2]);
      return 0;
      }
    catch(const std::exception& e) {
      std::fprintf(stderr, "Error: %s\n", e.what());
      return 1;
      }
    }

  const fs::path tmpDir = fs::temp_directory_path() / "gothic_phase_r1_empty_game";
  try {
    testUtf8Font(repoRoot);
    testManifestAndLoadOrder(repoRoot);
    testStandaloneMenu();
    prepareStandalonePackage(repoRoot, tmpDir);
    testStandaloneSessionAndSave(repoRoot, tmpDir);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  std::error_code ec;
  fs::remove_all(tmpDir, ec);

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-standalone-game-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-standalone-game-contract: ALL PASSED\n");
  return 0;
  }

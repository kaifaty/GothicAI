// Contract test for Npc::ServerDeedState lifecycle, simulation-loss latching,
// and binary save-format invariance in a headless standalone GameSession
// (zero Gothic II data files).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <miniz.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

struct NpcServerDeedContract final {
  static constexpr size_t npcBytes() noexcept { return sizeof(Npc); }
  static constexpr size_t stateBytes() noexcept { return sizeof(Npc::ServerDeedState); }
  static constexpr size_t ptrBytes() noexcept { return sizeof(std::unique_ptr<Npc::ServerDeedState>); }
  };

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

struct TempDirGuard final {
  fs::path path;
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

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
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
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
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

struct ZipEntry final {
  std::string          name;
  std::vector<uint8_t> payload;
  };

struct ZipReaderGuard final {
  mz_zip_archive zip{};
  bool           active = false;
  ~ZipReaderGuard() {
    if(active)
      mz_zip_reader_end(&zip);
    }
  };

std::vector<ZipEntry> extractZipEntries(const std::vector<uint8_t>& zipBytes,
                                        std::string_view requiredSubstring) {
  ZipReaderGuard guard;
  if(!mz_zip_reader_init_mem(&guard.zip, zipBytes.data(), zipBytes.size(), 0))
    throw std::runtime_error("mz_zip_reader_init_mem failed");
  guard.active = true;

  const mz_uint         numFiles = mz_zip_reader_get_num_files(&guard.zip);
  std::vector<ZipEntry> entries;
  entries.reserve(numFiles);

  for(mz_uint i = 0; i < numFiles; ++i) {
    if(mz_zip_reader_is_file_a_directory(&guard.zip, i))
      continue;
    mz_zip_archive_file_stat st{};
    if(!mz_zip_reader_file_stat(&guard.zip, i, &st))
      throw std::runtime_error("mz_zip_reader_file_stat failed");
    std::string entryName(st.m_filename);
    if(!requiredSubstring.empty() && entryName.find(requiredSubstring) == std::string::npos)
      continue;
    if(st.m_uncomp_size > uint64_t(std::numeric_limits<size_t>::max()))
      throw std::runtime_error("ZIP entry exceeds size_t");

    ZipEntry entry;
    entry.name = std::move(entryName);
    entry.payload.resize(size_t(st.m_uncomp_size));
    if(!entry.payload.empty() &&
       !mz_zip_reader_extract_to_mem(&guard.zip, i, entry.payload.data(), entry.payload.size(), 0))
      throw std::runtime_error("mz_zip_reader_extract_to_mem failed");
    entries.push_back(std::move(entry));
    }

  std::sort(entries.begin(), entries.end(), [](const ZipEntry& a, const ZipEntry& b) {
    return a.name < b.name;
    });
  return entries;
  }

void testServerDeedContract(const fs::path& repoRoot, const fs::path& tmpGameDir) {
  const std::string gameArg = tmpGameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char*       argv[]  = {
    "gothic-npc-server-deed-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty());

  Resources resources;
  Gothic    gothic;
  gothic.setupGlobalScripts();
  CHECK(gothic.isStandaloneGame());

  std::cout << "sizeof(Npc)=" << NpcServerDeedContract::npcBytes()
            << " sizeof(Npc::ServerDeedState)=" << NpcServerDeedContract::stateBytes()
            << " sizeof(ptr)=" << NpcServerDeedContract::ptrBytes() << "\n";
  CHECK(NpcServerDeedContract::stateBytes() >= sizeof(std::string) * 2 + sizeof(const Npc*) + sizeof(size_t));
  CHECK(NpcServerDeedContract::stateBytes() > NpcServerDeedContract::ptrBytes());

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);

  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;
  CHECK(hero->isPlayer());
  CHECK(!hero->hasServerDeedAllocated());

  auto* npc = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  CHECK(npc != nullptr);
  CHECK(npc != hero);
  if(npc == nullptr)
    return;
  CHECK(!npc->isPlayer());
  CHECK(!npc->hasServerDeedAllocated());

  for(int i = 0; i < 4; ++i)
    session->tick(16);

  CHECK(npc->processPolicy() == NpcProcessPolicy::AiNormal);
  CHECK(!hero->hasServerDeedAllocated());
  CHECK(!npc->hasServerDeedAllocated());

  // Initial state & non-allocating queries on hero and ordinary NPC.
  CHECK(!hero->isServerDeed("take_item"));
  CHECK(!hero->isServerDeed("attack", npc));
  CHECK(hero->isServerDeed(""));
  CHECK(!hero->hasServerDeedAllocated());

  CHECK(!npc->isServerDeed("take_item"));
  CHECK(!npc->isServerDeed("attack", hero));
  CHECK(npc->isServerDeed(""));
  npc->consumeServerAttack();
  CHECK(npc->serverDeedSimulationError() == nullptr);
  npc->clearServerDeed();
  CHECK(!npc->hasServerDeedAllocated());

  // Non-allocating serverDeedSimulationError() under AiFar -> AiNormal (no latch when no deed is active).
  npc->setProcessPolicy(NpcProcessPolicy::AiFar);
  const char* noDeedSimErrFar = npc->serverDeedSimulationError();
  CHECK(noDeedSimErrFar != nullptr && std::string_view(noDeedSimErrFar) == "left_simulation");
  CHECK(!npc->hasServerDeedAllocated());
  npc->setProcessPolicy(NpcProcessPolicy::AiNormal);
  CHECK(npc->serverDeedSimulationError() == nullptr);
  CHECK(!npc->hasServerDeedAllocated());

  // 1. Set "take_item" deed (lazy allocation).
  npc->setServerDeed("take_item", nullptr, 3, "OWNER_A");
  CHECK(npc->hasServerDeedAllocated());
  CHECK(npc->isServerDeed("take_item"));
  CHECK(!npc->isServerDeed("attack", hero));
  CHECK(!npc->isServerDeed(""));
  CHECK(npc->serverDeedSimulationError() == nullptr);

  // 2. Policy transition AiFar -> AiNormal preserves latched "left_simulation" error.
  npc->setProcessPolicy(NpcProcessPolicy::AiFar);
  const char* simErrFar = npc->serverDeedSimulationError();
  CHECK(simErrFar != nullptr && std::string_view(simErrFar) == "left_simulation");

  npc->setProcessPolicy(NpcProcessPolicy::AiNormal);
  const char* simErrLatched = npc->serverDeedSimulationError();
  CHECK(simErrLatched != nullptr && std::string_view(simErrLatched) == "left_simulation");
  CHECK(npc->hasServerDeedAllocated());

  // 3. New "attack" deed clears simulation-loss latch and checks victim pointer.
  npc->setServerDeed("attack", hero);
  CHECK(npc->hasServerDeedAllocated());
  CHECK(npc->isServerDeed("attack", hero));
  CHECK(!npc->isServerDeed("attack", nullptr));
  CHECK(npc->serverDeedSimulationError() == nullptr);

  // 4. consumeServerAttack() invalidates the attack deed while keeping ServerDeedState allocated;
  //    re-calling setServerDeed("attack", hero) without clearServerDeed() resets attackRecorded.
  npc->consumeServerAttack();
  CHECK(!npc->isServerDeed("attack", hero));
  CHECK(npc->hasServerDeedAllocated());

  npc->setServerDeed("attack", hero);
  CHECK(npc->hasServerDeedAllocated());
  CHECK(npc->isServerDeed("attack", hero));

  // 5. clearServerDeed() resets deed state and frees ServerDeedState.
  npc->clearServerDeed();
  CHECK(!npc->hasServerDeedAllocated());
  CHECK(!npc->isServerDeed("take_item"));
  CHECK(!npc->isServerDeed("attack", hero));
  CHECK(npc->isServerDeed(""));

  // 6. Save invariance: compare sorted ZIP entry names and decompressed payloads
  //    across all non-directory /npc/0/* entries before vs after setServerDeed.
  CHECK(!npc->hasServerDeedAllocated());
  std::vector<uint8_t> beforeBytes;
  {
    Tempest::MemWriter writer(beforeBytes);
    Serialize          out(writer);
    out.setContext(world);
    npc->save(out, 0, "/npc/");
  }
  CHECK(!npc->hasServerDeedAllocated());

  npc->setServerDeed("take_item", nullptr, 2, "OWNER_B");
  CHECK(npc->hasServerDeedAllocated());
  CHECK(npc->isServerDeed("take_item"));

  std::vector<uint8_t> afterBytes;
  {
    Tempest::MemWriter writer(afterBytes);
    Serialize          out(writer);
    out.setContext(world);
    npc->save(out, 0, "/npc/");
  }
  CHECK(npc->hasServerDeedAllocated());

  npc->clearServerDeed();
  CHECK(!npc->hasServerDeedAllocated());
  CHECK(!npc->isServerDeed("take_item"));
  CHECK(npc->isServerDeed(""));

  const auto beforeEntries = extractZipEntries(beforeBytes, "/npc/0/");
  const auto afterEntries  = extractZipEntries(afterBytes, "/npc/0/");
  CHECK(beforeEntries.size() >= 5);
  CHECK(beforeEntries.size() == afterEntries.size());
  if(beforeEntries.size() == afterEntries.size()) {
    for(size_t i = 0; i < beforeEntries.size(); ++i) {
      CHECK(beforeEntries[i].name == afterEntries[i].name);
      CHECK(beforeEntries[i].payload == afterEntries[i].payload);
      }
    }

  // 7. Full GameSession save/load round-trip with an active ServerDeedState on the ordinary NPC.
  npc->setServerDeed("take_item", nullptr, 4, "OWNER_C");
  CHECK(npc->hasServerDeedAllocated());
  std::vector<uint8_t> sessionSaveBytes;
  {
    Tempest::MemWriter writer(sessionSaveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "ServerDeed Contract Save", emptyThumb);
  }
  CHECK(!sessionSaveBytes.empty());

  const uint64_t savedTicks    = session->tickCount();
  const uint32_t savedNpcCount = world->npcCount();
  CHECK(savedNpcCount >= 2);
  session.reset();

  {
    Tempest::MemReader reader(sessionSaveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->world() != nullptr);
    CHECK(reloaded->player() != nullptr);
    CHECK(reloaded->tickCount() == savedTicks);

    auto* reloadedWorld = reloaded->world();
    auto* reloadedHero  = reloaded->player();
    if(reloadedWorld != nullptr && reloadedHero != nullptr) {
      CHECK(reloadedWorld->npcCount() == savedNpcCount);
      Npc* reloadedNpc = nullptr;
      for(uint32_t i = 0; i < reloadedWorld->npcCount(); ++i) {
        auto* candidate = reloadedWorld->npcById(i);
        if(candidate != nullptr && !candidate->isPlayer()) {
          reloadedNpc = candidate;
          break;
          }
        }
      CHECK(reloadedNpc != nullptr);
      CHECK(!reloadedHero->hasServerDeedAllocated());
      CHECK(!reloadedHero->isServerDeed("take_item"));
      CHECK(reloadedHero->isServerDeed(""));
      if(reloadedNpc != nullptr) {
        CHECK(!reloadedNpc->hasServerDeedAllocated());
        CHECK(!reloadedNpc->isServerDeed("take_item"));
        CHECK(reloadedNpc->isServerDeed(""));
        }
      }
  }
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_npc_server_deed_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);
    testServerDeedContract(repoRoot, tmpGuard.path);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-npc-server-deed-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-npc-server-deed-contract: ALL PASSED\n");
  return 0;
  }

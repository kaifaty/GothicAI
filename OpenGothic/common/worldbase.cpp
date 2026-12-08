#include "worldbase.h"

#include "worldchunkcatalogue.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"
#include "world/voblayer.h"
#include "loadprobe.h"
#include "resources.h"
#include "settings.h"
#include "contentcensus.h"

#include <Tempest/Log>

#include <rapidjson/document.h>
#include <algorithm>
#include <fstream>
#include <chrono>
#include <cctype>
#include <stdexcept>
#include <cstdlib>

using Tempest::Log;

WorldBaseResult tryWorldData(WorldData::Data& world, asset::WorldMesh& worldMesh,
                            std::string_view name, const std::filesystem::path& dir,
                            const std::filesystem::path& overrideDir,
                            const std::vector<std::pair<std::string,uintmax_t>>& baseArchives,
                            const std::map<std::string,std::filesystem::path>* ownMeshes,
                            ChunkTable* chunks, bool catalogue) {
  WorldBaseResult result;
  const auto started = std::chrono::steady_clock::now();
  try {
    if(dir.empty())
      throw std::runtime_error("base disabled");
    std::ifstream file(dir/"world.json",std::ios::binary);
    if(!file)
      throw std::runtime_error("world.json missing");
    const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    rapidjson::Document table;
    table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
    if(table.HasParseError() || !table.IsObject() ||
       !table.HasMember("archives") || !table["archives"].IsArray())
      throw std::runtime_error("invalid world archive index");
    std::vector<std::pair<std::string,uintmax_t>> archives;
    for(const auto& archive:table["archives"].GetArray()) {
      if(!archive.IsObject() || !archive.HasMember("name") || !archive["name"].IsString() ||
         !archive.HasMember("size") || !archive["size"].IsUint64())
        throw std::runtime_error("invalid archive identity");
      archives.emplace_back(archive["name"].GetString(),archive["size"].GetUint64());
      }
    std::sort(archives.begin(),archives.end());
    if(archives!=baseArchives)
      throw std::runtime_error("selected base archives differ from world.json");
    for(const char* required:{"vobs.json","waynet.json","sectors.json","bsp.bin","rooms.bin"})
      if(!std::filesystem::is_regular_file(dir/required))
        throw std::runtime_error(std::string(required)+" missing");
    const auto manifest = readWorldChunkManifest(dir);
    for(const auto& chunk:manifest.chunks)
      if(!std::filesystem::is_regular_file(dir/chunk))
        throw std::runtime_error(chunk+" missing from base");
    const auto separator = name.find_last_of("/\\");
    std::string key(separator==std::string_view::npos ? name : name.substr(separator+1));
    for(auto& c:key)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    if(manifest.source.world!=key)
      throw std::runtime_error("ZEN source world mismatch");
    if(LoadProbe::enabled())
      LoadProbe::mark("world_index");
    auto probeT = LoadProbe::now();
    auto data = WorldData::read(dir,overrideDir);
    if(LoadProbe::enabled())
      LoadProbe::mark("world_data_read",LoadProbe::msSince(probeT),
                      "vobs="+std::to_string(data.vobs.size())+" waypoints="+std::to_string(data.waynet ? data.waynet->points.size() : 0));
    if(data.source.world!=manifest.source.world || data.source.size!=manifest.source.size ||
       data.source.crc32!=manifest.source.crc32)
      throw std::runtime_error("world data source differs from world.json");
    if(!data.waynet)
      throw std::runtime_error("world waynet missing");
    probeT = LoadProbe::now();
    VobLayer::apply(data,dir,overrideDir,GameHost::inst().particleNameCheck(),ownMeshes);
    for(const auto& extraRoot : Resources::extraContentDirs()) {
      const auto extraWorld = Resources::worldContentDir(extraRoot, name);
      if(!extraWorld.empty() && extraWorld != overrideDir)
        VobLayer::apply(data,dir,extraWorld,GameHost::inst().particleNameCheck(),ownMeshes);
      }
    if(LoadProbe::enabled())
      LoadProbe::mark("voblayer",LoadProbe::msSince(probeT));
    ChunkTable chunkTable;
    probeT = LoadProbe::now();
    // Only route cooked chunk / far-tile / collision lookup through overrideDir when it actually overrides
    // chunk geometry or provides its own chunks.wci; vob-only or empty content directories use the base's cooked set.
    std::filesystem::path chunkOverrideDir;
    if(!overrideDir.empty()) {
      std::error_code ec;
      if(std::filesystem::is_regular_file(overrideDir/"chunks.wci", ec)) {
        chunkOverrideDir = overrideDir;
        } else {
        for(const auto& chunk : manifest.chunks) {
          if(std::filesystem::exists(overrideDir/chunk, ec)) {
            chunkOverrideDir = overrideDir;
            break;
            }
          }
        }
      }
    auto mesh = chunks==nullptr ? readWorldChunks(dir,chunkOverrideDir) :
                                  startWorldChunks(dir,chunkOverrideDir,manifest,chunkTable,catalogue);
    if(chunkTable.source)
      chunkTable.source->cooked().configureClusterLod(!Settings::has("INTERNAL","clusterLod") ||
                                                      Settings::getI("INTERNAL","clusterLod")!=0);
    if(LoadProbe::enabled())
      LoadProbe::mark("mesh_chunks_read",LoadProbe::msSince(probeT),
                      "chunks="+std::to_string(manifest.chunks.size())+" tris="+std::to_string(loadedWorldTriangles(mesh,chunkTable))+
                      " start="+(chunkTable.source && chunkTable.source->catalogue() ? "catalogue" : "stitched"));
    mesh.name = data.name;
    mesh.bbox = data.bbox;
    result.triangles = loadedWorldTriangles(mesh,chunkTable);
    result.chunks = manifest.chunks.size();
    worldMesh = std::move(mesh);
    world = std::move(data);
    if(chunks!=nullptr)
      *chunks=std::move(chunkTable);
    result.replaced = true;
    }
  catch(const std::exception& error) {
    result.error = error.what();
    }
  result.readMs = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
  return result;
  }

namespace {

WorldBaseResult tryStandaloneWorldData(WorldData::Data& world, asset::WorldMesh& worldMesh,
                                       std::string_view name, const std::filesystem::path& dir,
                                       ChunkTable* chunks, bool catalogue) {
  WorldBaseResult result;
  const auto started = std::chrono::steady_clock::now();
  try {
    if(dir.empty() || !std::filesystem::is_regular_file(dir / "world.json"))
      throw std::runtime_error("world.json missing");

    const auto manifest = readWorldChunkManifest(dir);
    if(manifest.chunks.empty())
      throw std::runtime_error("standalone world has no chunks");
    for(const auto& chunk : manifest.chunks) {
      if(!std::filesystem::is_regular_file(dir / chunk))
        throw std::runtime_error(chunk + " missing from standalone world");
      }

    ChunkTable chunkTable;
    auto mesh = chunks==nullptr ? readWorldChunks(dir, {}) :
                                  startWorldChunks(dir, {}, manifest, chunkTable, catalogue);

    // Derive world bbox from loaded vertices or chunk bounds when not provided by WorldData.
    if(!mesh.vertices.empty()) {
      asset::Vec3 bmin = mesh.vertices.front();
      asset::Vec3 bmax = mesh.vertices.front();
      for(const auto& v : mesh.vertices) {
        bmin.x = std::min(bmin.x, v.x); bmin.y = std::min(bmin.y, v.y); bmin.z = std::min(bmin.z, v.z);
        bmax.x = std::max(bmax.x, v.x); bmax.y = std::max(bmax.y, v.y); bmax.z = std::max(bmax.z, v.z);
        }
      mesh.bbox = asset::Aabb{bmin, bmax};
      }
    else if(!chunkTable.entries.empty()) {
      asset::Vec3 bmin = chunkTable.entries.front().min;
      asset::Vec3 bmax = chunkTable.entries.front().max;
      for(const auto& e : chunkTable.entries) {
        if(e.triangleCount == 0)
          continue;
        bmin.x = std::min(bmin.x, e.min.x); bmin.y = std::min(bmin.y, e.min.y); bmin.z = std::min(bmin.z, e.min.z);
        bmax.x = std::max(bmax.x, e.max.x); bmax.y = std::max(bmax.y, e.max.y); bmax.z = std::max(bmax.z, e.max.z);
        }
      mesh.bbox = asset::Aabb{bmin, bmax};
      }

    WorldData::Data data;
    bool hasFullData = true;
    for(const char* required : {"vobs.json", "waynet.json", "sectors.json", "bsp.bin", "rooms.bin"}) {
      if(!std::filesystem::is_regular_file(dir / required)) {
        hasFullData = false;
        break;
        }
      }
    if(hasFullData) {
      data = WorldData::read(dir, {});
      } else {
      data.name   = std::string(name);
      data.bbox   = mesh.bbox;
      data.waynet = std::make_shared<asset::WayNet>();

      // Optional start_point / start_waypoint in world.json, defaulting to bbox center above ground.
      asset::Vec3 startPos{
        0.5f * (mesh.bbox.min.x + mesh.bbox.max.x),
        mesh.bbox.max.y + 100.f,
        0.5f * (mesh.bbox.min.z + mesh.bbox.max.z)
        };
      std::string startName = "START";
      bool startInWaypoints = false;
      {
        std::ifstream f(dir / "world.json", std::ios::binary);
        if(f) {
          const std::string text{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
          rapidjson::Document doc;
          doc.Parse(text.data(), text.size());
          if(!doc.HasParseError() && doc.IsObject()) {
            if(auto it = doc.FindMember("start_point"); it != doc.MemberEnd() && it->value.IsArray() && it->value.Size() == 3) {
              const auto& a = it->value.GetArray();
              if(a[0].IsNumber() && a[1].IsNumber() && a[2].IsNumber())
                startPos = asset::Vec3{float(a[0].GetDouble()), float(a[1].GetDouble()), float(a[2].GetDouble())};
              }
            if(auto it = doc.FindMember("start_waypoint"); it != doc.MemberEnd() && it->value.IsString() && it->value.GetStringLength() > 0)
              startName.assign(it->value.GetString(), it->value.GetStringLength());
            if(auto it = doc.FindMember("waypoints"); it != doc.MemberEnd() && it->value.IsArray()) {
              for(const auto& wpVal : it->value.GetArray()) {
                if(!wpVal.IsObject())
                  continue;
                auto nIt = wpVal.FindMember("name");
                auto pIt = wpVal.FindMember("pos");
                if(nIt == wpVal.MemberEnd() || !nIt->value.IsString() || nIt->value.GetStringLength() == 0 ||
                   pIt == wpVal.MemberEnd() || !pIt->value.IsArray() || pIt->value.Size() != 3)
                  continue;
                const auto& pa = pIt->value.GetArray();
                if(!pa[0].IsNumber() || !pa[1].IsNumber() || !pa[2].IsNumber())
                  continue;
                auto wp = std::make_shared<asset::WayPoint>();
                wp->name     = std::string(nIt->value.GetString(), nIt->value.GetStringLength());
                wp->position = asset::Vec3{float(pa[0].GetDouble()), float(pa[1].GetDouble()), float(pa[2].GetDouble())};
                wp->direction = asset::Vec3{0.f, 0.f, 1.f};
                if(auto dIt = wpVal.FindMember("dir"); dIt != wpVal.MemberEnd() && dIt->value.IsArray() && dIt->value.Size() == 3) {
                  const auto& da = dIt->value.GetArray();
                  if(da[0].IsNumber() && da[1].IsNumber() && da[2].IsNumber())
                    wp->direction = asset::Vec3{float(da[0].GetDouble()), float(da[1].GetDouble()), float(da[2].GetDouble())};
                  }
                if(auto fpIt = wpVal.FindMember("free_point"); fpIt != wpVal.MemberEnd() && fpIt->value.IsBool())
                  wp->free_point = fpIt->value.GetBool();
                if(wp->name == startName)
                  startInWaypoints = true;
                data.waynet->points.push_back(std::move(wp));
                }
              }
            }
          }
      }

      if(!startInWaypoints) {
        auto wp = std::make_shared<asset::WayPoint>();
        wp->name       = startName;
        wp->position   = startPos;
        wp->direction  = asset::Vec3{0.f, 0.f, 1.f};
        wp->free_point = true;
        data.waynet->points.push_back(std::move(wp));
        }

      auto sp = std::make_shared<asset::VirtualObject>();
      sp->type     = asset::VirtualObjectType::zCVobStartpoint;
      sp->vob_name = startName;
      sp->position = startPos;
      sp->rotation = asset::Mat3{1,0,0, 0,1,0, 0,0,1};
      data.vobs.push_back(std::move(sp));

      // Optional warm point lights declared in standalone world.json ("lights": [{name, pos, range, color?}]).
      {
        std::ifstream f(dir / "world.json", std::ios::binary);
        if(f) {
          const std::string text{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
          rapidjson::Document doc;
          doc.Parse(text.data(), text.size());
          if(!doc.HasParseError() && doc.IsObject()) {
            if(auto it = doc.FindMember("lights"); it != doc.MemberEnd() && it->value.IsArray()) {
              uint32_t lightId = 0x71000000u;
              for(const auto& lVal : it->value.GetArray()) {
                if(!lVal.IsObject())
                  continue;
                auto pIt = lVal.FindMember("pos");
                if(pIt == lVal.MemberEnd() || !pIt->value.IsArray() || pIt->value.Size() != 3)
                  continue;
                const auto& pa = pIt->value.GetArray();
                if(!pa[0].IsNumber() || !pa[1].IsNumber() || !pa[2].IsNumber())
                  continue;
                auto lv = std::make_shared<asset::VLight>();
                lv->id          = lightId++;
                lv->type        = asset::VirtualObjectType::zCVobLight;
                lv->light_type  = asset::LightType::POINT;
                lv->is_static   = false;
                lv->on          = true;
                lv->quality     = asset::LightQuality::HIGH;
                lv->position    = asset::Vec3{float(pa[0].GetDouble()), float(pa[1].GetDouble()), float(pa[2].GetDouble())};
                lv->rotation    = asset::Mat3{1,0,0, 0,1,0, 0,0,1};
                lv->range       = 800.f;
                lv->color       = asset::Color{255, 196, 128, 255};
                if(auto nIt = lVal.FindMember("name"); nIt != lVal.MemberEnd() && nIt->value.IsString())
                  lv->vob_name.assign(nIt->value.GetString(), nIt->value.GetStringLength());
                if(auto rIt = lVal.FindMember("range"); rIt != lVal.MemberEnd() && rIt->value.IsNumber())
                  lv->range = std::max(100.f, float(rIt->value.GetDouble()));
                if(auto cIt = lVal.FindMember("color"); cIt != lVal.MemberEnd() && cIt->value.IsArray() && cIt->value.Size() >= 3) {
                  const auto& ca = cIt->value.GetArray();
                  if(ca[0].IsNumber() && ca[1].IsNumber() && ca[2].IsNumber())
                    lv->color = asset::Color{uint8_t(std::clamp(ca[0].GetInt(), 0, 255)),
                                             uint8_t(std::clamp(ca[1].GetInt(), 0, 255)),
                                             uint8_t(std::clamp(ca[2].GetInt(), 0, 255)), 255};
                  }
                const float r = lv->range;
                lv->bbox = asset::Aabb{
                  asset::Vec3{lv->position.x - r, lv->position.y - r, lv->position.z - r},
                  asset::Vec3{lv->position.x + r, lv->position.y + r, lv->position.z + r}
                  };
                data.vobs.push_back(std::move(lv));
                }
              }
            }
          }
      }
      }

    if(!data.waynet)
      data.waynet = std::make_shared<asset::WayNet>();
    mesh.name        = data.name.empty() ? std::string(name) : data.name;
    mesh.bbox        = data.bbox;
    result.triangles = loadedWorldTriangles(mesh, chunkTable);
    result.chunks    = manifest.chunks.size();
    worldMesh        = std::move(mesh);
    world            = std::move(data);
    if(chunks != nullptr)
      *chunks = std::move(chunkTable);
    result.replaced = true;
    }
  catch(const std::exception& error) {
    result.error = error.what();
    }
  result.readMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  return result;
  }

} // namespace

void loadWorld(WorldData::Data& world, asset::WorldMesh& worldMesh, std::string_view name, ChunkTable* chunks) {
  const bool catalogue = chunks!=nullptr;
  if(Resources::isStandaloneMode()) {
    std::filesystem::path standaloneDir;
    std::error_code ec;
    const auto extra = Resources::extraContentDirs();
    for(auto it = extra.rbegin(); it != extra.rend(); ++it) {
      const auto candidate = Resources::worldContentDir(*it, name);
      if(std::filesystem::is_regular_file(candidate / "world.json", ec)) {
        standaloneDir = candidate;
        break;
        }
      }
    const auto result = tryStandaloneWorldData(world, worldMesh, name, standaloneDir, chunks, catalogue);
    if(result.replaced) {
      Log::i("world standalone: \"", standaloneDir.string(), "\", ", result.triangles, " triangles, ",
             result.chunks, " chunks, ", result.readMs, " ms");
      return;
      }
    throw BaseStore::Error("standalone world " + std::string(name) + ": " + result.error);
    }

  const auto dir = Resources::worldBaseDir(name);
  const auto ownMeshes = Resources::meshReplacementFiles();
  // The catalogue start serves both streaming and non-streaming (-benchmark, OPENGOTHIC_STREAMING=0) loads
  // without stitching a whole WorldMesh (docs/landscape-plan.md, Д3, tasks 8–9).
  const auto result = tryWorldData(world,worldMesh,name,dir,Resources::worldOverrideDir(name),Resources::baseArchiveFiles(),
                                   &ownMeshes,chunks,catalogue);
  if(result.replaced) {
    if(Resources::contentCensus())
      Resources::contentCensus()->replaced(name,(Resources::worldContentDir("base",name)/"world.json").generic_string());
    Log::i("world base: \"",dir.string(),"\", ",result.triangles," triangles, ",
           result.chunks," chunks, ",result.readMs," ms");
    return;
    }
  if(Resources::contentCensus()) Resources::contentCensus()->missing(name,result.error);
  throw BaseStore::Error("world "+std::string(name)+": "+result.error);
  }

namespace {
bool readVobTreeLayer(Resources::VobTree& bundle, std::string_view filename) {
  const auto* layers=std::getenv("OPENGOTHIC_VOB_LAYERS");
  if(layers!=nullptr && std::string_view(layers)=="0")
    return false;
  const auto dirs = Resources::contentDirs();
  const auto separator=filename.find_last_of("/\\");
  auto name=std::filesystem::path(std::string(filename.substr(separator==std::string_view::npos ? 0 : separator+1)))
              .stem().string()+".json";
  for(auto& c:name) c=char(std::toupper(uint8_t(c)));
  const auto ownMeshes=Resources::meshReplacementFiles();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    const auto& content = *it;
    if(content.empty())
      continue;
    auto file=content/"vobtrees.d";
    try {
      if(!std::filesystem::is_directory(file))
        continue;
      for(const auto& entry:std::filesystem::directory_iterator(file)) {
        auto candidate=entry.path().filename().string();
        for(auto& c:candidate) c=char(std::toupper(uint8_t(c)));
        if(candidate!=name || !entry.is_regular_file()) continue;
        file=entry.path();
        const auto result=VobLayer::readTree(bundle,Resources::baseDir(),file,GameHost::inst().particleNameCheck(),content,&ownMeshes);
        if(result.errors.empty())
          return true;
        std::string errors;
        for(const auto& error:result.errors) {
          if(!errors.empty()) errors+="; ";
          errors+=error;
          }
        Log::e("vob tree: skipped ",errors);
        break;
        }
      }
    catch(const std::exception& error) {
      Log::e("vob tree: skipped ",file.string(),": ",error.what());
      }
    }
  return false;
  }
}

const std::vector<std::shared_ptr<asset::VirtualObject>>* loadVobBundle(std::string_view name) {
  return Resources::loadVobBundle(name,readVobTreeLayer);
  }

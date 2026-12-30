#include "worldbase.h"

#include "worldchunkcatalogue.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"
#include "world/voblayer.h"
#include "utils/ascii.h"
#include "loadprobe.h"
#include "resources.h"
#include "world/entitysimulation.h"
#include "settings.h"
#include "contentcensus.h"

#include <Tempest/Log>

#include <rapidjson/document.h>
#include <algorithm>
#include <fstream>
#include <optional>
#include <chrono>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <cstdlib>

using Tempest::Log;

namespace {
// NW_2_OW_ORETRAIL minus START_OW_ORETRAIL in the original bases. Keep the
// frame fixed even when a mod moves one of the triggers or removes it.
const WorldRegions::Region regions[] = {
  {"NEWWORLD.ZEN", {0.f,0.f,0.f}},
  {"OLDWORLD.ZEN", {30696.4355f-6660.63916f,5042.47754f-6519.19287f,-46101.5898f-41072.2461f}},
  };

std::filesystem::path cookedWorldDir(std::string_view name, const std::filesystem::path& dir,
                                     const std::filesystem::path& overrides) {
  if(!overrides.empty() || std::filesystem::exists(dir/"chunks.wci"))
    return {};
  const auto fingerprint = Resources::selectedBaseFingerprint();
  if(fingerprint.empty() || dir!=Resources::worldBaseDir(name))
    return {};
  return BaseStore::worldCachePath(fingerprint)/dir.filename();
  }

std::filesystem::path geometryOverride(const WorldCellManifest& manifest,const std::filesystem::path& dir,bool paired) {
  // A VOB-only directory must not shadow the base's cooked set.
  if(!dir.empty()) {
    if(paired)
      return dir.parent_path()/"oretrail"/std::filesystem::path(manifest.source.world).stem();
    std::error_code ec;
    if(std::filesystem::is_regular_file(dir/"chunks.wci",ec))
      return dir;
    for(const auto& chunk:manifest.chunks)
      if(std::filesystem::exists(dir/chunk,ec))
        return dir;
    }
  return {};
  }
}

// A single transition owns the decoded files. Resolve resource paths before
// launching the worker. Layer scripts, engine settings and the content census
// stay on the normal world loading path.
struct PreparedWorld {
  struct Region {
    std::filesystem::path dir, edits, cache;
    WorldData::Data data;
    asset::WorldMesh mesh;
    ChunkTable chunks;

    explicit Region(std::string_view name)
      :dir(Resources::worldBaseDir(name)),edits(Resources::worldOverrideDir(name)),
       cache(cookedWorldDir(name,dir,{})) {}

    void read(bool paired) {
      const auto manifest=readWorldChunkManifest(dir);
      data=WorldData::read(dir,edits);
      const auto geometry=geometryOverride(manifest,edits,paired);
      mesh=startWorldChunks(dir,geometry,manifest,chunks,true,geometry.empty() ? cache : std::filesystem::path{},paired);
      }

    bool matches(const std::filesystem::path& base,const std::filesystem::path& overrides,
                 const WorldChunkSource& source) const {
      return dir==base && edits==overrides && data.source.world==source.world &&
             data.source.size==source.size && data.source.crc32==source.crc32;
      }
    };
  Region home;
  std::optional<Region> other;

  PreparedWorld(std::string_view name,bool paired):home(name) {
    if(paired)
      other.emplace(WorldRegions::neighbour(*WorldRegions::find(name)).world);
    }
  };

std::future<std::shared_ptr<PreparedWorld>> prepareWorld(std::string_view name,bool paired) {
  auto files=std::make_shared<PreparedWorld>(name,paired);
  return std::async(std::launch::async,[files] {
    files->home.read(files->other.has_value());
    if(files->other) files->other->read(true);
    return files;
    });
  }

std::span<const WorldRegions::Region> WorldRegions::all() {
  return regions;
  }

const WorldRegions::Region& WorldRegions::addon() {
  // 34 whole 64 m cells east, five north. Check every source cell before joining.
  static const Region region{"ADDONWORLD.ZEN",{217600.f,0.f,32000.f}};
  return region;
  }

bool WorldRegions::isAddon(std::string_view world) {
  world.remove_prefix(world.find_last_of("/\\")+1);
  return std::ranges::equal(world,addon().world,{},GothicText::asciiUpper,GothicText::asciiUpper);
  }

const WorldRegions::Region* WorldRegions::find(std::string_view world) {
  if(auto sep=world.find_last_of("/\\");sep!=std::string_view::npos)
    world.remove_prefix(sep+1);
  for(auto& r:regions)
    if(std::equal(world.begin(),world.end(),r.world.begin(),r.world.end(),
                  [](char c,char expected) { return GothicText::asciiUpper(c)==expected; }))
      return &r;
  return nullptr;
  }

const WorldRegions::Portal* WorldRegions::portal(std::string_view from,std::string_view to) const {
  const auto same=[](std::string_view file,std::string_view expected) {
    file.remove_prefix(file.find_last_of("/\\")+1);
    return std::ranges::equal(file,expected,{},GothicText::asciiUpper,GothicText::asciiUpper);
    };
  for(const auto& p:portals)
    if(same(from,p.from) && same(to,p.to))
      return &p;
  return nullptr;
  }

static rapidjson::Document regionalData(const char* name,std::string_view defaults) {
  const auto content=Resources::worldOverrideDir(regions[0].world);
  const auto path=content.parent_path()/"oretrail"/name;
  rapidjson::Document data;
  if(!content.empty() && std::filesystem::exists(path)) {
    std::ifstream file(path,std::ios::binary);
    if(!file) throw std::runtime_error("Cannot read "+path.string());
    const std::string text(std::istreambuf_iterator<char>{file},{});
    data.Parse(text.data(),text.size());
    } else {
    data.Parse(defaults.data(),defaults.size());
    }
  if(data.HasParseError())
    throw std::runtime_error("Invalid regional JSON in "+path.string());
  return data;
  }

WorldRegions::WorldRegions(std::string_view defaults,std::string_view connections,bool legacyAddon) {
  if(Resources::isStandaloneMode())
    throw std::runtime_error("Shared regions require the Gothic II base");
  const auto links=regionalData("regional-routes.json",connections);
  if(!links.IsObject() || !links.HasMember("southWorld") || !links["southWorld"].IsString() ||
     !links.HasMember("routes") || !links["routes"].IsArray())
    throw std::runtime_error("Invalid regional boundary");
  // Older pass overrides contain only the road geometry and boundary.
  rapidjson::Document stock;
  if(!links.HasMember("portals") || !links.HasMember("ocean"))
    stock.Parse(connections.data(),connections.size());
  // v2 slots store NPC and object heights in the pre-ocean coordinate frame.
  const auto& water=links.HasMember("ocean") ? links : stock;
  if(!legacyAddon && water.IsObject() && water.HasMember("ocean")) {
    const auto& sea=water["ocean"];
    if(!sea.IsObject() || !sea.HasMember("level") || !sea["level"].IsNumber() ||
       !sea.HasMember("addonLevel") || !sea["addonLevel"].IsNumber() ||
       !sea.HasMember("sheets") || !sea["sheets"].IsArray())
      throw std::runtime_error("Invalid regional ocean");
    const auto level=sea["level"].GetFloat();
    for(const auto& row:sea["sheets"].GetArray()) {
      if(!row.IsArray() || row.Size()!=4)
        throw std::runtime_error("Invalid ocean bounds");
      for(const auto& v:row.GetArray())
        if(!v.IsInt() || std::abs(v.GetDouble())>500000)
          throw std::runtime_error("Invalid ocean coordinate");
      // Slightly tuck the extension below overlapping native water faces.
      OceanPatch patch{row[0].GetFloat(),row[1].GetFloat(),row[2].GetFloat(),row[3].GetFloat(),level-2.f};
      if(patch.x0>=patch.x1 || patch.z0>=patch.z1)
        throw std::runtime_error("Empty ocean sheet");
      for(const auto& other:ocean)
        if(other.x0<patch.x1 && other.x1>patch.x0 && other.z0<patch.z1 && other.z1>patch.z0)
          throw std::runtime_error("Overlapping ocean sheets");
      ocean.push_back(patch);
      }
    if(hasOcean())
      island.origin.y=level-sea["addonLevel"].GetFloat();
    }
  const auto& policy=links.HasMember("portals") ? links : stock;
  if(policy.IsObject() && policy.HasMember("portals")) {
    if(!policy["portals"].IsArray()) throw std::runtime_error("Invalid regional portal list");
    for(const auto& row:policy["portals"].GetArray()) {
      for(const auto key:{"from","to","entry"})
        if(!row.IsObject() || !row.HasMember(key) || !row[key].IsString() || !row[key].GetStringLength())
          throw std::runtime_error("Invalid regional portal endpoint");
      if(portal(row["from"].GetString(),row["to"].GetString()))
        throw std::runtime_error("Duplicate regional portal");
      portals.push_back({row["from"].GetString(),row["to"].GetString(),row["entry"].GetString()});
      }
    }
  const auto coordinate=[](const rapidjson::Value& row,const char* key) {
    if(!row.HasMember(key) || !row[key].IsInt())
      throw std::runtime_error("Invalid regional boundary coordinate");
    return float(row[key].GetInt());
    };
  south=find(links["southWorld"].GetString());
  boundaryZ=coordinate(links,"boundaryZ");
  margin=coordinate(links,"margin");
  if(!south || margin<0) throw std::runtime_error("Invalid regional boundary policy");
  for(const auto& link:links["routes"].GetArray()) {
    if(!link.IsObject() || !link.HasMember("points") || !link["points"].IsArray() ||
       !link.HasMember("requiresMine") || !link["requiresMine"].IsBool())
      throw std::runtime_error("Invalid regional route");
    const auto text=[&](const char* field) {
      if(!link.HasMember(field) || !link[field].IsString() || !link[field].GetStringLength())
        throw std::runtime_error("Invalid regional waypoint name");
      return std::string(link[field].GetString(),link[field].GetStringLength());
      };
    auto& route=routes.emplace_back();
    route.centerX=coordinate(link,"centerX");
    route.halfWidth=coordinate(link,"halfWidth");
    route.halfDepth=coordinate(link,"halfDepth");
    if(route.halfWidth<=0 || route.halfDepth<=margin)
      throw std::runtime_error("Invalid regional entry bounds");
    route.northEntry=text("northEntry");
    route.southEntry=text("southEntry");
    route.northTrigger=text("northTrigger");
    route.southTrigger=text("southTrigger");
    route.start=text("start");
    route.end=text("end");
    route.prefix=text("prefix");
    route.requiresMine=link["requiresMine"].GetBool();
    for(const auto& point:link["points"].GetArray()) {
      if(!point.IsArray() || point.Size()!=3 || !point[0].IsInt() || !point[1].IsInt() || !point[2].IsInt())
        throw std::runtime_error("Invalid regional waypoint coordinates");
      route.points.push_back({float(point[0].GetInt()),float(point[1].GetInt()),float(point[2].GetInt())});
      }
    }
  const auto groups=regionalData("regional-npcs.json",defaults);
  if(!groups.IsArray()) throw std::runtime_error("Expected regional NPC groups");
  std::unordered_set<std::string> seen;
  const auto addGroup=[&](const rapidjson::Value& group,bool addonOnly) {
    if(!group.IsObject() || !group.HasMember("variants") || !group["variants"].IsArray() ||
       group["variants"].Size()<2 || !group.HasMember("routine") || !group["routine"].IsString())
      throw std::runtime_error("Invalid regional NPC identity group");
    if(group.HasMember("addon") && !group["addon"].IsBool())
      throw std::runtime_error("Invalid regional NPC addon flag");
    const bool addonGroup=group.HasMember("addon") && group["addon"].GetBool();
    if(addonOnly && !addonGroup) return;
    const std::string_view policy(group["routine"].GetString(),group["routine"].GetStringLength());
    if(policy!="requested" && policy!="keep")
      throw std::runtime_error("Unknown regional routine policy");
    auto& identity=identities.emplace_back();
    identity.requestedRoutine=policy=="requested";
    identity.addon=addonGroup;
    for(const auto& id:group["variants"].GetArray()) {
      if(!id.IsString() || !id.GetStringLength() || !seen.emplace(id.GetString(),id.GetStringLength()).second)
        throw std::runtime_error("Invalid or duplicate regional NPC variant");
      identity.variants.emplace_back(id.GetString(),id.GetStringLength());
      }
    };
  bool hasAddonPolicy=false;
  for(const auto& group:groups.GetArray()) {
    addGroup(group,false);
    hasAddonPolicy|=group.HasMember("addon");
    }
  // Old pass overrides predate the island. Preserve their groups and add
  // only the missing island identities from the package.
  if(!hasAddonPolicy) {
    rapidjson::Document stockGroups;
    stockGroups.Parse(defaults.data(),defaults.size());
    if(!stockGroups.IsArray()) throw std::runtime_error("Expected stock regional NPC groups");
    for(const auto& group:stockGroups.GetArray())
      addGroup(group,true);
    }

  const auto indexRegion=[](const Region& r,auto& cells) {
    const auto dir = Resources::worldBaseDir(r.world);
    if(dir.empty())
      throw std::runtime_error("No base for "+std::string(r.world));
    const auto manifest = readWorldChunkManifest(dir);
    if(manifest.source.world!=r.world || manifest.chunkSize!=ChunkId::Size || manifest.cells.empty())
      throw std::runtime_error("Incompatible regional grid for "+std::string(r.world));

    // Translating a local tile by a fractional number of cells covers
    // both neighbours on that axis, including south of the origin.
    const auto offset = ChunkId::fromPosition(r.origin.x,r.origin.z);
    const int nx = std::fmod(r.origin.x,ChunkId::Size)==0 ? 1 : 2;
    const int nz = std::fmod(r.origin.z,ChunkId::Size)==0 ? 1 : 2;
    for(size_t i=0;i<manifest.cells.size();++i) {
      const auto id = manifest.cells[i].id;
      for(int x=0;x<nx;++x)
        for(int z=0;z<nz;++z) {
          const int64_t gx = int64_t(id.x)+offset.x+x;
          const int64_t gz = int64_t(id.z)+offset.z+z;
          if(gx<INT32_MIN || gx>INT32_MAX || gz<INT32_MIN || gz>INT32_MAX)
            throw std::runtime_error("Shared cell out of range for "+std::string(r.world));
          cells[{int32_t(gx),int32_t(gz)}].push_back({&r,id,i});
          }
      }
    };
  for(const auto& r:regions)
    indexRegion(r,grid);

  if(!portal(regions[0].world,addon().world) || !portal(addon().world,regions[0].world))
    return;
  const auto dir=Resources::worldBaseDir(addon().world);
  if(dir.empty() || !std::filesystem::is_regular_file(dir/"world.json"))
    return;
  decltype(grid) extra;
  try {
    indexRegion(island,extra);
    }
  catch(const std::runtime_error& e) {
    Log::e("Portal region unavailable: ",e.what());
    return;
    }
  for(const auto& cell:extra)
    if(grid.contains(cell.first))
      return;
  grid.merge(extra);
  addonDisjoint=true;
  }

bool WorldRegions::overOcean(const Tempest::Vec3& global) const {
  for(const auto& p:ocean)
    if(global.x>=p.x0 && global.x<=p.x1 && global.z>=p.z0 && global.z<=p.z1)
      return true;
  return false;
  }

std::vector<OceanPatch> WorldRegions::oceanIn(const Region& frame) const {
  auto sheets=ocean;
  for(auto& patch:sheets) {
    patch.x0-=frame.origin.x;
    patch.x1-=frame.origin.x;
    patch.z0-=frame.origin.z;
    patch.z1-=frame.origin.z;
    patch.y-=frame.origin.y;
    }
  return sheets;
  }

std::string_view WorldRegions::storyAt(Tempest::Vec3 global,std::string_view current) const {
  const float distance=global.z-boundaryZ;
  if(std::abs(distance)<margin) return current;
  return distance<0 ? south->world : neighbour(*south).world;
  }

std::string_view WorldRegions::entryAt(Tempest::Vec3 global,std::string_view next,bool mine) const {
  for(const auto& route:routes)
    if((mine || !route.requiresMine) && std::abs(global.x-route.centerX)<route.halfWidth &&
       std::abs(global.z-boundaryZ)<route.halfDepth)
      return find(next)==south ? route.southEntry : route.northEntry;
  return {};
  }

bool WorldRegions::replacesPortal(std::string_view destination,std::string_view trigger,
                                  std::string_view entrance,bool mine) const {
  const auto* to=find(destination);
  if(!to) return false;
  for(const auto& route:routes)
    if((mine || !route.requiresMine) && trigger==(to==south ? route.southTrigger : route.northTrigger) &&
       entrance==(to==south ? route.southEntry : route.northEntry))
      return true;
  return false;
  }

std::span<const WorldRegions::Source> WorldRegions::sources(ChunkId global) const {
  auto it = grid.find({global.x,global.z});
  if(it==grid.end())
    return {};
  return it->second;
  }

const WorldRegions::Source* WorldRegions::sourceAt(const Region& region, const Tempest::Vec3& global) const {
  const auto inGrid=[](float p) {
    return p>=double(INT32_MIN)*ChunkId::Size && p<(double(INT32_MAX)+1)*ChunkId::Size;
    };
  if(!inGrid(global.x) || !inGrid(global.z))
    return nullptr;
  // Compare in the shared frame. Subtracting the origin first can round a
  // point across an exact tile boundary in the Valley.
  const auto inside=[](float p,float origin,int32_t id) {
    return p>=origin+float(id)*ChunkId::Size && p<origin+(float(id)+1.f)*ChunkId::Size;
    };
  for(auto& source:sources(ChunkId::fromPosition(global.x,global.z)))
    if(source.region->world==region.world && inside(global.x,source.region->origin.x,source.local.x) &&
       inside(global.z,source.region->origin.z,source.local.z))
      return &source;
  return nullptr;
  }

const WorldRegions::Region& WorldRegions::neighbour(const Region& active) {
  return active.world==regions[0].world ? regions[1] : regions[0];
  }

asset::WorldMesh WorldRegions::openNeighbour(const Region& active,ChunkTable& table,Tempest::Vec3& shift,PreparedWorld* prepared) const {
  return openRegion(active,neighbour(active),table,shift,prepared);
  }

asset::WorldMesh WorldRegions::openAddon(const Region& active,ChunkTable& table,Tempest::Vec3& shift) const {
  if(!addonFits()) throw std::runtime_error("Missing or overlapping addon grid");
  return openRegion(active,island,table,shift,nullptr);
  }

asset::WorldMesh WorldRegions::openRegion(const Region& active,const Region& other,ChunkTable& table,
                                         Tempest::Vec3& shift,PreparedWorld* prepared) const {
  const auto dir=Resources::worldBaseDir(other.world);
  const auto manifest=readWorldChunkManifest(dir);
  const auto edits=Resources::worldOverrideDir(other.world);
  asset::WorldMesh mesh;
  if(prepared && prepared->other && prepared->other->matches(dir,edits,manifest.source)) {
    table=std::move(prepared->other->chunks);
    mesh=std::move(prepared->other->mesh);
    } else {
    const auto overrides=geometryOverride(manifest,edits,other.world!=addon().world);
    mesh=startWorldChunks(dir,overrides,manifest,table,true,cookedWorldDir(other.world,dir,overrides),true);
    }
  for(size_t i=0;i<table.entries.size();++i) {
    const auto id=table.entries[i].id;
    const Tempest::Vec3 center((float(id.x)+0.5f)*ChunkId::Size,0,(float(id.z)+0.5f)*ChunkId::Size);
    const auto* source=sourceAt(other,other.toGlobal(center));
    if(!source || source->index!=i || source->local!=id)
      throw std::runtime_error("Regional catalogue differs from the shared grid");
    }
  table.source->cooked().configureClusterLod(!Settings::has("INTERNAL","clusterLod") ||
                                             Settings::getI("INTERNAL","clusterLod")!=0);
  shift=other.origin-active.origin;
  Log::i("[region-stream] active=",std::string(active.world)," neighbour=",std::string(other.world),
         " cells=",table.entries.size()," delta_cm=",shift.x,",",shift.y,",",shift.z);
  return mesh;
  }

static WorldRegions::Passages readPair(const std::filesystem::path& root) {
  // The original 64-byte pair has a closed mine. Prefix the new format so a
  // truncated record cannot be mistaken for the original pair.
  std::ifstream file(root/"pair.sha256",std::ios::binary|std::ios::ate);
  const bool mine=file.tellg()!=64;
  file.seekg(0);
  char tag[4];
  if(mine && (!file.read(tag,sizeof(tag)) || std::string_view(tag,sizeof(tag))!="MINE"))
    throw std::runtime_error("Missing or unknown regional terrain pair");
  WorldRegions::Passages pair{true,mine};
  for(auto& digest:pair.indexes)
    if(!file.read(reinterpret_cast<char*>(digest.data()),std::streamsize(digest.size())))
      throw std::runtime_error("Incomplete regional terrain pair");
  if(file.peek()!=std::char_traits<char>::eof())
    throw std::runtime_error("Invalid regional terrain pair");
  return pair;
  }

WorldRegions::Passages WorldRegions::installedPassages() {
  const auto dir=Resources::worldOverrideDir(regions[0].world);
  if(dir.empty() || !std::filesystem::exists(dir.parent_path()/"oretrail"))
    return {};
  return readPair(dir.parent_path()/"oretrail");
  }

WorldRegions::Passages WorldRegions::passages(const ChunkTable& active,const ChunkTable& neighbour) {
  const auto* a=active.source->cooked().cookedSet();
  const auto* b=neighbour.source->cooked().cookedSet();
  if(!a || !b)
    throw std::runtime_error("Regional terrain requires two cooked catalogues");
  const auto root=a->overrideDir.parent_path();
  if(root.filename()!="oretrail" && b->overrideDir.parent_path().filename()!="oretrail")
    return {};
  if(find(a->source.world)==&regions[1])
    std::swap(a,b);
  const auto pair=readPair(root);
  if(a->overrideDir.parent_path()!=b->overrideDir.parent_path() ||
     a->indexSha256!=pair.indexes[0] || b->indexSha256!=pair.indexes[1])
    throw std::runtime_error("Ore trail catalogues do not match the cooked pair");
  return pair;
  }

namespace {
void applyWorldLayers(WorldData::Data& data,const WorldChunkSource& source,
                      const std::filesystem::path& dir,const std::filesystem::path& overrideDir,
                      const std::map<std::string,std::filesystem::path>* ownMeshes) {
  if(data.source.world!=source.world || data.source.size!=source.size || data.source.crc32!=source.crc32)
    throw std::runtime_error("world data source differs from world.json");
  VobLayer::apply(data,dir,overrideDir,GameHost::inst().particleNameCheck(),ownMeshes);
  for(const auto& extraRoot : Resources::extraContentDirs()) {
    const auto extraWorld = Resources::worldContentDir(extraRoot,source.world);
    if(!extraWorld.empty() && extraWorld!=overrideDir)
      VobLayer::apply(data,dir,extraWorld,GameHost::inst().particleNameCheck(),ownMeshes);
    }
  }

bool regionalObject(const WorldEntities::SceneEntry& row) {
  using WorldEntities::Role;
  if(row.role==Role::Model || row.role==Role::Scenery)
    return row.visual && row.visual->type!=asset::VisualType::PARTICLE_EFFECT &&
           (row.visual->type!=asset::VisualType::DECAL || row.facing==asset::SpriteAlignment::NONE);
  return row.interactive() || row.role==Role::Platform || row.role==Role::Pickup;
  }

void connectPassages(asset::WayNet& net,const WorldRegions::Region& active,bool mine,
                     std::span<const WorldRegions::Route> routes,std::unordered_set<std::string>& names) {
  const auto endpoint=[&](std::string_view name) {
    for(auto& wp:net.points)
      if(wp->name==name)
        return wp;
    throw std::runtime_error("Missing regional waypoint "+std::string(name));
    };
  for(const auto& route:routes) {
    if(route.requiresMine && !mine) continue;
    auto prev=endpoint(route.start);
    size_t i=0;
    for(const auto& global:route.points) {
      auto wp=std::make_shared<asset::WayPoint>();
      const auto pos=active.toLocal(global);
      // Height adjustment casts down from the waypoint. Start above the
      // highest rail or sloping road surface but below the tunnel roof.
      wp->position={pos.x,pos.y+85.f,pos.z};
      wp->direction={0,0,-1};
      wp->name=route.prefix+std::to_string(++i);
      if(!names.emplace(wp->name).second)
        throw std::runtime_error("Duplicate regional waypoint "+wp->name);
      net.points.push_back(wp);
      net.edges.emplace_back(prev,wp);
      prev=wp;
      }
    net.edges.emplace_back(prev,endpoint(route.end));
    }
  }
}

std::vector<std::shared_ptr<WorldEntities::SceneEntry>> WorldRegions::neighbourObjects(
    const Region& active,WorldData::Data& local,Passages passages,
    const WorldEntities::Catalogue& catalogue,WorldEntities::Mechanisms& mechanisms,
    WorldData::Data* rooms,PreparedWorld* prepared) const {
  return regionObjects(active,neighbour(active),local,passages,catalogue,mechanisms,rooms,prepared);
  }

std::vector<std::shared_ptr<WorldEntities::SceneEntry>> WorldRegions::addonObjects(
    const Region& active,WorldData::Data& local,const WorldEntities::Catalogue& catalogue,
    WorldEntities::Mechanisms& mechanisms,WorldData::Data* rooms) const {
  if(!addonFits()) throw std::runtime_error("Missing or overlapping addon grid");
  return regionObjects(active,island,local,{},catalogue,mechanisms,rooms,nullptr);
  }

std::vector<std::shared_ptr<WorldEntities::SceneEntry>> WorldRegions::regionObjects(
    const Region& active,const Region& other,WorldData::Data& local,Passages passages,
    const WorldEntities::Catalogue& catalogue,WorldEntities::Mechanisms& mechanisms,
    WorldData::Data* rooms,PreparedWorld* prepared) const {
  using namespace WorldEntities;
  const bool island=other.world==addon().world;
  const bool joined=island || passages.oreTrail;
  const auto shift=other.origin-active.origin;
  const auto dir=Resources::worldBaseDir(other.world);
  const auto edits=Resources::worldOverrideDir(other.world);
  const auto meshes=Resources::meshReplacementFiles();
  const auto manifest=readWorldChunkManifest(dir);
  auto data=prepared && prepared->other && prepared->other->matches(dir,edits,manifest.source) ?
            std::move(prepared->other->data) : WorldData::read(dir,edits);
  applyWorldLayers(data,manifest.source,dir,edits,&meshes);

  if(rooms) {
    rooms->bsp=std::move(data.bsp);
    rooms->rooms=std::move(data.rooms);
    }

  // The scene stores the role. The component blocks distinguish free points
  // from player starts, one-shot effects from ambience and external exits.
  auto definitions=readMechanisms(catalogue,manifest);
  std::unordered_set<std::string> selected;
  if(joined) {
    const auto* entrance=island ? portal(regions[0].world,other.world) : nullptr;
    for(const auto& block:catalogue.blocks()) {
      if(block.kind!=Kind::Start && block.kind!=Kind::Sound) continue;
      for(const auto& part:catalogue.read(block.kind,block.cell)) {
        const auto& key=catalogue.identities()[part.entity].key;
        if(const auto* point=std::get_if<Start>(&part.value)) {
          if(point->freePoint || (entrance && point->name==entrance->entry)) selected.insert(key.path);
          }
        else if(const auto* sound=std::get_if<Sound>(&part.value)) {
          if(!sound->enabled && !sound->name.empty() && sound->alternate.empty() &&
             sound->mode==uint8_t(asset::SoundMode::ONCE)) selected.insert(key.path);
          }
        }
      }
    for(const auto& [key,record]:definitions)
      if(const auto& signal=record.signal; signal && signal->type==Signal::Level &&
         (island || !replacesPortal(signal->destination,signal->name,signal->entrance,passages.mine)))
        selected.insert(key.path);
    }
  std::unordered_set<uint32_t> ids;
  for(const auto& entry:local.scene)
    ids.insert(entry->handle);
  const auto translate=[&](asset::Vec3& p) {
    p.x+=shift.x;
    p.y+=shift.y;
    p.z+=shift.z;
    };
  // Layer entities bypass the catalogue. Keep their source keys for script bindings.
  for(auto& placement:data.authored) {
    translate(placement.world.position);
    local.authored.emplace_back(std::move(placement));
    }
  const auto scope=[&](std::string& name) {
    if(!name.empty())
      name=std::string(other.world)+"/"+name;
    };
  if(joined) {
    if(!data.waynet || !local.waynet)
      throw std::runtime_error("Regional navigation requires both waynets");
    auto& net=*local.waynet;
    std::unordered_set<std::string> names;
    for(auto& wp:net.points)
      names.emplace(wp->name);
    for(auto& wp:data.waynet->points) {
      // The unqualified player start and graveyard belong to the starting map.
      if(wp->name=="START" || wp->name=="TOT")
        scope(wp->name);
      if(!names.emplace(wp->name).second)
        throw std::runtime_error("Ambiguous regional waypoint "+wp->name);
      translate(wp->position);
      net.points.push_back(wp);
      }
    net.edges.insert(net.edges.end(),data.waynet->edges.begin(),data.waynet->edges.end());
    if(!island) connectPassages(net,active,passages.mine,routes,names);
    Log::i("[region-stream] waypoints=",net.points.size()," edges=",net.edges.size()," mine=",passages.mine);
    }
  decltype(data.scene) objects;
  std::vector<uint32_t> parents(data.scene.size(),NoParent);
  for(size_t i=0;i<data.scene.size();++i) {
    auto& row=*data.scene[i];
    // Positions are absolute. Keep descendants of skipped rows attached to
    // their nearest surviving ancestor in the parent-first installation order.
    if(row.parent!=NoParent && row.parent>=i)
      throw std::runtime_error(row.placement.path+": invalid regional parent");
    row.parent=row.parent==NoParent ? NoParent : parents[row.parent];
    parents[i]=row.parent;
    const bool event=joined && (row.role==Role::Emitter || row.role==Role::Camera ||
                     row.role==Role::Damage || row.role==Role::Quake ||
                     (row.role>=Role::Control && row.role<=Role::Script) || selected.contains(row.placement.path));
    if(!regionalObject(row) && !event) continue;
    // The old two-region layer handles use the high bit and both parities.
    // Allocate transient addon handles from the scene order, including layer rows.
    if(island) {
      if(i>=AddonId) throw std::runtime_error("Addon scene is too large");
      row.handle=AddonId|uint32_t(i);
      }
    else if(VobLayer::isAdded(row)) row.handle|=1u;
    else if(row.handle<NeighbourId) row.handle|=NeighbourId;
    else throw std::runtime_error("Regional object handle out of range");
    if(row.handle==UINT32_MAX || !ids.insert(row.handle).second)
      throw std::runtime_error("Conflicting regional object handle "+std::to_string(row.handle));
    translate(row.position);
    translate(row.bounds.min);
    translate(row.bounds.max);
    if((event && row.role!=Role::Point) || row.role==Role::Platform)
      scope(row.name);
    if(row.action) {
      scope(row.action->target);
      scope(row.action->failure);
      for(auto& input:row.action->inputs) scope(input);
      for(auto& target:row.action->targets) scope(target.name);
      }
    if(auto record=definitions.extract(row.placement)) {
      auto& m=record.mapped();
      if(m.interaction) scope(m.interaction->target);
      if(m.signal) {
        scope(m.signal->name);
        scope(m.signal->target);
        }
      if(m.motion)
        for(auto& frame:m.motion->frames)
          translate(frame.position);
      if(!mechanisms.insert(std::move(record)).inserted)
        throw std::runtime_error(row.placement.path+": duplicate regional mechanism");
      }
    parents[i]=uint32_t(objects.size());
    objects.emplace_back(std::move(data.scene[i]));
    }
  Log::i("[region-stream] objects=",objects.size()," source=",std::string(other.world));
  return objects;
  }

WorldBaseResult tryWorldData(WorldData::Data& world, asset::WorldMesh& worldMesh,
                            std::string_view name, const std::filesystem::path& dir,
                            const std::filesystem::path& overrideDir,
                            const std::vector<std::pair<std::string,uintmax_t>>& baseArchives,
                            const std::map<std::string,std::filesystem::path>* ownMeshes,
                            ChunkTable* chunks, bool catalogue, bool paired, PreparedWorld* prepared) {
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
    for(const char* required:{"scene.json","waynet.json","sectors.json","bsp.bin","rooms.bin"})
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
    const bool reuse=prepared && chunks && catalogue && paired==prepared->other.has_value() &&
                     prepared->home.matches(dir,overrideDir,manifest.source);
    auto data = reuse ? std::move(prepared->home.data) : WorldData::read(dir,overrideDir);
    data.physicsStreaming=manifest.physicsStreaming;
    if(LoadProbe::enabled())
      LoadProbe::mark("world_data_read",LoadProbe::msSince(probeT),
                      "placements="+std::to_string(data.scene.size())+" waypoints="+std::to_string(data.waynet ? data.waynet->points.size() : 0));
    if(data.source.world!=manifest.source.world || data.source.size!=manifest.source.size ||
       data.source.crc32!=manifest.source.crc32)
      throw std::runtime_error("world data source differs from world.json");
    if(!data.waynet)
      throw std::runtime_error("world waynet missing");
    probeT = LoadProbe::now();
    applyWorldLayers(data,manifest.source,dir,overrideDir,ownMeshes);
    if(LoadProbe::enabled())
      LoadProbe::mark("voblayer",LoadProbe::msSince(probeT));
    ChunkTable chunkTable;
    probeT = LoadProbe::now();
    asset::WorldMesh mesh;
    if(reuse) {
      mesh=std::move(prepared->home.mesh);
      chunkTable=std::move(prepared->home.chunks);
      Log::i("[portal] reused world data and landscape for ",manifest.source.world);
      } else {
      const auto chunkOverrideDir=geometryOverride(manifest,overrideDir,paired);
      const auto cookedDir=catalogue ? cookedWorldDir(name,dir,chunkOverrideDir) : std::filesystem::path{};
      mesh = chunks==nullptr ? readWorldChunks(dir,chunkOverrideDir) :
                               startWorldChunks(dir,chunkOverrideDir,manifest,chunkTable,catalogue,cookedDir);
      }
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
    for(const char* required : {"scene.json", "waynet.json", "sectors.json", "bsp.bin", "rooms.bin"}) {
      if(!std::filesystem::is_regular_file(dir / required)) {
        hasFullData = false;
        break;
        }
      }
    if(hasFullData) {
      data = WorldData::read(dir, {});
      } else {
      data.source = manifest.source;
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
            if(auto provider=doc.FindMember("provider");provider!=doc.MemberEnd()) {
              if(!provider->value.IsString()) throw std::runtime_error("invalid world provider");
              data.authored=WorldEntities::readStandalone(dir,provider->value.GetString());
              if(std::filesystem::exists(dir/"entities/index.bin") || std::filesystem::exists(dir/"entities/components.wca"))
                WorldEntities::Simulation::loadCatalogue(dir,manifest)->applyTo(data.authored);
              }
            else if(doc.HasMember("objects") || doc.HasMember("sounds") || doc.HasMember("lights"))
              throw std::runtime_error("component placements require a world provider");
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

      if(data.authored.empty()) {
        auto& start=data.authored.emplace_back();
        start.key=WorldEntities::Key::placed(data.source.world,"standalone","start");
        start.world.position=startPos;
        start.bounds={startPos,startPos};
        start.components.emplace_back(WorldEntities::Start{startName});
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

void loadWorld(WorldData::Data& world, asset::WorldMesh& worldMesh, std::string_view name, ChunkTable* chunks, bool paired, PreparedWorld* prepared) {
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
  // The catalogue start serves both streaming and non-streaming (-benchmark, JIVAT_STREAMING=0) loads
  // without stitching a whole WorldMesh (docs/landscape-plan.md, Д3, tasks 8–9).
  const auto result = tryWorldData(world,worldMesh,name,dir,Resources::worldOverrideDir(name),Resources::baseArchiveFiles(),
                                   &ownMeshes,chunks,catalogue,paired,prepared);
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
bool readAttachmentLayer(WorldData::AttachmentGroup& group, std::string_view filename) {
  const auto* layers=std::getenv("JIVAT_VOB_LAYERS");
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
        const auto result=VobLayer::readGroup(group,Resources::baseDir(),file,GameHost::inst().particleNameCheck(),content,&ownMeshes);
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

std::shared_ptr<const WorldData::AttachmentGroup> loadAttachments(std::string_view name) {
  return Resources::loadAttachments(name,readAttachmentLayer);
  }

// The catalogue start (docs/landscape-plan.md, Д3, task 8; worldchunkcatalogue.h): with streaming on and a cooked
// set the world load reads no GLB and stitches nothing, and gives what the stitched start gives.
//   - On the cooked chunk contract's fixtures, the strip with its edits, the synthetic cloth world with its three
//     edits and the base's NEWWORLD cooked into a scratch copy (hard links; the base is never written): the
//     catalogue start's chunk table (cells, files, meshes, counts and bounds bit for bit after world cloth), material
//     table and packing representatives, the materials the streaming view decodes in their order, the landscape's
//     bounds, WorldCloth::extract's result, static collision's input and every cell of the ring (its triangles in
//     stitched order with their ids) equal the stitched start's (readWorldChunks and extract).
//   - Every case that refuses the start gives the stitched start's result and its own line. A cell whose .wcb fails
//     after the start can still supply its geometry to streaming and collision from its unchanged GLB.
// Needs GOTHIC_DIR and a ready base for NEWWORLD.

#include "basestore.h"
#include "sceneinstance.h"
#include "commandline.h"
#include "graphics/landscapestart.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "loadprobe.h"
#include "physics/worldcloth.h"
#include "physics/worldclothbundle.h"
#include "physics/worldcollisionmesh.h"
#include "physics/dynamicworld.h"
#include "physics/terrainqueries.h"
#include "physics/terrainobjects.h"
#include "physics/worldcollisionpages.h"
#include "resources.h"
#include "worldchunkcatalogue.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldchunk_fixtures.h"
#include "worldchunk_strip.h"
#include "worldchunks.h"
#include "worlddata.h"
#include "worldentities.h"
#include "world/chunkresidency.h"
#include "world/componentstream.h"
#include "world/movablevobs.h"
#include "world/staticobjects.h"
#include "worldcloth_fixtures.h"

#include <Tempest/Log>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace {
namespace fs = std::filesystem;
using namespace WorldChunkFixtures;
using Clock = std::chrono::steady_clock;

void require(bool condition, const std::string& message) {
  if(!condition)
    throw std::runtime_error(message);
  }

struct TemporaryDirectory {
  fs::path path = fs::temp_directory_path()/
    ("gothic-world-catalogue-contract-"+std::to_string(Clock::now().time_since_epoch().count()));
  ~TemporaryDirectory() {
    std::error_code error;
    fs::remove_all(path,error);
    }
  };

const WorldChunkSource fixtureSource = {"CONTRACT.ZEN",3,0x00C0FFEEu};

void setEnv(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name,value==nullptr ? "" : value);
#else
  if(value==nullptr)
    unsetenv(name);
  else
    setenv(name,value,1);
#endif
  }

double msSince(Clock::time_point start) {
  return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
  }

bool sameBits(const asset::Vec3& a, const asset::Vec3& b) {
  for(unsigned axis=0;axis<3;++axis)
    if(std::bit_cast<uint32_t>(a[axis])!=std::bit_cast<uint32_t>(b[axis]))
      return false;
  return true;
  }

bool sameBits(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return sameBits(asset::Vec3{a.x,a.y,a.z},asset::Vec3{b.x,b.y,b.z});
  }

std::string compareReads(const WorldChunkMesh& expected, const WorldChunkMesh& actual) {
  auto difference=compareWorldMeshes(expected.mesh,actual.mesh);
  if(!difference.empty())
    return difference;
  if(expected.vertexIds!=actual.vertexIds)
    return "vertexIds differ";
  if(expected.featureIds!=actual.featureIds)
    return "featureIds differ";
  return {};
  }

// A world load up to the streaming view: the start, then WorldCloth::extract, as World's constructor runs them.
struct Start {
  asset::WorldMesh      landscape;
  ChunkTable            table;
  WorldCloth::Extracted cloth;
  bool                  clothBundle = false;
  std::string           log;
  double                ms = 0;
  const WorldCatalogue* catalogue() const { return table.source ? table.source->catalogue() : nullptr; }
  };

std::unique_ptr<Start> start(const fs::path& dir, const fs::path& over, bool catalogue, const fs::path& out={}) {
  LogCapture log;
  auto s=std::make_unique<Start>();
  const auto started=Clock::now();
  const auto manifest=readWorldChunkManifest(dir);
  s->landscape=catalogue ? startWorldChunks(dir,over,manifest,s->table,true,out) : readWorldChunks(dir,over,&s->table);
  s->cloth=WorldCloth::extract(s->landscape,&s->table);
  s->ms=msSince(started);
  s->clothBundle=WorldCloth::lastPath()==WorldCloth::Path::Bundle;
  s->log=log.take();
  return s;
  }

// Everything the streaming load takes from a start; the stitched start's is expected. Collision goes first, as at
// load: its fallback leaves the stitched read the cells' fallback reuses.
void compareStarts(const std::string& label, Start& expected, Start& actual) {
  auto fail=[&](const std::string& what) { throw std::runtime_error(label+": "+what); };
  const auto& e=expected.table.entries;
  const auto& a=actual.table.entries;
  if(e.size()!=a.size())
    fail(std::to_string(a.size())+" cells, the stitched start "+std::to_string(e.size()));
  for(size_t i=0;i<e.size();++i)
    if(!(e[i].id==a[i].id) || e[i].file!=a[i].file || !(e[i].meshes==a[i].meshes) ||
       e[i].triangleCount!=a[i].triangleCount || !sameBits(e[i].min,a[i].min) || !sameBits(e[i].max,a[i].max))
      fail("chunk table entry "+std::to_string(i)+" ("+e[i].file+"): "+std::to_string(a[i].triangleCount)+" vs "+
           std::to_string(e[i].triangleCount)+" triangles, or another cell, file, mesh list or bounds");
  if(expected.landscape.materials.size()!=actual.landscape.materials.size())
    fail("material tables of "+std::to_string(actual.landscape.materials.size())+" and "+
         std::to_string(expected.landscape.materials.size()));
  for(size_t m=0;m<expected.landscape.materials.size();++m)
    if(!gothicglb::sameMaterial(expected.landscape.materials[m],actual.landscape.materials[m]))
      fail("material "+std::to_string(m)+" differs");
  if(expected.landscape.name!=actual.landscape.name)
    fail("the landscape's name differs");
  if(PackedMesh::landscapeMaterialMap(expected.landscape)!=PackedMesh::landscapeMaterialMap(actual.landscape))
    fail("the packing representatives differ");
  // What streamingWorldView decodes and the bounds it gives the view (graphics/landscapestart.h).
  const auto es=landscapeStart(expected.landscape,expected.table), as=landscapeStart(actual.landscape,actual.table);
  if(es.materials!=as.materials)
    fail("the streaming view decodes other materials or in another order");
  if(!sameBits(es.bounds.first,as.bounds.first) || !sameBits(es.bounds.second,as.bounds.second))
    fail("the landscape's bounds differ");
  if(expected.clothBundle!=actual.clothBundle)
    fail("WorldCloth::extract took the bundle on one start only");
  auto difference=compareWorldCloth(expected.cloth,actual.cloth);
  if(!difference.empty())
    fail("world cloth: "+difference);

  WorldCollisionSource ec(expected.table,expected.clothBundle,expected.landscape);
  WorldCollisionSource ac(actual.table,actual.clothBundle,actual.landscape);
  difference=compareWorldMeshes(ec(),ac());
  if(!difference.empty())
    fail("static collision's input: "+difference);
  if(ec.probe().find(" input=chunks")!=ac.probe().find(" input=chunks"))
    fail("static collision's input came from "+ac.probe()+", on the stitched start from "+ec.probe());

  const auto eLists=chunkSourceLists(expected.table), aLists=chunkSourceLists(actual.table);
  for(size_t i=0;i<e.size();++i) {
    const auto want=expected.table.source->read(i,eLists.at(i));
    const auto got=actual.catalogue() ? actual.table.source->readLandscape(i) : actual.table.source->read(i,aLists.at(i));
    difference=compareReads(want,got);
    if(!difference.empty())
      fail("cell "+e[i].file+": "+difference);
    }
  }

// The catalogue start of a cooked set equals the stitched start, logs its one line, and reads every cell of the ring
// from its .wcb. Returns both starts' times.
std::pair<double,double> expectCatalogue(const std::string& label, const fs::path& dir, const fs::path& over={}) {
  const auto stitched=start(dir,over,false);
  const auto catalogue=start(dir,over,true);
  require(catalogue->catalogue()!=nullptr,label+": the catalogue start was not taken: "+catalogue->log);
  require(stitched->catalogue()==nullptr && !stitched->table.triangleChunks.empty(),label+": the stitched start");
  require(tagged(catalogue->log,"[world-catalogue] ")==1 &&
          catalogue->log.find("cells from the index and the world cloth bundle")!=std::string::npos,
          label+": the catalogue start must log its one line, logged: "+catalogue->log);
  require(catalogue->table.triangleChunks.empty() && catalogue->table.triangleSources.empty() &&
          catalogue->landscape.polygons.material_indices.empty() && catalogue->landscape.vertices.empty(),
          label+": the catalogue start must hold no geometry");
  require(loadedWorldTriangles(catalogue->landscape,catalogue->table)==
          loadedWorldTriangles(stitched->landscape,stitched->table)+stitched->cloth.original.polygons.material_indices.size(),
          label+": the catalogue start must count the stitched mesh's triangles");
  LogCapture log;
  compareStarts(label,*stitched,*catalogue);
  const auto reads=catalogue->table.source->reads();
  const auto lines=log.take();
  require(reads.cooked==catalogue->table.entries.size() && reads.glb==0,label+": "+std::to_string(reads.cooked)+
          " cells from their .wcb and "+std::to_string(reads.glb)+" from their GLB");
  require(tagged(lines,"[world-catalogue] ")==0,label+": no fallback may run, logged: "+lines);
  std::printf("%s: the catalogue start equals the stitched start on %zu cells; start %.1f ms against %.1f ms\n",
              label.c_str(),catalogue->table.entries.size(),catalogue->ms,stitched->ms);
  return {catalogue->ms,stitched->ms};
  }

// A case that refuses the catalogue start: the stitched result, with lines catalogue lines naming reason.
void expectStitched(const std::string& label, const fs::path& dir, const fs::path& over, size_t lines,
                    const std::string& reason={}) {
  const auto stitched=start(dir,over,false);
  const auto refused=start(dir,over,true);
  std::printf("%s: %s\n",label.c_str(),refused->log.c_str());
  require(refused->catalogue()==nullptr,label+": the catalogue start must not be taken");
  require(tagged(refused->log,"[world-catalogue] ")==lines,label+": "+std::to_string(lines)+" catalogue lines expected, "
          "logged: "+refused->log);
  require(reason.empty() || refused->log.find(reason)!=std::string::npos,label+": the line must say '"+reason+"'");
  compareStarts(label,*stitched,*refused);
  }

void expectLateChunkRecovery(const fs::path& dir, const fs::path& over, ChunkId id) {
  const auto healthy=start(dir,over,true);
  const auto catalogue=start(dir,over,true);
  require(healthy->catalogue()!=nullptr && catalogue->catalogue()!=nullptr,"both worlds must start from the catalogue");
  const auto& entries=catalogue->table.entries;
  const auto entry=std::find_if(entries.begin(),entries.end(),[id](const auto& e) { return e.id==id; });
  require(entry!=entries.end(),"the cell to damage must exist");
  const size_t cell=size_t(entry-entries.begin());
  const auto path=cookedChunkPath(dir,over,entry->file);
  const auto label="a .wcb truncated after the start: "+path.filename().string();
  const auto want=healthy->table.source->readLandscape(cell);
  require(healthy->table.source->reads().cooked==1,label+": the reference cell must come from its .wcb");
  WorldCollisionSource expected(healthy->table,healthy->clothBundle,healthy->landscape);
  const auto& expectedCollision=expected();
  require(expected.probe().find(" input=chunks")!=std::string::npos,label+": reference collision must come from chunks");

  auto bytes=fileBytes(path);
  bytes.pop_back();
  writeBytes(path,bytes);
  LogCapture log;
  // Read the damaged cell before collision has a chance to prepare a fallback.
  const auto difference=compareReads(want,catalogue->table.source->readLandscape(cell));
  require(difference.empty(),label+": the recovered cell differs: "+difference);
  for(size_t i=0;i<entries.size();++i)
    if(i!=cell)
      (void)catalogue->table.source->readLandscape(i);
  const auto reads=catalogue->table.source->reads();
  require(reads.glb==1 && reads.cooked+1==entries.size(),label+": only the damaged cell may read its GLB");

  WorldCollisionSource actual(catalogue->table,catalogue->clothBundle,catalogue->landscape);
  const auto collisionDifference=compareWorldMeshes(expectedCollision,actual());
  require(collisionDifference.empty(),label+": the collision input differs: "+collisionDifference);
  require(actual.probe().find(" input=chunks")!=std::string::npos,label+": collision must still come from chunks");
  const auto lines=log.take();
  std::printf("%s: %s\n",label.c_str(),lines.c_str());
  require(lines.find(path.filename().string()+" not used, the cell reads its GLB")!=std::string::npos,
          label+": the fallback must name the damaged chunk, logged: "+lines);
  require(lines.find("read and stitched for a fallback")==std::string::npos,
          label+": the world must not be stitched, logged: "+lines);
  }

// ---- the fixtures, cooked beside their GLBs ----

void entityCatalogue(const fs::path& root) {
  using namespace WorldEntities;
  WorldChunkManifest world;
  world.source=fixtureSource;
  Placement parent,child;
  parent.key=Key::placed(world.source.world,"pack","house");
  parent.world.position={100,0,0};
  parent.world.rotation={0,0,2, 0,1,0, -1,0,0};
  parent.components.emplace_back(Model{"mesh"});
  child.parent=parent.key;
  child.socket="door";
  child.key=child.parent.child(child.socket,"bell");
  child.world.position={100,0,6};
  child.world.rotation=parent.world.rotation;
  Sound bell;
  bell.clip="bell";
  child.components={bell,Collision{"shape",18.f},WorldEntities::Animation{"swing"}};
  require(child.key!=parent.key.child("window","bell") &&
          child.key!=Key::placed(world.source.world,"pack","barn").child("door","bell") &&
          parent.key!=Key::placed(world.source.world,"other","house") &&
          parent.key!=Key::placed("OTHER","pack","house"),"placement namespace collision");

  const auto dir=root/"catalogue";
  Catalogue::write(dir,world,{child,parent});
  const auto index=Catalogue::open(dir,world);
  const auto* row=index.find(child.key);
  const auto pinned=index.details({0,0});
  require(pinned.size()==2 && row && row->parent!=NoParent && index.identities()[row->parent].key==parent.key &&
          pinned[1].local.position==asset::Vec3{3,0,0} && pinned[1].local.rotation==asset::Mat3::identity() &&
          row->cell==ChunkId{0,0} && row->has(Kind::Sound),"wrong parent, inverse transform or cell");

  auto moved=child;
  moved.world.position.x=-1;
  Catalogue::write(root/"moved",world,{parent,moved});
  const auto next=Catalogue::open(root/"moved",world);
  const auto* same=next.find(child.key);
  require(same && same->cell==ChunkId{-1,0} && next.read(Kind::Sound,{0,0}).empty() &&
          next.read(Kind::Sound,same->cell).size()==1,"crossing a cell must preserve the key");
  const auto parentPage=next.details({0,0});
  require(parentPage.size()==1 && next.details({2,3}).empty() &&
          next.identities()[parentPage.front().owner].key==parent.key,"wrong page membership");
  for(int visit=0;visit<2;++visit) {
    const auto other=next.details(same->cell);
    require(other.size()==1 && other[0].socket=="door" && next.identities()[other[0].owner].key==child.key &&
            same->parent==parentPage[0].owner && parentPage[0].local==parent.world,
            "cross-cell parent changed across page release");
    }
  const auto collision=next.read(Kind::Collision,same->cell);
  require(collision.size()==1 && std::get<Collision>(collision.front().value).massKg==18.f,
          "collision mass must survive catalogue reload in a different cell");

  auto reject=[](const char* reason,auto test) {
    try { test(); }
    catch(const std::exception& e) {
      require(std::string_view(e.what()).find(reason)!=std::string_view::npos,
              std::string("expected ")+reason+", got "+e.what());
      return;
      }
    throw std::runtime_error(std::string("accepted ")+reason);
    };
  const auto bad=root/"bad";
  reject("duplicate",[&]{ Catalogue::write(bad,world,{parent,parent}); });
  reject("missing parent",[&]{ Catalogue::write(bad,world,{child}); });
  auto cycle=parent;
  cycle.parent=child.key;
  reject("cycle",[&]{ Catalogue::write(bad,world,{child,cycle}); });
  auto broken=child;
  broken.socket="roof";
  reject("attachment",[&]{ Catalogue::write(bad,world,{parent,broken}); });
  require(!fs::exists(bad),"invalid catalogue published");
  reject("already exists",[&]{ Catalogue::write(dir,world,{parent}); });
  auto stale=world;
  ++stale.source.crc32;
  reject("stale world",[&]{ Catalogue::open(dir,stale); });

  {
  // The barn sorts first. Removing it renumbers both remaining owners without
  // changing their keys, local placement data or component payloads.
  auto barn=parent;
  barn.key=Key::placed(world.source.world,"pack","barn");
  barn.world.position.x=7000;
  const auto original=root/"original";
  const BuildInput previous{original,"v1"};
  const auto clean=Catalogue::write(original,world,{child,parent,barn},{{},"v1"});
  require(clean.rebuilt==5 && clean.pagesRebuilt==2 && !clean.reused,"wrong initial block count");
  auto contents=[](const fs::path& path) {
    std::map<fs::path,std::string> files;
    for(const auto& file:fs::directory_iterator(path))
      files.emplace(file.path().filename(),readText(file.path()));
    return files;
    };
  const auto before=contents(original);
  require(before.contains("cook.bin"),"missing component fingerprints");
  auto compare=[&](const std::string& name,const WorldChunkManifest& source,
                   const std::vector<Placement>& input,const BuildInput& prior) {
    const auto out=root/name,reference=root/(name+"-clean");
    const auto stats=Catalogue::write(out/"",source,input,prior);
    Catalogue::write(reference,source,input,{{},prior.revision});
    require(contents(out)==contents(reference),name+": incremental files differ from clean conversion");
    return stats;
    };

  // A failed conversion and an abandoned staging tree must not block a retry.
  reject("inside the previous generation",[&]{ Catalogue::write(original/"new",world,{parent},previous); });
  const auto alias=root/"ORIGINAL";
  if(fs::exists(alias) && fs::equivalent(alias,original))
    reject("inside the previous generation",[&]{ Catalogue::write(alias/"new",world,{parent},previous); });
  const auto retry=root/"retry";
  reject("attachment",[&]{ Catalogue::write(retry,world,{parent,barn,broken},previous); });
  require(!fs::exists(retry) && contents(original)==before,"failed conversion published changes");
  fs::create_directory(root/"retry.tmp.0");
  writeText(root/"retry.tmp.0/index.bin","incomplete");
  Catalogue::open(original,world).verify();
  const auto repeat=compare("retry",world,{barn,parent,child},previous);
  require(repeat.reused==5 && !repeat.rebuilt && repeat.pagesReused==2 && !repeat.pagesRebuilt,
          "unchanged conversion rebuilt data");

  auto edited=child;
  std::get<Sound>(edited.components.front()).clip="chime";
  const auto local=compare("local-edit",stale,{barn,parent,edited},previous);
  require(local.rebuilt==1 && local.reused==4 && local.pagesReused==2,"local sound edit invalidated unrelated data");
  const auto erased=compare("erased",stale,{parent,child},previous);
  require(erased.removed==1 && erased.reused==4 && !erased.rebuilt && erased.pagesReused==1,
          "removing an earlier owner invalidated unrelated data");
  const auto relocated=compare("relocated",stale,{parent,barn,moved},previous);
  require(relocated.reused==2 && relocated.rebuilt==3 && relocated.pagesRebuilt==2 && relocated.pagesReused==1,
          "crossing a cell did not update just the affected groups");
  auto shifted=parent;
  shifted.world.position.x+=10;
  const auto relative=compare("relative",world,{shifted,barn,moved},{root/"relocated","v1"});
  require(relative.pagesRebuilt==2 && relative.pagesReused==1 && relative.reused==5,
          "parent motion did not invalidate the remote attachment page");

  auto house=parent,other=barn;
  for(auto* placement:{&house,&other})
    std::get<Model>(placement->components.front()).asset="new-mesh";
  const auto shared=compare("shared-model",stale,{house,other,child},previous);
  require(shared.rebuilt==2 && shared.reused==3,"shared model change missed one of its cells");
  const auto revision=compare("revision",world,{parent,barn,child},{original,"v2"});
  require(revision.rebuilt==5 && !revision.reused && revision.pagesRebuilt==2,"stale converter revision reused");
  require(contents(original)==before,"incremental conversion modified its source");

  auto bytes=before.at("model.bin");
  bytes.back()^=1;
  writeText(original/"model.bin",bytes);
  const auto repair=compare("repair",world,{parent,barn,child},previous);
  require(repair.corrupt==1 && repair.rebuilt==1 && repair.reused==4 && repair.pagesReused==2 &&
          readText(original/"model.bin")==bytes,"damaged block was not repaired in isolation");
  std::puts("Incremental catalogue: clean equivalence, retry, dependencies, revision and repair passed");
  }

  // Even opening the index must not decode other types. Remove access to them
  // after opening, then check the sound payload and the owning key.
  for(const char* file:{"model.bin","collision.bin","animation.bin"})
    writeText(dir/file,std::string(size_t(fs::file_size(dir/file)),'X'));
  const auto isolated=Catalogue::open(dir,world);
  reject("bad block",[&]{ isolated.read(Kind::Model,{0,0}); });
  for(const char* file:{"model.bin","collision.bin","animation.bin"})
    fs::rename(dir/file,dir/(std::string(file)+".offline"));
  const auto audio=isolated.read(Kind::Sound,{0,0});
  require(audio.size()==1 && isolated.identities()[audio.front().entity].key==child.key &&
          std::get<Sound>(audio.front().value)==bell,"sound must be independent of other files");
  auto damaged=readText(root/"moved/pages.bin");
  damaged[0]^=1;
  writeText(root/"moved/pages.bin",damaged);
  const auto partial=Catalogue::open(root/"moved",world);
  require(partial.details({0,0}).size()==1,"distant page damage blocked the active cell");
  reject("bad placement page",[&]{ partial.details({-1,0}); });
  fs::resize_file(root/"moved/sound.bin",2);
  reject("wrong file size",[&]{ Catalogue::open(root/"moved",world); });
  reject("bad block",[&]{ next.read(Kind::Sound,{-1,0}); });

  const auto base=root/"stale";
  fs::create_directories(base);
  writeText(base/"base.json",R"({"format":"gothic-base","version":2,"format_sha256":")"+std::string(64,'0')+R"("})");
  BaseImport::Identity identity;
  reject("base importer format differs",[&]{ BaseStore::openPreparedBase(base,identity); });
  std::puts("Entity catalogue: stable keys, local transforms, isolated sound and refusals passed");
  }

template<class Check>
void waitComponent(Check ready) {
  const auto timeout=Clock::now()+std::chrono::seconds(5);
  while(!ready()) {
    require(Clock::now()<timeout,"component worker timed out");
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

void staticComponents(const fs::path& root) {
  using namespace WorldEntities;
  using Stream=ComponentStream;
  const auto dir=root/"static";
  auto mesh=selectionMesh();
  for(auto p:{asset::Vec3{6500,0,100},asset::Vec3{-8185,0,-5665}}) {
    const auto i=uint32_t(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(),{p,{p.x+100,0,p.z},{p.x,0,p.z+100}});
    mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(),{i,i+1,i+2});
    mesh.polygons.feature_indices.insert(mesh.polygons.feature_indices.end(),{0,1,2});
    mesh.polygons.material_indices.push_back(0);
    mesh.polygons.lightmap_indices.push_back(-1);
    mesh.polygons.flags.emplace_back();
    }
  const auto manifest=writeWorldChunks(mesh,{"PORT",1,7},dir);
  auto json=readText(dir/"world.json");
  json.insert(json.find('{')+1,R"(
    "start_point":[0,0,0],
    "objects":[
      {"key":"wall","pos":[6400,0,2500],"model":"OW_MISC_BURNED_WALL_02.3DS","collision":"OW_MISC_BURNED_WALL_02.3DS"},
      {"key":"life-fish-basket-1","pos":[-8185,-189.5,-5665],"yaw_deg":20,
       "model":"OWN_HARBOUR_FISHBASKET_01.3DS","collision":"OWN_HARBOUR_FISHBASKET_01.3DS"},
      {"key":"invalid","pos":[0,0,0],"collision":"ABSENT_SHAPE.3DS"}],
  )");
  writeText(dir/"world.json",json);
  writeStandalone(dir,"harbour",dir/"entities");
  StaticObjects objects(Catalogue::open(dir/"entities",manifest),true,false);
  CookedSet set;
  set.source=manifest.source;
  set.index=dir/"chunks.wci";
  set.cells=3;
  CollisionPages::cook(set,mesh,{});
  auto physics=TerrainQueries::createMoving(std::make_shared<CollisionPages>(CollisionPages::open(set)),{8,512*1024});
  auto& terrain=physics->terrainWindow();
  const WorldEntities::Scene scenes[]={{dir,{},{}}};
  auto game=Simulation::newGame("test",scenes,"PORT");
  auto registration=[&](const char* id)->const StaticObjects::Registration& {
    return objects.at(Key::placed("PORT","harbour",id));
    };
  const auto matrix=[&](const auto& entry) {
    const auto& pose=game.find(game.placed(entry.first))->transform.local;
    const auto& m=pose.rotation;
    return Tempest::Matrix4x4(m[0].x,m[1].x,m[2].x,pose.position.x,
                              m[0].y,m[1].y,m[2].y,pose.position.y,
                              m[0].z,m[1].z,m[2].z,pose.position.z,0,0,0,1);
    };
  bool failed=false;
  try { objects.place(registration("invalid"),*physics,Tempest::Matrix4x4::mkIdentity(),nullptr); }
  catch(const std::runtime_error& e) { failed=std::string_view(e.what()).find("ABSENT_SHAPE")!=std::string_view::npos; }
  require(failed,"a missing shape was treated as safe");
  auto focus=[&](ChunkId cell) { terrain.prime({cell,cell,cell,cell}); };
  const bool basket=Resources::meshReplacementFiles().count("OWN_HARBOUR_FISHBASKET_01")!=0;
  const ProtoMesh* model=nullptr;
  std::shared_ptr<ProtoMesh> published;
  Stream stream(game,{2,8*1024*1024,1024*1024},{
    [&](const Stream::Resource& r,const Instance&) {
      const auto& name=std::get<Model>(*r.data).asset;
      auto ready=stream.takeMesh(name);
      require(ready && ready->packed && !ready->packed->indices.empty(),"matching collision lost its visual pack");
      bool replaced=false;
      const auto original=Resources::loadVisualMesh(name,&replaced);
      const PackedMesh reference(original,PackedMesh::PK_Visual,replaced);
      require(ready->packed->indices==reference.indices && ready->source.replaced==replaced,
              "physics changed visual winding or replacement policy");
      published=Resources::publishStaticVisual(name,ready->source,*ready->packed);
      model=published.get();
      },
    [&](const Stream::Resource&,Simulation*) { model=nullptr; published.reset(); }
    });
  const auto& wall=registration("wall");
  auto body=objects.place(wall,*physics,matrix(wall),basket ? nullptr : &stream);
  focus({0,0});
  const auto left=body.nativeId();
  require(left!=UINT32_MAX && !objects.releaseIdleShapes(),"live wall lost its mesh");
  focus({1,0});
  require(body.nativeId()==left && physics->collision().bodyCount()==2,"wall duplicated or rebuilt across cells");
  std::puts("Static components: one native wall across two cells, missing shape rejected");

  const auto& entry=basket ? registration("life-fish-basket-1") : wall;
  const auto id=game.placed(entry.first);
  if(basket) body=objects.place(entry,*physics,matrix(entry),&stream);
  const auto pos=game.find(id)->transform.local.position;
  const Tempest::Vec3 here{pos.x,pos.y,pos.z}, away{100000,0,100000};
  const auto cell=ChunkId::fromPosition(pos.x,pos.z);
  const ChunkTable table;
  ChunkResidency view(table);
  auto* placements=physics->collision().terrainQueries()->objects();
  placements->setComponentQueue(&stream);
  Stream::Ticket ticket=0;
  auto look=[&](Tempest::Vec3 hero,Tempest::Vec3 camera,bool visible,bool physical) {
    view.update(hero,camera,5000);
    stream.updateView(ticket,id,Kind::Model,view);
    waitComponent([&]{
      stream.pump({1024*1024,1024*1024,Clock::time_point::max()});
      return stream.status(ticket)!=Stream::Status::Pending;
      });
    require(bool(model)==visible && (body.nativeId()!=UINT32_MAX)==physical,"model/physics residency mismatch");
    if(model)
      require(!model->attach.empty() && !model->attach[0].shape,"render-only model built collision");
    };
  focus({15,15});
  look(away,away,false,false);
  require(objects.releaseIdleShapes()>0 && !objects.releaseIdleShapes(),"cold collision meshes retained");
  size_t cold=0;
  placements->exportShapes([&](const auto& shape,uint8_t) {
    require(shape.mShape!=nullptr,"empty navigation shape");
    ++cold;
    },false);
  require(cold==1 && objects.releaseIdleShapes()==1 && body.nativeId()==UINT32_MAX,
          "export failed to reconstruct cold placement independently of residency");
  require(stream.stats().meshBytes>0,"source consumed before first camera demand");
  look(away,here,true,false);
  require(!stream.stats().meshBytes && stream.stats().meshReused==1,"first camera demand reread collision source");
  const TerrainDemand demand{cell,cell,cell,cell};
  terrain.prepare(demand);
  terrain.cancelPreparation();
  require(!terrain.stats().prepared && body.nativeId()==UINT32_MAX,"abandoned shape became visible");
  terrain.prepare(demand);
  waitComponent([&]{return terrain.stats().prepared || !terrain.error().empty();});
  require(terrain.error().empty() && body.nativeId()==UINT32_MAX,"worker changed a live placement");
  require(terrain.update(demand)==TerrainWindow::State::Ready,"prepared collision did not commit");
  look(here,here,true,true);
  const auto held=body.nativeId();
  bool rejected=false;
  try { placements->publish({900,900},{901,901},[]{throw std::runtime_error("rejected surface");}); }
  catch(const std::runtime_error&) { rejected=true; }
  require(rejected && body.nativeId()==held && !objects.releaseIdleShapes(),"rollback lost active collision");
  look(here,away,false,true);
  require(body.nativeId()==held && !stream.stats().bytes && body.position().x==pos.x,"lost contact after camera exit");
  if(basket) {
    const Tempest::Vec3 up{0,100,0};
    const auto hit=physics->collision().rayCast(here+up,here-up,1u<<DynamicWorld::C_Object,true);
    require(hit.hasHit && hit.body && hit.body->nativeId()==held,"unseen basket does not block the ray");
    }
  focus({15,15});
  look(away,away,false,false);
  require(objects.releaseIdleShapes()==1,"last body failed to release its collision mesh");

  const auto& name=entry.second.model->asset;
  const auto request=[&] {
    return stream.schedule(Kind::Model,Stream::Reason::View,0,[&](auto) {
      model=stream.acquireModel(name,false);
      return model!=nullptr;
      });
    };
  const Stream::Frame slice{0,0,Clock::time_point::max()};
  const auto abandoned=request();
  stream.pump(slice);
  require(!model && stream.status(abandoned)==Stream::Status::Pending,"cold publication did not yield");
  stream.cancel(abandoned);
  const std::string_view forecast[]={name,name};
  stream.predictModels(forecast);
  stream.predictModels({});
  require(stream.stats().modelsCancelled==2 && !stream.stats().bytes,"turn retained pending prediction");
  auto warm=[&] {
    waitComponent([&]{ stream.predictModels(forecast); return stream.stats().meshBytes>0; });
    require(!stream.stats().modelsPrepared && stream.stats().bytes<=7*1024*1024,
            "prediction published a draw or borrowed required capacity");
    };
  warm();
  stream.predictModels({});
  require(!stream.stats().meshBytes && stream.stats().predictionDrops==1,"cancelled destination retained a pack");
  warm();
  const auto next=request();
  waitComponent([&]{ stream.pump(slice); return stream.status(next)!=Stream::Status::Pending; });
  require(model && stream.stats().modelsPrepared==1 && stream.stats().modelsCancelled==2,"obsolete model published");
  require(stream.stats().predictionHits==1 && stream.stats().predicted==3 && !stream.stats().meshBytes,
          "predicted pack was not promoted exactly once");
  stream.predictModels({});
  stream.schedule(Kind::Model,Stream::Reason::NearView,0,[&](auto) {
    require(stream.acquireModel(name,true)==model,"two placements loaded duplicate models");
    return true;
    });
  stream.pump(slice);
  require(stream.retainModel(name),"first placement exceeded retention budget");
  const auto bytes=stream.stats().retainedGeometryBytes;
  require(bytes && stream.retainModel(name) && stream.stats().retainedGeometryBytes==bytes,
          "shared geometry charged more than once");
  stream.resumeModel(name);
  require(stream.stats().retainedGeometryBytes==bytes,"first return removed a shared reservation");
  require(!stream.releaseModel(name) && !model->attach.empty(),"first release invalidated the second draw");
  stream.resumeModel(name);
  require(!stream.stats().retainedGeometryBytes,"last return leaked a reservation");
  auto retired=stream.releaseModel(name);
  require(retired.get()==model && stream.stats().modelsReleased==1,"last draw retained its model");
  stream.schedule(Kind::Model,Stream::Reason::NearView,0,[&](auto) {
    model=stream.acquireModel(name,true);
    return true;
    });
  stream.pump({0,0,Clock::time_point::min(),true});
  require(model && model!=retired.get() && stream.releaseModel(name).get()==model,
          "urgent arrival reused a model waiting for its frame fence");
  model=nullptr;
  const std::string_view missing[]={"MISSING_PREDICTED_MODEL.MRM"};
  stream.predictModels(missing);
  const auto before=stream.stats();
  stream.schedule(Kind::Model,Stream::Reason::NearView,0,[&](auto) {
    stream.acquireModel(missing[0],true);
    return true;
    });
  failed=false;
  try { stream.pump(slice); }
  catch(const std::runtime_error& e) { failed=std::string_view(e.what()).find("MISSING_PREDICTED_MODEL")!=std::string_view::npos; }
  require(failed && stream.stats().predictionDrops==before.predictionDrops+1 &&
          stream.stats().predictionHits==before.predictionHits,"failed prediction bypassed normal demand");
  stream.predictModels({});
  using State=ChunkResidency::State;
  const float edge=float(cell.x+1)*ChunkId::Size;
  view.update(here,{edge+26000.f,0,here.z},25000);
  require(view.cameraDesired(cell,State::Far)==State::Far && view.cameraDesired(cell,State::Outside)==State::Outside,
          "the hero overrode camera hysteresis");
  placements->setComponentQueue(nullptr);
  require(stream.stats().kinds[size_t(Kind::Collision)].published>=2,"terrain bypassed the component queue");
  std::printf("Static components: %s four states passed\n",entry.first.path.c_str());
  }

void componentStreaming(const fs::path& root) {
  using namespace WorldEntities;
  using Stream=ComponentStream;
  using Reason=Stream::Reason;
  using Status=Stream::Status;
  const auto dir=root/"session";
  const auto manifest=writeWorldChunks(selectionMesh(),{"SESSION",1,7},dir);
  const auto packages=root/"packages",mod=packages/"chimes";
  const auto layer=mod/"content/worlds/SESSION/components.wclayer";
  fs::create_directories(layer.parent_path());
  writeText(mod/"mod.json",R"({"id":"chimes","version":"1.0.0","sdk_api":"^4.0"})");
  Placement first,second,other;
  first.key=Key::placed("SESSION","pack","platform");
  WorldEntities::Sound bell;
  bell.clip="bell";
  first.components={bell,Model{"mesh"},Collision{"shape"},WorldEntities::Animation{"turn"},WorldEntities::Light{}};
  second.parent=first.key;
  second.socket="hook";
  second.key=first.key.child(second.socket,"bell");
  second.components={bell};
  other.key=Key::placed("SESSION","pack","next");
  other.world.position.x=10000;
  other.components={Collision{"next"},bell};
  Catalogue::write(dir/"entities",manifest,{first,second,other});
  const auto index=Catalogue::open(dir/"entities",manifest);
  {
  const auto fingerprint=BaseImport::sha256File(dir/"entities/index.bin");
  const auto archive=dir/"entities/components.wca",copy=root/"copy.wca";
  auto rejects=[](const char* reason,auto operation) {
    try { operation(); }
    catch(const std::runtime_error&) { return; }
    throw std::runtime_error(reason);
    };
  index.pack(archive,manifest,fingerprint);
  index.pack(copy,manifest,fingerprint);
  const auto bytes=readText(archive);
  require(bytes.size()>=12 && bytes==readText(copy),"non-deterministic component archive");
  rejects("accepted stale fingerprint",[&]{ Catalogue::openArchive(archive,manifest,std::string(64,'f')); });
  auto damaged=bytes;
  damaged[bytes.size()-9]^=1; // WCA version in the footer
  writeText(copy,damaged);
  rejects("accepted unknown archive version",[&]{ Catalogue::openArchive(copy,manifest,fingerprint); });
  writeText(copy,bytes.substr(0,bytes.size()-1));
  rejects("accepted truncated archive",[&]{ Catalogue::openArchive(copy,manifest,fingerprint); });
  {
  // Keep the outer checksum valid to reach structural checks.
  auto corruptDirectory=[&](const fs::path& source,auto change) {
    auto data=fileBytes(source);
    const auto length=get32(data,data.size()-8);
    const auto start=data.size()-12-length;
    change(data,start);
    put32(data,data.size()-4,worldChunkCrc32(data.data()+start,length));
    writeBytes(copy,data);
    };
  corruptDirectory(archive,[](auto& data,size_t start) {
    put32(data,start+72+get32(data,start+68),UINT32_MAX);
    });
  rejects("accepted invalid range",[&]{ Catalogue::openArchive(copy,manifest,fingerprint); });
  // WCA1 is raw. Even a valid directory CRC must not authorize expansion.
  corruptDirectory(archive,[](auto& data,size_t) {
    const auto decoded=data.size()-12-4; // last range, just before the footer
    put32(data,decoded,get32(data,decoded)+1);
    });
  rejects("accepted unequal raw lengths",[&]{ Catalogue::openArchive(copy,manifest,fingerprint); });
  auto packed=Catalogue::openArchive(archive,manifest,fingerprint);
  packed.verify();
  auto damage=[&](Kind kind) {
    const auto* part=packed.block(kind,{0,0});
    require(part && part->size,"missing archived block");
    damaged.at(size_t(part->offset)+part->size-1)^=1;
    };
  damaged=bytes;
  damage(Kind::Model);
  damage(Kind::Collision);
  writeText(copy,damaged);
  const auto isolated=Catalogue::openArchive(copy,manifest,fingerprint);
  require(isolated.read(Kind::Sound,{0,0}).size()==2,"unrelated archive damage blocked sound");
  for(auto kind:{Kind::Model,Kind::Collision})
    rejects("accepted corrupt component",[&]{ isolated.read(kind,{0,0}); });
  rejects("verified corrupt archive",[&]{ isolated.verify(); });

  auto changed=other;
  std::get<WorldEntities::Sound>(changed.components.back()).clip="chime";
  Catalogue::write(root/"modified",manifest,{changed,second,first});
  const auto replacement=Catalogue::open(root/"modified",manifest);
  packed.writeLayer(layer,replacement);
  packed.writeLayer(root/"repeat.wca",replacement);
  require(readText(layer)==readText(root/"repeat.wca"),"non-deterministic sound layer");
  {
  auto localChange=second;
  std::get<WorldEntities::Sound>(localChange.components.front()).clip="gong";
  Catalogue::write(root/"both",manifest,{changed,localChange,first});
  const auto both=root/"both.wclayer";
  packed.writeLayer(both,Catalogue::open(root/"both",manifest));
  auto unsupported=readText(both);
  unsupported.at(unsupported.size()-9)^=1; // WCL1 is the only supported layer encoding
  writeText(copy,unsupported);
  rejects("accepted unknown layer encoding",[&]{ packed.applyLayer(copy); });
  corruptDirectory(both,[](auto& data,size_t start) {
    const auto record=start+72+24;
    put32(data,record+4,UINT32_MAX);
    put32(data,record+20,UINT32_MAX);
    });
  rejects("accepted oversized layer record",[&]{ packed.applyLayer(copy); });
  require(std::get<WorldEntities::Sound>(packed.read(Kind::Sound,{0,0})[1].value)==bell,
          "oversized second record published the first override");
  corruptDirectory(both,[](auto& data,size_t start) {
    put32(data,start+72+24,get32(data,start+72));
    });
  rejects("accepted duplicate layer key",[&]{ packed.applyLayer(copy); });
  require(std::get<WorldEntities::Sound>(packed.read(Kind::Sound,{0,0})[1].value)==bell,
          "failed layer partially published");
  }
  packed.applyLayer(root/"both.wclayer");
  const auto* localOwners=packed.block(Kind::Sound,{0,0});
  require(!packed.overridden(Kind::Sound,localOwners->owners.at(0)) &&
          packed.overridden(Kind::Sound,localOwners->owners.at(1)),"unchanged neighbour marked as overridden");
  packed.applyLayer(layer);
  std::vector<Placement> authored={first,second,other};
  packed.applyTo(authored);
  require(std::get<WorldEntities::Sound>(authored[1].components.front()).clip=="gong" &&
          std::get<WorldEntities::Sound>(authored[2].components.back()).clip=="chime","SDK layer order differs");
  packed=Catalogue::openArchive(archive,manifest,fingerprint);
  packed.applyLayer(layer);
  const auto local=packed.read(Kind::Sound,{0,0}),remote=packed.read(Kind::Sound,{1,0});
  require(local.size()==2 && std::get<WorldEntities::Sound>(local[0].value)==bell &&
          std::get<WorldEntities::Sound>(local[1].value)==bell && remote.size()==1 &&
          packed.identities()[remote[0].entity].key==other.key &&
          std::get<WorldEntities::Sound>(remote[0].value).clip=="chime","sound layer crossed cell boundaries");
  auto swap=first;
  std::get<Model>(swap.components[1]).asset="replacement";
  std::get<Collision>(swap.components[2]).asset="collider";
  Catalogue::write(root/"swapped",manifest,{swap,second,other});
  index.writeLayer(root/"swap.wclayer",Catalogue::open(root/"swapped",manifest));
  packed.applyLayer(root/"swap.wclayer");
  SceneEntry source;
  source.placement=first.key;
  source.visible=true;
  source.visual=std::make_shared<asset::VisualMesh>();
  source.visual->type=asset::VisualType::MESH;
  source.visual->name="mesh";
  for(bool graphics:{false,true}) {
    StaticObjects objects(packed,graphics,true);
    const auto* entry=objects.resolve(source);
    require(entry && (!graphics || entry->second.model->asset=="replacement") &&
            entry->second.collision->asset=="collider","scene overwrote a component layer");
    }
  {
  auto twin=first,variant=first;
  twin.key=Key::placed("SESSION","pack","twin");
  variant.key=Key::placed("SESSION","pack","variant");
  std::get<Model>(variant.components[1]).strength=0.5f;
  std::get<Collision>(variant.components[2]).massKg=8.f;
  Catalogue::write(root/"shared",manifest,{first,twin,variant});
  StaticObjects objects(Catalogue::open(root/"shared",manifest),true,true);
  const auto& originalParts=objects.at(first.key).second;
  const auto& same=objects.at(twin.key).second;
  const auto& different=objects.at(variant.key).second;
  require(originalParts.model==same.model && originalParts.collision==same.collision &&
          different.model->strength==0.5f && different.collision->massKg==8.f &&
          originalParts.model->strength==0 && originalParts.collision->massKg==0,
          "descriptor sharing ignored authored properties");
  source.visual->name="alternate";
  require(objects.resolve(source) && originalParts.model->asset=="alternate" &&
          originalParts.collision->asset=="alternate" && same.model->asset=="mesh" &&
          same.collision->asset=="shape","scene swap changed a shared descriptor");
  source.visual->name="mesh";
  }
  auto effect=first;
  WorldEntities::Particle fx;
  fx.visual="fire";
  effect.components={fx};
  Catalogue::write(root/"fire",manifest,{effect});
  auto particles=Catalogue::open(root/"fire",manifest);
  std::get<WorldEntities::Particle>(effect.components.front()).visual="sparks";
  Catalogue::write(root/"sparks",manifest,{effect});
  particles.writeLayer(root/"effect.wclayer",Catalogue::open(root/"sparks",manifest));
  particles.applyLayer(root/"effect.wclayer");
  source.visual->name="fire";
  StaticObjects effects(particles,true,false);
  const auto installed=effects.takeScene(effect.key,source.visual.get());
  require(installed && std::get<WorldEntities::Particle>(*installed).visual=="sparks","particle override lost");
  damaged=bytes;
  damage(Kind::Light);
  }
  require(readText(archive)==bytes,"layer modified the base archive");
  const auto lamp=dir/"entities/light.bin";
  const auto original=readText(lamp);
  writeText(lamp,std::string(original.size(),'X'));
  rejects("packed corrupt source",[&]{ index.pack(root/"failed.wca",manifest,fingerprint); });
  require(!fs::exists(root/"failed.wca"),"published incomplete archive");
  writeText(lamp,original);
  // Only the archive has a broken light, so the session must use it to detect the error.
  writeText(archive,damaged);
  }
  const auto away=root/"other";
  Catalogue::write(away/"entities",writeWorldChunks(selectionMesh(),{"AWAY",1,7},away),{});
  const WorldEntities::Scene scenes[]={{dir,{},{}},{away,{},{}}};
  auto fresh=[&]{ return Simulation::newGame("test",scenes,"SESSION"); };
  auto game=fresh();
  const auto a=game.placed(first.key), b=game.placed(second.key), c=game.placed(other.key);
  const auto owner=std::this_thread::get_id();
  std::shared_ptr<const Component> fence;
  std::vector<Kind> published;
  bool latest=false;
  size_t released=0;
  Stream::Owner callbacks{
    [&](const Stream::Resource& r,const Instance& state) {
      require(std::this_thread::get_id()==owner && game.find(r.entity)==&state,"wrong publication owner");
      published.push_back(r.kind);
      if(r.kind==Kind::Sound) {
        latest=state.sound.value();
        if(r.entity==a) fence=r.data;
        }
      },
    [&](const Stream::Resource& r,Simulation* world) {
      ++released;
      if(world && r.kind==Kind::Sound) world->setSound(r.entity,false);
      }
    };
  const Stream::Frame frame{UINT64_MAX,UINT64_MAX,Clock::time_point::max()};
  const Stream::Limits limits{8,65536,4096};
  {
  Stream stream(game,{3,65536,4096},callbacks);
  asset::StaticMeshSource source;
  source.replaced=true;
  source.mesh.positions.resize(12);
  const auto* positions=source.mesh.positions.data();
  stream.retainMesh("tower",std::move(source));
  require(stream.stats().meshBytes>=sizeof(asset::Vec3)*12 && stream.stats().bytes==stream.stats().meshBytes,
          "collision source outside component budget");
  std::vector<Kind> order;
  auto light=stream.schedule(Kind::Light,Reason::View,0,[&](auto){ order.push_back(Kind::Light); return true; });
  auto sound=stream.request(a,Kind::Sound,{Reason::Listener});
  require(light && sound && !stream.schedule(Kind::Particle,Reason::View,0,[](auto){ return true; }),
          "prepared and file work must share admission");
  int slices=0;
  auto model=stream.schedule(Kind::Model,Reason::NearView,0,[&](auto){
    if(!slices) {
      auto mesh=stream.takeMesh("tower");
      require(mesh && mesh->source.replaced && mesh->source.mesh.positions.data()==positions && !stream.takeMesh("tower"),
              "static model lost its shared collision source");
      }
    order.push_back(Kind::Model);
    return ++slices==2;
    });
  stream.commitCollision([&]{ order.push_back(Kind::Collision); });
  stream.pump({0,0,Stream::Time::min(),true});
  require(order==std::vector{Kind::Collision,Kind::Model} && stream.status(model)==Status::Pending,
          "support and nearest view must precede optional work");
  stream.cancel(sound);
  stream.cancel(light);
  stream.pump(frame);
  require(stream.stats().meshReused==1 && !stream.stats().bytes,"published model retained staging bytes");
  require(slices==2 && order.back()==Kind::Model && stream.stats().consumers==0,
          "partial cell did not resume or cancelled work ran");
  bool caught=false;
  try { stream.commitCollision([]{ throw std::runtime_error("rejected terrain"); }); }
  catch(const std::runtime_error&) { caught=true; }
  require(caught && !stream.stats().pending && stream.stats().kinds[size_t(Kind::Collision)].failed==1,
          "failed transaction escaped the barrier");
  }
  {
  // A dense near cell can use the entire frame on every visit. Even a
  // low-priority release must get a turn behind the mandatory work.
  Stream stream(game,limits,{[](const auto&,const auto&){},[](const auto&,auto*){}});
  unsigned safety=0,nearSlices=0,farSlices=0,releases=0;
  bool collisionDone=false;
  const auto collision=stream.schedule(Kind::Collision,Reason::Collision,0,[&](auto){
    collisionDone=true;
    ++safety;
    return false;
    });
  const auto nearCell=stream.schedule(Kind::Model,Reason::NearView,0,[&](auto until){
    require(collisionDone,"near cell ran before collision");
    ++nearSlices;
    std::this_thread::sleep_until(until);
    return false;
    });
  const auto farCell=stream.schedule(Kind::Model,Reason::View,10,[&](auto){
    require(collisionDone,"far cell ran before collision");
    ++farSlices;
    return false;
    });
  const auto release=stream.schedule(Kind::Model,Reason::View,INT32_MIN,[&](auto){
    require(collisionDone,"release ran before collision");
    return ++releases==2;
    });
  const auto listener=stream.request(a,Kind::Sound,{Reason::Listener});
  require(collision && nearCell && farCell && release && listener,"could not queue mixed view work");
  waitComponent([&]{
    collisionDone=false;
    stream.pump({UINT64_MAX,UINT64_MAX,Clock::now()+std::chrono::milliseconds(2)});
    return nearSlices>=48 && (stream.status(listener)==Status::Resident || nearSlices>=96);
    });
  std::printf("PROBE component_queue safety=%u near=%u far=%u releases=%u peak=%zu\n",
              safety,nearSlices,farSlices,releases,stream.stats().peakConsumers);
  require(safety>=nearSlices && farSlices>=2 && releases==2 && stream.stats().pending==3,
          "continuous near work starved the far queue");
  require(stream.status(listener)==Status::Resident && stream.stats().ioReads==1,"far read or publication starved");
  stream.cancel(listener);
  stream.cancel(farCell);
  stream.cancel(nearCell);
  stream.cancel(collision);
  require(stream.stats().pending==0,"cancelled slices remained pending");
  }
  auto drain=[&](Stream& stream) {
    waitComponent([&]{ stream.pump(frame); return !stream.stats().pending && !stream.stats().reading; });
    };
  {
  // Discover the sparse override through the package manifest, without applying it by hand.
  auto session=Simulation::newGame("test",scenes,"SESSION",packages);
  const auto id=session.placed(other.key);
  const auto& cat=*session.catalogueFor(other.key);
  const auto* part=cat.block(Kind::Sound,{1,0});
  require(part && cat.overridden(Kind::Sound,part->owners.at(0)),
          "package did not override the remote sound");
  std::string clip;
  Stream stream(session,limits,{
    [&](const Stream::Resource& r,const Instance&) {
      require(r.entity==id && r.kind==Kind::Sound,"wrong package sound owner");
      clip=std::get<WorldEntities::Sound>(*r.data).clip;
      },
    [](const Stream::Resource&,Simulation*){}
    });
  const auto ticket=stream.request(id,Kind::Sound,{Reason::Listener});
  drain(stream);
  const auto stats=stream.stats();
  require(stream.status(ticket)==Status::Resident && clip=="chime" && stats.ioBlocks==1 &&
          stats.ioReads==1 && stats.ioBytes==part->size && !stats.ioExtraBytes,"wrong package sound or extra reads");
  stream.cancel(ticket);
  const auto base=game.catalogueFor(other.key)->read(Kind::Sound,{1,0});
  require(!stream.stats().bytes && std::get<WorldEntities::Sound>(base.at(0).value)==bell,
          "package retained sound bytes or modified the base");
  std::printf("SESSION mod: bell -> chime, one read of %u bytes, all released, base unchanged\n",part->size);
  }
  {
  // Release the placement page and retire the middle subscriber before the
  // shared sound block can publish. Its replacement has a new owner and pose.
  auto session=fresh();
  const auto parent=session.placed(first.key);
  const auto child=session.placed(second.key);
  const auto& cat=*session.catalogueFor(second.key);
  auto page=cat.details({0,0});
  const auto source=std::find_if(page.begin(),page.end(),[&](const auto& row) {
    return cat.identities()[row.owner].key==second.key;
    });
  require(source!=page.end(),"missing child on the active page");
  const WorldEntities::Attachment pose{parent,source->socket,{{1,2,3},asset::Mat3::identity()}};
  const auto middle=session.create(second.key,pose);
  const auto last=session.create(second.key,pose);
  std::vector<WorldEntities::EntityId> owners;
  Stream stream(session,limits,{
    [&](const Stream::Resource& r,const Instance& state) {
      require(session.find(r.entity)==&state && state.prototype==second.key && state.transform.parent==parent,
              "sound published to a different placement");
      owners.push_back(r.entity);
      },
    [](const Stream::Resource&,Simulation*){}
    });
  const auto keep=stream.request(child,Kind::Sound,{Reason::Listener});
  const auto stale=stream.request(middle,Kind::Sound,{Reason::Listener});
  const auto tail=stream.request(last,Kind::Sound,{Reason::Listener});
  stream.pump({frame.readBytes,0,frame.until});
  std::vector<PlacementDetail>().swap(page);
  session.remove(middle);
  const auto replacement=session.create(second.key,{parent,"hook",{{4,5,6},asset::Mat3::identity()}});
  const auto renewed=stream.request(replacement,Kind::Sound,{Reason::Listener});
  stream.cancel(stale);
  drain(stream);
  std::sort(owners.begin(),owners.end());
  require(stale && replacement!=middle && !session.find(middle) && stream.status(stale)==Status::Missing &&
          owners==std::vector<WorldEntities::EntityId>{child,last,replacement} &&
          session.find(last)->transform==pose && session.worldPose(replacement).position==asset::Vec3{4,5,6} &&
          stream.stats().ioReads==1,"shared block lost or aliased a live owner after removal");
  for(auto ticket:{keep,tail,renewed}) stream.cancel(ticket);
  require(!stream.stats().bytes && !stream.stats().consumers,"retired subscriber retained a reservation");
  }
  {
  // Two neighbouring ranges, with two consumers of one placement and a
  // second placement in the same block. Cancel only one consumer in flight.
  size_t sounds=0;
  Stream stream(game,limits,{
    [&](const Stream::Resource& r,const Instance&) {
      require(r.kind==Kind::Sound && std::get<WorldEntities::Sound>(*r.data)==bell,"wrong batched component");
      ++sounds;
      },
    [](const Stream::Resource&,Simulation*){}
    });
  const auto localBytes=index.block(Kind::Sound,{0,0})->size;
  const auto remoteBytes=index.block(Kind::Sound,{1,0})->size;
  const auto total=localBytes+remoteBytes;
  const auto local=stream.request(a,Kind::Sound,{Reason::Listener,1});
  const auto child=stream.request(b,Kind::Sound,{Reason::Listener});
  const auto remote=stream.request(c,Kind::Sound,{Reason::Listener});
  stream.pump({total,0,frame.until});
  const auto keep=stream.request(a,Kind::Sound,{Reason::Listener,2});
  stream.cancel(local);
  drain(stream);
  const auto stats=stream.stats();
  require(local && sounds==3 && stream.status(local)==Status::Missing && stream.status(keep)==Status::Resident &&
          stream.status(child)==Status::Resident && stream.status(remote)==Status::Resident &&
          stats.ioBlocks==2 && stats.ioReads==1 && stats.ioBytes==total && !stats.ioExtraBytes &&
          stats.openHandles && stats.bufferPeak>=total && stats.poolPeak>=stats.bufferPeak && stats.poolPeak<=limits.bytes,
          "shared range was reread, overread or cancelled for a live consumer");
  for(auto ticket:{keep,child,remote}) stream.cancel(ticket);
  require(!stream.stats().bytes && !stream.stats().bufferBytes,"shared read leaked a reservation");

  // The next frame permits only the first range, reusing the same buffer.
  const auto again=stream.request(a,Kind::Sound,{Reason::Listener});
  const auto far=stream.request(c,Kind::Sound,{Reason::Listener});
  stream.pump({localBytes,0,frame.until});
  waitComponent([&]{ stream.pump({0,UINT64_MAX,frame.until}); return !stream.stats().reading; });
  require(stream.status(again)==Status::Resident && stream.status(far)==Status::Pending &&
          stream.stats().ioBytes==total+localBytes && stream.stats().bufferReuses,"batch exceeded frame budget or lost buffer");
  stream.cancel(again);
  stream.cancel(far);

  // A CRC failure in one range must not poison its neighbour.
  const auto bad=stream.request(a,Kind::Light,{Reason::View});
  const auto good=stream.request(a,Kind::Sound,{Reason::Listener});
  drain(stream);
  require(stream.status(bad)==Status::Failed && stream.status(good)==Status::Resident &&
          stream.stats().ioReads==3 && sounds==5,"bad CRC escaped its range");
  stream.cancel(bad);
  stream.cancel(good);
  require(!stream.stats().bytes && !stream.stats().bufferBytes && stream.stats().peakBytes<=limits.bytes,
          "failed block retained a buffer or exceeded the budget");
  }
  {
  Stream stream(game,limits,callbacks);
  const auto listen=stream.request(a,Kind::Sound,{Reason::Listener,1});
  const auto another=stream.request(a,Kind::Sound,{Reason::Listener,2});
  const auto child=stream.request(b,Kind::Sound,{Reason::Listener,1});
  require(stream.request(a,Kind::Sound,{Reason::Listener,1,7})==listen,"duplicate demand");
  const auto turn=stream.request(a,Kind::Animation,{Reason::Animation,0,7,Clock::now()});
  auto held=stream.request(a,Kind::Collision,{Reason::Support,0,-1,Clock::now()});
  const ChunkTable table;
  ChunkResidency view(table);
  view.update({},{},5000);
  Stream::Ticket model=0;
  stream.updateView(model,a,Kind::Model,view);
  stream.pump({0,UINT64_MAX,frame.until});
  stream.pump({UINT64_MAX,UINT64_MAX,Clock::now()});
  require(model && !stream.stats().reading && stream.stats().bytes==0,"read outside frame budget");
  waitComponent([&]{ stream.pump({UINT64_MAX,0,frame.until}); return !stream.stats().reading; });
  require(published.empty() && stream.stats().pending==5,"published without a byte budget");
  game.setSound(a,true);
  drain(stream);
  require(published==std::vector<Kind>{Kind::Collision,Kind::Model,Kind::Animation,Kind::Sound,Kind::Sound} &&
          stream.stats().kinds[size_t(Kind::Sound)].reads==1 && stream.stats().kinds[size_t(Kind::Collision)].missed==1 &&
          fence && game.find(a)->sound.value(),"priority, deadline or shared read");
  stream.cancel(listen);
  require(released==0 && stream.status(another)==Status::Resident,"one consumer released shared component");
  view.update({100000,0,0},{100000,0,0},5000);
  stream.updateView(model,a,Kind::Model,view);
  require(!model && stream.status(turn)==Status::Resident && stream.status(child)==Status::Resident,"view owns unrelated demand");
  CookedSet set;
  set.source=manifest.source;
  set.index=dir/"chunks.wci";
  set.cells=2;
  auto mesh=selectionMesh();
  mesh.vertices.insert(mesh.vertices.end(),{{10100,0,100},{10200,0,100},{10100,0,200}});
  mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(),{3,4,5});
  mesh.polygons.material_indices.push_back(0);
  CollisionPages::cook(set,mesh,{});
  std::atomic_bool allowTerrain=true;
  auto scene=TerrainQueries::createMoving(std::make_shared<CollisionPages>(CollisionPages::open(set)),{8,512*1024},
    [&](const CollisionPages& pages,uint32_t page) {
      waitComponent([&]{ return allowTerrain.load(); });
      return pages.readBlock(page);
      });
  auto& terrain=scene->terrainWindow();
  terrain.prime({{0,0},{0,0},{0,0},{0,0}});
  allowTerrain=false;
  const TerrainDemand demand{{1,0},{1,0},{1,0},{1,0}};
  const auto next=stream.request(c,Kind::Collision,{Reason::Collision});
  require(!stream.advance(held,next,terrain,demand) && stream.status(held)==Status::Resident,"lost old support");
  const auto old=held;
  drain(stream);
  require(!stream.advance(held,next,terrain,demand) && terrain.covers({0,0},{0,0}) && held==old,"lost terrain");
  allowTerrain=true;
  waitComponent([&]{ return stream.advance(held,next,terrain,demand); });
  require(terrain.covers({1,0},{1,0}) && held==next && stream.status(old)==Status::Missing && stream.stats().stalls>=2,
          "support handoff");
  const auto broken=stream.request(a,Kind::Light,{Reason::View});
  drain(stream);
  require(stream.status(broken)==Status::Failed && stream.error(broken).find("bad block")!=std::string::npos &&
          stream.status(held)==Status::Resident,"corrupt block not isolated");
  stream.cancel(another);
  require(!game.find(a)->sound.value() && stream.status(child)==Status::Resident,"missing writeback");
  const auto original=game.find(b)->transform;
  auto moved=original;
  moved.local.position.x+=2*ChunkId::Size;
  game.move(b,moved);
  const auto before=released;
  stream.commitCollision([]{});
  require(released==before && stream.status(child)==Status::Missing && released==before+1,
          "terrain transaction ran the listener release under its lock");
  game.move(b,original);
  stream.cancel(held);
  stream.cancel(turn);
  stream.cancel(broken);
  require(stream.stats().bytes==Stream::reservation(*index.block(Kind::Sound,{0,0})) &&
          std::get<WorldEntities::Sound>(*fence).clip=="bell","device reference released early");
  fence.reset();
  require(!stream.stats().bytes && !stream.stats().consumers,"leaked component block");
  require(!stream.prefetch(a,Kind::Sound,1,0) && !stream.prefetch(a,Kind::Sound,1000,1),"invalid look-ahead");
  const auto alone=stream.request(a,Kind::Sound,{Reason::Prefetch,4,0,Clock::now()});
  stream.pump(frame);
  require(alone && stream.status(alone)==Status::Missing && !stream.stats().consumers,
          "last expired prediction kept a subscription");
  const auto ahead=stream.prefetch(a,Kind::Sound,0,1);
  const auto peer=stream.prefetch(a,Kind::Sound,0,1,1);
  require(ahead && peer && ahead!=peer && stream.prefetch(a,Kind::Sound,0,1,1)==peer,
          "predictions need stable per-consumer tickets");
  // Use explicit deadlines so this does not depend on worker or scheduler speed.
  stream.request(a,Kind::Sound,{Reason::Prefetch,0});
  stream.request(a,Kind::Sound,{Reason::Prefetch,1});
  const auto expired=stream.request(a,Kind::Sound,{Reason::Prefetch,2,-1,Clock::now()});
  stream.pump(frame);
  require(expired && stream.status(expired)==Status::Missing && stream.stats().consumers==2,
          "expired prediction affected another consumer");
  stream.cancel(ahead);
  require(stream.status(peer)==Status::Pending && stream.stats().consumers==1,
          "cancelling one prediction lost the shared read");
  const auto predicted=stream.request(a,Kind::Sound,{Reason::Prefetch,3});
  game.setSound(a,true);
  const auto real=stream.request(a,Kind::Sound,{Reason::Listener});
  drain(stream);
  require(predicted && stream.status(peer)==Status::Missing && stream.status(predicted)==Status::Missing &&
          stream.stats().consumers==1 && !stream.prefetch(a,Kind::Sound,0,1,4) &&
          stream.status(real)==Status::Resident && latest &&
          stream.stats().kinds[size_t(Kind::Sound)].reads==2,"prefetch promotion or stale state");
  stream.retainMesh("old",asset::StaticMeshSource{});
  require(stream.stats().meshBytes>0,"source missing before world exit");
  auto obsolete=stream.schedule(Kind::Particle,Reason::View,0,[](auto)->bool {
    throw std::runtime_error("published an attachment after world exit");
    });
  game.enter("AWAY");
  game.enter("SESSION");
  stream.pump(frame);
  require(obsolete && stream.status(obsolete)==Status::Missing && !stream.takeMesh("old") &&
          !stream.stats().meshBytes,"world exit kept prepared work");
  require(!game.find(a)->sound.value() && stream.status(real)==Status::Missing,"world exit missed writeback");
  fence.reset();
  }
  {
  const auto soundBytes=Stream::reservation(*index.block(Kind::Sound,{0,0}));
  const auto supportBytes=Stream::reservation(*index.block(Kind::Collision,{0,0}));
  Stream stream(game,{3,soundBytes+supportBytes,supportBytes},callbacks);
  stream.retainMesh("far",asset::StaticMeshSource{});
  require(stream.stats().meshBytes>0,"pending mesh not admitted");
  const auto sound=stream.request(a,Kind::Sound,{Reason::Listener});
  drain(stream);
  require(!stream.takeMesh("far") && !stream.stats().meshBytes && stream.stats().meshDiscarded==1,
          "file request failed to reclaim optional mesh memory");
  stream.retainMesh("blocked",asset::StaticMeshSource{});
  require(!stream.takeMesh("blocked"),"mesh consumed the support reserve");
  const auto blocked=stream.request(a,Kind::Model,{Reason::View});
  for(uint64_t i=0;i<32;++i) {
    require(!stream.request(a,Kind::Animation,{Reason::Animation,i}),"queue limit");
    stream.pump(frame);
    }
  const auto safety=stream.request(a,Kind::Collision,{Reason::Support});
  waitComponent([&]{ stream.pump(frame); return stream.status(safety)==Status::Resident; });
  require(stream.status(blocked)==Status::Pending && stream.stats().peakConsumers==3 &&
          stream.stats().peakBytes==soundBytes+supportBytes && stream.stats().deferred>=32,"required reserve");
  stream.cancel(sound);
  fence.reset();
  drain(stream);
  require(stream.status(blocked)==Status::Resident,"deferred component never resumed");
  }
  {
  const auto charge=Stream::reservation(*index.block(Kind::Collision,{0,0}));
  Stream stream(game,{3,charge,charge},callbacks);
  const auto optional=stream.request(a,Kind::Collision,{Reason::Prefetch});
  stream.pump(frame);
  const auto mandatory=stream.request(a,Kind::Collision,{Reason::Support});
  drain(stream);
  require(optional && stream.status(optional)==Status::Missing && stream.status(mandatory)==Status::Resident &&
          stream.stats().ioReads==1,"rejected prediction poisoned mandatory support");
  }
  {
  // Complete a genuine old read after each invalidation, even if cancellation
  // has been observed. The final session deliberately reuses the same IDs.
  std::atomic_bool started=false,allow=false,stopped=false;
  Stream stream(game,limits,callbacks,[&](const Catalogue& cat,const Block& block,const std::atomic_bool& stop) {
    started=true;
    waitComponent([&]{ return allow.load(); });
    stopped=stop.load();
    return cat.read(block.kind,block.cell);
    });
  published.clear();
  for(int step=0;step<4;++step) {
    started=false;
    allow=false;
    stopped=false;
    const auto stale=stream.request(step==0 ? b : c,Kind::Sound,{Reason::Listener});
    stream.pump(frame);
    waitComponent([&]{ return started.load(); });
    if(step==0) {
      auto transform=game.find(a)->transform;
      transform.local.position.x=-7000;
      game.move(a,transform);
      }
    if(step==1) game.remove(c);
    if(step==2) {
      game.enter("AWAY");
      game.enter("SESSION");
      }
    if(step==3) game=fresh();
    require(stream.status(stale)==Status::Missing,"obsolete ticket survived invalidation");
    if(step==1) game=fresh();
    if(step==3) {
      require(game.placed(other.key)==c,"expected reused entity id");
      stream.request(c,Kind::Sound,{Reason::Listener});
      game.setSound(c,true);
      stream.cancel(stale);
      }
    allow=true;
    drain(stream);
    require(stream.stats().kinds[size_t(Kind::Sound)].discarded==uint64_t(step+1) &&
            (step==3 ? published.size()==1 && latest : stopped && published.empty()),"published obsolete work");
    }
  }
  {
  // The new generation must not inherit a cancelled read of the same block.
  std::atomic_bool started=false;
  auto rejecting=callbacks;
  rejecting.publish=[](const Stream::Resource&,const Instance&){ throw std::runtime_error("owner rejected resource"); };
  Stream stream(game,limits,rejecting,[&](const Catalogue& cat,const Block& block,const std::atomic_bool& stop) {
    if(!started.exchange(true)) waitComponent([&]{ return stop.load(); });
    return cat.read(block.kind,block.cell,&stop);
    });
  const auto obsolete=stream.request(a,Kind::Model,{Reason::View});
  stream.pump(frame);
  waitComponent([&]{ return started.load(); });
  stream.cancel(obsolete);
  const auto current=stream.request(a,Kind::Model,{Reason::View});
  drain(stream);
  const auto stats=stream.stats();
  require(stream.error(current)=="owner rejected resource" && stats.bytes==0 && stats.peakBytes<=limits.bytes &&
          stats.kinds[size_t(Kind::Model)].discarded==1 && stats.kinds[size_t(Kind::Model)].reads==2,
          "generation reuse or partial publication");
  }
  std::atomic_bool started=false,cancelled=false;
  {
  Stream stream(game,limits,callbacks,[&](const Catalogue& cat,const Block& block,const std::atomic_bool& stop) {
    if(block.kind==Kind::Collision) return cat.read(block.kind,block.cell,&stop);
    started=true;
    waitComponent([&]{ return stop.load(); });
    cancelled=true;
    return std::vector<Entry>{};
    });
  const auto background=stream.request(a,Kind::Model,{Reason::NearView});
  stream.pump(frame);
  waitComponent([&]{ return started.load(); });
  const auto support=stream.request(a,Kind::Collision,{Reason::Support});
  waitComponent([&]{ stream.pump(frame); return stream.status(support)==Status::Resident; });
  require(!cancelled && stream.status(background)==Status::Pending,"support waited for the background reader");
  }
  require(cancelled,"shutdown did not stop the reader");
  Stream reopened(game,limits,callbacks);
  const auto model=reopened.request(a,Kind::Model,{Reason::View});
  drain(reopened);
  require(reopened.status(model)==Status::Resident,"stream did not reopen");
  reopened.cancel(model);
  // Truncate a live generation after indexing, leaving all but one byte of
  // the requested range. A partial response must not reach the owner.
  const auto* part=game.catalogueFor(first.key)->block(Kind::Sound,{0,0});
  fs::resize_file(dir/"entities/components.wca",part->offset+part->size-1);
  const auto before=published.size();
  const auto partial=reopened.request(a,Kind::Sound,{Reason::Listener});
  drain(reopened);
  require(reopened.status(partial)==Status::Failed && published.size()==before &&
          !reopened.stats().bytes && !reopened.stats().bufferBytes && reopened.stats().peakBytes<=limits.bytes,
          "partial range published, leaked a reservation or exceeded the budget");
  std::puts("Component stream: batched ranges, independent owners, budgets, cancellation, 4 late reads discarded, shutdown and reopen passed");
  }

void fixtureSets(const fs::path& root) {
  const auto selection=root/"selection";
  writeWorldChunks(selectionMesh(),fixtureSource,selection);
  const auto source=root/"uncooked";
  fs::copy(selection,source,fs::copy_options::recursive);
  cookWorldChunks(selection);
  expectCatalogue("selection",selection);
  const auto cached=start(source,{},true,selection);
  require(cached->catalogue()!=nullptr,"external catalogue: "+cached->log);
  compareStarts("external catalogue",*start(selection,{},false),*cached);
  require(cached->table.source->reads().cooked==cached->table.entries.size(),"external cells fell back to GLB");

  const auto chunks=root/"chunks";
  writeWorldChunks(chunkFixtureMesh(),fixtureSource,chunks);
  const auto objects=root/"chunk-objects";
  fs::copy(chunks,objects,fs::copy_options::recursive);
  const auto cells=readWorldChunkManifest(chunks).cells;
  std::string list;
  for(size_t i=0;i<cells.size();++i) {
    const auto stem="chunks/"+std::to_string(cells[i].id.x)+"_"+std::to_string(cells[i].id.z);
    for(const auto* extra:{"_collision.glb","_lod1.glb"})
      writeText(objects/(stem+extra),"not a GLB: never opened");
    list+=std::string(i==0 ? "" : ",")+cellEntry("["+std::to_string(cells[i].id.x)+","+std::to_string(cells[i].id.z)+"]",
          "{\"file\":\""+stem+"_collision.glb\",\"role\":\"collision\"},"+drawMesh(stem+"_lod1.glb","1")+","+
          drawMesh(cells[i].drawFile()));
    }
  writeText(objects/"world.json",withChunks(readText(chunks/"world.json"),list));
  for(const auto* dir:{&chunks,&objects}) {
    cookWorldChunks(*dir);
    expectCatalogue(dir==&chunks ? "chunk fixture" : "chunk fixture as objects with unreadable extra files",*dir);
    }

  // The strip with an edit of 1_0, the border edit and both 1_0 and 2_0 edited.
  const auto base=stripMesh();
  const auto strip=root/"strip";
  writeWorldChunks(base,fixtureSource,strip);
  cookWorldChunks(strip);
  expectCatalogue("strip",strip);
  const auto edit=writeStripOverride(root/"strip-edit",base,false);
  const auto border=writeStripOverride(root/"strip-border",base,true);
  const auto second=writeStripOverride(root/"strip-second",base,false,{2,0});
  const auto both=root/"strip-both";
  fs::create_directories(both/"chunks");
  fs::copy_file(edit/"chunks/1_0.glb",both/"chunks/1_0.glb");
  fs::copy_file(second/"chunks/2_0.glb",both/"chunks/2_0.glb");
  for(const auto* over:{&edit,&border,&both}) {
    cookWorldChunks(strip,*over);
    expectCatalogue("strip with the override "+over->filename().string(),strip,*over);
    }
  // The second override's added IDs, material and triangle ranks also depend on the first one.
  expectLateChunkRecovery(strip,both,{2,0});

  // The cloth world: islands across a cell border and several in a cell, with each of its three edits.
  const auto world=clothWorld();
  const auto cloth=root/"cloth";
  writeWorldChunks(world.mesh,clothSource,cloth);
  cookWorldChunks(cloth);
  expectCatalogue("cloth world",cloth);
  const std::pair<const char*,void(*)(const fs::path&,const ClothWorld&)> edits[] = {
    {"moved",writeMovedClothCell},{"added",writeAddedClothCell},{"removed",writeRemovedClothCell}};
  for(const auto& [name,write]:edits) {
    const auto over=root/(std::string("cloth-")+name);
    write(over,world);
    cookWorldChunks(cloth,over);
    expectCatalogue(std::string("cloth world with the ")+name+" edit",cloth,over);
    }
  }

// ---- the cases that refuse the start, each in a fresh copy of the cooked cloth world with its added edit ----

void refusals(const fs::path& root) {
  const auto world=clothWorld();
  const auto cooked=root/"refusal-cooked", over=root/"refusal-cooked-added";
  writeWorldChunks(world.mesh,clothSource,cooked);
  writeAddedClothCell(over,world);
  cookWorldChunks(cooked,over);
  size_t number=0;
  // A copy of the base and the override; the set's index and bundle lie in the override.
  auto copy=[&] {
    const auto dir=root/("refusal-"+std::to_string(++number));
    fs::create_directories(dir);
    fs::copy(cooked,dir/"base",fs::copy_options::recursive);
    fs::copy(over,dir/"over",fs::copy_options::recursive);
    return std::pair{dir/"base",dir/"over"};
    };

  fs::path dir, set;
  std::tie(dir,set)=copy();
  fs::remove(set/wci::FileName);
  expectStitched("no index",dir,set,0);

  std::tie(dir,set)=copy();
  for(const auto* flag:{"JIVAT_WCB","JIVAT_WORLD_CATALOGUE"}) {
    setEnv(flag,"0");
    try {
      expectStitched(std::string(flag)+"=0",dir,set,0);
      }
    catch(...) {
      setEnv(flag,nullptr);
      throw;
      }
    setEnv(flag,nullptr);
    }
  // Task 9: JIVAT_STREAMING=0 still takes the catalogue start without stitching a whole WorldMesh.
  setEnv("JIVAT_STREAMING","0");
  try {
    expectCatalogue("JIVAT_STREAMING=0",dir,set);
    }
  catch(...) {
    setEnv("JIVAT_STREAMING",nullptr);
    throw;
    }
  setEnv("JIVAT_STREAMING",nullptr);

  std::tie(dir,set)=copy();
  writeBytes(dir/"chunks/0_0.glb",padJson(fileBytes(dir/"chunks/0_0.glb")));
  expectStitched("a GLB of another length than the index's",dir,set,1,"bytes, the index lists the cell with a GLB of");

  std::tie(dir,set)=copy();
  auto bytes=fileBytes(set/wci::FileName);
  put32(bytes,32,get32(bytes,32)^1u); // the source world's CRC32
  writeBytes(set/wci::FileName,bytes);
  expectStitched("an index of another world",dir,set,1,"names another source world");

  std::tie(dir,set)=copy();
  fs::remove(dir/"chunks/0_0.wcb");
  expectStitched("a missing .wcb",dir,set,1,"0_0.wcb is missing");

  std::tie(dir,set)=copy();
  fs::remove(set/wcl::FileName);
  expectStitched("no world cloth bundle",dir,set,1,"the world cloth bundle is missing");

  std::tie(dir,set)=copy();
  bytes=fileBytes(set/wcl::FileName);
  bytes[80]=uint8_t(bytes[80]^1u); // the rules' SHA-256
  writeBytes(set/wcl::FileName,bytes);
  expectStitched("a bundle of other rules",dir,set,1,"other world cloth rules");

  std::tie(dir,set)=copy();
  bytes=fileBytes(set/wcl::FileName);
  bytes[48]=uint8_t(bytes[48]^1u); // the index's SHA-256
  writeBytes(set/wcl::FileName,bytes);
  expectStitched("a bundle of another index",dir,set,1,"was cooked with another index");

  std::tie(dir,set)=copy();
  bytes=fileBytes(set/wcl::FileName);
  put32(bytes,4,1); // a bundle of version 1 holds no cells' catalogue
  writeBytes(set/wcl::FileName,bytes);
  expectStitched("a bundle of version 1",dir,set,1,"version");

  // The original cell contributes to cloth; its excluded triangles must stay out of streaming and collision.
  std::tie(dir,set)=copy();
  expectLateChunkRecovery(dir,set,{0,0});

  // After the start the set no longer fits the bundle: 0_0.glb replaced at the index's length by the cell without the
  // ship flag, its .wcb truncated. The collision fallback runs the island search on its stitched read, as the start
  // without the bundle does, instead of failing the load; the cell then reads its GLB against that read, no second one.
  {
  const auto edited=root/"refusal-changed";
  writeWorldChunks(world.mesh,clothSource,edited);
  writeRemovedClothCell(root/"refusal-changed-edit",world);
  auto original=fileBytes(edited/"chunks/0_0.glb"), changed=fileBytes(root/"refusal-changed-edit/chunks/0_0.glb");
  require(original.size()%4==0 && changed.size()%4==0,"GLBs are 4-byte aligned");
  while(original.size()<changed.size())
    original=padJson(original);
  while(changed.size()<original.size())
    changed=padJson(changed);
  writeBytes(edited/"chunks/0_0.glb",original);
  cookWorldChunks(edited);
  writeBytes(edited/"chunks/0_0.glb",changed);
  bytes=fileBytes(edited/"chunks/0_0.wcb");
  bytes.pop_back();
  writeBytes(edited/"chunks/0_0.wcb",bytes);
  setEnv("JIVAT_WCB","0");
  const auto plain=start(edited,{},false);
  setEnv("JIVAT_WCB",nullptr);
  const auto catalogue=start(edited,{},true);
  require(catalogue->catalogue()!=nullptr,"a GLB changed at the same length is not noticed at the start");
  LogCapture log;
  WorldCollisionSource ec(plain->table,plain->clothBundle,plain->landscape);
  WorldCollisionSource ac(catalogue->table,catalogue->clothBundle,catalogue->landscape);
  const auto difference=compareWorldMeshes(ec(),ac());
  require(difference.empty(),"the collision fallback must give the island search's landscape: "+difference);
  const auto& entries=catalogue->table.entries;
  const auto cell=size_t(std::find_if(entries.begin(),entries.end(),[](const auto& e) { return e.id==ChunkId{0,0}; })-
                         entries.begin());
  (void)catalogue->table.source->readLandscape(cell);
  const auto lines=log.take();
  std::printf("a set changed after the start: %s\n",lines.c_str());
  require(lines.find("does not fit the stitched read, the island search runs")!=std::string::npos &&
          tagged(lines,"[world-catalogue] ")==2,"one stitched read with the island search must serve both, logged: "+lines);
  }

  // A stitched read that fails is not repeated: 0_0.glb unreadable at its length and its .wcb truncated; the cell's
  // second read throws the kept failure even after the GLB is back.
  {
  std::tie(dir,set)=copy();
  bytes=fileBytes(dir/"chunks/0_0.wcb");
  bytes.pop_back();
  writeBytes(dir/"chunks/0_0.wcb",bytes);
  const auto glb=fileBytes(dir/"chunks/0_0.glb");
  auto broken=glb;
  broken[0]='X';
  writeBytes(dir/"chunks/0_0.glb",broken);
  const auto catalogue=start(dir,set,true);
  require(catalogue->catalogue()!=nullptr,"a broken GLB of the index's length is not noticed at the start");
  const auto& entries=catalogue->table.entries;
  const auto cell=size_t(std::find_if(entries.begin(),entries.end(),[](const auto& e) { return e.id==ChunkId{0,0}; })-
                         entries.begin());
  std::string errors[2];
  for(auto& error:errors) {
    try {
      (void)catalogue->table.source->readLandscape(cell);
      }
    catch(const std::exception& e) {
      error=e.what();
      }
    writeBytes(dir/"chunks/0_0.glb",glb);
    }
  std::printf("a failed stitched read: %s; again: %s\n",errors[0].c_str(),errors[1].c_str());
  require(errors[0].find("the stitched read of the fallback failed")!=std::string::npos && errors[1]==errors[0],
          "the second read must throw the kept failure without reading again");
  }
  }

// ---- the base's NEWWORLD in a scratch copy ----

// Bake in a separate process so the importer and its temporary storage never
// contribute to the high-water mark of the catalogue reader.
void bakeCatalogue(const fs::path& world,const fs::path& out,std::string_view mode) {
  using namespace WorldEntities;
  const bool dense=mode=="dense";
  require(mode=="1" || mode=="10" || mode=="100" || dense,"expected 1, 10, 100 or dense");
  const int copies=mode=="1" ? 1 : mode=="100" ? 100 : 10;
  const auto manifest=readWorldChunkManifest(world);
  require(manifest.source.world=="NEWWORLD.ZEN","expected NEWWORLD.ZEN");
  const auto catalogue=Catalogue::open(world/"entities",manifest);
  StaticObjects objects(catalogue,true,true);
  std::vector<Placement> placements;
  for(const auto& row:WorldData::read(world).scene) {
    if((row->role!=Role::Model && row->role!=Role::Scenery) || !row->visual || MovableVobs::classify(*row))
      continue;
    const auto* entry=objects.resolve(*row);
    if(!entry || entry->second.collision->asset.empty() || entry->second.model->asset.empty()) continue;
    // Scene transforms are absolute. Keep the original key on the first copy.
    // The 19.4 offsets move replicas by 40 cells or retain their XZ coverage.
    for(int i=0;i<copies;++i) {
      auto& p=placements.emplace_back();
      p.key=row->placement;
      if(i) p.key.path+="-replica-"+std::to_string(i);
      p.world={row->position,row->rotation};
      p.bounds=row->bounds;
      const auto shift=float(i)*(dense ? 5000.f : 256000.f);
      const unsigned axis=dense ? 1u : 2u;
      p.world.position[axis]+=shift;
      p.bounds.min[axis]+=shift;
      p.bounds.max[axis]+=shift;
      p.components={*entry->second.model,*entry->second.collision};
      }
    }
  require(!placements.empty(),"no static collision models in NEWWORLD");
  std::printf("catalogue-bake mode=%.*s placements=%zu\n",int(mode.size()),mode.data(),placements.size());
  Catalogue::write(out,manifest,std::move(placements));
  }

void probeCatalogue(const fs::path& world,const fs::path& dir) {
  using namespace WorldEntities;
  const auto manifest=readWorldChunkManifest(world);
  const auto memory=[] {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX info{};
    require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info))!=0,
            "cannot read working set");
    return std::tuple{double(info.WorkingSetSize)/1048576.,double(info.PeakWorkingSetSize)/1048576.,size_t(info.PrivateUsage)};
#else
    double rss=0,footprint=0,peak=0;
    LoadProbe::processMb(rss,footprint);
#if defined(__linux__) || defined(__APPLE__)
    rusage usage{};
    require(getrusage(RUSAGE_SELF,&usage)==0,"cannot read peak RSS");
#if defined(__APPLE__)
    peak=double(usage.ru_maxrss)/1048576.;
#else
    peak=double(usage.ru_maxrss)/1024.;
#endif
#endif
    return std::tuple{rss,peak,LoadProbe::mallocBytes().inUse};
#endif
    };
  const auto [rss0,peak0,used0]=memory();
  const auto start=Clock::now();
  const auto index=Catalogue::open(dir,manifest);
  const auto openMs=msSince(start);
  const auto [rss,peak,used]=memory();
  const auto market=ChunkId::fromPosition(9107.f,-3432.f);
  const auto query=Clock::now();
  const auto active=index.read(Kind::Model,market);
  require(!active.empty(),"empty NEWWORLD market");
  uint32_t crc=0;
  const auto page=index.details(market);
  require(page.size()==active.size(),"wrong market page size");
  for(size_t i=0;i<page.size();++i) {
    require(page[i].owner==active[i].entity,"market order changed");
    const auto& row=index.identities()[page[i].owner];
    require(row.cell==market && row.has(Kind::Collision),"wrong market owner");
    crc=worldChunkCrc32(row.key.path.data(),row.key.path.size(),crc);
    for(unsigned axis=0;axis<3;++axis)
      crc=worldChunkCrc32(&page[i].local.position[axis],sizeof(float),crc);
    }
  const auto activeMs=msSince(query);
  std::printf("catalogue-probe rows=%zu blocks=%zu index_bytes=%zu open_ms=%.4f rss_before_mib=%.3f rss_mib=%.3f "
              "peak_before_mib=%.3f peak_mib=%.3f "
#ifdef _WIN32
              "private_delta_bytes=%lld "
#else
              "heap_delta_bytes=%lld "
#endif
              "active=%zu crc=%08x active_ms=%.4f\n",index.identities().size(),index.blocks().size(),
              size_t(fs::file_size(dir/"index.bin")),openMs,rss0,rss,peak0,peak,
              static_cast<long long>(used)-static_cast<long long>(used0),active.size(),unsigned(crc),activeMs);
  }

void newWorld(const fs::path& root, const fs::path& world) {
  {
  using namespace WorldEntities;
  const auto manifest=readWorldChunkManifest(world);
  const auto index=Catalogue::open(world/"entities",manifest);
  const auto rows=index.identities();
  const auto sound=std::find_if(rows.begin(),rows.end(),[](const auto& e){ return e.has(Kind::Sound); });
  require(sound!=rows.end(),"NEWWORLD has no sound component");
  const WorldEntities::Scene scenes[]={{world,{},{}}};
  auto game=Simulation::newGame("test",scenes,manifest.source.world);
  const auto id=game.placed(sound->key);
  using Stream=ComponentStream;
  bool loaded=false;
  Stream stream(game,{2,1024*1024,0},{
    [&](const Stream::Resource& r,const Instance& state) {
      loaded=r.entity==id && state.prototype==sound->key && std::get<WorldEntities::Sound>(*r.data).name==sound->sound->name;
      },
    [](const Stream::Resource&,Simulation*){}
    });
  const auto ticket=stream.request(id,Kind::Sound,{Stream::Reason::Listener});
  waitComponent([&]{
    stream.pump({1024*1024,1024*1024,Clock::time_point::max()});
    return stream.status(ticket)!=Stream::Status::Pending;
    });
  stream.cancel(ticket);
  const auto stats=stream.stats();
  require(loaded && stats.kinds[size_t(Kind::Sound)].reads==1 && stats.bytes==0,"NEWWORLD stream");
  std::printf("NEWWORLD sound: one block, %llu bytes reserved, all released\n",
              static_cast<unsigned long long>(stats.peakBytes));
  }
  const auto scratch=root/"NEWWORLD";
  const auto inBase=cookedFiles(world);
  linkWorld(world,scratch);
  const auto started=Clock::now();
  const auto stats=cookWorldChunks(scratch);
  std::printf("NEWWORLD cooked beside its GLBs: %zu cells, %zu cloth surfaces, %.1f s\n",stats.cells,stats.clothSurfaces,
              std::chrono::duration<double>(Clock::now()-started).count());
  require(cookedFiles(world)==inBase,"the base must not be written");
  expectCatalogue("base NEWWORLD",scratch);
  }

}

int main(int argc,char** argv) {
  TemporaryDirectory temporary;
  try {
    if(argc==5 && std::string_view(argv[1])=="--catalogue-bake") {
      bakeCatalogue(argv[2],argv[3],argv[4]);
      return EXIT_SUCCESS;
      }
    if(argc==4 && std::string_view(argv[1])=="--catalogue-probe") {
      probeCatalogue(argv[2],argv[3]);
      return EXIT_SUCCESS;
      }
    require(argc==1,"usage: --catalogue-bake WORLD OUTPUT {1|10|100|dense} or --catalogue-probe WORLD OUTPUT");
    fs::create_directories(temporary.path);
    entityCatalogue(temporary.path);
    componentStreaming(temporary.path);
    fixtureSets(temporary.path);
    refusals(temporary.path);

    const auto* gothic=std::getenv("GOTHIC_DIR");
    require(gothic!=nullptr && *gothic!='\0',"GOTHIC_DIR must point to a Gothic II installation");
    const char* args[]={"gothic-world-catalogue-contract","-g",gothic};
    CommandLine commandLine(3,args);
    Resources resources;
    Resources::loadBase(worldBaseProfile());
    const auto world=Resources::worldBaseDir("NEWWORLD.ZEN");
    require(!world.empty() && fs::exists(world/"world.json"),"the base has no NEWWORLD");
    staticComponents(temporary.path);
    newWorld(temporary.path,world);
    std::puts("World catalogue start contract passed");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& error) {
    std::fprintf(stderr,"FAIL: %s\n",error.what());
    return EXIT_FAILURE;
    }
  }

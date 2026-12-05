// Static collision's input from the cooked chunk records (docs/landscape-plan.md, Д3, task 5;
// physics/worldcollisionmesh.h). Each world is loaded as the game loads it — readWorldChunks with the cooked set,
// then WorldCloth::extract — and the collision mesh the builder makes from the records equals the landscape in all
// PackedMesh PK_Physic reads (vertices bit for bit, vertex and material indices, every material's name, group and
// disable_collision); PackedMesh PK_Physic of both is identical, and a second build gives the same arrays:
//   - the synthetic cloth world with its three override sets (a moved cloth vertex, an added island, a removed one);
//   - the three-cell strip with the border override (ids renumbered across cells) and the override of cell 2,0 that
//     appends a material;
//   - a landscape with a material with disable_collision, water and two named sector materials over several cells;
//   - the base's NEWWORLD in a scratch copy of hard links, where two DynamicWorlds (stitched landscape, collision
//     mesh) also give byte-identical navigation geometry and the same answer to a grid of vertical rays.
// Every fallback leaves the stitched landscape in use with its log line.
// Needs GOTHIC_DIR and a ready base for NEWWORLD. content-convert time-world times the builder and PK_Physic.

#include "commandline.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/worldcloth.h"
#include "physics/worldclothbundle.h"
#include "physics/worldcollisionbuild.h"
#include "physics/worldcollisionbundle.h"
#include "physics/worldcollisionmesh.h"
#include "resources.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldchunks.h"
#include "staticcollision_probe.h"
#include "worldcloth_fixtures.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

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
    ("gothic-worldcollision-chunks-contract-"+std::to_string(Clock::now().time_since_epoch().count()));
  ~TemporaryDirectory() {
    std::error_code error;
    fs::remove_all(path,error);
    }
  };

uint32_t bits(float v) { return std::bit_cast<uint32_t>(v); }

double ms(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double,std::milli>(b-a).count();
  }

// ---- loading as the game does ----

struct Loaded {
  asset::WorldMesh      landscape;
  ChunkTable            table;
  WorldCloth::Extracted cloth;
  WorldCloth::Path      path = WorldCloth::Path::None;
  WorldCollisionInput   input;
  std::string           log;
  };

// World's constructor: readWorldChunks with the cooked set, extract, then the collision input.
Loaded load(const fs::path& dir, const fs::path& over, bool cooked=true) {
  Loaded out;
  LogCapture log;
  setCookedPath(cooked);
  try {
    out.landscape = readWorldChunks(dir,over,&out.table);
    }
  catch(...) {
    setCookedPath(true);
    throw;
    }
  setCookedPath(true);
  out.cloth = WorldCloth::extract(out.landscape,&out.table);
  out.path  = WorldCloth::lastPath();
  out.input = worldCollisionInput(out.table,out.path==WorldCloth::Path::Bundle);
  out.log   = log.take();
  return out;
  }

// Empty when the collision mesh holds what PackedMesh PK_Physic reads of the landscape, and nothing else.
std::string compareInput(const asset::WorldMesh& e, const asset::WorldMesh& a) {
  if(e.vertices.size()!=a.vertices.size())
    return "vertices: "+std::to_string(e.vertices.size())+" vs "+std::to_string(a.vertices.size());
  for(size_t i=0;i<e.vertices.size();++i)
    if(bits(e.vertices[i].x)!=bits(a.vertices[i].x) || bits(e.vertices[i].y)!=bits(a.vertices[i].y) ||
       bits(e.vertices[i].z)!=bits(a.vertices[i].z))
      return "vertex "+std::to_string(i)+" differs";
  const auto& p = e.polygons;
  const auto& q = a.polygons;
  if(p.material_indices.size()!=q.material_indices.size() || p.vertex_indices.size()!=q.vertex_indices.size())
    return "triangles: "+std::to_string(p.material_indices.size())+" vs "+std::to_string(q.material_indices.size());
  for(size_t i=0;i<p.vertex_indices.size();++i)
    if(p.vertex_indices[i]!=q.vertex_indices[i])
      return "corner "+std::to_string(i)+" uses vertex "+std::to_string(p.vertex_indices[i])+" vs "+
             std::to_string(q.vertex_indices[i]);
  for(size_t t=0;t<p.material_indices.size();++t)
    if(p.material_indices[t]!=q.material_indices[t])
      return "triangle "+std::to_string(t)+" has material "+std::to_string(p.material_indices[t])+" vs "+
             std::to_string(q.material_indices[t]);
  if(e.materials.size()!=a.materials.size())
    return "materials: "+std::to_string(e.materials.size())+" vs "+std::to_string(a.materials.size());
  for(size_t m=0;m<e.materials.size();++m) {
    const auto& x = e.materials[m];
    const auto& y = a.materials[m];
    if(x.name!=y.name || x.group!=y.group || x.disable_collision!=y.disable_collision || !gothicglb::sameMaterial(x,y))
      return "material "+std::to_string(m)+" ("+x.name+") differs";
    }
  if(!a.features.empty() || !q.feature_indices.empty() || !q.lightmap_indices.empty() || !q.flags.empty())
    return "the collision mesh carries features, feature indices, lightmaps or flags";
  return {};
  }

struct Packed {
  std::string difference;
  size_t      vertices = 0, indices = 0, subMeshes = 0;
  };

// PackedMesh PK_Physic of both: vertices, indices, and every sub mesh's material name, group, offset and length.
Packed comparePacked(const asset::WorldMesh& landscape, const asset::WorldMesh& collision) {
  const PackedMesh e(landscape,PackedMesh::PK_Physic), a(collision,PackedMesh::PK_Physic);
  Packed out {{},e.vertices.size(),e.indices.size(),e.subMeshes.size()};
  if(e.vertices.size()!=a.vertices.size() ||
     (!e.vertices.empty() && std::memcmp(e.vertices.data(),a.vertices.data(),e.vertices.size()*sizeof(e.vertices[0]))!=0))
    out.difference = "packed vertices differ ("+std::to_string(e.vertices.size())+" vs "+
                     std::to_string(a.vertices.size())+")";
  else if(e.indices!=a.indices)
    out.difference = "packed indices differ";
  else if(e.subMeshes.size()!=a.subMeshes.size())
    out.difference = std::to_string(e.subMeshes.size())+" vs "+std::to_string(a.subMeshes.size())+" sub meshes";
  for(size_t i=0;out.difference.empty() && i<e.subMeshes.size();++i) {
    const auto& x = e.subMeshes[i];
    const auto& y = a.subMeshes[i];
    if(x.material.name!=y.material.name || x.material.group!=y.material.group || x.iboOffset!=y.iboOffset ||
       x.iboLength!=y.iboLength)
      out.difference = "sub mesh "+std::to_string(i)+" ('"+x.material.name+"') differs";
    }
  return out;
  }

// The game's load of dir with over gives the collision mesh, equal to the landscape after extract.
Loaded expectEqual(const std::string& label, const fs::path& dir, const fs::path& over={}) {
  auto loaded = load(dir,over);
  require(loaded.path==WorldCloth::Path::Bundle,label+": extract must take the bundle; log: "+loaded.log);
  require(loaded.input.mesh.has_value() && &loaded.input.select(loaded.landscape)==&*loaded.input.mesh,
          label+": the builder must give the collision mesh and DynamicWorld must get it; log: "+loaded.log);
  const auto& mesh = *loaded.input.mesh;
  const auto line = "[world-collision] chunks "+cookedIndexPath(dir,over).string()+": "+
                    std::to_string(mesh.polygons.material_indices.size())+" triangles, "+
                    std::to_string(mesh.vertices.size())+" vertices, ";
  require(tagged(loaded.log,"[world-collision] ")==1 && loaded.log.find(line)!=std::string::npos,
          label+": the log must hold the line '"+line+"…' alone, got: "+loaded.log);
  auto difference = compareInput(loaded.landscape,mesh);
  require(difference.empty(),label+": the collision mesh differs from the landscape: "+difference);
  const auto packed = comparePacked(loaded.landscape,mesh);
  require(packed.difference.empty(),label+": PackedMesh PK_Physic differs: "+packed.difference);
  // Determinism: a second build of the same load gives the same arrays.
  LogCapture quiet;
  const auto again = worldCollisionInput(loaded.table,true);
  require(again.mesh.has_value(),label+": a second build must give the collision mesh too");
  difference = compareInput(mesh,*again.mesh);
  require(difference.empty(),label+": a second build differs from the first: "+difference);
  std::printf("%s: %zu triangles (%zu taken out as cloth), %zu vertices, %zu materials equal the landscape; "
              "PK_Physic %zu vertices, %zu indices, %zu sub meshes identical; a second build equal; %.1f ms\n",
              label.c_str(),mesh.polygons.material_indices.size(),loaded.cloth.original.polygons.material_indices.size(),
              mesh.vertices.size(),mesh.materials.size(),packed.vertices,packed.indices,packed.subMeshes,
              loaded.input.ms);
  return loaded;
  }

// ---- fixtures ----

void clothFixtures(const fs::path& root) {
  const auto world = clothWorld();
  const auto dir = root/"cloth";
  writeWorldChunks(world.mesh,clothSource,dir);
  cookWorldChunks(dir);
  const auto plain = expectEqual("synthetic cloth world",dir);
  require(plain.cloth.original.polygons.material_indices.size()==88,"the cloth world takes 88 triangles out as cloth");
  const auto moved = root/"cloth-moved", added = root/"cloth-added", removed = root/"cloth-removed";
  writeMovedClothCell(moved,world);
  writeAddedClothCell(added,world);
  writeRemovedClothCell(removed,world);
  const std::pair<const char*,fs::path> overrides[] = {{"override: cell 0,0 with a moved cloth vertex",moved},
    {"override: a new cloth island as added geometry in cell 2,0",added},{"override: cell 0,0 without the ship flag",removed}};
  for(const auto& [label,over]:overrides) {
    cookWorldChunks(dir,over);
    expectEqual(label,dir,over);
    }
  }

void stripFixtures(const fs::path& root) {
  const auto base = stripMesh();
  const auto strip = root/"strip";
  writeWorldChunks(base,stripSource,strip);
  cookWorldChunks(strip);
  expectEqual("strip",strip);
  // The border override: cell 1,0's copy of the vertex it shares with 0,0 moves, so 0,0's copy gets a new id.
  const auto border = writeStripOverride(root/"strip-border",base,true);
  cookWorldChunks(strip,border);
  {
  const auto index = CookedIndex::read(cookedIndexPath(strip,border));
  const auto cells = readWorldChunkManifest(strip).cells;
  size_t renumbered = 0;
  for(size_t i=0;i<cells.size();++i)
    if(cells[i].id==ChunkId{0,0})
      renumbered = index.vertexExceptions(i).size();
  require(renumbered>0 && index.appendedMaterials()==1,
          "the border override must renumber a vertex of cell 0,0 and append its material");
  }
  expectEqual("strip with the border override (a vertex of 0,0 renumbered, a material appended)",strip,border);
  const auto second = writeStripOverride(root/"strip-second",base,false,{2,0});
  cookWorldChunks(strip,second);
  require(CookedIndex::read(cookedIndexPath(strip,second)).appendedMaterials()==1,
          "the override of cell 2,0 must append its material");
  expectEqual("strip with the override of cell 2,0 (a material appended)",strip,second);
  }

void collisionFixture(const fs::path& root) {
  const auto mesh = collisionWorld();
  const auto dir = root/"collision";
  writeWorldChunks(mesh,collisionSource,dir);
  cookWorldChunks(dir);
  const auto loaded = expectEqual("disable_collision, water and two named sector materials over 8 cells",dir);
  // Each special material lies in several cells, and each packs into its own kind of sub mesh.
  for(const auto* name:{"COLLISION_FOLIAGE","COLLISION_LAKE","SECTOR:HALL_A","SECTOR:HALL_B"}) {
    size_t material = 0;
    while(material<loaded.landscape.materials.size() && loaded.landscape.materials[material].name!=name)
      ++material;
    std::vector<uint32_t> cells;
    for(size_t t=0;t<loaded.landscape.polygons.material_indices.size();++t)
      if(loaded.landscape.polygons.material_indices[t]==material &&
         std::find(cells.begin(),cells.end(),loaded.table.triangleChunks[t])==cells.end())
        cells.push_back(loaded.table.triangleChunks[t]);
    require(cells.size()>=2,std::string(name)+" must lie in several cells, it lies in "+std::to_string(cells.size()));
    }
  const auto& collision = *loaded.input.mesh;
  size_t solid = 0;
  for(const auto material:collision.polygons.material_indices)
    solid += !collision.materials[material].disable_collision;
  const PackedMesh packed(collision,PackedMesh::PK_Physic);
  size_t water = 0, sectors = 0;
  for(const auto& sub:packed.subMeshes) {
    water += sub.material.group==asset::MaterialGroup::WATER;
    sectors += sub.material.name.find(':')!=std::string::npos;
    }
  require(solid<collision.polygons.material_indices.size() && packed.indices.size()==solid*3,
          "disable_collision must keep its triangles out of the package");
  require(water==1 && sectors==2,"the package must hold one water sub mesh and the two named sectors apart");
  }

// ---- fallbacks: each case in a fresh copy of the cooked cloth world ----

void expectLandscape(const std::string& label, const fs::path& dir, const fs::path& file, const std::string& reason,
                     bool cooked=true) {
  const auto loaded = load(dir,{},cooked);
  const auto lines = tagged(loaded.log,"[world-collision] ");
  const auto at = loaded.log.find("[world-collision] ");
  std::printf("%s: the stitched landscape; %s\n",label.c_str(),at==std::string::npos ? "no [world-collision] line" :
              loaded.log.substr(at,loaded.log.find('\n',at)-at).c_str());
  require(!loaded.input.mesh && &loaded.input.select(loaded.landscape)==&loaded.landscape,
          label+": the stitched landscape must give the collision; log: "+loaded.log);
  if(reason.empty()) {
    require(lines==0,label+": nothing must be logged, got: "+loaded.log);
    return;
    }
  const auto head = "[world-collision] "+file.string()+": ";
  require(lines==1 && loaded.log.find(head)!=std::string::npos && loaded.log.find(reason)!=std::string::npos &&
          loaded.log.find("; the collision comes from the stitched landscape")!=std::string::npos,
          label+": the log must hold one line '"+head+"…"+reason+"…', got: "+loaded.log);
  }

void fallbacks(const fs::path& root) {
  const auto world = clothWorld();
  const auto cooked = root/"fallback-cooked";
  writeWorldChunks(world.mesh,clothSource,cooked);
  cookWorldChunks(cooked);
  size_t number = 0;
  auto copy = [&] {
    const auto dir = root/("fallback-"+std::to_string(++number));
    fs::copy(cooked,dir,fs::copy_options::recursive);
    return dir;
    };

  // Every file valid, but extract did not take the bundle for this load: that alone keeps the records out.
  {
  const auto loaded = load(cooked,{});
  require(loaded.input.mesh.has_value(),"the cooked cloth world must give the collision mesh");
  LogCapture log;
  const auto refused = worldCollisionInput(loaded.table,false);
  const auto text = log.take();
  const auto line = "[world-collision] "+(cooked/wcl::FileName).string()+": WorldCloth::extract did not take the "
                    "bundle for this load; the collision comes from the stitched landscape";
  std::printf("extract did not take the bundle: the stitched landscape; %s\n",line.c_str());
  require(!refused.mesh && &refused.select(loaded.landscape)==&loaded.landscape && tagged(text,"[world-collision] ")==1 &&
          text.find(line)!=std::string::npos,"without the bundle taken by extract the stitched landscape must give the "
          "collision with the line '"+line+"', got: "+text);
  }

  auto dir = copy();
  expectLandscape("OPENGOTHIC_WCB=0",dir,{},{},false);

  dir = copy();
  fs::remove(dir/wci::FileName);
  expectLandscape("no index",dir,{},{});

  dir = copy();
  fs::remove(dir/wcl::FileName);
  expectLandscape("no world cloth bundle",dir,dir/wcl::FileName,"the world cloth bundle is missing");

  dir = copy();
  auto bytes = fileBytes(dir/wcl::FileName);
  bytes[80] = uint8_t(bytes[80]^1u); // the rules' SHA-256
  writeBytes(dir/wcl::FileName,bytes);
  expectLandscape("a bundle of other rules",dir,dir/wcl::FileName,
                  "was cooked with other world cloth rules than this build's");

  dir = copy();
  fs::remove(dir/"chunks/2_0.wcb");
  expectLandscape("one .wcb missing",dir,dir/"chunks/2_0.wcb","the cell's .wcb is missing");

  dir = copy();
  bytes = fileBytes(dir/"chunks/2_0.wcb");
  bytes.pop_back();
  writeBytes(dir/"chunks/2_0.wcb",bytes);
  expectLandscape("one .wcb truncated",dir,dir/"chunks/2_0.wcb","truncated: ");

  dir = copy();
  fs::copy_file(dir/"chunks/1_0.wcb",dir/"chunks/2_0.wcb",fs::copy_options::overwrite_existing);
  expectLandscape("the .wcb of another cell copied over",dir,dir/"chunks/2_0.wcb",
                  "2_0.wcb was cooked for cell 1,0, world.json lists it for cell 2,0");

  dir = copy();
  writeBytes(dir/"chunks/2_0.glb",padJson(fileBytes(dir/"chunks/2_0.glb")));
  expectLandscape("a GLB of another length at load",dir,dir/wci::FileName,
                  "bytes at world load, the index lists the cell with a GLB of");
  }

}

// ---- the base's NEWWORLD: the same bodies from both inputs ----

void setCollisionMeshFlag(bool enabled) {
  if(enabled)
    unsetenv("OPENGOTHIC_COLLISION_MESH");
  else
    setenv("OPENGOTHIC_COLLISION_MESH","0",1);
  }

// Builds a dense 2x2-cell (128 m x 128 m) synthetic world spanning x in [0, 12800], z in [0, 12800]
// with EARTH, STONE, WATER, named sector S:CELLAR and a disable_collision material, subdivided into
// 16x16 quads per cell (2048 triangles) so Half A (--same) and Half B (coarse <= 5 cm) can be tested.
asset::WorldMesh makeDenseD4World() {
  asset::WorldMesh m;
  auto makeMat = [](const char* name, asset::MaterialGroup grp, bool noCol=false) {
    asset::Material mat {};
    mat.name              = name;
    mat.texture           = "GROUND.TGA";
    mat.group             = grp;
    mat.disable_collision = noCol;
    return mat;
    };
  m.materials = {
    makeMat("MAT_EARTH",   asset::MaterialGroup::EARTH, false),
    makeMat("MAT_STONE",   asset::MaterialGroup::STONE, false),
    makeMat("MAT_WATER",   asset::MaterialGroup::WATER, false),
    makeMat("S:CELLAR",    asset::MaterialGroup::STONE, false),
    makeMat("MAT_NOCOL",   asset::MaterialGroup::WOOD,  true),
    };
  m.features.push_back({{0.f,0.f},0xFFFFFFFFu,{0.f,1.f,0.f}});
  constexpr int N = 32; // 32x32 quads across 2x2 cells (400 cm per step)
  constexpr float step = 400.f;
  m.vertices.reserve(size_t(N+1)*size_t(N+1) + 4);
  for(int iz=0; iz<=N; ++iz)
    for(int ix=0; ix<=N; ++ix) {
      const float x = float(ix)*step;
      const float z = float(iz)*step;
      // Gentle slope + subtle 1.5 cm ripple on interior walkable ground (well within 5 cm budget).
      const bool border = (ix==0 || ix==N || iz==0 || iz==N || ix==N/2 || iz==N/2);
      const float ripple = border ? 0.f : 1.5f * std::sin(float(ix)*0.9f) * std::cos(float(iz)*0.9f);
      const float y = (ix<N/2 ? 0.f : 0.1f*(x - float(N/2)*step)) + ripple;
      m.vertices.push_back({x,y,z});
      }
  auto addTri = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t mat) {
    m.polygons.vertex_indices.push_back(a);
    m.polygons.vertex_indices.push_back(b);
    m.polygons.vertex_indices.push_back(c);
    m.polygons.feature_indices.push_back(0);
    m.polygons.feature_indices.push_back(0);
    m.polygons.feature_indices.push_back(0);
    m.polygons.material_indices.push_back(mat);
    m.polygons.lightmap_indices.push_back(-1);
    m.polygons.flags.push_back({});
    };
  for(int iz=0; iz<N; ++iz)
    for(int ix=0; ix<N; ++ix) {
      uint32_t mat = 0; // EARTH
      if(ix>=N/2 && iz<N/2)
        mat = 1; // STONE
      else if(ix<N/2 && iz>=N/2)
        mat = 2; // WATER
      else if(ix>=N/2 && iz>=N/2)
        mat = 3; // S:CELLAR
      const uint32_t v00 = uint32_t(iz*(N+1)+ix);
      const uint32_t v10 = uint32_t(iz*(N+1)+ix+1);
      const uint32_t v01 = uint32_t((iz+1)*(N+1)+ix);
      const uint32_t v11 = uint32_t((iz+1)*(N+1)+ix+1);
      // Gothic world meshes use left-handed CW front-facing winding (PhysicVbo::addIndex swaps 1<->2 for Jolt CCW).
      addTri(v00,v10,v01,mat);
      addTri(v10,v11,v01,mat);
      }
  // Add a non-collidable overhang quad above the terrain.
  const uint32_t base = uint32_t(m.vertices.size());
  m.vertices.push_back({1000.f,500.f,1000.f});
  m.vertices.push_back({5000.f,500.f,1000.f});
  m.vertices.push_back({1000.f,500.f,5000.f});
  m.vertices.push_back({5000.f,500.f,5000.f});
  addTri(base+0,base+1,base+2,4);
  addTri(base+1,base+3,base+2,4);
  return m;
  }

void d4CollisionContract(const fs::path& root) {
  const auto dir = root/"d4-dense";
  const auto mesh = makeDenseD4World();
  const WorldChunkSource src{"D4TEST.ZEN",12345,0xD4D4D4D4u};
  writeWorldChunks(mesh,src,dir,ChunkId::Size);
  cookWorldChunks(dir);

  // 1. Half A ("same mesh first"): collision.wcol with simplify=false must match draw mesh bit-for-bit.
  {
    CollisionBuildOptions sameOpts;
    sameOpts.simplify = false;
    const auto stats = cookCollisionBundle(dir,{},{},sameOpts);
    require(stats.written && stats.outputTriangles==stats.inputTriangles && stats.maxErrorCm==0.f,
            "D4 Half A: --same collision.wcol must preserve exact triangle count and 0 error");
    const auto loaded = load(dir,{});
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::CollisionBundle,
            "D4 Half A: worldCollisionInput must select CollisionBundle");
    require(loaded.input.probe().find("input=collision-bundle")!=std::string::npos,
            "D4 Half A: probe must report input=collision-bundle");
    const auto packed = comparePacked(loaded.landscape,*loaded.input.mesh);
    require(packed.difference.empty(),"D4 Half A: PackedMesh PK_Physic must match draw mesh: "+packed.difference);
    const auto drawProbe = StaticCollisionProbe::probe(loaded.landscape,loaded.cloth.original,loaded.table);
    const auto colProbe  = StaticCollisionProbe::probe(*loaded.input.mesh,loaded.cloth.original,loaded.table);
    require(StaticCollisionProbe::sameNavigation(drawProbe.navigation,colProbe.navigation),
            "D4 Half A: navigation geometry must be byte-identical");
    require(drawProbe.rays==colProbe.rays,"D4 Half A: all rays must match bit-for-bit");
  }

  // 2. Half B ("coarse mesh"): simplify=true with 5 cm tolerance must drastically reduce triangles
  //    while keeping rays within <= 5 cm and preserving materials, water, sectors and 64 m chunk seams.
  {
    CollisionBuildOptions coarseOpts;
    coarseOpts.simplify      = true;
    coarseOpts.targetErrorCm = 5.0f;
    const auto stats = cookCollisionBundle(dir,{},{},coarseOpts);
    require(stats.written && stats.outputTriangles < stats.inputTriangles/4 && stats.maxErrorCm <= 5.0f,
            "D4 Half B: coarse collision.wcol must reduce triangles >4x within 5 cm error (got "+
            std::to_string(stats.inputTriangles)+" -> "+std::to_string(stats.outputTriangles)+
            ", err="+std::to_string(stats.maxErrorCm)+")");
    const auto loaded = load(dir,{});
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::CollisionBundle,
            "D4 Half B: worldCollisionInput must select coarse CollisionBundle");

    DynamicWorld dwDraw(nullptr,loaded.landscape,&loaded.cloth.original);
    DynamicWorld dwCoarse(nullptr,*loaded.input.mesh,&loaded.cloth.original);
    constexpr uint32_t landMask  = 1u<<DynamicWorld::C_Landscape;
    constexpr uint32_t waterMask = 1u<<DynamicWorld::C_Water;
    float maxHeightErr = 0.f;
    size_t checkedRays = 0;
    auto checkRay = [&](float x, float z, uint32_t mask) {
      const auto a = StaticCollisionProbe::rayCast(dwDraw,{x,2000.f,z},{x,-500.f,z},mask);
      const auto b = StaticCollisionProbe::rayCast(dwCoarse,{x,2000.f,z},{x,-500.f,z},mask);
      require(a.hasHit==b.hasHit,"D4 Half B: ray hit mismatch at ("+std::to_string(x)+","+std::to_string(z)+")");
      if(a.hasHit) {
        const float dy = std::abs(a.point.y - b.point.y);
        maxHeightErr = std::max(maxHeightErr,dy);
        require(dy<=5.1f,"D4 Half B: ray height error "+std::to_string(dy)+" cm exceeds 5 cm");
        require(a.material==b.material,"D4 Half B: ray material differs at ("+std::to_string(x)+","+std::to_string(z)+")");
        const std::string sa = a.sector ? a.sector : "";
        const std::string sb = b.sector ? b.sector : "";
        require(sa==sb,"D4 Half B: ray sector differs ('"+sa+"' vs '"+sb+"')");
        ++checkedRays;
        }
      };
    // Interior grid rays across all 4 material/sector quadrants (staying inside outer rim).
    for(float x=200.f; x<=12600.f; x+=800.f)
      for(float z=200.f; z<=12600.f; z+=800.f) {
        if(std::abs(x-6400.f)<5.f || std::abs(z-6400.f)<5.f)
          continue; // skip exact material seam line where both sides meet
        checkRay(x,z,landMask);
        checkRay(x,z,waterMask);
        }
    // 64 m chunk boundary seam check at -1/0/+1 mm away from quadrant junction.
    for(float along=400.f; along<=6000.f; along+=400.f)
      for(float off:{-0.1f,0.f,0.1f}) {
        const auto d = StaticCollisionProbe::rayCast(dwDraw,{6400.f+off,2000.f,along},{6400.f+off,-500.f,along},landMask);
        const auto r = StaticCollisionProbe::rayCast(dwCoarse,{6400.f+off,2000.f,along},{6400.f+off,-500.f,along},landMask);
        require(d.hasHit,"D4 Half B: reference draw ray must hit on 64 m chunk border");
        require(r.hasHit,"D4 Half B: seam crack detected on 64 m chunk border");
        ++checkedRays;
        }
    require(checkedRays>=200,"D4 Half B: expected >=200 checked rays");
    std::printf("D4 coarse collision.wcol: %llu -> %llu tris, err<=%.2f cm (ray max dy=%.2f cm across %zu rays)\n",
                static_cast<unsigned long long>(stats.inputTriangles),
                static_cast<unsigned long long>(stats.outputTriangles),
                double(stats.maxErrorCm),double(maxHeightErr),checkedRays);
  }

  // 3. Kill-switch OPENGOTHIC_COLLISION_MESH=0 must bypass collision.wcol and fall back to Chunks.
  {
    setCollisionMeshFlag(false);
    const auto loaded = load(dir,{});
    setCollisionMeshFlag(true);
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::Chunks,
            "D4 kill-switch: OPENGOTHIC_COLLISION_MESH=0 must fall back to Chunks");
  }

  // 4. Corrupted collision.wcol must fall back gracefully to Chunks without failing load.
  {
    const auto colPath = cookedCollisionPath(dir);
    const std::string junk = "corrupt-wcol";
    gothicglb::writeFile(colPath,junk.data(),junk.size());
    const auto loaded = load(dir,{});
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::Chunks,
            "D4 fallback: corrupted collision.wcol must fall back to Chunks");
    require(loaded.log.find("[world-collision]")!=std::string::npos,
            "D4 fallback: corrupted collision.wcol must log a warning");
    fs::remove(colPath);
  }

  // 5. Explicit role="collision" GLB in world.json (partial cells + draw fallback for others).
  {
    const auto glbDir = root/"d4-role-glb";
    writeWorldChunks(mesh,src,glbDir,ChunkId::Size);
    // Write a simplified 2-triangle collision GLB for cell 0_0 (covering x,z in [0,6400], y=0, EARTH).
    asset::WorldMesh col00;
    asset::Material earth {};
    earth.name = "MAT_EARTH";
    earth.texture = "GROUND.TGA";
    earth.group = asset::MaterialGroup::EARTH;
    col00.materials = {earth};
    col00.vertices = {{0.f,0.f,0.f},{6400.f,0.f,0.f},{0.f,0.f,6400.f},{6400.f,0.f,6400.f}};
    col00.polygons.vertex_indices = {0,1,2, 1,3,2};
    col00.polygons.material_indices = {0,0};
    writeCollisionGlb(col00,glbDir/"chunks/0_0_collision.glb");

    // Rewrite chunks/0_0.glb string entry in world.json to an object entry with role="collision".
    const auto wjPath = glbDir/"world.json";
    auto wjBytes = gothicglb::readFile(wjPath);
    std::string wj(wjBytes.begin(),wjBytes.end());
    const std::string needle = "\"chunks/0_0.glb\"";
    const auto pos = wj.find(needle);
    require(pos!=std::string::npos,"D4 role=collision: expected chunks/0_0.glb in world.json");
    wj.replace(pos,needle.size(),
               "{\"cell\":[0,0],\"meshes\":[{\"file\":\"chunks/0_0.glb\",\"role\":\"draw\",\"level\":0},"
               "{\"file\":\"chunks/0_0_collision.glb\",\"role\":\"collision\"}]}");
    gothicglb::writeFile(wjPath,wj.data(),wj.size());

    const auto loaded = load(glbDir,{},false);
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::CollisionGlb,
            "D4 role=collision: worldCollisionInput must select CollisionGlb");
    require(loaded.input.probe().find("input=collision-glb")!=std::string::npos,
            "D4 role=collision: probe must report input=collision-glb");
    require(loaded.input.mesh->polygons.material_indices.size() < loaded.landscape.polygons.material_indices.size(),
            "D4 role=collision: partial collision GLB must reduce triangle count");
    DynamicWorld dw(nullptr,*loaded.input.mesh,&loaded.cloth.original);
    const auto r00 = StaticCollisionProbe::rayCast(dw,{3200.f,1000.f,3200.f},{3200.f,-500.f,3200.f},1u<<DynamicWorld::C_Landscape);
    const auto r11 = StaticCollisionProbe::rayCast(dw,{9600.f,1000.f,9600.f},{9600.f,-500.f,9600.f},1u<<DynamicWorld::C_Landscape);
    require(r00.hasHit && std::abs(r00.point.y)<0.1f && r00.material==asset::MaterialGroup::EARTH,
            "D4 role=collision: cell 0_0 ray must hit collision GLB at y=0 EARTH");
    require(r11.hasHit && r11.sector!=nullptr && std::string(r11.sector)=="S:CELLAR",
            "D4 role=collision: cell 1_1 without collision GLB must fall back to draw mesh (S:CELLAR)");
    std::puts("D4 role=collision GLB (partial + draw fallback) passed");
  }
  }

// The two DynamicWorlds go through the shared probe (staticcollision_probe.h).
struct WorldCollisionChunksContract {
  static void compare(const Loaded& loaded) {
    const auto stitched = StaticCollisionProbe::probe(loaded.landscape,loaded.cloth.original,loaded.table);
    const auto chunks   = StaticCollisionProbe::probe(*loaded.input.mesh,loaded.cloth.original,loaded.table);
    const auto& a = stitched.navigation;
    require(StaticCollisionProbe::sameNavigation(a,chunks.navigation),
            "NEWWORLD: the navigation geometry of the two DynamicWorlds differs");
    require(stitched.rays.size()==chunks.rays.size() && stitched.grid==chunks.grid,"NEWWORLD: ray counts differ");
    size_t hits[2] = {}, sectors = 0;
    for(size_t i=0;i<stitched.rays.size();++i) {
      require(stitched.rays[i]==chunks.rays[i],"NEWWORLD: ray "+std::to_string(i)+" differs (hit, point, normal, "
              "material or sector)");
      if(i<stitched.grid)
        hits[i%2] += stitched.rays[i].hit;
      sectors += !stitched.rays[i].sector.empty();
      }
    require(hits[0]>0 && hits[1]>0 && stitched.grid>=4000 && sectors>0,
            "NEWWORLD: the rays must hit land, water and named sectors");
    std::printf("NEWWORLD: two DynamicWorlds (%.0f ms from the stitched landscape, %.0f ms from the collision mesh): "
                "navigation %zu+%zu triangles byte-identical; %zu vertical grid rays (%zu land, %zu water hits) and "
                "%zu short rays through named sector triangles identical, %zu rays in a named sector\n",
                stitched.buildMs,chunks.buildMs,a.triangles.size()/3,a.waterTriangles.size()/3,stitched.grid,hits[0],
                hits[1],stitched.rays.size()-stitched.grid,sectors);
    }

  static void newWorld(const fs::path& root, const fs::path& world) {
    const auto scratch = root/"NEWWORLD";
    const auto inBase = cookedFiles(world);
    linkWorld(world,scratch);
    const auto started = Clock::now();
    const auto stats = cookWorldChunks(scratch);
    std::printf("NEWWORLD cooked beside its GLBs in %s: %zu cells, %.1f s\n",scratch.string().c_str(),stats.cells,
                ms(started,Clock::now())/1000.0);
    require(cookedFiles(world)==inBase,"the base must not be written");
    const auto loaded = expectEqual("base NEWWORLD",scratch);
    compare(loaded);
    }
  };

int main(int argc, char** argv) {
  try {
    TemporaryDirectory temporary;
    fs::create_directories(temporary.path);
    if(argc==2 && std::string_view(argv[1])=="--d4") {
      d4CollisionContract(temporary.path);
      std::puts("World collision D4 contract passed");
      return EXIT_SUCCESS;
      }
    clothFixtures(temporary.path);
    stripFixtures(temporary.path);
    collisionFixture(temporary.path);
    fallbacks(temporary.path);
    d4CollisionContract(temporary.path);

    const auto* gothic = std::getenv("GOTHIC_DIR");
    require(gothic!=nullptr && *gothic!='\0',"GOTHIC_DIR must point to a Gothic II installation");
    const char* args[] = {"gothic-worldcollision-chunks-contract","-g",gothic};
    CommandLine commandLine(3,args);
    Resources resources;
    Resources::loadBase();
    const auto base = Resources::worldBaseDir("NEWWORLD.ZEN");
    require(!base.empty() && fs::exists(base/"world.json"),"the base has no NEWWORLD");
    WorldCollisionChunksContract::newWorld(temporary.path,base);
    std::puts("World collision from chunk records contract passed");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& error) {
    std::fprintf(stderr,"FAIL: %s\n",error.what());
    return EXIT_FAILURE;
    }
  }

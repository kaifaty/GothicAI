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
#include "import/groundmaterials.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/watermap.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/physicmeshshape.h"
#include "physics/physicvbo.h"
#include "physics/staticcollision.h"
#include "physics/terrainqueries.h"
#include "physics/watervelocityfield.h"
#include "world/wayheights.h"
#include "world/world.h"
#include "world/waypoint.h"
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <thread>
#include "physics/worldcloth.h"
#include "game/movealgo.h"
#include "physics/worldclothbundle.h"
#include "physics/worldcollisionbuild.h"
#include "physics/worldcollisionbundle.h"
#include "physics/worldcollisionmesh.h"
#include "physics/worldcollisionpages.h"
#include "resources.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldchunks.h"
#include "staticcollision_probe.h"
#include "worldcloth_fixtures.h"

#include <algorithm>
#include <atomic>
#include <future>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <set>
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
  expectLandscape("JIVAT_WCB=0",dir,{},{},false);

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
#ifdef _WIN32
  _putenv_s("JIVAT_COLLISION_MESH",enabled ? "" : "0");
#else
  if(enabled)
    unsetenv("JIVAT_COLLISION_MESH");
  else
    setenv("JIVAT_COLLISION_MESH","0",1);
#endif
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

// Builds a 3x3-cell (192 m x 192 m) synthetic world spanning x, z in [0, 19200] cm so
// simplifyDomain() exercises all 3 passes of simplifyTiledPass(), material seams across
// 64 m and 128 m tile boundaries, disable_collision filtering, open outer borders, and
// interior non-manifold edges (via a vertical fin reusing exact ground vertices).
asset::WorldMesh makeMultiPassD4World() {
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
  constexpr int N = 48; // 48x48 quads across 3x3 cells (400 cm per step)
  constexpr float step = 400.f;
  m.vertices.reserve(size_t(N+1)*size_t(N+1) + 7u);
  for(int iz=0; iz<=N; ++iz)
    for(int ix=0; ix<=N; ++ix) {
      const float x = float(ix)*step;
      const float z = float(iz)*step;
      const bool border = (ix==0 || ix==N || iz==0 || iz==N || ix%16==0 || iz%16==0);
      const float ripple = border ? 0.f : 1.5f * std::sin(float(ix)*0.9f) * std::cos(float(iz)*0.9f);
      const float y = (ix<32 ? 0.f : 0.05f*(x - 12800.f)) + ripple;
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
      uint32_t mat = 0u; // MAT_EARTH
      if(ix>=24 && iz<24)
        mat = 1u; // MAT_STONE
      else if(ix<24 && iz>=24)
        mat = 2u; // MAT_WATER
      else if(ix>=24 && iz>=24)
        mat = 3u; // S:CELLAR
      const uint32_t v00 = uint32_t(iz*(N+1)+ix);
      const uint32_t v10 = uint32_t(iz*(N+1)+ix+1);
      const uint32_t v01 = uint32_t((iz+1)*(N+1)+ix);
      const uint32_t v11 = uint32_t((iz+1)*(N+1)+ix+1);
      addTri(v00,v10,v01,mat);
      addTri(v10,v11,v01,mat);
      }
  // Interior vertical fin inside cell (1,1) along x=8000 (ix=20), z in [8000,8800] (iz=20..22).
  // Reuses exact ground vertices along x=8000 so base edges share 3 distinct faces.
  const uint32_t finTopBase = uint32_t(m.vertices.size());
  for(int iz=20; iz<=22; ++iz) {
    const uint32_t g = uint32_t(iz*(N+1)+20);
    const auto& gv = m.vertices[g];
    m.vertices.push_back({gv.x, gv.y + 200.f, gv.z});
    }
  for(uint32_t k=0; k<2u; ++k) {
    const uint32_t b0 = uint32_t((20u+k)*uint32_t(N+1) + 20u);
    const uint32_t b1 = uint32_t((21u+k)*uint32_t(N+1) + 20u);
    const uint32_t t0 = finTopBase + k;
    const uint32_t t1 = finTopBase + k + 1u;
    addTri(b0,b1,t0,1u);
    addTri(b1,t1,t0,1u);
    }
  // Non-collidable overhang quad crossing the (6400, 6400) tile junction.
  const uint32_t base = uint32_t(m.vertices.size());
  m.vertices.push_back({5000.f,500.f,5000.f});
  m.vertices.push_back({7800.f,500.f,5000.f});
  m.vertices.push_back({5000.f,500.f,7800.f});
  m.vertices.push_back({7800.f,500.f,7800.f});
  addTri(base+0u,base+1u,base+2u,4u);
  addTri(base+1u,base+3u,base+2u,4u);
  return m;
  }

const CookedSet& sourceSet(const Loaded& loaded) {
  const auto* set=loaded.table.source->cooked().cookedSet();
  require(set!=nullptr,"pages need a verified chunk index");
  return *set;
  }

void checkPages(const Loaded& loaded,const CookedCollisionStats& stats,const asset::WorldMesh& source) {
  const auto pages=CollisionPages::open(sourceSet(loaded),&stats.sourceSha256);
  const ChunkId cell{0,0};
  const auto owners=pages.select(std::array{cell,cell});
  const auto region=pages.read(owners);
  uint64_t bytes=0;
  for(const auto id:owners)
    bytes+=pages.blocks()[id].bytes;
  require(stats.pagesWritten && !region.triangles.empty() && region.bytesRead==bytes &&
          bytes+pages.catalogueBytes()<stats.pagesBytes,"one cell must read only its distinct owner blocks");
  const auto full=pages.readAll();
  const auto diff=compareInput(source,full.mesh);
  require(diff.empty(),"page round trip: "+diff);
  require(comparePacked(source,full.mesh).difference.empty(),"page packing changed");
  require(full.bytesRead+pages.catalogueBytes()==stats.pagesBytes,"incomplete page coverage");
  std::printf("Pages (%d,%d): %zu/%zu blocks, %llu catalogue + %llu payload / %llu bytes, %zu/%zu faces\n",
              cell.x,cell.z,owners.size(),pages.blocks().size(),
              static_cast<unsigned long long>(pages.catalogueBytes()),static_cast<unsigned long long>(bytes),
              static_cast<unsigned long long>(stats.pagesBytes),region.triangles.size(),full.triangles.size());
  const auto resident=StaticCollisionProbe::probe(source,loaded.cloth.original,loaded.table);
  const auto assembled=StaticCollisionProbe::probe(full.mesh,loaded.cloth.original,loaded.table);
  require(StaticCollisionProbe::sameNavigation(resident.navigation,assembled.navigation) &&
          resident.rays==assembled.rays && resident.queries==assembled.queries,"pages changed D4 hits or queries");
  auto partial=TerrainQueries::create(nullptr,std::make_shared<CollisionPages>(pages),std::array{cell},&loaded.cloth.original);
  auto& collision=partial->collision();
  const auto bodies=collision.bodyCount();
  const auto nav=partial->navigationGeometry();
  require(StaticCollisionProbe::sameNavigation(resident.navigation,nav) &&
          NavMesh::cacheKey(nav,{},"world")==NavMesh::cacheKey(resident.navigation,{},"world"),
          "navigation changed with the active cell");
  collision.terrainQueries()->prepareAll();
  const auto detached=StaticCollisionProbe::probe(*partial,source,loaded.table);
  require(resident.rays==detached.rays && StaticCollisionProbe::sameNavigation(nav,detached.navigation),
          "detached terrain changed a hit or the navigation snapshot");
  require(collision.bodyCount()==bodies,"query preparation created a distant physics body");
  std::printf("Pages: %zu rays, %zu queries (%zu duplicates) and navigation identical\n",
              resident.rays.size(),resident.queries.size(),resident.duplicates);
  }

void pageFailures(CookedSet set,const CookedCollisionStats& stats) {
  // Only metadata survives from the level. No WCOL, GLBs or WCBs in this directory.
  const auto original=set.index.parent_path()/CollisionPages::FileName;
  set.dir=set.index.parent_path()/"detached";
  set.index=set.dir/wci::FileName;
  fs::create_directories(set.dir);
  const auto path=set.index.parent_path()/CollisionPages::FileName;
  fs::copy_file(original,path);
  const auto saved=gothicglb::readFile(path);
  const auto pages=CollisionPages::open(set);
  const std::array first={ChunkId{0,0}};
  const auto ids=pages.select(first);
  require(!ids.empty() && ids.back()+1<pages.blocks().size(),"fixture needs a distant block");
  const auto rejects=[](const auto& operation,const char* why) {
    try { operation(); }
    catch(const std::runtime_error& e) {
      require(std::string_view(e.what()).find(why)!=std::string_view::npos,e.what());
      return;
      }
    throw std::runtime_error(std::string("pages accepted: ")+why);
    };
  auto other=set;
  other.indexSha256[0]^=1;
  rejects([&] { CollisionPages::open(other); },"index changed");
  auto source=stats.sourceSha256;
  source[0]^=1;
  rejects([&] { CollisionPages::open(set,&source); },"collision source changed");

  auto broken=saved;
  broken[size_t(pages.blocks().back().offset)]^=1;
  rejects([&] {
    writeCookedFile(path,broken,{},[](const fs::path&) { throw std::runtime_error("interrupted"); });
    },"interrupted");
  require(gothicglb::readFile(path)==saved,"failed verification published a partial file");
  gothicglb::writeFile(path,broken.data(),broken.size());
  const auto damaged=CollisionPages::open(set);
  require(!damaged.read(ids).triangles.empty(),"unrelated corruption blocked a local read");
  rejects([&] { damaged.readAll(); },"checksum mismatch at");
  broken=saved;
  const size_t index=saved.size()-size_t(pages.catalogueBytes());
  broken[index]^=1;
  gothicglb::writeFile(path,broken.data(),broken.size());
  rejects([&] { CollisionPages::open(set); },"catalogue checksum");
  broken=saved;
  const auto rules=WorldCloth::rulesSha256();
  const auto end=broken.data()+broken.size();
  const auto it=std::search(broken.data()+index,end,rules.begin(),rules.end());
  require(it!=end,"missing cloth rules");
  *it^=1;
  const auto hash=sha256Bytes(std::span(broken).subspan(index,broken.size()-index-48));
  std::copy(hash.begin(),hash.end(),end-hash.size());
  gothicglb::writeFile(path,broken.data(),broken.size());
  rejects([&] { CollisionPages::open(set); },"cloth rules changed");
  gothicglb::writeFile(path,saved.data(),saved.size()-1);
  rejects([&] { CollisionPages::open(set); },"footer");
  gothicglb::writeFile(path,saved.data(),saved.size());
  }

void pageOwnership(CookedSet set,const asset::WorldMesh& input) {
  set.index=set.index.parent_path()/"ownership"/wci::FileName;
  fs::create_directories(set.index.parent_path());
  asset::WorldMesh m;
  m.materials=input.materials;
  // Coincident cyclic faces cross the origin and a second seam. The ledge
  // straddles x=6400, with its bottom and top on opposite sides.
  m.vertices={{-100,0,0},{13000,0,0},{-100,0,100},
              {6200,0,300},{6400,0,300},{6400,0,500},{6400,40,300},{6400,40,500},{6600,40,300}};
  m.polygons.vertex_indices={0,1,2, 1,2,0, 3,4,5, 4,6,5, 5,6,7, 6,8,7};
  m.polygons.material_indices={0,1,0,0,0,0};
  CollisionPages::cook(set,m,{});
  const auto pages=CollisionPages::open(set);
  const std::array cells={ChunkId{-1,0},ChunkId{2,0}};
  const auto ids=pages.select(cells);
  require(ids.size()==1 && pages.select(std::array{cells.front()})==ids &&
          pages.select(std::array{cells.back()})==ids,"crossing faces must share one owner");
  require(pages.read(ids).triangles==std::vector<uint32_t>{0,1},"distant request loaded a local ledge");
  const auto part=pages.read(pages.select(std::array{ChunkId{0,0}}));
  require(pages.blocks().size()==2 && compareInput(m,part.mesh).empty(),"split ledge or lost duplicate");
  const auto collision=StaticCollision::fromPages(pages,cells,{},false);
  require(collision.land->hasRayDuplicates(0),"lost duplicate ray references");

  // Two independent files reuse local IDs. The second crosses a negative
  // boundary only after translation, and both floors occupy the same XZ.
  auto adjacent=set;
  adjacent.index=set.index.parent_path()/"adjacent"/wci::FileName;
  fs::create_directories(adjacent.index.parent_path());
  auto upper=m;
  for(auto& v:upper.vertices)
    v.y+=10;
  CollisionPages::cook(adjacent,upper,{});
  auto pair=std::make_shared<CollisionPages>(pages);
  pair->attach(CollisionPages::open(adjacent),{-175,140,-30});
  const auto remote=pair->read(pair->select(std::array{ChunkId{-1,-1}}));
  require(!pages.neighbourCovers(-275,-30) && pair->neighbourCovers(-275,-30),"translated neighbour coverage missing");
  require(remote.triangles==std::vector<uint32_t>{6,7} && remote.vertices.front()==9 &&
          remote.mesh.vertices.front()==asset::Vec3{-275,150,-30} &&
          remote.mesh.polygons.material_indices.front()==m.materials.size(),"translated page IDs or coordinates lost");
  const auto both=pair->readAll();
  require(both.vertices.size()==18 && both.triangles.size()==12 && pair->identity()!=pages.identity() &&
          !pair->fromNeighbour(5) && pair->fromNeighbour(6) && !pair->fromNeighbour(UINT32_MAX),
          "regional catalogue collision");
  auto scene=TerrainQueries::createMoving(pair,{4,1024*1024});
  scene->terrainWindow().prime(World::terrainDemand({1000,0,20},500,500,.25f,10));
  const auto cast=[&](float y) {
    return scene->collision().rayCast({1000,y,20},{1000,-100,20},1u<<DynamicWorld::C_Landscape,true);
    };
  const auto top=cast(300),bottom=cast(80);
  require(top.hasHit && bottom.hasHit && pair->fromNeighbour(top.sourceTriangle) &&
          !pair->fromNeighbour(bottom.sourceTriangle) && std::abs(top.point.y-150)<.1f && std::abs(bottom.point.y)<.1f,
          "moving Jolt surface did not retain both regions");

  // Only the mountain is active. The recovery limit must still be a hundred
  // metres below the valley, even before the valley has been queried.
  set.index=set.index.parent_path()/"valley"/wci::FileName;
  fs::create_directories(set.index.parent_path());
  m.vertices={{0,1000,0},{500,1000,0},{0,1000,500},
              {8000,-20000,0},{8500,-20000,0},{8000,-20000,500},
              {8000,-18000,0},{8500,-18000,0},{8000,-18000,500},
              {8000,-19500,0},{8500,-19500,0},{8000,-19500,500}};
  // The upward water query sees the underside of the surface.
  m.polygons.vertex_indices={0,1,2,3,4,5,6,8,7,9,10,11,9,11,10};
  m.polygons.material_indices={0,0,2,0,0};
  CollisionPages::cook(set,m,{});
  auto mountains=TerrainQueries::create(nullptr,std::make_shared<CollisionPages>(CollisionPages::open(set)),
                                       std::array{ChunkId{0,0}});
  auto& world=mountains->collision();
  auto item=world.addDynamicBody(new JPH::BoxShape(JPH::Vec3::sReplicate(.1f)),
                                 Tempest::Matrix4x4::mkIdentity(),.5f,1.f);
  item->setPosition({8200,-19000,100});
  world.tick(1);
  require(item->position().y < -18000,"mountain window recovered an item above the valley");
  item->setPosition({8200,-31000,100});
  world.tick(1);
  require(item->position().y > -100,"item was not recovered below the global limit");
  world.terrainQueries()->prepareAll();
  const auto wet=mountains->waterRay({8200,-19000,100},0);
  require(wet.hasCol && std::abs(wet.wdepth+18000)<.1f,"distant water outside the local grid");
  require(!mountains->waterRay({8200,-19900,100},0).hasCol,"water passed through the cave ceiling");
  WayHeights heights({},{});
  const auto* path=heights.tryProfile({8100,-20000,100},{8300,-20000,100},50,.7f,*mountains);
  require(path && std::abs(path->heightAt({8200,-20000,100})+20000)<.1f,"distant route climbed onto the cave roof");
  }

void distantQueries(const CollisionPages& pages,const fs::path& dir) {
  const auto source=std::make_shared<CollisionPages>(pages);
  auto partial=TerrainQueries::create(nullptr,source,std::array{ChunkId{0,0}});
  auto& collision=partial->collision();
  auto& terrain=*collision.terrainQueries();
  const auto bodies=collision.bodyCount();
  const Tempest::Vec3 from{8800,240,9600},to{9600,320,9600};
  const auto saved=partial->validateSectorName("S:CELLAR");
  require(saved=="S:CELLAR" && partial->validateSectorName("missing").empty(),"sector not available at restore");
  WayPoint point({9600,880,9600},"REMOTE");
  WayHeights heights({},{});
  bool rejected=false;
  try { heights.adjust(point,*partial); }
  catch(const std::runtime_error&) { rejected=true; }
  require(rejected && heights.misses()==0 && !heights.tryProfile(from,to,50,.7f,*partial),
          "missing terrain produced a waypoint or a cached path");
  const auto epoch=collision.landscapeStaticEpoch();
  terrain.servicePending();
  const auto deadline=Clock::now()+std::chrono::seconds(10);
  while(!partial->terrainReady(from,to) && Clock::now()<deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    terrain.servicePending();
    }
  require(collision.landscapeStaticEpoch()!=epoch && partial->terrainReady(from,to) &&
          heights.tryProfile(from,to,50,.7f,*partial),
          "ground profile did not recover after the background read");
  heights.adjust(point,*partial);
  const auto hit=partial->landRay(point.position());
  require(hit.hasCol && hit.sector && hit.sector==saved.data() && std::abs(point.groundPos.y-320)<2,
          "incorrect distant support or sector");
  terrain.prepareAll();
  require(saved==partial->validateSectorName("S:CELLAR") && saved.data()==partial->landRay(point.position()).sector,
          "replacing query geometry invalidated a saved sector");
  require(collision.bodyCount()==bodies,"distant support created physics bodies");
  const auto water=partial->navigationRay({3100,500,9500},{3100,-500,9500},nullptr);
  require(water.hasCol && water.kind==DynamicWorld::NavigationHit::Water,"water lost in combined ray");
  require(partial->landSweep(point.position(),10,1000).hasCol,"distant sweep missed terrain");

  auto other=TerrainQueries::create(nullptr,source,std::array{ChunkId{1,1}});
  const auto nav=partial->navigationGeometry();
  require(StaticCollisionProbe::sameNavigation(nav,other->navigationGeometry()) && !nav.waterTriangles.empty(),
          "moving the active region changed water or navigation");
  NavMesh route;
  route.buildOrLoad(nav,{},dir/"remote-nav","D4TEST");
  require(route.findPath({20,0,20},{96,3.2f,96}).complete,"no route across the unloaded cells");
  auto door=collision.addCollisionBody(new JPH::BoxShape(JPH::Vec3(.1f,1.f,1.f)),
                                      Tempest::Matrix4x4::mkIdentity(),.5f,DynamicWorld::C_Object,true);
  door->setPosition({9200,400,9600});
  const Tempest::Vec3 eye{8800,400,9600},target{9600,400,9600};
  require(partial->ray(eye,target).hasCol,"closed door did not block a distant ray");
  const auto count=collision.staticTriangles([](const auto&) {},true);
  require(count[0]==1 && count[2]==1 && count[3]==1 &&
          StaticCollisionProbe::sameNavigation(nav,partial->navigationGeometry()),"kinematic export categories");
  door->setPosition({9200,400,10000});
  require(!partial->ray(eye,target).hasCol,"moved door still blocks a distant ray");
  std::puts("Terrain: deferred profile, distant support, sector lifetime, route, water and moving door passed");
  }

constexpr TerrainWindow::Limits routeLimits{24,512*1024};

void finishWindow(TerrainWindow& window,const TerrainDemand& target) {
  const auto deadline=Clock::now()+std::chrono::seconds(30);
  while(window.update(target)==TerrainWindow::State::Loading) {
    require(Clock::now()<deadline,"timed out preparing terrain window");
    std::this_thread::yield();
    }
  require(window.error().empty(),window.error());
  }

using Route=std::vector<std::vector<uint32_t>>;

Route movingRoute(std::shared_ptr<const CollisionPages> pages,const asset::WorldMesh& sourceMesh,bool reverse) {
  using Tempest::Vec3;
  const auto demand=[](const Vec3& p) {return World::terrainDemand(p,500,500,.25f,10);};
  const Vec3 start{3200,0,3030};
  const auto initial=demand(start);
  const auto first=pages->select(initial.requiredLo,initial.requiredHi);
  require(first.size()>=2,"route needs two mandatory reads");
  // Block one of the first two reads until the other worker has published
  // its slot and taken a third job. Only the initial load has a barrier.
  std::promise<void> third;
  auto signal=third.get_future().share();
  std::atomic_uint reads=0;
  auto scene=TerrainQueries::createMoving(pages,routeLimits,[&](const CollisionPages& source,uint32_t id) {
    const auto n=++reads;
    if(n==3)
      third.set_value();
    if(n<=2 && id==first[reverse ? 0u : 1u])
      require(signal.wait_for(std::chrono::seconds(5))==std::future_status::ready,"no independent terrain reader");
    return source.readBlock(id);
    });
  auto& world=scene->collision();
  auto& window=scene->terrainWindow();
  // The resident strip exceeds Jolt's 256 m mesh partition threshold.
  // Apply the same internal-edge policy to both landscapes.
  StaticCollision reference([&]() -> const asset::WorldMesh& {return sourceMesh;},{},true);
  CollisionWorld whole;
  auto ground=whole.addChunkedLandscape(reference.landShape,*reference.land,DynamicWorld::materialFriction(asset::MaterialGroup::NONE));
  finishWindow(window,initial);
  const auto baseline=window.stats();
  const auto shapeBytes=world.staticCollisionStats().mSizeBytes;
  require(baseline.reads==baseline.active && baseline.active<pages->blocks().size(),"window read the whole level");
  auto hero=world.createVirtualCharacter(25,180,start);
  auto matrix=Tempest::Matrix4x4::mkIdentity();
  matrix.translate(start.x,10,3370);
  auto box=world.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),matrix,0,1);
  auto control=whole.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),matrix,0,1);
  constexpr uint64_t dt=17;
  constexpr auto land=1u<<DynamicWorld::C_Landscape;
  CollisionWorld::CharacterMoveResult pose;
  for(int i=0;i<60;++i) {
    pose=hero->move({},dt,50,.785398163f,80,nullptr);
    world.tick(dt);
    whole.tick(dt);
    }
  require(pose.grounded && world.bodyCount()==2,"moving scene must start with support and a box");
  const auto settled=box->position();
  float drift=0;
  Route events;
  auto cell=ChunkId::fromPosition(start.x,start.z);
  std::vector<double> times;
  for(int cycle=0;cycle<2;++cycle) {
    for(float dx:{8.f,-8.f})
      for(int frame=0;frame<3200;++frame) {
        const Vec3 step{dx,0,0};
        const auto before=Clock::now();
        const auto target=demand(pose.position+step);
        const bool allowed=window.canAdvance(target);
        times.push_back(ms(before,Clock::now()));
        require(allowed,"normal movement exhausted the terrain reserve");
        require(window.covers(target.requiredLo,target.requiredHi) &&
                window.coversObjects(target.requiredObjectsLo(),target.requiredObjectsHi()),
                "movement advanced outside the installed terrain or object range");
        pose=hero->move(step,dt,50,.785398163f,80,nullptr);
        if(frame==0) {
          box->setVelocity({dx/.017f,0,0},{});
          control->setVelocity({dx/.017f,0,0},{});
          }
        world.tick(dt);
        whole.tick(dt);
        drift=std::max({drift,std::abs(box->position().y-settled.y),std::abs(box->position().y-control->position().y)});
        if(!pose.grounded || drift>.5f || world.bodyCount()!=2) {
          std::printf("Route frame %d: grounded %d, hero %.3f %.3f, box %.3f %.3f (settled %.3f, reference %.3f), %zu bodies\n",
                      frame,int(pose.grounded),double(pose.position.x),double(pose.position.y),
                      double(box->position().x),double(box->position().y),double(settled.y),double(control->position().y),world.bodyCount());
          throw std::runtime_error("lost ground or changed body count during streaming");
          }
        const auto now=ChunkId::fromPosition(pose.position.x,pose.position.z);
        if(now==cell)
          continue;
        cell=now;
        const auto floor=world.rayCast(pose.position+Vec3(0,100,0),pose.position-Vec3(0,100,0),land);
        require(floor.hasHit && floor.sourceTriangle!=UINT32_MAX,"lost persistent support ID");
        require(floor.body && floor.body->friction()==ground->friction() && ground->friction()>0,
                "streaming changed ground friction for items and debris");
        std::vector<uint32_t> event{uint32_t(cell.x),uint32_t(frame),floor.sourceTriangle};
        for(const auto& hit:world.overlaps(*box,1,land,true)) {
          require(hit.triangle.valid && hit.triangle.sourceTriangle!=UINT32_MAX,"missing box contact ID");
          event.push_back(hit.triangle.sourceTriangle);
          }
        require(event.size()>3,"box lost its support");
        std::sort(event.begin()+3,event.end());
        events.push_back(std::move(event));
        }
    const auto now=window.stats();
    require(events.size()==size_t(cycle+1)*8 && std::abs(pose.position.x-start.x)<5,"missing crossing or drift");
    require(now.active==baseline.active && now.triangles==baseline.triangles && now.reserved==now.active &&
            now.pageBytes==baseline.pageBytes && now.reservedBytes==now.pageBytes &&
            world.staticCollisionStats().mSizeBytes==shapeBytes,"terrain grew after a round trip");
    require(now.peakBytes<=routeLimits.pageBytes && now.evictions>0 &&
            now.reads==now.active+now.evictions,"over budget or reread a shared page");
    }
  const auto stats=window.stats();
  std::sort(times.begin(),times.end());
  std::printf("Route box settled at %.4f cm, maximum height deviation %.4f cm\n",double(settled.y),double(drift));
  std::printf("Moving route %s: %zu events, %zu ticks, 0 holds, 2 bodies, %llu installs, %llu reads, %llu evictions, "
              "%zu blocks, %llu page bytes, %llu peak page bytes, %zu shape bytes, update p99 %.4f max %.4f ms\n",
              reverse ? "B/A" : "A/B",events.size(),times.size(),(unsigned long long)stats.installs,
              (unsigned long long)stats.reads,(unsigned long long)stats.evictions,stats.active,
              (unsigned long long)stats.pageBytes,(unsigned long long)stats.peakBytes,size_t(shapeBytes),
              times[times.size()*99/100],times.back());
  return events;
  }

// The floor probe of the virtual character: the moving surface is one native
// body, so a standing NPC must not cast a ray every step.
void movingFloor(std::shared_ptr<const CollisionPages> pages) {
  using Tempest::Vec3;
  constexpr auto land=1u<<DynamicWorld::C_Landscape;
  constexpr float depth=5000;
  const auto request=[](float x) {return World::terrainDemand({x,0,3030},500,500,.25f,10);};
  auto scene=TerrainQueries::createMoving(pages,routeLimits);
  auto& world=scene->collision();
  auto& window=scene->terrainWindow();
  finishWindow(window,request(5500));
  const auto raysOf=[&](const auto& ask) {
    world.tick(17);
    ask();
    world.tick(17);
    return world.rayCount();
    };

  for(float x=4300;x<=6700;x+=100)
    for(float z:{2300.f,2401.f,3030.f,3999.f,4100.f})
      for(float y:{120.f,1.f,-1.f}) {
        const Vec3 from{x,y,z};
        CollisionWorld::FloorHitCache cache;
        const bool expected=world.rayCast(from,from-Vec3(0,depth,0),land).hasHit;
        require(expected==(y>0 && z>2400 && z<4000),"unexpected floor in the moving fixture");
        for(int i=0;i<2;++i)
          require(world.hasFloorBelowCached(from,depth,land,cache)==expected && cache.valid==expected,
                  "moving floor probe differs from the ray");
        }

  const Vec3 feet{6300,1,3030};
  CollisionWorld::FloorHitCache cache;
  const auto ask=[&] {require(world.hasFloorBelowCached(feet,depth,land,cache),"lost the moving floor");};
  require(raysOf(ask)==1,"first floor probe must cast one ray");
  require(raysOf([&] {for(int i=0;i<10;++i) ask();})==0,"standing over the moving floor cast rays");

  const auto epoch=world.landscapeStaticEpoch();
  finishWindow(window,request(6500));
  require(world.landscapeStaticEpoch()!=epoch,"window did not replace the surface");
  // The allocator may hand the freed address to the new shape. Stage it.
  CollisionWorld::FloorHitCache fresh;
  require(world.hasFloorBelowCached(feet+Vec3(100,0,0),depth,land,fresh) && fresh.bodyId==cache.bodyId,
          "window replaced the surface body");
  cache.shape=fresh.shape;
  require(raysOf(ask)==1,"a replaced surface was trusted by its address");
  require(raysOf(ask)==0,"the new surface was not cached");

  finishWindow(window,request(28800));
  bool rejected=false;
  try { world.hasFloorBelowCached(feet,depth,land,cache); }
  catch(const std::runtime_error&) { rejected=true; }
  require(rejected,"cached floor answered outside prepared coverage");
  std::puts("Moving floor probe: ray parity, standing hits, replaced surface and coverage passed");
  }

void movingFailures(std::shared_ptr<const CollisionPages> pages,const fs::path& path) {
  using State=TerrainWindow::State;
  const auto request=[](int x) {return World::terrainDemand({float(x*6400+3200),0,3030},500,500,.25f,10);};
  const auto start=request(0),far=request(4),back=request(-3);
  const auto epoch=[](DynamicWorld& world) {return world.collision().landscapeStaticEpoch();};
  const auto deadline=[] {return Clock::now()+std::chrono::seconds(5);};
  {
    auto pair=TerrainQueries::createMoving(pages,{pages->blocks().size(),routeLimits.pageBytes});
    auto& window=pair->terrainWindow();
    const auto support=[&](float x) {
      return pair->collision().rayCast({x,100,3030},{x,-100,3030},1u<<DynamicWorld::C_Landscape).hasHit;
      };
    window.prime(start);
    const auto single=window.stats();
    require(window.tryPrime(std::array{start,start}),"overlap rejected");
    const auto overlap=window.stats();
    require(overlap.active==single.active && overlap.reads==single.reads && overlap.triangles==single.triangles,
            "overlap duplicated terrain");
    const auto close=World::terrainDemand({5200,0,3030},500,500,.25f,10);
    require(window.tryPrime(std::array{start,close}) && window.coversObjects({8,7},{13,7}),
            "continuous placements rejected a query across the overlap");
    const auto split=std::array{start,far};
    require(window.tryPrime(split),"could not separate terrain windows");
    std::set<uint32_t> expected;
    for(const auto& region:split) {
      const auto blocks=pages->select(region.lo,region.hi);
      expected.insert(blocks.begin(),blocks.end());
      }
    const auto both=window.stats();
    require(both.active==expected.size() && both.reads==expected.size() &&
            !window.covers({2,0},{2,0}) && !window.coversObjects({40,7},{40,7}) &&
            !window.coversObjects({8,7},{72,7}) && support(3200) && support(28800),
            "split terrain lost support or filled the gap");
    for(float x:{25590.f,25610.f}) {
      const auto crossing=World::terrainDemand({x,0,3030},500,500,.25f,10);
      const auto until=deadline();
      while(window.walk(std::array{start,crossing})==State::Loading)
        require(Clock::now()<until,"timed out crossing the guest cell");
      require(window.error().empty() && support(3200) && support(x),"guest crossing lost support");
      }
    require(window.tryPrime(start),"could not release guest terrain");
    const auto disconnected=window.stats();
    require(disconnected.active==single.active && !window.coversStep(far) &&
            !window.coversObjects(far.requiredObjectsLo(),far.requiredObjectsHi()) && support(3200),
            "disconnect retained the guest window or evicted the host");
    const auto surface=epoch(*pair);
    const auto extra=both.active-single.active;
    window.prefetch(std::array{start,far,far});
    window.prefetch(std::array{far});
    const auto readyBy=deadline();
    while(window.stats().prefetchReads<extra) {
      require(Clock::now()<readyBy,"terrain forecast did not start all missing reads");
      std::this_thread::yield();
      }
    const auto warm=window.stats();
    require(extra>0 && warm.prefetched==extra && warm.prefetchReads==extra &&
            warm.installs==disconnected.installs && epoch(*pair)==surface &&
            !window.coversStep(far) && support(3200),"shared forecast duplicated reads or published terrain");
    // The guest walks through an intermediate window. Only part of the
    // forecast becomes mandatory. The rest must survive until the next step.
    const auto middle=request(2);
    const auto across=std::array{start,middle};
    const auto middleBlocks=pages->select(middle.lo,middle.hi);
    expected.insert(middleBlocks.begin(),middleBlocks.end());
    const auto walkBy=deadline();
    while(!window.covers(middle.lo,middle.hi)) {
      require(Clock::now()<walkBy && window.walk(across)!=State::Failed,"intermediate terrain stalled");
      window.prefetch(std::array{far});
      std::this_thread::yield();
      }
    const auto kept=window.stats();
    require(kept.prefetchHits>0 && kept.prefetched>0 && kept.prefetchHits+kept.prefetched==extra &&
            kept.prefetchReads==extra && !window.coversStep(far),"walk lost or reread part of the forecast");
    require(window.tryPrime(split) && window.stats().active==both.active && support(3200) && support(28800),
            "guest terrain did not recover on return");
    const auto promoted=window.stats();
    require(promoted.prefetchHits==extra && promoted.prefetched==0 && promoted.reads==disconnected.reads+expected.size()-single.active,
            "guest return reread predicted terrain");
    window.prefetch(std::array{back});
    require(window.stats().prefetched>0,"turn test needs an uncached block");
    window.prefetch({});
    const auto releasedBy=deadline();
    while(window.stats().reserved!=promoted.active) {
      require(Clock::now()<releasedBy,"cancelled terrain forecast retained reservations");
      std::this_thread::yield();
      }
    require(window.stats().prefetched==0 && window.installs()==promoted.installs &&
            !window.coversStep(back) && support(3200) && support(28800),"turn changed published terrain");
    std::printf("Player terrain blocks: single=%zu overlap=%zu split=%zu disconnect=%zu return=%zu\n",
                single.active,overlap.active,both.active,disconnected.active,window.stats().active);

    // Two pairs share two disjoint windows. Give the readers exactly enough
    // room for the union. A duplicate reservation would block the crossing.
    auto shared=TerrainQueries::createMoving(pages,{both.active,both.pageBytes});
    auto& terrain=shared->terrainWindow();
    terrain.prime(start);
    const auto publish=[&](std::span<const TerrainDemand> targets) {
      const auto before=terrain.installs();
      const auto until=deadline();
      // Covered actors can walk before the replacement is visible. Each
      // change of roster here needs a new publication, even on shared land.
      while(terrain.installs()==before) {
        require(Clock::now()<until && terrain.walk(targets)!=State::Failed,"shared terrain publication stalled");
        std::this_thread::yield();
        }
      for(const auto& target:targets)
        require(terrain.coversStep(target),"shared terrain dropped a player");
      };
    const auto roundTrip=[&] {
      const auto before=terrain.stats();
      terrain.prefetch(std::array{far,far});
      publish(std::array{start,start,far,far});
      publish(std::array{start,start,far});
      const auto away=terrain.stats();
      require(away.active==both.active && away.decodedBytes==both.decodedBytes &&
              away.reads==before.reads+extra && away.evictions==before.evictions,
              "shared pages reread or evicted before the last guest left");
      publish(std::array{start,start});
      publish(std::array{start});
      const auto home=terrain.stats();
      require(home.active==single.active && home.reads==away.reads && home.evictions==before.evictions+extra &&
              !terrain.coversStep(far) && home.reserved==home.active && home.prefetched==0,
              "guest disconnect leaked pages or reread host terrain");
      return home;
      };
    roundTrip();
    const auto baseline=roundTrip();
    const auto shapeBytes=shared->collision().staticCollisionStats().mSizeBytes;
    constexpr int cycles=12;
    for(int i=0;i<cycles;++i) {
      const auto home=roundTrip();
      require(home.reservedBytes==baseline.reservedBytes && home.decodedBytes==baseline.decodedBytes &&
              home.peakBytes==baseline.peakBytes && home.pendingMax==baseline.pendingMax &&
              shared->collision().staticCollisionStats().mSizeBytes==shapeBytes,"shared terrain grew after warmup");
      }
    const auto final=terrain.stats();
    std::printf("PROBE terrain_players players=4 warmup=2 cycles=%d reads=%llu bytes_read=%llu pending_max=%zu "
                "home_pages=%zu home_bytes=%llu decoded_bytes=%llu shape_bytes=%zu peak_page_bytes=%llu\n",
                cycles,(unsigned long long)(final.reads-baseline.reads),(unsigned long long)(final.bytesRead-baseline.bytesRead),
                final.pendingMax,final.active,(unsigned long long)final.reservedBytes,(unsigned long long)final.decodedBytes,
                size_t(shapeBytes),(unsigned long long)final.peakBytes);
    }
  const auto retreat=[&](DynamicWorld& world,const TerrainDemand& failed,const TerrainDemand& safe) {
    auto& window=world.terrainWindow();
    const auto surface=epoch(world);
    const auto before=window.stats();
    for(int i=0;i<16;++i)
      require(!window.canAdvance(failed),"walking accepted a failed terrain request");
    require(window.stats().reads==before.reads && window.stats().cancelled==before.cancelled+1 &&
            window.covers(safe.requiredLo,safe.requiredHi) && epoch(world)==surface,
            "walking retried a failed request every frame or lost support");
    require(window.canAdvance(safe) && window.error().empty() && epoch(world)==surface,
            "failed terrain demand prevented retreat");
    const auto until=deadline();
    while(window.stats().reserved!=before.active) {
      require(Clock::now()<until,"retreat leaked terrain reservations");
      std::this_thread::yield();
      }
    };
  for(bool reload:{false,true}) {
    std::promise<void> entered,release;
    auto gate=release.get_future().share();
    std::atomic_bool delay=false;
    auto scene=TerrainQueries::createMoving(pages,routeLimits,[&](const CollisionPages& src,uint32_t id) {
      if(delay.exchange(false)) {
        entered.set_value();
        require(gate.wait_until(deadline())==std::future_status::ready,"blocked reader timed out");
        throw std::ios_base::failure("obsolete page failure");
        }
      return src.readBlock(id);
      });
    auto& w=scene->terrainWindow();
    finishWindow(w,start);
    auto& physics=scene->collision();
    auto hero=physics.createVirtualCharacter(25,180,{3200,0,3030});
    auto transform=Tempest::Matrix4x4::mkIdentity();
    transform.translate(3200.f,120.f,3370.f);
    auto falling=physics.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),transform,0,1);
    for(int i=0;i<30;++i)
      hero->move({},17,50,.785398163f,80,nullptr);
    const auto original=epoch(*scene);
    delay=true;
    require(!w.canAdvance(far),"hero entered an unprepared window");
    require(entered.get_future().wait_until(deadline())==std::future_status::ready,"reader did not start");
    const auto step=physics.simulationStep();
    for(int i=0;i<12;++i) {
      const auto allowed=w.canAdvance(far);
      const auto pose=hero->move({allowed ? 8.f : 0.f,0,0},17,50,.785398163f,80,nullptr);
      require(pose.grounded && std::abs(pose.position.x-3200)<.1f && w.covers(start.requiredLo,start.requiredHi),
              "delayed read lost the last supported pose");
      physics.tick(17);
      }
    require(physics.simulationStep()>step && falling->position().y<115 && epoch(*scene)==original,
            "waiting for I/O paused simulation");
    hero.reset();
    falling.reset();
    if(reload) {
      w.reset();
      require(scene->collision().bodyCount()==0 && !w.covers(start.requiredLo,start.requiredHi),"old save still active");
      require(w.update(far)==State::Loading,"same pages reused across saves");
      }
    else
      require(w.canAdvance(start) && epoch(*scene)==original,"turn replaced the installed group");
    release.set_value();
    const auto until=deadline();
    while(!w.stats().discarded && Clock::now()<until)
      std::this_thread::yield();
    require(w.stats().discarded && w.stats().cancelled && w.error().empty(),"stale read reached the new target");
    finishWindow(w,reload ? far : start);
    require(w.stats().installs==(reload ? 2u : 1u),"obsolete request was installed");
    }

  auto narrow=TerrainQueries::createMoving(pages,{pages->select(start.lo,start.hi).size(),routeLimits.pageBytes});
  auto& limited=narrow->terrainWindow();
  finishWindow(limited,start);
  const auto saved=epoch(*narrow);
  limited.prefetch(std::array{far});
  require(limited.stats().prefetched==0 && limited.stats().prefetchReads==0,"forecast exceeded block budget");
  require(limited.update(far)==State::Failed && !limited.error().empty() && epoch(*narrow)==saved &&
          limited.covers(start.lo,start.hi) && limited.stats().reads==limited.stats().active,
          "partial group installed or read over budget");
  retreat(*narrow,far,start);

  uint64_t requiredBytes=0;
  for(auto id:pages->select(start.requiredLo,start.requiredHi))
    requiredBytes+=pages->blocks()[id].bytes;
  auto minimal=TerrainQueries::createMoving(pages,{routeLimits.blocks,requiredBytes});
  auto& reduced=minimal->terrainWindow();
  finishWindow(reduced,start);
  reduced.prefetch(std::array{far});
  require(reduced.stats().prefetched==0 && reduced.stats().prefetchReads==0,"forecast exceeded page byte budget");
  require(reduced.stats().peakBytes==requiredBytes && reduced.covers(start.requiredLo,start.requiredHi) &&
          !reduced.covers(start.lo,start.hi) && reduced.update(far)==State::Failed,
          "page byte budget removed mandatory blocks or exposed the missing reserve");
  retreat(*minimal,far,start);
  require(!reduced.tryPrime(std::array{start,far}) && reduced.coversStep(start) &&
          reduced.stats().active==reduced.stats().reserved,"over-budget guest lost host support");
  reduced.cancelPreparation();

  std::atomic_bool transient=false,persistent=false;
  std::atomic_uint attempts=0;
  const auto blocked=pages->select(start.requiredLo,start.requiredHi).front();
  auto scene=TerrainQueries::createMoving(pages,routeLimits,[&](const CollisionPages& src,uint32_t id) {
    if(id==blocked && persistent) {
      ++attempts;
      throw std::ios_base::failure("persistent terrain I/O failure");
      }
    if(transient.exchange(false))
      throw std::ios_base::failure("temporary terrain I/O failure");
    return src.readBlock(id);
    });
  auto& w=scene->terrainWindow();
  finishWindow(w,start);
  const auto old=epoch(*scene);
  const auto good=gothicglb::readFile(path);
  auto corrupt=good;
  const auto damaged=pages->select(far.requiredLo,far.requiredHi).front();
  corrupt.at(size_t(pages->blocks()[damaged].offset))^=1;
  gothicglb::writeFile(path,corrupt.data(),corrupt.size());
  const auto until=deadline();
  while(w.update(far)==State::Loading && Clock::now()<until)
    std::this_thread::yield();
  require(w.error().find("checksum mismatch")!=std::string::npos && epoch(*scene)==old && w.covers(start.lo,start.hi),
          "failed read replaced support");
  retreat(*scene,far,start);
  require(!w.tryPrime(far) && epoch(*scene)==old,"failed handoff lost the current surface");
  w.cancelPreparation();
  gothicglb::writeFile(path,good.data(),good.size());
  {
  DynamicWorld::ReadOnlyQueryScope readers(scene.get());
  const auto end=deadline();
  while(!w.stats().prepared && Clock::now()<end) {
    require(w.update(back)==State::Loading && epoch(*scene)==old,"published inside a reader scope");
    std::this_thread::yield();
    }
  require(w.stats().prepared && w.update(back)==State::Loading && epoch(*scene)==old,"reader barrier was bypassed");
  }
  require(w.tryPrime(back),"could not publish prepared terrain for handoff");
  require(epoch(*scene)!=old && !w.covers(start.requiredLo,start.requiredHi),"recovery kept stale terrain");

  const auto before=w.stats();
  transient=true;
  const auto retryDeadline=deadline();
  while(!w.canAdvance(far)) {
    require(Clock::now()<retryDeadline && w.covers(back.requiredLo,back.requiredHi),
            "retry timed out or lost support");
    std::this_thread::yield();
    }
  const auto after=w.stats();
  require(!transient && after.reads==before.reads+after.active+1 && after.installs==before.installs+1 &&
          after.reserved==after.active && w.covers(far.requiredLo,far.requiredHi),
          "walking retry duplicated reads, reservations or publication");

  persistent=true;
  const auto failDeadline=deadline();
  while(w.update(start)==State::Loading && Clock::now()<failDeadline)
    std::this_thread::yield();
  require(attempts==2 && w.error().find("persistent terrain I/O failure")!=std::string::npos &&
          w.installs()==after.installs && w.covers(far.requiredLo,far.requiredHi),
          "persistent terrain failure exceeded one retry or lost support");
  retreat(*scene,start,far);
  persistent=false;
  const auto restoredDeadline=deadline();
  while(!w.canAdvance(start)) {
    require(Clock::now()<restoredDeadline && w.covers(far.requiredLo,far.requiredHi),
            "could not walk to the repaired terrain");
    std::this_thread::yield();
    }
  require(w.installs()==after.installs+1 && w.error().empty() && w.covers(start.requiredLo,start.requiredHi),
          "repaired terrain was not installed exactly once");

  std::promise<void> started;
  std::atomic_uint calls=0;
  std::unique_ptr<DynamicWorld> closing;
  closing=TerrainQueries::createMoving(pages,routeLimits,[&](const CollisionPages& src,uint32_t id) {
    if(++calls==1)
      started.set_value();
    const auto end=deadline();
    while(!closing->terrainWindow().stats().cancelled) {
      require(Clock::now()<end,"shutdown did not cancel the pending read");
      std::this_thread::yield();
      }
    return src.readBlock(id);
    });
  auto& retiring=closing->terrainWindow();
  retiring.update(start);
  require(started.get_future().wait_until(deadline())==std::future_status::ready,"close test did not start");
  retiring.stop();
  const auto stopped=retiring.stats();
  require(stopped.cancelled==1 && stopped.discarded==calls && stopped.reserved==0 && stopped.installs==0,
          "terrain shutdown did not drain in-flight reads");
  retiring.prepare(far);
  require(retiring.update(far)==State::Failed && retiring.stats().reads==stopped.reads,
          "retired window accepted a new request");
  closing.reset();
  require(calls<=2,"closing the world drained the whole queue");
  std::puts("Moving terrain: delayed read, turn, save reset, stale error, budget, read failure, reader barrier and close passed");
  std::puts("Walking retry: one transient failure recovered, persistent failure retained support");
  std::puts("Walking recovery: block and byte budgets, corrupt page, retreat and repair passed");
  }

void movingFixture(CookedSet set) {
  set.index=set.index.parent_path()/"moving"/wci::FileName;
  fs::create_directories(set.index.parent_path());
  asset::WorldMesh m;
  auto& material=m.materials.emplace_back();
  material.name="S:STRIP";
  material.group=asset::MaterialGroup::STONE;
  for(int x=-5*16;x<=8*16;++x)
    for(int z=6;z<=10;++z)
      m.vertices.push_back({float(x*400),0,float(z*400)});
  for(uint32_t x=0;x<13*16;++x)
    for(uint32_t z=0;z<4;++z) {
      const auto a=x*5+z;
      m.polygons.vertex_indices.insert(m.polygons.vertex_indices.end(),{a,a+6,a+1,a,a+5,a+6});
      m.polygons.material_indices.insert(m.polygons.material_indices.end(),{0,0});
      }
  CollisionPages::cook(set,m,{});
  auto pages=std::make_shared<CollisionPages>(CollisionPages::open(set));
  const auto expected=movingRoute(pages,m,false);
  require(movingRoute(pages,m,true)==expected,"read order changed crossing events or persistent contacts");
  movingFloor(pages);
  movingFailures(pages,set.index.parent_path()/CollisionPages::FileName);
  }

void movingNewWorld(const Loaded& loaded) {
  const auto pages=std::make_shared<CollisionPages>(CollisionPages::open(sourceSet(loaded)));
  auto scene=TerrainQueries::createMoving(pages,{512,64*1024*1024});
  auto& window=scene->terrainWindow();
  uint64_t initial=0;
  size_t initialShape=0;
  for(auto cell:{ChunkId{3,-2},ChunkId{4,-3},ChunkId{0,0},ChunkId{3,-2}}) {
    const Tempest::Vec3 p{float(cell.x*6400+3200),0,float(cell.z*6400+3200)};
    const auto target=World::terrainDemand(p,12800,2000,.5f,100);
    const auto started=Clock::now();
    finishWindow(window,target);
    const auto readyMs=ms(started,Clock::now());
    const auto now=window.stats();
    const auto shape=size_t(scene->collision().staticCollisionStats().mSizeBytes);
    require(now.active==pages->select(target.lo,target.hi).size() && now.active<pages->blocks().size() &&
            now.reserved==now.active && shape && scene->collision().bodyCount()==(now.waterTriangles ? 2u : 1u),
            "NEWWORLD window retained extra blocks or surface bodies");
    if(!initial) {
      initial=now.pageBytes;
      initialShape=shape;
      }
    else if(cell==ChunkId{3,-2})
      require(initial==now.pageBytes && initialShape==shape && now.evictions,"NEWWORLD grew after returning");
    if(cell==ChunkId{0,0}) {
      // The deep-water bench starts the swim here in Khorinis harbour.
      DynamicWorld resident(nullptr,loaded.landscape);
      const Tempest::Vec3 feet{-1540.356f,-801.885f,-876.627f};
      const auto full=resident.waterRay(feet,50),local=scene->waterRay(feet,50);
      const auto floor=resident.floorRay(feet,5000),support=scene->floorRay(feet,5000);
      require(full.hasCol && local.hasCol && std::abs(full.wdepth-local.wdepth)<.1f &&
              floor.hasCol && support.hasCol && std::abs(floor.v.y-support.v.y)<.1f,
              "Khorinis harbour water or support differs from resident physics");
      for(float y:{feet.y,feet.y+50.f}) {
        const auto swim=MoveAlgo::chestUnderWater(std::max(y,support.v.y),100,local.wdepth);
        require(swim==(y==feet.y) && swim==MoveAlgo::chestUnderWater(std::max(y,floor.v.y),100,full.wdepth),
                "harbour swim threshold changed");
        }
      std::printf("Moving harbour: surface %.3f cm, floor %.3f cm, swim threshold matched resident physics\n",
                  double(local.wdepth),double(support.v.y));
      }
    std::printf("Moving NEWWORLD (%d,%d): %zu/%zu blocks, %zu land and %zu water faces, %llu page bytes, %zu shape bytes, "
                "%llu peak page bytes, %llu reads, %llu evictions, %.2f ms to ready\n",
                cell.x,cell.z,now.active,pages->blocks().size(),now.triangles,now.waterTriangles,
                (unsigned long long)now.pageBytes,shape,
                (unsigned long long)now.peakBytes,(unsigned long long)now.reads,(unsigned long long)now.evictions,readyMs);
    }
  }

void d4Pages(const Loaded& loaded,const CookedCollisionStats& stats,bool exact) {
  checkPages(loaded,stats,*loaded.input.mesh);
  const auto& set=sourceSet(loaded);
  const auto pages=CollisionPages::open(set);
  const auto strip=pages.read(pages.select(std::array{ChunkId{0,0},ChunkId{1,0}}));
  require(strip.triangles.size()<stats.outputTriangles,"seam probe must use a partial world");
  const DynamicWorld world(nullptr,*loaded.input.mesh,&loaded.cloth.original);
  const DynamicWorld local(nullptr,strip.mesh,&loaded.cloth.original);
  for(float z:{137.f,2741.f,5935.f})
    for(float offset:{-.1f,0.f,.1f}) {
      const auto cast=[&](const DynamicWorld& w) {
        return StaticCollisionProbe::rayCast(w,{6400.f+offset,2000.f,z},{6400.f+offset,-500.f,z},
                                             1u<<DynamicWorld::C_Landscape);
        };
      const auto a=cast(world),b=cast(local);
      require(a.hasHit && b.hasHit && bits(a.point.y)==bits(b.point.y) && a.material==b.material &&
              std::string_view(a.sector ? a.sector : "")==(b.sector ? b.sector : ""),
              "partial D4 seam changed ground, material or sector");
      }
  const StaticCollision::Cache cache{set.index.parent_path()/"cache",{"abc","D4","test",0,StaticCollision::clothRules()}};
  const std::array first={ChunkId{0,0}};
  const auto cold=StaticCollision::fromPages(pages,first,cache,true);
  const auto warm=StaticCollision::fromPages(pages,first,cache,true);
  require(cold.stats.inputCalled && !cold.stats.cacheHit && warm.stats.cacheHit && !warm.stats.inputCalled &&
          cold.sectors==warm.sectors && cold.land->triangleCount()==warm.land->triangleCount() &&
          cold.water->triangleCount()==warm.water->triangleCount(),"page cache did not restore this generation");
  const auto other=StaticCollision::fromPages(pages,std::array{ChunkId{1,1}},cache,true);
  require(!other.stats.cacheHit && other.water->triangleCount()>0 && other.land->triangleCount()>0,
          "page cache crossed regions or lost water");
  const auto unsplit=StaticCollision::fromPages(pages,first,cache,false);
  require(!unsplit.stats.cacheHit,"different Jolt split policy reused the same shape");
  if(exact) {
    distantQueries(pages,set.index.parent_path());
    pageFailures(set,stats);
    pageOwnership(set,*loaded.input.mesh);
    movingFixture(set);
    }
  }

namespace {

struct ContactsMeshBuilder {
  asset::WorldMesh mesh;
  ChunkTable       table;

  explicit ContactsMeshBuilder(size_t cellCount) {
    table.entries.resize(cellCount);
    for(size_t i = 0; i < cellCount; ++i)
      table.entries[i].id = {static_cast<int32_t>(i), 0};
    }

  uint32_t addVertex(float x, float y, float z) {
    const uint32_t id = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({x, y, z});
    return id;
    }

  void addTri(uint32_t cell, uint32_t a, uint32_t b, uint32_t c) {
    mesh.polygons.vertex_indices.push_back(a);
    mesh.polygons.vertex_indices.push_back(b);
    mesh.polygons.vertex_indices.push_back(c);
    mesh.polygons.material_indices.push_back(0);
    table.triangleChunks.push_back(cell);
    ++table.entries[cell].triangleCount;
    }

  // Closed tetrahedron: all 6 edges have count==2, distinctFaces==2, winding==0 (isInterior() == true).
  void addClosedTet(uint32_t cell, uint32_t u, uint32_t v, uint32_t a, uint32_t b) {
    addTri(cell, u, v, a);
    addTri(cell, v, u, b);
    addTri(cell, u, a, b);
    addTri(cell, v, b, a);
    }

  // Closed octahedron around apex/bot: all 12 edges have isInterior() == true.
  void addClosedOctahedron(uint32_t cell, uint32_t apex, uint32_t bot, const std::array<uint32_t, 4>& ring) {
    for(size_t i = 0; i < 4; ++i) {
      const uint32_t r0 = ring[i];
      const uint32_t r1 = ring[(i + 1u) % 4u];
      addTri(cell, apex, r0, r1);
      addTri(cell, bot, r1, r0);
      }
    }
  };

wcb::Position makeWcbPos(const asset::Vec3& v, uint32_t source = wcb::None) {
  return {v.x, v.y, v.z, source};
  }

void worldChunkContactsContract() {
  // 1. Multi-cell shared seams: 2-cell and 3-cell T-junction / corner contacts.
  {
    ContactsMeshBuilder b(3);
    const uint32_t p0 = b.addVertex(0.f, 0.f, 0.f);     // shared by cells 0, 1, 2 (3-cell corner)
    const uint32_t p1 = b.addVertex(10.f, 0.f, 0.f);    // shared by cells 0, 1 (2-cell seam {0,1})
    const uint32_t p2 = b.addVertex(0.f, 10.f, 0.f);    // shared by cells 0, 2 (2-cell seam {0,2})
    const uint32_t p3 = b.addVertex(0.f, 0.f, 10.f);    // shared by cells 0, 1, 2 (3-cell seam {0,3})
    const uint32_t p4 = b.addVertex(5.f, 5.f, 20.f);    // isolated vertex shared by cells 1, 2
    const uint32_t c0a = b.addVertex(-10.f, -5.f, 5.f);
    const uint32_t c0b = b.addVertex(-10.f,  0.f, -5.f);
    const uint32_t c0c = b.addVertex(-10.f,  5.f, 5.f);
    const uint32_t c1a = b.addVertex(5.f, -10.f, 5.f);
    const uint32_t c1b = b.addVertex(15.f, -10.f, 5.f);
    const uint32_t c1c = b.addVertex(10.f, 10.f, 25.f);
    const uint32_t c2a = b.addVertex(-5.f, 15.f, 5.f);
    const uint32_t c2b = b.addVertex(5.f, 15.f, 5.f);
    const uint32_t c2c = b.addVertex(0.f, 15.f, 25.f);
    const uint32_t c2d = b.addVertex(-5.f, 5.f, 25.f);
    const uint32_t c2e = b.addVertex(10.f, 15.f, 30.f);
    const uint32_t c2f = b.addVertex(15.f, 5.f, 30.f);
    const uint32_t c2g = b.addVertex(5.f, 0.f, 30.f);

    b.addClosedTet(0, p0, p1, c0a, c0b);
    b.addClosedTet(0, p0, p3, c0c, p2);
    b.addClosedTet(1, p0, p1, c1a, c1b);
    b.addClosedTet(1, p0, p3, p4, c1c);
    b.addClosedTet(2, p0, p2, c2a, c2b);
    b.addClosedTet(2, p0, p3, c2c, c2d);
    b.addClosedTet(2, p4, c2e, c2f, c2g);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.positionBits.size() == b.mesh.vertices.size(), "contacts S1: unexpected positionBits count");
    for(uint32_t i = 0; i < static_cast<uint32_t>(b.mesh.vertices.size()); ++i) {
      const auto& v = b.mesh.vertices[i];
      const std::array<uint32_t, 3> expectedBits = {bits(v.x), bits(v.y), bits(v.z)};
      require(contacts.positionBits[i] == expectedBits, "contacts S1: positionBits first-seen order mismatch");
      require(contacts.vertexPositions[i] == i, "contacts S1: vertexPositions mismatch");
      }
    require(contacts.cells.size() == 3, "contacts S1: expected 3 cells");
    require(contacts.cells[0].edges == std::vector<ClusterLod::Edge>{{0, 1}, {0, 2}, {0, 3}},
            "contacts S1: cell 0 edges mismatch");
    require(contacts.cells[0].positions.empty(), "contacts S1: cell 0 positions must be empty");
    require(contacts.cells[1].edges == std::vector<ClusterLod::Edge>{{0, 1}, {0, 3}},
            "contacts S1: cell 1 edges mismatch");
    require(contacts.cells[1].positions == std::vector<uint32_t>{4},
            "contacts S1: cell 1 positions mismatch");
    require(contacts.cells[2].edges == std::vector<ClusterLod::Edge>{{0, 2}, {0, 3}},
            "contacts S1: cell 2 edges mismatch");
    require(contacts.cells[2].positions == std::vector<uint32_t>{4},
            "contacts S1: cell 2 positions mismatch");

    const std::vector<wcb::Position> local0 = {
      makeWcbPos(b.mesh.vertices[p3], 0),
      makeWcbPos(b.mesh.vertices[p1], 1),
      makeWcbPos(b.mesh.vertices[p0], 2),
      makeWcbPos(b.mesh.vertices[p2], 3),
      };
    require(contacts.localPins(0, local0) == std::vector<wcb::ContactPin>{{0, 2}, {1, 2}, {2, 3}},
            "contacts S1: cell 0 localPins mismatch");

    const std::vector<wcb::Position> local1 = {
      makeWcbPos(b.mesh.vertices[p4], 0),
      makeWcbPos(b.mesh.vertices[p3], 1),
      makeWcbPos(b.mesh.vertices[p1], 2),
      makeWcbPos(b.mesh.vertices[p0], 3),
      };
    require(contacts.localPins(1, local1) == std::vector<wcb::ContactPin>{{0, wcb::None}, {1, 3}, {2, 3}},
            "contacts S1: cell 1 localPins mismatch");
  }

  // 2. Two-sided / non-manifold shared edges.
  {
    // 2a. 4-face balanced interior two-sided sheet edge across two cells -> pinned in both cells.
    ContactsMeshBuilder b(2);
    const uint32_t u = b.addVertex(0.f, 0.f, 0.f);
    const uint32_t v = b.addVertex(10.f, 0.f, 0.f);
    const uint32_t a0 = b.addVertex(5.f, 10.f, 0.f);
    const uint32_t b0 = b.addVertex(5.f, -10.f, 0.f);
    const uint32_t a1 = b.addVertex(5.f, 0.f, 10.f);
    const uint32_t b1 = b.addVertex(5.f, 0.f, -10.f);
    b.addTri(0, u, v, a0);
    b.addTri(0, v, u, a0);
    b.addTri(0, v, u, b0);
    b.addTri(0, u, v, b0);
    b.addTri(1, u, v, a1);
    b.addTri(1, v, u, a1);
    b.addTri(1, v, u, b1);
    b.addTri(1, u, v, b1);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.cells[0].edges == std::vector<ClusterLod::Edge>{{0, 1}},
            "contacts S2a: 4-face two-sided interior edge must pin in cell 0");
    require(contacts.cells[1].edges == std::vector<ClusterLod::Edge>{{0, 1}},
            "contacts S2a: 4-face two-sided interior edge must pin in cell 1");
    require(contacts.cells[0].positions.empty() && contacts.cells[1].positions.empty(),
            "contacts S2a: covered two-sided sheet vertices must not emit in positions");
    const std::vector<wcb::Position> local = {makeWcbPos(b.mesh.vertices[v], 0), makeWcbPos(b.mesh.vertices[u], 1)};
    require(contacts.localPins(0, local) == std::vector<wcb::ContactPin>{{0, 1}},
            "contacts S2a: cell 0 localPins mismatch");
    require(contacts.localPins(1, local) == std::vector<wcb::ContactPin>{{0, 1}},
            "contacts S2a: cell 1 localPins mismatch");
  }
  {
    // 2b. 3-face non-manifold junction -> isInterior() == false -> open boundary in both cells.
    ContactsMeshBuilder b(2);
    const uint32_t u = b.addVertex(0.f, 0.f, 0.f);
    const uint32_t v = b.addVertex(10.f, 0.f, 0.f);
    const uint32_t a0 = b.addVertex(5.f, 10.f, 0.f);
    const uint32_t b0 = b.addVertex(5.f, -10.f, 0.f);
    const uint32_t c0 = b.addVertex(5.f, 0.f, 10.f);
    const uint32_t a1 = b.addVertex(5.f, 10.f, 5.f);
    const uint32_t b1 = b.addVertex(5.f, -10.f, 5.f);
    const uint32_t c1 = b.addVertex(5.f, 0.f, -10.f);
    b.addTri(0, u, v, a0);
    b.addTri(0, v, u, b0);
    b.addTri(0, u, v, c0);
    b.addTri(1, u, v, a1);
    b.addTri(1, v, u, b1);
    b.addTri(1, u, v, c1);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.cells[0].edges.empty() && contacts.cells[1].edges.empty(),
            "contacts S2b: 3-face non-manifold edge must not pin");
    require(contacts.cells[0].positions.empty() && contacts.cells[1].positions.empty(),
            "contacts S2b: endpoints of 3-face open junction must be excluded from positions");
    const std::vector<wcb::Position> local = {makeWcbPos(b.mesh.vertices[u], 0), makeWcbPos(b.mesh.vertices[v], 1)};
    require(contacts.localPins(0, local).empty() && contacts.localPins(1, local).empty(),
            "contacts S2b: localPins must be empty");
  }
  {
    // 2c. Mixed interior-in-A / open-in-B shared edges in both cell orders.
    for(bool interiorFirst : {true, false}) {
      ContactsMeshBuilder b(2);
      const uint32_t u = b.addVertex(0.f, 0.f, 0.f);
      const uint32_t v = b.addVertex(10.f, 0.f, 0.f);
      const uint32_t a0 = b.addVertex(5.f, 10.f, 5.f);
      const uint32_t b0 = b.addVertex(5.f, -10.f, 5.f);
      const uint32_t a1 = b.addVertex(5.f, 0.f, -10.f);
      const uint32_t intCell  = interiorFirst ? 0u : 1u;
      const uint32_t openCell = interiorFirst ? 1u : 0u;
      b.addClosedTet(intCell, u, v, a0, b0);
      b.addTri(openCell, u, v, a1);

      const auto contacts = worldChunkContacts(b.mesh, b.table);
      require(contacts.cells[intCell].edges == std::vector<ClusterLod::Edge>{{0, 1}},
              "contacts S2c: edge must be pinned in interior cell");
      require(contacts.cells[intCell].positions.empty(),
              "contacts S2c: interior cell positions must be empty");
      require(contacts.cells[openCell].edges.empty(),
              "contacts S2c: edge must NOT be pinned in open cell");
      require(contacts.cells[openCell].positions.empty(),
              "contacts S2c: open vertices must be excluded from positions in open cell");
      const std::vector<wcb::Position> local = {makeWcbPos(b.mesh.vertices[u], 0), makeWcbPos(b.mesh.vertices[v], 1)};
      require(contacts.localPins(intCell, local) == std::vector<wcb::ContactPin>{{0, 1}},
              "contacts S2c: localPins must emit edge in interior cell");
      require(contacts.localPins(openCell, local).empty(),
              "contacts S2c: localPins must be empty in open cell");
      }
  }

  // 3. Open boundary edges & isolated interior shared vertices.
  {
    ContactsMeshBuilder b(2);
    const uint32_t apexA = b.addVertex(0.f, 10.f, 0.f);   // pos 0: isolated interior in cell 0, open in cell 1
    const uint32_t r0 = b.addVertex(-5.f, 0.f, -5.f);
    const uint32_t r1 = b.addVertex( 5.f, 0.f, -5.f);
    const uint32_t r2 = b.addVertex( 5.f, 0.f,  5.f);
    const uint32_t r3 = b.addVertex(-5.f, 0.f,  5.f);
    const uint32_t botA = b.addVertex(0.f, -10.f, 0.f);
    const uint32_t openV = b.addVertex(100.f, 0.f, 0.f);  // pos 6: on open boundary edge in both cells
    const uint32_t o0a = b.addVertex(110.f, 0.f, 0.f);
    const uint32_t o0b = b.addVertex(100.f, 0.f, 10.f);
    const uint32_t apexB = b.addVertex(50.f, 10.f, 0.f);  // pos 9: isolated interior in cell 0, added first
    const uint32_t b0a = b.addVertex(45.f, 0.f, -5.f);
    const uint32_t b0b = b.addVertex(55.f, 0.f, -5.f);
    const uint32_t b0c = b.addVertex(50.f, 0.f,  5.f);
    const uint32_t c1a = b.addVertex(0.f, 20.f, 5.f);
    const uint32_t c1b = b.addVertex(5.f, 20.f, 0.f);
    const uint32_t c1c = b.addVertex(100.f, 20.f, 5.f);
    const uint32_t c1d = b.addVertex(105.f, 20.f, 0.f);
    const uint32_t c1e = b.addVertex(50.f, 20.f, 5.f);
    const uint32_t c1f = b.addVertex(55.f, 20.f, 0.f);

    // Add apexB before apexA in cell 0 so cellSharedList sees 9 before 0, verifying ascending sort.
    b.addClosedTet(0, apexB, b0a, b0b, b0c);
    b.addClosedOctahedron(0, apexA, botA, {r0, r1, r2, r3});
    b.addTri(0, openV, o0a, o0b);

    b.addTri(1, apexA, c1a, c1b);
    b.addTri(1, openV, c1c, c1d);
    b.addTri(1, apexB, c1e, c1f);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.cells[0].edges.empty(), "contacts S3: cell 0 edges must be empty");
    require(contacts.cells[0].positions == std::vector<uint32_t>{0, 9},
            "contacts S3: cell 0 positions must keep sorted isolated interior shared vertices and drop open vertex");
    require(contacts.cells[1].edges.empty() && contacts.cells[1].positions.empty(),
            "contacts S3: cell 1 open shared vertices must be excluded");

    const std::vector<wcb::Position> local0 = {
      makeWcbPos(b.mesh.vertices[apexB], 0),
      makeWcbPos(b.mesh.vertices[openV], 1),
      makeWcbPos(b.mesh.vertices[apexA], 2),
      };
    require(contacts.localPins(0, local0) == std::vector<wcb::ContactPin>{{0, wcb::None}, {2, wcb::None}},
            "contacts S3: localPins must emit sorted {localIdx, wcb::None} for isolated interior vertices");
    require(contacts.localPins(1, local0).empty(), "contacts S3: cell 1 localPins must be empty");
  }

  // 4. Duplicate / identical vertex coordinates & -0.f normalization.
  {
    ContactsMeshBuilder b(2);
    const uint32_t zNegA = b.addVertex(-0.f,  0.f, -0.f);  // pos 0
    const uint32_t zPosB = b.addVertex(+0.f, -0.f, +0.f);  // -> pos 0
    const uint32_t x10A  = b.addVertex(10.f, -0.f,  0.f);  // pos 1
    const uint32_t x10B  = b.addVertex(10.f, +0.f, -0.f);  // -> pos 1
    const uint32_t a0    = b.addVertex(0.f,  10.f, 0.f);   // pos 2
    const uint32_t b0    = b.addVertex(0.f, -10.f, 0.f);   // pos 3
    const uint32_t a1    = b.addVertex(20.f,  10.f, 0.f);  // pos 4
    const uint32_t b1    = b.addVertex(20.f, -10.f, 0.f);  // pos 5
    const uint32_t isoA  = b.addVertex(30.f, 30.f, 30.f);  // pos 6
    const uint32_t isoB  = b.addVertex(30.f, 30.f, 30.f);  // -> pos 6
    const uint32_t t0a   = b.addVertex(35.f, 30.f, 30.f);  // pos 7
    const uint32_t t0b   = b.addVertex(30.f, 35.f, 30.f);  // pos 8
    const uint32_t t0c   = b.addVertex(30.f, 30.f, 35.f);  // pos 9
    const uint32_t t1a   = b.addVertex(25.f, 30.f, 30.f);  // pos 10
    const uint32_t t1b   = b.addVertex(30.f, 25.f, 30.f);  // pos 11
    const uint32_t t1c   = b.addVertex(30.f, 30.f, 25.f);  // pos 12

    // Cell 0 uses indices {zNegA, x10A, isoA}; cell 1 uses completely distinct indices {zPosB, x10B, isoB}.
    b.addClosedTet(0, zNegA, x10A, a0, b0);
    b.addClosedTet(0, isoA, t0a, t0b, t0c);
    b.addClosedTet(1, zPosB, x10B, a1, b1);
    b.addClosedTet(1, isoB, t1a, t1b, t1c);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.positionBits.size() == 13, "contacts S4: duplicate coordinates must collapse");
    require(contacts.positionBits[0] == std::array<uint32_t, 3>{0u, 0u, 0u},
            "contacts S4: -0.f must normalize to 0u bits");
    require(contacts.positionBits[1] == std::array<uint32_t, 3>{bits(10.f), 0u, 0u},
            "contacts S4: -0.f in y/z must normalize to 0u bits");
    require(contacts.vertexPositions == std::vector<uint32_t>{0, 0, 1, 1, 2, 3, 4, 5, 6, 6, 7, 8, 9, 10, 11, 12},
            "contacts S4: vertexPositions canonical mapping mismatch");
    require(contacts.cells[0].edges == std::vector<ClusterLod::Edge>{{0, 1}},
            "contacts S4: distinct duplicate vertex indices across cells must produce shared edge in cell 0");
    require(contacts.cells[1].edges == std::vector<ClusterLod::Edge>{{0, 1}},
            "contacts S4: distinct duplicate vertex indices across cells must produce shared edge in cell 1");
    require(contacts.cells[0].positions == std::vector<uint32_t>{6} &&
            contacts.cells[1].positions == std::vector<uint32_t>{6},
            "contacts S4: duplicate isolated coordinates must produce shared position pin");

    const std::vector<wcb::Position> localDup = {
      {99.f, 99.f, 99.f, 0u},
      {+0.f, -0.f, +0.f, 1u}, // first match for pos 0
      {-0.f, +0.f, -0.f, 2u}, // duplicate for pos 0
      {10.f, -0.f, +0.f, 3u}, // first match for pos 1
      {10.f, +0.f, -0.f, 4u}, // duplicate for pos 1
      {30.f, 30.f, 30.f, 5u}, // first match for pos 6
      {30.f, 30.f, 30.f, 6u}, // duplicate for pos 6
      };
    require(contacts.localPins(0, localDup) == std::vector<wcb::ContactPin>{{1u, 3u}, {5u, wcb::None}},
            "contacts S4: duplicate local positions must keep first matching index");

    const std::vector<wcb::Position> localMissing = {{30.f, 30.f, 30.f, 0u}, {0.f, 0.f, 0.f, 1u}};
    require(contacts.localPins(0, localMissing) == std::vector<wcb::ContactPin>{{0u, wcb::None}},
            "contacts S4: edge with missing local endpoint must be skipped cleanly");

    WorldChunkContacts deg;
    deg.positionBits = {{0u, 0u, 0u}};
    deg.cells.resize(1);
    deg.cells[0].edges = {{0u, 0u}};
    deg.cells[0].positions = {0u};
    const std::vector<wcb::Position> degPos = {{-0.f, 0.f, -0.f, 0u}, {0.f, 0.f, 0.f, 1u}};
    require(deg.localPins(0, degPos) == std::vector<wcb::ContactPin>{{0u, wcb::None}},
            "contacts S4: degenerate ia==ib edge must be skipped without covering position");
  }

  // 5. Empty inputs & degenerate triangles.
  {
    asset::WorldMesh emptyMesh;
    ChunkTable emptyTable;
    const auto cEmpty = worldChunkContacts(emptyMesh, emptyTable);
    require(cEmpty.positionBits.empty() && cEmpty.vertexPositions.empty() && cEmpty.cells.empty(),
            "contacts S5: empty mesh/table must produce empty contacts");
    require(cEmpty.localPins(0, {}).empty(), "contacts S5: out-of-range cell on empty contacts must return empty");

    ContactsMeshBuilder zeroTris(2);
    zeroTris.addVertex(1.f, 2.f, 3.f);
    zeroTris.addVertex(4.f, 5.f, 6.f);
    const auto cZero = worldChunkContacts(zeroTris.mesh, zeroTris.table);
    require(cZero.positionBits.size() == 2 && cZero.vertexPositions == std::vector<uint32_t>{0, 1} &&
            cZero.cells.size() == 2 &&
            cZero.cells[0].edges.empty() && cZero.cells[0].positions.empty() &&
            cZero.cells[1].edges.empty() && cZero.cells[1].positions.empty(),
            "contacts S5: 0-triangle cells must produce empty cell contacts");
  }
  {
    // Empty middle cell + degenerate triangle (p0 == p1) recording Shared vertices while skipping edges.
    ContactsMeshBuilder b(3);
    const uint32_t p0 = b.addVertex(0.f, 0.f, 0.f);
    const uint32_t p1 = b.addVertex(10.f, 0.f, 0.f);
    const uint32_t p0Dup = b.addVertex(-0.f, 0.f, 0.f); // maps to pos 0
    const uint32_t c2a = b.addVertex(0.f, 10.f, 0.f);
    const uint32_t c2b = b.addVertex(0.f, 0.f, 10.f);

    // Cell 0 has degenerate triangles (p0 == p1 via p0Dup, and p1 == p2).
    b.addTri(0, p0, p0Dup, p1);
    b.addTri(0, p0, p1, p1);
    // Cell 1 intentionally has 0 triangles.
    // Cell 2 uses p0 and p1 on open edges.
    b.addTri(2, p0, c2a, c2b);
    b.addTri(2, p1, c2a, c2b);

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.cells.size() == 3, "contacts S5: expected 3 cells");
    require(contacts.cells[0].edges.empty(),
            "contacts S5: degenerate triangles must skip edge emission (no self-loop)");
    require(contacts.cells[0].positions == std::vector<uint32_t>{0, 1},
            "contacts S5: degenerate triangles must still record Shared vertices");
    require(contacts.cells[1].edges.empty() && contacts.cells[1].positions.empty(),
            "contacts S5: 0-triangle cell 1 must have empty contacts");
    require(contacts.cells[2].edges.empty() && contacts.cells[2].positions.empty(),
            "contacts S5: cell 2 open shared vertices must be excluded");

    const std::vector<wcb::Position> local0 = {
      makeWcbPos(b.mesh.vertices[p0], 0),
      makeWcbPos(b.mesh.vertices[p1], 1),
      };
    require(contacts.localPins(0, {}) .empty(), "contacts S5: localPins with empty positions must be empty");
    require(contacts.localPins(3, local0).empty(), "contacts S5: localPins with cell==cells.size() must be empty");
    require(contacts.localPins(99, local0).empty(), "contacts S5: localPins with out-of-range cell must be empty");
    require(contacts.localPins(0, local0) == std::vector<wcb::ContactPin>{{0u, wcb::None}, {1u, wcb::None}},
            "contacts S5: localPins must emit pins for degenerate-triangle Shared vertices");
  }

  // 6. Larger 4x4 (16-cell) multi-cell grid: exercises FlatHashMap power-of-2 growth and generation stamps.
  {
    constexpr uint32_t Grid = 4;
    constexpr uint32_t Cells = Grid * Grid;
    constexpr uint32_t Rings = 51; // 50 segments * 20 cm = 1000 cm per cell
    constexpr float CellSize = 1000.f;
    constexpr float StepZ = 20.f;
    constexpr float Height = 100.f;

    ContactsMeshBuilder b(Cells);
    constexpr uint32_t UnsetPos = std::numeric_limits<uint32_t>::max();
    std::vector<uint32_t> gridCanon((Grid + 1u) * 2u * (Grid * (Rings - 1u) + 1u), UnsetPos);
    const auto gridIndex = [&](uint32_t gx, uint32_t gy, uint32_t gz) -> size_t {
      return (static_cast<size_t>(gx) * 2u + static_cast<size_t>(gy)) *
             static_cast<size_t>(Grid * (Rings - 1u) + 1u) + static_cast<size_t>(gz);
      };

    uint32_t nextCanon = 0;
    std::vector<std::vector<uint32_t>> cellMeshVerts(Cells);
    std::vector<std::vector<uint32_t>> cellPrismCanon(Cells);

    for(uint32_t cz = 0; cz < Grid; ++cz)
      for(uint32_t cx = 0; cx < Grid; ++cx) {
        const uint32_t ci = cz * Grid + cx;
        auto& verts = cellMeshVerts[ci];
        auto& canons = cellPrismCanon[ci];
        verts.reserve(Rings * 4u + 8u);
        canons.reserve(Rings * 4u);

        for(uint32_t r = 0; r < Rings; ++r) {
          const uint32_t gz = cz * (Rings - 1u) + r;
          const float z = static_cast<float>(gz) * StepZ;
          for(uint32_t k = 0; k < 4u; ++k) {
            const uint32_t gx = cx + ((k == 1u || k == 2u) ? 1u : 0u);
            const uint32_t gy = (k == 2u || k == 3u) ? 1u : 0u;
            const float x = static_cast<float>(gx) * CellSize;
            const float y = static_cast<float>(gy) * Height;
            verts.push_back(b.addVertex(x, y, z));
            uint32_t& c = gridCanon[gridIndex(gx, gy, gz)];
            if(c == UnsetPos)
              c = nextCanon++;
            canons.push_back(c);
            }
          }

        const auto vAt = [&](uint32_t r, uint32_t k) { return verts[r * 4u + k]; };
        for(uint32_t r = 0; r + 1u < Rings; ++r)
          for(uint32_t k = 0; k < 4u; ++k) {
            const uint32_t kn = (k + 1u) % 4u;
            b.addTri(ci, vAt(r, k), vAt(r, kn), vAt(r + 1u, kn));
            b.addTri(ci, vAt(r, k), vAt(r + 1u, kn), vAt(r + 1u, k));
            }
        b.addTri(ci, vAt(0, 0), vAt(0, 2), vAt(0, 1));
        b.addTri(ci, vAt(0, 0), vAt(0, 3), vAt(0, 2));
        const uint32_t top = Rings - 1u;
        b.addTri(ci, vAt(top, 0), vAt(top, 1), vAt(top, 2));
        b.addTri(ci, vAt(top, 0), vAt(top, 2), vAt(top, 3));
        }

    // Add 16 isolated interior shared apex vertices (each shared between cell ci and cell (ci-1)%16)
    // plus disjoint private tet vertices per cell so every cell has 2 sorted positions.
    std::array<uint32_t, Cells> apexVert {};
    std::array<uint32_t, Cells> apexCanon {};
    for(uint32_t ci = 0; ci < Cells; ++ci) {
      apexVert[ci] = b.addVertex(static_cast<float>(ci) * 10.f, 250.f, -500.f);
      apexCanon[ci] = nextCanon++;
      }
    for(uint32_t ci = 0; ci < Cells; ++ci) {
      const float bx = static_cast<float>(ci) * 10.f;
      const uint32_t pB1 = b.addVertex(bx + 4.f, 210.f, -700.f); nextCanon++;
      const uint32_t pB2 = b.addVertex(bx + 5.f, 220.f, -700.f); nextCanon++;
      const uint32_t pB3 = b.addVertex(bx + 6.f, 230.f, -700.f); nextCanon++;
      const uint32_t pA1 = b.addVertex(bx + 1.f, 210.f, -600.f); nextCanon++;
      const uint32_t pA2 = b.addVertex(bx + 2.f, 220.f, -600.f); nextCanon++;
      const uint32_t pA3 = b.addVertex(bx + 3.f, 230.f, -600.f); nextCanon++;
      const uint32_t nextApex = apexVert[(ci + 1u) % Cells];
      const uint32_t selfApex = apexVert[ci];
      // Add nextApex before selfApex to verify ascending sort of cell.positions when ci < 15.
      b.addClosedTet(ci, nextApex, pB1, pB2, pB3);
      b.addClosedTet(ci, selfApex, pA1, pA2, pA3);
      cellMeshVerts[ci].insert(cellMeshVerts[ci].end(), {nextApex, pB1, pB2, pB3, selfApex, pA1, pA2, pA3});
      }

    const auto contacts = worldChunkContacts(b.mesh, b.table);
    require(contacts.positionBits.size() == nextCanon, "contacts S6: unexpected canonical position count");
    require(contacts.cells.size() == Cells, "contacts S6: expected 16 cells");

    std::vector<uint32_t> canonToLocal(nextCanon, UnsetPos);
    for(uint32_t cz = 0; cz < Grid; ++cz)
      for(uint32_t cx = 0; cx < Grid; ++cx) {
        const uint32_t ci = cz * Grid + cx;
        const auto& canons = cellPrismCanon[ci];
        const auto pAt = [&](uint32_t r, uint32_t k) { return canons[r * 4u + k]; };

        std::vector<ClusterLod::Edge> expectedEdges;
        auto pushEdge = [&](uint32_t a, uint32_t c) {
          expectedEdges.push_back({std::min(a, c), std::max(a, c)});
          };
        if(cx > 0) {
          for(uint32_t r = 0; r < Rings; ++r)
            pushEdge(pAt(r, 0), pAt(r, 3));
          for(uint32_t r = 0; r + 1u < Rings; ++r) {
            pushEdge(pAt(r, 0), pAt(r + 1u, 0));
            pushEdge(pAt(r, 3), pAt(r + 1u, 3));
            }
          }
        if(cx + 1u < Grid) {
          for(uint32_t r = 0; r < Rings; ++r)
            pushEdge(pAt(r, 1), pAt(r, 2));
          for(uint32_t r = 0; r + 1u < Rings; ++r) {
            pushEdge(pAt(r, 1), pAt(r + 1u, 1));
            pushEdge(pAt(r, 2), pAt(r + 1u, 2));
            }
          }
        if(cz > 0) {
          pushEdge(pAt(0, 0), pAt(0, 1));
          pushEdge(pAt(0, 1), pAt(0, 2));
          pushEdge(pAt(0, 2), pAt(0, 3));
          pushEdge(pAt(0, 3), pAt(0, 0));
          pushEdge(pAt(0, 0), pAt(0, 2));
          }
        if(cz + 1u < Grid) {
          const uint32_t top = Rings - 1u;
          pushEdge(pAt(top, 0), pAt(top, 1));
          pushEdge(pAt(top, 1), pAt(top, 2));
          pushEdge(pAt(top, 2), pAt(top, 3));
          pushEdge(pAt(top, 3), pAt(top, 0));
          pushEdge(pAt(top, 0), pAt(top, 2));
          }
        std::sort(expectedEdges.begin(), expectedEdges.end());
        expectedEdges.erase(std::unique(expectedEdges.begin(), expectedEdges.end()), expectedEdges.end());
        require(contacts.cells[ci].edges == expectedEdges,
                "contacts S6: cell " + std::to_string(ci) + " edges mismatch");

        std::vector<uint32_t> expectedPositions = {apexCanon[ci], apexCanon[(ci + 1u) % Cells]};
        std::sort(expectedPositions.begin(), expectedPositions.end());
        require(contacts.cells[ci].positions == expectedPositions,
                "contacts S6: cell " + std::to_string(ci) + " positions mismatch");

        // Build reversed localPositions for cell ci and verify localPins parity.
        const auto& mv = cellMeshVerts[ci];
        std::vector<wcb::Position> localPos;
        localPos.reserve(mv.size());
        for(size_t rev = mv.size(); rev > 0; --rev) {
          const uint32_t vIdx = mv[rev - 1u];
          const uint32_t cId = contacts.vertexPositions[vIdx];
          canonToLocal[cId] = static_cast<uint32_t>(localPos.size());
          localPos.push_back(makeWcbPos(b.mesh.vertices[vIdx], vIdx));
          }

        std::vector<wcb::ContactPin> expectedPins;
        expectedPins.reserve(expectedEdges.size() + expectedPositions.size());
        for(const auto& e : expectedEdges) {
          const uint32_t la = canonToLocal[e[0]];
          const uint32_t lb = canonToLocal[e[1]];
          expectedPins.push_back({std::min(la, lb), std::max(la, lb)});
          }
        for(const uint32_t p : expectedPositions)
          expectedPins.push_back({canonToLocal[p], wcb::None});
        std::sort(expectedPins.begin(), expectedPins.end(), [](const wcb::ContactPin& x, const wcb::ContactPin& y) {
          return x.a < y.a || (x.a == y.a && x.b < y.b);
          });
        require(contacts.localPins(ci, localPos) == expectedPins,
                "contacts S6: cell " + std::to_string(ci) + " localPins mismatch");
        for(const uint32_t vIdx : mv)
          canonToLocal[contacts.vertexPositions[vIdx]] = UnsetPos;
        }
  }

  std::puts("worldChunkContacts and localPins contract passed");
  }

} // namespace

void d4CollisionContract(const fs::path& root) {
  worldChunkContactsContract();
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
    d4Pages(loaded,stats,true);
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
    d4Pages(loaded,stats,false);

    {
      DynamicWorld scene(nullptr,*loaded.input.mesh,&loaded.cloth.original);
      std::string probe;
      TerrainQueries::startGame(scene,loaded.table,true,true,probe);
      auto& world=scene.collision();
      const auto count=world.bodyCount();
      std::unique_ptr<PhysicMeshShape> shape(PhysicMeshShape::load(PackedMesh(*loaded.input.mesh,PackedMesh::PK_Physic)));
      auto pose=Tempest::Matrix4x4::mkIdentity();
      pose.translate(0,5000,0);
      auto platform=scene.addStaticObj(shape.get(),pose,"platform");
      pose.translate(50000,0,0);
      auto remote=scene.addStaticObj(shape.get(),pose,"remote");
      constexpr auto objects=1u<<DynamicWorld::C_Object;
      const Tempest::Vec3 top(210,7000,310),bottom(210,4500,310);
      const auto hit=world.rayCast(top,bottom,objects);
      require(hit.hasHit && hit.body && world.raySweep(top,bottom,5,objects).hasHit,
              "placement probes missed a detached platform");
      const std::vector<const CollisionWorld::CollisionBody*> ignore{hit.body};
      require(!world.rayCast(top,bottom,objects,false,nullptr,&ignore).hasHit &&
              world.bodyCount()==count && platform.nativeId()==UINT32_MAX && remote.nativeId()==UINT32_MAX,
              "startup registered native placements or ignored a ray exclusion");
      finishWindow(scene.terrainWindow(),{{0,0},{0,0},{0,0},{0,0}});
      const auto active=world.rayCast(top,bottom,objects);
      require(active.hasHit && active.point.y==hit.point.y && platform.nativeId()!=UINT32_MAX && remote.nativeId()==UINT32_MAX,
              "first window changed support or published a remote placement");
    }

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

  // 3. Kill-switch JIVAT_COLLISION_MESH=0 must bypass collision.wcol and fall back to Chunks.
  {
    setCollisionMeshFlag(false);
    const auto loaded = load(dir,{});
    setCollisionMeshFlag(true);
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::Chunks,
            "D4 kill-switch: JIVAT_COLLISION_MESH=0 must fall back to Chunks");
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
    DynamicWorld resident(nullptr,*loaded.input.mesh,&loaded.cloth.original);
    const auto bodies=resident.collision().bodyCount();
    std::string probe;
    TerrainQueries::startGame(resident,loaded.table,true,false,probe);
    require(!resident.movingTerrain() && resident.collision().bodyCount()==bodies &&
            !resident.collision().terrainQueries() && probe.find("physics_streaming=0")!=std::string::npos,
            "automatic physics streaming modified the resident scene on invalid data");
    bool rejected=false;
    try { TerrainQueries::startGame(resident,loaded.table,true,true,probe); }
    catch(const std::runtime_error&) { rejected=true; }
    require(rejected,"explicit physics streaming accepted invalid collision data");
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

  // 6. 3x3 (192 m) multi-pass simplification: 3-pass simplifyTiledPass(), material seams,
  //    non-manifold fin edges, bit-exact determinism, lockChunkBorders, pages, and 64m/128m seam rays.
  {
    const auto mesh3x3 = makeMultiPassD4World();
    CollisionBuildOptions coarseOpts;
    coarseOpts.simplify      = true;
    coarseOpts.targetErrorCm = 5.0f;

    const auto a = buildWorldCollisionMesh(mesh3x3,coarseOpts);
    const auto b = buildWorldCollisionMesh(mesh3x3,coarseOpts);
    require(a.outputTriangles < a.inputTriangles/4 && a.maxErrorCm <= 5.0f,
            "D4 multi-pass: coarse build must reduce triangles >4x within 5 cm error (got "+
            std::to_string(a.inputTriangles)+" -> "+std::to_string(a.outputTriangles)+
            ", err="+std::to_string(a.maxErrorCm)+")");
    require(a.outputTriangles==b.outputTriangles && a.outputVertices==b.outputVertices &&
            bits(a.maxErrorCm)==bits(b.maxErrorCm),
            "D4 multi-pass: repeated buildWorldCollisionMesh stats or maxErrorCm differ");
    const auto directDiff = compareInput(a.mesh,b.mesh);
    require(directDiff.empty(),"D4 multi-pass: repeated buildWorldCollisionMesh differs: "+directDiff);

    const auto dir3x3 = root/"d4-multipass";
    const WorldChunkSource src3x3{"D4MULTIPASS.ZEN",54321,0xD4333333u};
    writeWorldChunks(mesh3x3,src3x3,dir3x3,ChunkId::Size);
    cookWorldChunks(dir3x3);
    const auto stats = cookCollisionBundle(dir3x3,{},{},coarseOpts);
    require(stats.written && stats.outputTriangles < stats.inputTriangles/4 && stats.maxErrorCm <= 5.0f,
            "D4 multi-pass: cooked collision.wcol must reduce triangles >4x within 5 cm error (got "+
            std::to_string(stats.inputTriangles)+" -> "+std::to_string(stats.outputTriangles)+
            ", err="+std::to_string(stats.maxErrorCm)+")");
    const auto loaded = load(dir3x3,{});
    require(loaded.input.mesh.has_value() && loaded.input.source==WorldCollisionInput::Source::CollisionBundle,
            "D4 multi-pass: worldCollisionInput must select CollisionBundle");

    require(loaded.table.triangleChunks.size()==loaded.landscape.polygons.material_indices.size(),
            "D4 multi-pass: triangleChunks size must match landscape triangle count");
    CollisionBuildOptions lockedOpts;
    lockedOpts.simplify         = true;
    lockedOpts.targetErrorCm    = 5.0f;
    lockedOpts.lockChunkBorders = true;
    const auto la = buildWorldCollisionMesh(loaded.landscape,lockedOpts,&loaded.table);
    const auto lb = buildWorldCollisionMesh(loaded.landscape,lockedOpts,&loaded.table);
    require(la.outputTriangles < la.inputTriangles/4 && la.maxErrorCm <= 5.0f,
            "D4 multi-pass locked: coarse build must reduce triangles >4x within 5 cm error (got "+
            std::to_string(la.inputTriangles)+" -> "+std::to_string(la.outputTriangles)+
            ", err="+std::to_string(la.maxErrorCm)+")");
    require(la.outputTriangles==lb.outputTriangles && la.outputVertices==lb.outputVertices &&
            bits(la.maxErrorCm)==bits(lb.maxErrorCm),
            "D4 multi-pass locked: repeated buildWorldCollisionMesh stats or maxErrorCm differ");
    const auto lockedDiff = compareInput(la.mesh,lb.mesh);
    require(lockedDiff.empty(),"D4 multi-pass locked: repeated buildWorldCollisionMesh differs: "+lockedDiff);

    const auto full = CollisionPages::open(sourceSet(loaded),&stats.sourceSha256).readAll();
    const auto pageDiff = compareInput(*loaded.input.mesh,full.mesh);
    require(pageDiff.empty(),"D4 multi-pass: CollisionPages round trip differs: "+pageDiff);
    const auto pagePacked = comparePacked(*loaded.input.mesh,full.mesh);
    require(pagePacked.difference.empty(),
            "D4 multi-pass: CollisionPages PackedMesh PK_Physic differs: "+pagePacked.difference);

    DynamicWorld dwDraw(nullptr,loaded.landscape,&loaded.cloth.original);
    DynamicWorld dwCoarse(nullptr,*loaded.input.mesh,&loaded.cloth.original);
    constexpr uint32_t landMask  = 1u<<DynamicWorld::C_Landscape;
    constexpr uint32_t waterMask = 1u<<DynamicWorld::C_Water;
    float maxHeightErr = 0.f;
    size_t checkedRays = 0, landHits = 0, waterHits = 0, sectorHits = 0;

    auto checkRay = [&](float x, float z, uint32_t mask, const char* context) -> bool {
      const auto d = StaticCollisionProbe::rayCast(dwDraw,{x,2000.f,z},{x,-500.f,z},mask);
      const auto c = StaticCollisionProbe::rayCast(dwCoarse,{x,2000.f,z},{x,-500.f,z},mask);
      require(d.hasHit==c.hasHit,
              std::string("D4 multi-pass (")+context+"): ray hit mismatch at ("+
              std::to_string(x)+","+std::to_string(z)+")");
      if(d.hasHit) {
        const float dy = std::abs(d.point.y - c.point.y);
        maxHeightErr = std::max(maxHeightErr,dy);
        require(dy<=5.1f,
                std::string("D4 multi-pass (")+context+"): ray height error "+
                std::to_string(dy)+" cm exceeds 5 cm at ("+std::to_string(x)+","+std::to_string(z)+")");
        require(d.material==c.material,
                std::string("D4 multi-pass (")+context+"): ray material differs at ("+
                std::to_string(x)+","+std::to_string(z)+")");
        const std::string sd = d.sector ? d.sector : "";
        const std::string sc = c.sector ? c.sector : "";
        require(sd==sc,
                std::string("D4 multi-pass (")+context+"): ray sector differs ('"+sd+"' vs '"+sc+"')");
        ++checkedRays;
        landHits   += size_t(mask==landMask);
        waterHits  += size_t(mask==waterMask);
        sectorHits += size_t(!sd.empty());
        return true;
        }
      return false;
      };

    for(float x=200.f; x<=19000.f; x+=800.f)
      for(float z=200.f; z<=19000.f; z+=800.f) {
        if(std::abs(x-8000.f)<5.f ||
           std::abs(x-6400.f)<5.f || std::abs(x-12800.f)<5.f ||
           std::abs(z-6400.f)<5.f || std::abs(z-12800.f)<5.f ||
           std::abs(x-9600.f)<5.f || std::abs(z-9600.f)<5.f)
          continue;
        checkRay(x,z,landMask,"interior-land");
        checkRay(x,z,waterMask,"interior-water");
        }

    for(float boundary:{6400.f,12800.f}) {
      for(float z=400.f; z<=18800.f; z+=800.f) {
        if(std::abs(z-6400.f)<5.f || std::abs(z-9600.f)<5.f || std::abs(z-12800.f)<5.f)
          continue;
        const uint32_t mask = (boundary==6400.f && z>9600.f) ? waterMask : landMask;
        for(float off:{-0.1f,0.f,0.1f})
          require(checkRay(boundary+off,z,mask,"x-boundary"),
                  "D4 multi-pass: seam crack or missing hit on X boundary");
        }
      for(float x=400.f; x<=18800.f; x+=800.f) {
        if(std::abs(x-6400.f)<5.f || std::abs(x-8000.f)<5.f || std::abs(x-9600.f)<5.f || std::abs(x-12800.f)<5.f)
          continue;
        const uint32_t mask = (boundary==12800.f && x<9600.f) ? waterMask : landMask;
        for(float off:{-0.1f,0.f,0.1f})
          require(checkRay(x,boundary+off,mask,"z-boundary"),
                  "D4 multi-pass: seam crack or missing hit on Z boundary");
        }
      }

    require(checkedRays>=500 && landHits>0 && waterHits>0 && sectorHits>0,
            "D4 multi-pass: expected >=500 checked rays covering land, water and S:CELLAR");
    std::printf("D4 multi-pass (3x3, 192 m): %llu -> %llu tris (locked %llu), err<=%.2f cm "
                "(ray max dy=%.2f cm across %zu rays)\n",
                static_cast<unsigned long long>(stats.inputTriangles),
                static_cast<unsigned long long>(stats.outputTriangles),
                static_cast<unsigned long long>(la.outputTriangles),
                double(stats.maxErrorCm),double(maxHeightErr),checkedRays);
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

  // Every swimmable triangle of the map: its centre and points towards its corners, from 30 cm above the surface
  // down to 20 m below it. collision answers with its own upward ray.
  static void waterHeight(const char* name, const std::shared_ptr<const WaterMap>& map, const asset::WorldMesh& collision,
                          float tolerance) {
    DynamicWorld ray(nullptr,collision), mapped(nullptr,collision);
    mapped.setWaterMap(map);
    std::vector<Tempest::Vec3> points;
    for(size_t i=0;i<map->triangles().size();++i) {
      if((map->triangleUses()[i] & WaterMap::Swim)==0)
        continue;
      const auto& t = map->triangles()[i];
      const Tempest::Vec3 centre((t.x[0]+t.x[1]+t.x[2])/3.f,(t.y[0]+t.y[1]+t.y[2])/3.f,(t.z[0]+t.z[1]+t.z[2])/3.f);
      for(int k=0;k<4;++k) {
        const auto p = k==3 ? centre : centre+(Tempest::Vec3(t.x[k],t.y[k],t.z[k])-centre)*0.7f;
        for(float down:{-30.f,1.f,120.f,2000.f})
          points.push_back(p-Tempest::Vec3(0,down,0));
        }
      }
    std::vector<DynamicWorld::RayWaterResult> expected, got;
    auto start = Clock::now();
    for(const auto& p:points) expected.push_back(ray.waterRay(p,0));
    const auto rayMs = ms(start,Clock::now());
    start = Clock::now();
    for(const auto& p:points) got.push_back(mapped.waterRay(p,0));
    const auto mapMs = ms(start,Clock::now());
    size_t wet = 0, missing = 0, extra = 0, shown = 0;
    float worst = 0;
    for(size_t i=0;i<points.size();++i) {
      const auto &a = expected[i], &b = got[i];
      const float off = a.hasCol && b.hasCol ? std::abs(a.wdepth-b.wdepth) : 0.f;
      wet     += a.hasCol;
      missing += a.hasCol && !b.hasCol;
      extra   += !a.hasCol && b.hasCol;
      worst    = std::max(worst,off);
      if((a.hasCol!=b.hasCol || off>tolerance) && shown++<12)
        std::printf("  differs at %.2f %.2f %.2f: ray %d %.2f, map %d %.2f\n",double(points[i].x),double(points[i].y),
                    double(points[i].z),int(a.hasCol),double(a.wdepth),int(b.hasCol),double(b.wdepth));
      }
    const auto count = double(points.size());
    std::printf("%s water height: %zu queries, %zu wet, worst %.4f cm, %zu missing, %zu extra; ray %.2f us, map %.2f us each\n",
                name,points.size(),wet,double(worst),missing,extra,rayMs*1000/count,mapMs*1000/count);
    std::fflush(stdout);
    require(wet>1000 && worst<=tolerance,std::string(name)+": the water map's height differs from the collision ray");
    require((missing+extra)*10000<=points.size(),std::string(name)+": the water map disagrees with the collision about where water is");
    }

  // Every water sheet of the world: its bodies, level and bed, the bed against the collision's own downward ray.
  static void waterBed(const char* name, const WaterMap& map, const asset::WorldMesh& collision) {
    const auto& sheets = map.waterSheets();
    const auto& bodies = map.waterBodies();
    for(size_t i=0;i<sheets.size();++i) {
      const auto& s = sheets[i];
      std::printf("  sheet %zu: %.0f m2 in %.0f cm cells, %u tiles, %u bodies\n",i,double(s.area),double(s.cellCm),s.tiles,s.bodies);
      size_t small = 0;
      for(uint32_t b=s.firstBody;b<s.firstBody+s.bodies;++b) {
        const auto& body = bodies[b];
        if(body.area<20.f) {
          ++small;
          continue;
          }
        std::printf("    body %u: level %.2f..%.2f m, %.0f m2, mean depth %.2f m, %.0f m2 without ground\n",b,double(body.lowest)/100,
                    double(body.highest)/100,double(body.area),double(body.depth)/100,double(body.openSea));
        }
      if(small>0)
        std::printf("    and %zu under 20 m2\n",small);
      }
    std::printf("%s bed: %zu sheets, %zu bodies, %zu tiles in %zu blocks, %zu bytes\n",name,sheets.size(),bodies.size(),
                map.stats().bedTiles,map.stats().bedBlocks,map.stats().bedBytes);

    DynamicWorld world(nullptr,collision);
    size_t open = 0, land = 0, unknown = 0, sea = 0, compared = 0, other = 0, differs = 0, overlaps = 0, deep = 0, buried = 0, unburied = 0;
    for(size_t i=0;i<map.triangles().size();++i) {
      if((map.triangleUses()[i] & (WaterMap::Swim|WaterMap::Shore))!=(WaterMap::Swim|WaterMap::Shore))
        continue;
      const auto& t = map.triangles()[i];
      const float side = std::max({std::hypot(t.x[1]-t.x[0],t.z[1]-t.z[0]),std::hypot(t.x[2]-t.x[0],t.z[2]-t.z[0]),400.f});
      const int   n    = std::min(int(side/400.f),64);
      for(int a=0;a<n;++a)
        for(int b=0;a+b<n;++b) {
          const float u = (float(a)+0.33f)/float(n), v = (float(b)+0.33f)/float(n), w = 1.f-u-v;
          const Tempest::Vec3 p(t.x[0]*w+t.x[1]*u+t.x[2]*v,t.y[0]*w+t.y[1]*u+t.y[2]*v,t.z[0]*w+t.z[1]*u+t.z[2]*v);
          const auto at = map.ground(p.x,p.z,p.y);
          if(!at) {
            ++unknown;
            continue;
            }
          // The cell's own centre, where its bed was taken.
          const float cell = sheets[bodies[at->body].sheet].cellCm;
          const Tempest::Vec3 c((std::floor(p.x/cell)+0.5f)*cell,p.y,(std::floor(p.z/cell)+0.5f)*cell);
          if(at->shoreCm<=0.f) {
            ++land;
            // Over a buried sheet lies the ground the map names, or the support that stands there.
            if(at->bed) {
              const auto hit = world.landRay({c.x,*at->bed+10.f,c.z},200.f);
              if(!hit.hasCol || *at->bed<at->level || std::abs(hit.v.y-*at->bed)>2.f)
                ++unburied;
              ++buried;
              }
            continue;
            }
          ++open;
          if(std::abs(at->level-p.y)>100.f)
            ++overlaps;
          if(!at->bed) {
            ++sea;
            continue;
            }
          Tempest::Vec3 from(c.x,at->level,c.z);
          bool found = false, plain = true;
          DynamicWorld::RayLandResult hit;
          for(int k=0;k<12 && !found;++k) {
            hit = world.landRay(from,40000.f);
            if(!hit.hasCol)
              break;
            asset::Material mat;
            mat.group = hit.mat;
            found  = WaterBed::classify(mat)==WaterBed::Ground::Bed;
            plain &= found || hit.mat!=asset::MaterialGroup::UNDEFINED;
            from.y = hit.v.y-1.f;
            }
          if(!found || !plain) {
            ++other;
            continue;
            }
          ++compared;
          // Deeper ground is stored as the limit. A cell's centre can lie on an edge of two triangles of a cliff.
          if(at->level-*at->bed>=8191.f && hit.v.y<=*at->bed+2.f)
            ++deep;
          else if(std::abs(hit.v.y-*at->bed)>2.f && differs++<12)
            std::printf("  bed differs at %.1f %.1f: level %.2f, map %.2f, ray %.2f\n",double(c.x),double(c.z),double(at->level),
                        double(*at->bed),double(hit.v.y));
          }
      }
    std::printf("%s bed: %zu samples of open water, %zu of the buried sheet near it, %zu deeper in the ground; %zu open sea without ground, "
                "%zu beds compared with the ray, %zu differ, %zu below the 82 m limit, %zu under other materials, %zu on another level; "
                "%zu of %zu buried samples without that ground above\n",
                name,open,land,unknown,sea,compared,differs,deep,other,overlaps,unburied,buried);
    std::fflush(stdout);
    for(size_t i=0;i<sheets.size();++i)
      require(sheets[i].bodies>0 && sheets[i].tiles>0,std::string(name)+": water sheet "+std::to_string(i)+" has no body");
    require(compared>1000 && differs*200<=compared,std::string(name)+": the bed differs from the collision");
    require(buried>1000 && unburied*50<=buried,std::string(name)+": the map buries open water");
    require(overlaps*200<=open,std::string(name)+": the bed grid's level differs from the sheet");
    }

  // The world's water map against the collision's own upward ray and against the rasterisers it replaces.
  static std::shared_ptr<const WaterMap> waterMap(const char* name, const Loaded& loaded) {
    const auto lists = chunkTriangleLists(loaded.landscape,loaded.table);
    std::vector<WaterMap::Cell> cells(lists.size());
    const auto started = Clock::now();
    for(size_t i=0;i<cells.size();++i) {
      const std::span<const uint32_t> list(lists[i]);
      cells[i].add(loaded.landscape,&list,UngroupedGround);
      }
    const auto map = WaterMap::build(cells);
    const auto& s = map->stats();
    std::printf("%s water map: %.0f ms, %zu triangles, shore %zu tiles in %zu blocks, flow %zu tiles in %zu blocks, %zu bytes\n",
                name,ms(started,Clock::now()),s.triangles,s.shoreTiles,s.shoreBlocks,s.flowTiles,s.flowBlocks,s.bytes);

    waterHeight(name,map,loaded.landscape,1.f);

    waterBed(name,*map,loaded.landscape);

    // The windows the game used to rasterise from its loaded chunks.
    std::vector<WaterShore::Tri> shore;
    for(size_t i=0;i<map->triangles().size();++i)
      if(map->triangleUses()[i] & WaterMap::Shore)
        shore.push_back(map->triangles()[i]);
    const size_t step = std::max<size_t>(1,shore.size()/150);
    size_t windows = 0;
    for(size_t i=0;i<shore.size();i+=step,++windows) {
      float ox=0, oz=0;
      std::vector<float> a, b;
      WaterShore::snapOrigin(shore[i].x[0]+731.f,shore[i].z[0]-419.f,ox,oz);
      WaterShore::rasterize(shore,ox,oz,a);
      map->shoreWindow(ox,oz,b);
      require(a==b,std::string(name)+": a shore window differs from the rasteriser");
      }
    std::printf("%s shore: %zu windows identical to the rasteriser\n",name,windows);

    // The river window too, except its outer 14 cells, where the window's edge used to cut erosion and diffusion.
    std::vector<RiverFlow::Tri>         flow;
    std::vector<RiverFlow::ObstacleTri> obstacles;
    for(const auto& cell:cells) {
      flow.insert(flow.end(),cell.flowTriangles().begin(),cell.flowTriangles().end());
      obstacles.insert(obstacles.end(),cell.flowObstacles().begin(),cell.flowObstacles().end());
      }
    constexpr int size = RiverFlow::FlowGridSize, edge = 14;
    const size_t flowStep = std::max<size_t>(1,flow.size()/150);
    size_t edgeCells = 0;
    windows = 0;
    for(size_t i=0;i<flow.size();i+=flowStep,++windows) {
      float ox=0, oz=0;
      std::vector<uint8_t> a, b;
      std::vector<float>   ha, hb;
      RiverFlow::snapFlowOrigin(flow[i].x[0]+731.f,flow[i].z[0]-419.f,ox,oz);
      const bool wet = RiverFlow::rasterizeFlowField(flow,obstacles,ox,oz,a,ha);
      require(map->flowWindow(ox,oz,b,hb)==wet,std::string(name)+": the map and the rasteriser disagree about a river window");
      if(!wet)
        continue;
      require(ha==hb,std::string(name)+": a river window's height differs from the rasteriser");
      for(int z=0;z<size;++z)
        for(int x=0;x<size;++x) {
          const size_t at = (size_t(z)*size_t(size)+size_t(x))*4u;
          if(std::equal(a.begin()+std::ptrdiff_t(at),a.begin()+std::ptrdiff_t(at+4),b.begin()+std::ptrdiff_t(at)))
            continue;
          require(x<edge || z<edge || x>=size-edge || z>=size-edge,std::string(name)+": the current differs inside a river window");
          ++edgeCells;
          }
      }
    std::printf("%s current: %zu windows identical to the rasteriser inside the outer %d cells, %zu edge cells differ\n",
                name,windows,edge,edgeCells);
    return map;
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
    const auto water = waterMap("NEWWORLD",loaded);
    for(bool simplify:{false,true}) {
      CollisionBuildOptions options;
      options.simplify=simplify;
      const auto cooked=cookCollisionBundle(scratch,{},{},options);
      const auto bundle=CollisionBundle::read(scratch/wcol::FileName).toWorldMesh();
      waterHeight(simplify ? "NEWWORLD simplified collision" : "NEWWORLD cooked collision",water,bundle,1.f);
      checkPages(loaded,cooked,bundle);
      if(!simplify)
        movingNewWorld(loaded);
      }
    }

  // The water the player meets: the content directory's cells over the base.
  static void contentWater(const fs::path& world, const fs::path& content) {
    waterMap("NEWWORLD with content",load(world,content));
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
    Resources::loadBase(WorldChunkFixtures::worldBaseProfile());
    const auto base = Resources::worldBaseDir("NEWWORLD.ZEN");
    require(!base.empty() && fs::exists(base/"world.json"),"the base has no NEWWORLD");
    WorldCollisionChunksContract::newWorld(temporary.path,base);
    if(const auto content = Resources::worldOverrideDir("NEWWORLD.ZEN"); fs::is_directory(content/"chunks"))
      WorldCollisionChunksContract::contentWater(base,content);
    std::puts("World collision from chunk records contract passed");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& error) {
    std::fprintf(stderr,"FAIL: %s\n",error.what());
    return EXIT_FAILURE;
    }
  }

#include "worldcook.h"
#include "basestore.h"
#include "physics/worldcollisionpages.h"
#include "utils/utf8path.h"

#include "gothicglb.h"
#include "physics/worldclothbundle.h"
#include "physics/worldcollisionbuild.h"
#include "physics/worldcollisionbundle.h"
#include "physics/worldcollisionmesh.h"
#if CONTENT_CONVERT_PACKED_MESH
#include "graphics/mesh/submesh/packedmesh.h"
#endif
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldchunks.h"
#include "worlddata.h"
#include "worldentities.h"
#include "worldfartilebuild.h"
#include "worldfartilebundle.h"
#include "worldregionlayout.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;

namespace WorldCook {

const char* const usage =
  "       content-convert cook-regions <worlds dir> [--content <override worlds dir>] --out <dir>\n"
  "       content-convert cook-world <world dir> [--content <override world dir>] [--out <dir>] [--no-far-tiles]\n"
  "       content-convert verify-cooked-world <world dir> [--content <override world dir>] [--out <dir>]\n"
  "       content-convert build-collision <world dir> [--content <override world dir>] [--out <dir>] [--same | --error-cm <cm>]\n"
  "       content-convert build-far-tiles <world dir> [--content <override world dir>] [--out <dir>] [--tile-cells N] [--error-cm <cm>]\n"
  "       content-convert time-world <world dir> [--content <dir>] [--out <dir>]\n";

// The index identifies the input GLBs, not the derived payloads. Hash the files
// in a fixed order independent of the cache root and directory enumeration.
static std::string cacheDigest(const fs::path& out, const WorldCellManifest& manifest) {
  std::string entries;
  const auto add=[&](const fs::path& relative) {
    entries+=relative.generic_string();
    entries+='\0';
    entries+=BaseImport::sha256File(out/relative);
    };
  add(wci::FileName);
  add(wcl::FileName);
  add(wcol::FileName);
  add(CollisionPages::FileName);
  add(wft::FileName);
  for(const auto& cell:manifest.cells)
    add(fs::path(cell.drawFile()).replace_extension(".wcb"));
  return BaseImport::sha256(entries);
  }

bool prepareWorlds(const fs::path& base, const std::string& fingerprint) {
  bool prepared=false;
  constexpr const char* marker="d4.sha256";
  for(const auto& entry:fs::directory_iterator(base/"content"/"worlds")) {
    const auto& dir=entry.path();
    if(!entry.is_directory() || !fs::is_regular_file(dir/"world.json"))
      continue;
    const auto entities=dir/"entities";
    const bool haveEntities=fs::is_regular_file(entities/"index.bin");
    const bool cooked=fs::exists(dir/wci::FileName);
    if(cooked && !haveEntities) continue;
    const auto manifest=readWorldChunkManifest(dir);
    if(haveEntities) {
      BaseStore::prepareComponentArchive(fingerprint,dir.filename(),
        [&](const auto& file) { WorldEntities::Catalogue::openArchive(file,manifest,fingerprint).verify(); },
        [&](const auto& file) { WorldEntities::Catalogue::open(entities,manifest).pack(file,manifest,fingerprint); });
      prepared=true;
      }
    if(cooked || manifest.cells.empty()) continue;
    const auto verify=[&](const fs::path& out) {
      const auto path=out/wci::FileName;
      const auto bytes=gothicglb::readFile(path);
      const auto index=CookedIndex::open(bytes,path.string());
      checkCookedIndex(index,manifest);
      const CookedSet set{path,sha256Bytes(bytes),manifest.source,manifest.cells.size(),{},dir,{}};
      checkClothBundle(ClothBundle::read(out/wcl::FileName),set);
      const auto collision=out/wcol::FileName;
      const auto mesh=gothicglb::readFile(collision);
      checkCollisionBundle(CollisionBundle::open(mesh,collision.string()),set);
      const auto source=sha256Bytes(mesh);
      if(CollisionPages::open(set,&source).blocks().empty())
        throw std::runtime_error("empty collision page catalogue");
      checkFarTileBundle(FarTileBundle::openHeader(out/wft::FileName),set);
      if(fs::exists(out/marker)) {
        const auto digest=cacheDigest(out,manifest);
        if(fs::file_size(out/marker)!=digest.size())
          throw std::runtime_error("invalid cooked world digest");
        const auto stored=gothicglb::readFile(out/marker);
        if(!std::equal(stored.begin(),stored.end(),digest.begin(),digest.end()))
          throw std::runtime_error("cooked world digest mismatch");
        return;
        }
      // Older caches have no digest. Validate their records without rewriting them.
      for(size_t i=0;i<manifest.cells.size();++i) {
        const auto& file=manifest.cells[i].drawFile();
        const auto chunk=CookedChunk::read(cookedChunkPath(dir,{},file,out),true);
        checkCookedCell(chunk,i,manifest,index,chunkGlbPath(dir,{},file));
        }
      };
    BaseStore::prepareWorld(fingerprint,dir.filename(),verify,[&](const fs::path& out) {
      std::cerr << "Preparing world " << FileUtil::pathToUtf8(dir.filename()) << "\n";
      const auto stats=cookWorldChunks(dir,{},out);
      const auto collision=cookCollisionBundle(dir,{},out,{});
      const auto far=cookFarTileBundle(dir,{},out,{});
      const auto digest=cacheDigest(out,manifest);
      gothicglb::writeFile(out/marker,digest.data(),digest.size());
      std::cerr << stats.cells << " cells, " << stats.clothSurfaces << " cloth surfaces, "
                << collision.outputTriangles << " collision triangles, " << far.tileCount << " far tiles\n";
      });
    prepared=true;
    }
  return prepared;
  }

namespace {

using Clock = std::chrono::steady_clock;
constexpr int runs = 5;

double ms(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double,std::milli>(b-a).count();
  }

struct Options {
  fs::path world, content, out;
  bool     same = false;
  bool     noFarTiles = false;
  float    errorCm = -1.0f;
  uint32_t tileCells = 4;
  };

std::optional<Options> parse(const std::vector<std::string>& args) {
  if(args.size()<2)
    return std::nullopt;
  Options o;
  o.world = FileUtil::pathFromUtf8(args[1]);
  for(size_t i=2;i<args.size();) {
    if(args[i]=="--same") {
      if(args[0]!="build-collision")
        return std::nullopt;
      o.same = true;
      ++i;
      continue;
      }
    if(args[i]=="--no-far-tiles") {
      if(args[0]!="cook-world")
        return std::nullopt;
      o.noFarTiles = true;
      ++i;
      continue;
      }
    if(i+1>=args.size())
      return std::nullopt;
    if(args[i]=="--content")
      o.content = FileUtil::pathFromUtf8(args[i+1]);
    else if(args[i]=="--out")
      o.out = FileUtil::pathFromUtf8(args[i+1]);
    else if(args[i]=="--error-cm" && (args[0]=="build-collision" || args[0]=="build-far-tiles")) {
      o.errorCm = std::stof(args[i+1]);
      if(o.errorCm<0.f)
        return std::nullopt;
      }
    else if(args[i]=="--tile-cells" && args[0]=="build-far-tiles") {
      const int v = std::stoi(args[i+1]);
      if(v<1 || v>64)
        return std::nullopt;
      o.tileCells = uint32_t(v);
      }
    else
      return std::nullopt;
    i += 2;
    }
  return o;
  }

int buildCollision(const Options& o) {
  CollisionBuildOptions opts;
  opts.simplify      = !o.same;
  opts.targetErrorCm = o.errorCm>=0.f ? o.errorCm : 5.0f;
  const auto stats = cookCollisionBundle(o.world,o.content,o.out,opts);
  const auto colPath = cookedCollisionPath(o.world,o.content,o.out);
  std::printf("collision bundle %s %s (%s): %llu -> %llu triangles, %llu -> %llu vertices, max_err %.3f cm, "
              "%llu bytes (%.1f ms)\n",
              colPath.string().c_str(),stats.written ? "written" : "left unchanged",
              o.same ? "same" : "coarse",
              static_cast<unsigned long long>(stats.inputTriangles),
              static_cast<unsigned long long>(stats.outputTriangles),
              static_cast<unsigned long long>(stats.inputVertices),
              static_cast<unsigned long long>(stats.outputVertices),
              double(stats.maxErrorCm),
              static_cast<unsigned long long>(stats.bytes),
              stats.ms);
  std::printf("collision pages %s (%llu bytes), source SHA-256 ",
              stats.pagesWritten ? "written" : "left unchanged",static_cast<unsigned long long>(stats.pagesBytes));
  for(auto byte:stats.sourceSha256)
    std::printf("%02x",unsigned(byte));
  std::puts("");
  return 0;
  }

int buildFarTiles(const Options& o) {
  FarTileBuildOptions opts;
  opts.tileCells     = o.tileCells;
  opts.targetErrorCm = o.errorCm>=0.f ? o.errorCm : 15.0f;
  const auto stats = cookFarTileBundle(o.world,o.content,o.out,opts);
  const auto ftPath = cookedFarTilesPath(o.world,o.content,o.out);
  std::printf("far tiles bundle %s %s (%ux%u): %u tiles (%u cells), %llu -> %llu triangles, %llu -> %llu vertices, "
              "max_err %.3f cm, %llu bytes (%.1f ms)\n",
              ftPath.string().c_str(),stats.written ? "written" : "left unchanged",
              opts.tileCells,opts.tileCells,stats.tileCount,stats.cellCount,
              static_cast<unsigned long long>(stats.inputTriangles),
              static_cast<unsigned long long>(stats.outputTriangles),
              static_cast<unsigned long long>(stats.inputVertices),
              static_cast<unsigned long long>(stats.outputVertices),
              double(stats.maxErrorCm),
              static_cast<unsigned long long>(stats.bytes),
              stats.ms);
  return 0;
  }

int cook(const Options& o) {
  const auto started = Clock::now();
  const auto stats = cookWorldChunks(o.world,o.content,o.out);
  std::printf("%s: %zu cells, %llu triangles cooked; %zu .wcb written, %zu left unchanged; index %s %s; "
              "GLB %llu bytes, .wcb %llu bytes (%llu hierarchy), index %llu bytes; %s, %zu contact pins (%.1f s)\n",
              o.world.string().c_str(),stats.cells,static_cast<unsigned long long>(stats.triangles),stats.written,
              stats.left,cookedIndexPath(o.world,o.content,o.out).string().c_str(),
              stats.indexWritten ? "written" : "left unchanged",static_cast<unsigned long long>(stats.glbBytes),
              static_cast<unsigned long long>(stats.wcbBytes),static_cast<unsigned long long>(stats.hierarchyBytes),
              static_cast<unsigned long long>(stats.indexBytes),
              stats.textureIndexPresent ? "base textures.json" : "no base textures.json",
              stats.contactPins,
              ms(started,Clock::now())/1000.0);
  std::printf("world cloth bundle %s %s: %zu surfaces, %llu triangles taken out of the cells, %llu bytes\n",
              cookedClothPath(o.world,o.content,o.out).string().c_str(),stats.clothWritten ? "written" : "left unchanged",
              stats.clothSurfaces,static_cast<unsigned long long>(stats.clothTriangles),
              static_cast<unsigned long long>(stats.clothBytes));
  if(!o.noFarTiles) {
    FarTileBuildOptions ftOpts;
    const auto ft = cookFarTileBundle(o.world,o.content,o.out,ftOpts);
    const auto ftPath = cookedFarTilesPath(o.world,o.content,o.out);
    std::printf("far tiles bundle %s %s (%ux%u): %u tiles (%u cells), %llu -> %llu triangles, %llu -> %llu vertices, "
                "max_err %.3f cm, %llu bytes (%.1f ms)\n",
                ftPath.string().c_str(),ft.written ? "written" : "left unchanged",
                ftOpts.tileCells,ftOpts.tileCells,ft.tileCount,ft.cellCount,
                static_cast<unsigned long long>(ft.inputTriangles),
                static_cast<unsigned long long>(ft.outputTriangles),
                static_cast<unsigned long long>(ft.inputVertices),
                static_cast<unsigned long long>(ft.outputVertices),
                double(ft.maxErrorCm),
                static_cast<unsigned long long>(ft.bytes),
                ft.ms);
    }
  return 0;
  }

int verify(const Options& o) {
  const auto started = Clock::now();
  const auto difference = verifyCookedWorld(o.world,o.content,o.out,true);
  if(!difference.empty()) {
    std::cerr << "content-convert: " << o.world.string() << ": the cooked world differs from readWorldChunks: "
              << difference << '\n';
    return 1;
    }
  const auto manifest = readWorldChunkManifest(o.world);
  const auto colPath = cookedCollisionPath(o.world,o.content,o.out);
  std::error_code colErr;
  if(fs::is_regular_file(colPath,colErr)) {
    const auto idxPath = cookedIndexPath(o.world,o.content,o.out);
    CookedSet set;
    set.index       = idxPath;
    set.indexSha256 = sha256Bytes(gothicglb::readFile(idxPath));
    set.source      = manifest.source;
    set.cells       = manifest.cells.size();
    const auto bundle = CollisionBundle::read(colPath);
    checkCollisionBundle(bundle,set);
    }
  const auto ftPath = cookedFarTilesPath(o.world,o.content,o.out);
  std::error_code ftErr;
  if(fs::is_regular_file(ftPath,ftErr)) {
    const auto idxPath = cookedIndexPath(o.world,o.content,o.out);
    CookedSet set;
    set.index       = idxPath;
    set.indexSha256 = sha256Bytes(gothicglb::readFile(idxPath));
    set.source      = manifest.source;
    set.cells       = manifest.cells.size();
    const auto bundle = FarTileBundle::read(ftPath);
    checkFarTileBundle(bundle,set);
    }
  std::printf("%s: %zu cooked cells and the index assemble into readWorldChunks' mesh and chunk table; every GLB "
              "matches its chunk's length and SHA-256; v%u hierarchy, texture input and contact sections match rebuilt bytes; "
              "the world cloth bundle equals a fresh island search (%.1f s)\n",
              o.world.string().c_str(),manifest.cells.size(),wcb::Version,ms(started,Clock::now())/1000.0);
  return 0;
  }

// Compare existing ancestors by file identity so aliases on case-insensitive
// volumes cannot turn a separate cache into an in-place cook.
bool containsPath(const fs::path& root,fs::path child) {
  if(!fs::exists(root))
    return false;
  for(;;) {
    if(fs::exists(child) && fs::equivalent(child,root))
      return true;
    if(child==child.root_path())
      return false;
    child=child.parent_path();
    }
  }

int cookRegions(const Options& o) {
  const auto out=fs::weakly_canonical(fs::absolute(o.out));
  for(const auto& input:{o.world,o.content}) {
    if(input.empty())
      continue;
    const auto dir=fs::canonical(input);
    if(containsPath(dir,out) || containsPath(out,dir))
      throw std::runtime_error("cook-regions: output "+FileUtil::pathToUtf8(out)+" overlaps input "+FileUtil::pathToUtf8(dir));
    }

  const auto graph=chunkGlbPath(o.world,o.content,"regions.json");
  const auto source=FileUtil::pathToUtf8(graph);
  const auto bytes=gothicglb::readFile(graph);
  const auto layout=WorldRegionLayout::parse({reinterpret_cast<const char*>(bytes.data()),bytes.size()},source);
  WorldRegionLayout::Cells cells;
  // Validate the entire graph and its inputs before updating any region.
  const auto eachRegion=[&](auto action) {
    for(const auto& region:layout.regions) {
      Options dir;
      dir.world=o.world/region.world;
      if(!o.content.empty())
        dir.content=o.content/region.world;
      dir.out=out/region.world;
      try {
        action(region,dir);
        }
      catch(const std::exception& e) {
        throw std::runtime_error(source+": "+region.id+" ("+FileUtil::pathToUtf8(dir.world)+"): "+e.what());
        }
      }
    };
  eachRegion([&](const auto& region,const Options& dir) {
    if(!dir.content.empty())
      for(const auto* name:{"world.json","unreferenced.bin"})
        if(fs::exists(dir.content/name))
          throw std::runtime_error("unsupported manifest override "+FileUtil::pathToUtf8(dir.content/name));
    const auto manifest=readWorldChunkManifest(dir.world);
    if(manifest.chunkSize!=ChunkId::Size || manifest.cells.empty())
      throw std::runtime_error("world.json needs a nonempty 6400 cm cell grid");
    if(!fs::is_regular_file(dir.world/"unreferenced.bin"))
      throw std::runtime_error("missing unreferenced.bin");
    auto& local=cells[region.id];
    for(const auto& cell:manifest.cells) {
      local.emplace(cell.id.x,cell.id.z);
      for(const auto& mesh:cell.meshes) {
        if(mesh.role!=ChunkMeshRole::Draw || mesh.level!=0)
          throw std::runtime_error("cook-regions only supports draw level 0, unsupported mesh "+mesh.file);
        const auto file=chunkGlbPath(dir.world,dir.content,mesh.file);
        if(!fs::is_regular_file(file))
          throw std::runtime_error("missing mesh "+FileUtil::pathToUtf8(file));
        }
      const auto parent=(dir.out/cell.drawFile()).parent_path();
      if(fs::weakly_canonical(parent)!=parent.lexically_normal())
        throw std::runtime_error("redirected output directory "+FileUtil::pathToUtf8(parent));
      }
    });
  WorldRegionLayout::validateCells(layout,cells,source);
  eachRegion([](const auto&,const Options& dir) {
    cook(dir);
    // Collision bundles carry the index digest, including after a mesh override.
    cookCollisionBundle(dir.world,dir.content,dir.out,{});
    if(verify(dir)!=0)
      throw std::runtime_error("cooked region verification failed");
    });
  writeCookedFile(out/"regions.json",bytes);
  return 0;
  }

// Read only the point blocks and use placement order for the initial spawn.
const WorldEntities::SceneEntry* startPoint(const WorldData::Data& data,const std::filesystem::path& dir) {
  const auto catalogue=WorldEntities::Catalogue::open(dir/"entities",readWorldChunkManifest(dir));
  std::set<WorldEntities::Key> starts;
  for(const auto& block:catalogue.blocks())
    if(block.kind==WorldEntities::Kind::Start)
      for(const auto& row:catalogue.read(block.kind,block.cell))
        if(!std::get<WorldEntities::Start>(row.value).freePoint)
          starts.insert(catalogue.identities()[row.entity].key);
  for(const auto& row:data.scene)
    if(starts.contains(row->placement)) return row.get();
  return nullptr;
  }

struct Series {
  std::string         name;
  std::vector<double> values;
  };

void printSeries(const Series& s) {
  auto v = s.values;
  std::sort(v.begin(),v.end());
  std::printf("| %-48s | %10.1f | %10.1f | %10.1f |\n",s.name.c_str(),v[v.size()/2],v.front(),v.back());
  }

#if CONTENT_CONVERT_PACKED_MESH
// FNV-1a over what DynamicWorld takes from a PK_Physic package: vertices, indices, each sub mesh's material name,
// group, offset and length. Two inputs that pack the same give the same value.
uint64_t packedDigest(const PackedMesh& p) {
  uint64_t h = 1469598103934665603ull;
  auto bytes = [&](const void* data, size_t size) {
    const auto* b = static_cast<const uint8_t*>(data);
    for(size_t i=0;i<size;++i)
      h = (h^b[i])*1099511628211ull;
    };
  const uint64_t counts[] = {p.vertices.size(),p.indices.size(),p.subMeshes.size()};
  bytes(counts,sizeof(counts));
  bytes(p.vertices.data(),p.vertices.size()*sizeof(p.vertices[0]));
  bytes(p.indices.data(),p.indices.size()*sizeof(p.indices[0]));
  for(const auto& sub:p.subMeshes) {
    const uint64_t fields[] = {sub.material.name.size(),uint64_t(sub.material.group),sub.iboOffset,sub.iboLength};
    bytes(fields,sizeof(fields));
    bytes(sub.material.name.data(),sub.material.name.size());
    }
  return h;
  }
#endif

int timeWorld(const Options& o) {
  const auto manifest = readWorldChunkManifest(o.world);
  std::vector<fs::path> glbs, wcbs;
  const auto indexPath = cookedIndexPath(o.world,o.content,o.out);
  uint64_t glbBytes = 0, wcbBytes = 0;
  bool cooked = fs::exists(indexPath);
  const uint64_t indexBytes = cooked ? fs::file_size(indexPath) : 0;
  for(const auto& cell:manifest.cells) {
    glbs.push_back(chunkGlbPath(o.world,o.content,cell.drawFile()));
    wcbs.push_back(cookedChunkPath(o.world,o.content,cell.drawFile(),o.out));
    glbBytes += fs::file_size(glbs.back());
    if(fs::exists(wcbs.back()))
      wcbBytes += fs::file_size(wcbs.back());
    else
      cooked = false;
    }

  // The Near ring: the 5 x 5 cells around the start point.
  const auto data = WorldData::read(o.world);
  const auto* start = startPoint(data,o.world);
  std::vector<size_t> nearCells;
  ChunkId startCell;
  if(start!=nullptr) {
    startCell = ChunkId::fromPosition(start->position.x,start->position.z);
    for(size_t i=0;i<manifest.cells.size();++i)
      if(std::abs(manifest.cells[i].id.x-startCell.x)<=2 && std::abs(manifest.cells[i].id.z-startCell.z)<=2)
        nearCells.push_back(i);
    }

  // Warm the page cache once: every run below reads the same files from memory.
  for(const auto* list:{&glbs,&wcbs})
    for(const auto& path:*list)
      if(fs::exists(path))
        (void)gothicglb::readFile(path);
  if(cooked)
    (void)gothicglb::readFile(indexPath);
  // The world cloth bundle beside the index, checked against it as the game checks it at load.
  const auto clothPath = cookedClothPath(o.world,o.content,o.out);
  const bool bundled = cooked && fs::exists(clothPath);
  CookedSet set;
  if(bundled) {
    const auto bytes = gothicglb::readFile(indexPath);
    set = {indexPath,sha256Bytes(bytes),manifest.source,manifest.cells.size(),{}};
    (void)gothicglb::readFile(clothPath);
    }

  enum { ReadGlb, Today, Parse, Sort, Stitch, Rest, TodayNear, SourceNear, ReadWcb, Validate, Index, Assemble, CookedNear,
         ClothSearch, ClothRead, ClothApply, Collision, PackLandscape, PackCollision };
  std::vector<Series> series = {
    {"today: read GLB files (separate pass)",{}},
    {"today: readWorldChunks total",{}},
    {"  read + cgltf parse + attribute extraction",{}},
    {"  source-order sort",{}},
    {"  ID resolution, dedup maps, stitching, table",{}},
    {"  rest: trace copy, teardown of reader and sets",{}},
    {"today: ChunkMeshSource::read of the Near ring",{}},
    {"cooked: ChunkMeshSource::read of the Near ring",{}},
    {"cooked: read .wcb files and the index",{}},
    {"cooked: validate (open + index + world.json + GLB stat)",{}},
    {"cooked: read + validate the index alone",{}},
    {"cooked: assemble whole mesh and table",{}},
    {"cooked: read + validate the index and the Near ring",{}},
    {"cloth: WorldCloth::extract by island search",{}},
    {"cloth: read + validate the bundle",{}},
    {"cloth: apply the bundle (exclusions, retain)",{}},
    {"collision mesh from chunk records (read + build)",{}},
    {"PackedMesh PK_Physic of the stitched landscape",{}},
    {"PackedMesh PK_Physic of the collision mesh",{}},
    };
  ChunkTable table;
  size_t triangles = 0, collisionTriangles = 0;
  uint64_t nearTriangles = 0;
  uint64_t nearCooked = 0;
  uint64_t nearHierarchyBytes = 0, nearHierarchyStorage = 0;
  size_t clothSurfaces = 0, clothTriangles = 0;
  for(int run=0;run<runs;++run) {
    auto t0 = Clock::now();
    uint64_t read = 0;
    for(const auto& path:glbs)
      read += gothicglb::readFile(path).size();
    series[ReadGlb].values.push_back(ms(t0,Clock::now()));
    if(read!=glbBytes)
      throw std::runtime_error("GLB files changed while timing");

    {
    WorldChunkTrace trace;
    table = {};
    t0 = Clock::now();
    auto mesh = readWorldChunks(o.world,o.content,&table,&trace);
    const auto t1 = Clock::now();
    triangles = mesh.polygons.material_indices.size();
    // The Near ring's triangles as loaded, before the world cloth bundle takes its triangles out of the table.
    nearTriangles = 0;
    for(const auto i:nearCells)
      nearTriangles += table.entries[i].triangleCount;
    series[Today].values.push_back(ms(t0,t1));
    series[Parse].values.push_back(ms(t0,trace.parsed));
    series[Sort].values.push_back(ms(trace.parsed,trace.ordered));
    series[Stitch].values.push_back(ms(trace.ordered,trace.stitched));
    series[Rest].values.push_back(ms(trace.stitched,t1));
    // The game's streaming reader on the GLB path: one GLB per chunk, IDs from the stitched world's tables.
    // currentFile always takes that path; the files are unchanged, so it reads what JIVAT_WCB=0 reads.
    const auto lists = chunkTriangleLists(mesh,table);
    std::vector<std::vector<uint32_t>> sources;
    for(const auto i:nearCells) {
      sources.emplace_back();
      for(const auto t:lists[i])
        sources.back().push_back(table.triangleSources[t]);
      }
    auto nearRing = [&](bool glb) {
      for(size_t k=0;k<nearCells.size();++k)
        if(table.source->read(nearCells[k],sources[k],glb).mesh.polygons.material_indices.size()!=sources[k].size())
          throw std::runtime_error("a Near chunk reads back another triangle count");
      };
    const auto t2 = Clock::now();
    nearRing(true);
    series[TodayNear].values.push_back(ms(t2,Clock::now()));
    // The same reads on the cooked path, when the world is cooked beside its GLBs (the game ignores --out).
    const auto before = table.source->reads().cooked;
    const auto t3 = Clock::now();
    nearRing(false);
    const auto t4 = Clock::now();
    nearCooked = table.source->reads().cooked-before;
    if(nearCooked==nearCells.size())
      series[SourceNear].values.push_back(ms(t3,t4));

    // World cloth: the island search on a copy of the stitched mesh and table, then the bundle on the loaded ones.
    {
    auto searchedMesh = mesh;
    auto searchedTable = table;
    const auto c0 = Clock::now();
    const auto searched = WorldCloth::searchIslands(searchedMesh,&searchedTable);
    series[ClothSearch].values.push_back(ms(c0,Clock::now()));
    clothSurfaces  = searched.surfaces.size();
    clothTriangles = searched.original.polygons.material_indices.size();
    }
    if(bundled) {
      const auto c1 = Clock::now();
      const auto bundle = ClothBundle::read(clothPath);
      checkClothBundle(bundle,set);
      const auto c2 = Clock::now();
      const auto applied = applyClothBundle(bundle,mesh,table);
      const auto c3 = Clock::now();
      if(applied.surfaces.size()!=clothSurfaces || applied.original.polygons.material_indices.size()!=clothTriangles)
        throw std::runtime_error("the world cloth bundle holds other surfaces than the island search");
      series[ClothRead].values.push_back(ms(c1,c2));
      series[ClothApply].values.push_back(ms(c2,c3));
      // Static collision's input from the records of the set the load read (the game ignores --out).
      if(table.source->cooked().cookedSet()!=nullptr) {
        const auto collision = worldCollisionInput(table,true);
        if(!collision.mesh)
          throw std::runtime_error("the collision mesh could not be built from the chunk records");
        const bool sameMesh = collision.source==WorldCollisionInput::Source::Chunks;
        if(sameMesh && collision.mesh->polygons.material_indices.size()!=mesh.polygons.material_indices.size())
          throw std::runtime_error("the collision mesh has another triangle count than the landscape");
        collisionTriangles = collision.mesh->polygons.material_indices.size();
        series[Collision].values.push_back(collision.ms);
#if CONTENT_CONVERT_PACKED_MESH
        // Both inputs packed as DynamicWorld packs them, each alone and in turns.
        uint64_t digests[2] = {};
        for(int k=0;k<2;++k) {
          const bool landscape = (run+k)%2==0;
          const auto p0 = Clock::now();
          const PackedMesh packed(landscape ? mesh : *collision.mesh,PackedMesh::PK_Physic);
          series[landscape ? PackLandscape : PackCollision].values.push_back(ms(p0,Clock::now()));
          digests[landscape ? 0 : 1] = packedDigest(packed);
          }
        if(sameMesh && digests[0]!=digests[1])
          throw std::runtime_error("PackedMesh PK_Physic of the collision mesh differs from the stitched landscape's");
#endif
        }
      }
    }
    if(!cooked)
      continue;

    auto share = [](std::vector<uint8_t>&& bytes) {
      return std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
      };
    auto span = [](const std::shared_ptr<const std::vector<uint8_t>>& bytes) {
      return std::span<const uint8_t>(bytes->data(),bytes->size());
      };
    t0 = Clock::now();
    const auto indexBytesRead = share(gothicglb::readFile(indexPath));
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> bytes;
    for(const auto& path:wcbs)
      bytes.push_back(share(gothicglb::readFile(path)));
    const auto t1 = Clock::now();
    CookedWorld world;
    world.dir = o.world;
    world.manifest = readWorldChunkManifest(o.world);
    world.index = CookedIndex::open(span(indexBytesRead),indexPath.string(),indexBytesRead);
    checkCookedIndex(world.index,world.manifest);
    for(size_t i=0;i<bytes.size();++i) {
      world.cells.push_back(CookedChunk::open(span(bytes[i]),wcbs[i].string(),bytes[i]));
      checkCookedCell(world.cells.back(),i,world.manifest,world.index,glbs[i]);
      }
    const auto t2 = Clock::now();
    ChunkTable assembled;
    const auto mesh = assembleCookedWorld(world,&assembled);
    const auto t3 = Clock::now();
    if(mesh.polygons.material_indices.size()!=triangles)
      throw std::runtime_error("the cooked world has another triangle count");
    series[ReadWcb].values.push_back(ms(t0,t1));
    series[Validate].values.push_back(ms(t1,t2));
    series[Assemble].values.push_back(ms(t2,t3));

    // The index alone, and a Near reader's view: the index, then only its cells.
    const auto t4 = Clock::now();
    const auto index = CookedIndex::read(indexPath);
    checkCookedIndex(index,manifest);
    const auto t5 = Clock::now();
    series[Index].values.push_back(ms(t4,t5));
    const auto nearIndex = CookedIndex::read(indexPath);
    checkCookedIndex(nearIndex,manifest);
    nearHierarchyBytes = nearHierarchyStorage = 0;
    for(const auto i:nearCells) {
      const auto chunk = CookedChunk::read(wcbs[i],true);
      checkCookedCell(chunk,i,manifest,nearIndex,glbs[i]);
      if(chunk.version()>=wcb::MinHierarchyVersion) {
        nearHierarchyBytes += chunk.hierarchy().byteSize();
        nearHierarchyStorage += sizeof(CookedChunk)+chunk.byteSize();
        }
      }
    series[CookedNear].values.push_back(ms(t5,Clock::now()));
    }

  std::printf("world %s: %zu cells, %zu triangles; GLB %llu bytes, .wcb %llu bytes, index %llu bytes%s\n",
              o.world.string().c_str(),manifest.cells.size(),triangles,static_cast<unsigned long long>(glbBytes),
              static_cast<unsigned long long>(wcbBytes),static_cast<unsigned long long>(indexBytes),
              cooked ? "" : " (not cooked: cooked path skipped)");
  if(cooked) {
    const auto index = CookedIndex::read(indexPath);
    size_t vertexExceptions = 0, featureExceptions = 0, materialExceptions = 0;
    for(size_t i=0;i<index.cells().size();++i) {
      vertexExceptions   += index.vertexExceptions(i).size();
      featureExceptions  += index.featureExceptions(i).size();
      materialExceptions += index.materialExceptions(i).size();
      }
    std::printf("index %s: %zu cells, %zu missing orders, exceptions: %zu vertex, %zu feature, %zu material; "
                "%zu appended materials\n",indexPath.string().c_str(),index.cells().size(),index.missing().size(),
                vertexExceptions,featureExceptions,materialExceptions,index.appendedMaterials());
    }
  std::printf("world cloth: %zu surfaces, %zu triangles by island search; bundle %s%s\n",clothSurfaces,clothTriangles,
              clothPath.string().c_str(),bundled ? (": "+std::to_string(fs::file_size(clothPath))+" bytes").c_str() :
              " missing (bundle rows skipped)");
  if(!series[Collision].values.empty())
    std::printf("collision mesh from chunk records: %zu triangles, the landscape's after the bundle\n",
                collisionTriangles);
  if(start!=nullptr) {
    uint64_t nearGlb = 0, nearWcb = 0;
    for(const auto i:nearCells) {
      nearGlb += fs::file_size(glbs[i]);
      if(cooked)
        nearWcb += fs::file_size(wcbs[i]);
      }
    std::printf("start point %s at (%.0f, %.0f, %.0f), cell %d,%d; Near ring 5 x 5: %zu cells, %llu triangles, "
                "GLB %llu bytes, .wcb %llu bytes\n",start->name.c_str(),double(start->position.x),
                double(start->position.y),double(start->position.z),startCell.x,startCell.z,nearCells.size(),
                static_cast<unsigned long long>(nearTriangles),static_cast<unsigned long long>(nearGlb),
                static_cast<unsigned long long>(nearWcb));
    if(nearHierarchyStorage!=0)
      std::printf("Near cluster hierarchy: %llu payload bytes, %llu bytes including retained .wcb backing and views\n",
                  static_cast<unsigned long long>(nearHierarchyBytes),static_cast<unsigned long long>(nearHierarchyStorage));
    }
  else
    std::printf("no start point in %s\n",o.world.string().c_str());
  std::printf("wall ms over %d runs, warm page cache:\n| %-48s | %10s | %10s | %10s |\n|---|---:|---:|---:|\n",runs,
              "stage","median","min","max");
  for(const auto& s:series)
    if(!s.values.empty())
      printSeries(s);
    else if(&s==&series[SourceNear])
      std::printf("| %-48s | not cooked: %llu of %zu Near cells read their .wcb beside the GLB |\n",s.name.c_str(),
                  static_cast<unsigned long long>(nearCooked),nearCells.size());
    else if(&s==&series[Collision])
      std::printf("| %-48s | not cooked beside the GLBs with a bundle (the game ignores --out) |\n",s.name.c_str());
    else if(&s==&series[PackLandscape] || &s==&series[PackCollision])
      std::printf("| %-48s | no collision mesh, or a converter built without the game (no PackedMesh) |\n",
                  s.name.c_str());
  return 0;
  }

}

void roundTrip(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir) {
  cookWorldChunks(dir,overrideDir,outDir);
  const auto difference = verifyCookedWorld(dir,overrideDir,outDir,true);
  if(!difference.empty())
    throw std::runtime_error("cooked round trip of "+dir.string()+": "+difference);
  }

void clothRoundTrip(const fs::path& dir) {
  auto fail = [&](const std::string& reason) {
    throw std::runtime_error("world cloth round trip in "+dir.string()+": "+reason);
    };
  // A city banner across the border of cells 0,0 and 1,0 (four positions, four triangles, both sides) and a
  // ground triangle in cell 2,0.
  asset::WorldMesh mesh;
  mesh.materials.resize(2);
  mesh.materials[0].name = "SELF_TEST_GROUND";
  mesh.materials[1].name = "NW_CITY_FLAG_01";
  mesh.vertices = {{6300,600,100},{6500,600,100},{6500,300,100},{6300,300,100},{13000,0,0},{13100,0,0},{13000,0,100}};
  for(uint32_t i=0;i<7;++i)
    mesh.features.push_back({{float(i)*0.25f,0.5f},0xFF102030u+i,{0.f,0.f,1.f}});
  const uint32_t triangles[5][3] = {{0,1,2},{0,2,3},{0,2,1},{0,3,2},{4,5,6}};
  for(uint32_t t=0;t<5;++t) {
    for(const auto v:triangles[t]) {
      mesh.polygons.vertex_indices.push_back(v);
      mesh.polygons.feature_indices.push_back(v);
      }
    mesh.polygons.material_indices.push_back(t<4 ? 1 : 0);
    mesh.polygons.lightmap_indices.push_back(-1);
    mesh.polygons.flags.emplace_back();
    }
  writeWorldChunks(mesh,{"CLOTH.ZEN",5,0xC10751u},dir);
  roundTrip(dir,{},{});
  const auto bundle = ClothBundle::read(cookedClothPath(dir,{})).data();
  size_t excluded = 0, cells = 0;
  for(const auto& cell:bundle.exclusions) {
    excluded += cell.size();
    cells += cell.empty() ? 0 : 1;
    }
  if(bundle.cloth.surfaces.size()!=1 || excluded!=4 || cells!=2)
    fail(std::to_string(bundle.cloth.surfaces.size())+" surfaces, "+std::to_string(excluded)+" triangles out of "+
         std::to_string(cells)+" cells; expected one banner of 4 triangles across two cells");
  // The game's extract takes the bundle (the island search with JIVAT_WCB=0) and gives the search's result.
  const char* flag = std::getenv("JIVAT_WCB");
  const bool off = flag!=nullptr && std::string(flag)=="0";
  ChunkTable cookedTable, searchedTable;
  auto cookedMesh = readWorldChunks(dir,{},&cookedTable);
  auto searchedMesh = cookedMesh;
  searchedTable = cookedTable;
  const auto taken = WorldCloth::extract(cookedMesh,&cookedTable);
  if(WorldCloth::lastPath()!=(off ? WorldCloth::Path::Search : WorldCloth::Path::Bundle))
    fail(off ? "extract with JIVAT_WCB=0 took the bundle" : "extract did not take the bundle");
  const auto searched = WorldCloth::searchIslands(searchedMesh,&searchedTable);
  auto difference = compareWorldCloth(searched,taken);
  if(difference.empty())
    difference = compareWorldMeshes(searchedMesh,cookedMesh);
  if(difference.empty())
    difference = compareChunkTables(searchedTable,cookedTable);
  if(!difference.empty())
    fail("extract with the bundle differs from the island search: "+difference);
  }

std::optional<int> run(const std::vector<std::string>& args) {
  if(args.empty() || (args[0]!="cook-regions" && args[0]!="cook-world" && args[0]!="verify-cooked-world" &&
                      args[0]!="build-collision" && args[0]!="build-far-tiles" && args[0]!="time-world"))
    return std::nullopt;
  const auto options = parse(args);
  if(!options || (args[0]=="cook-regions" && (options->world.empty() || options->out.empty()))) {
    std::cerr << "usage:\n" << usage;
    return 2;
    }
  if(args[0]=="cook-regions")
    return cookRegions(*options);
  if(args[0]=="cook-world")
    return cook(*options);
  if(args[0]=="verify-cooked-world")
    return verify(*options);
  if(args[0]=="build-collision")
    return buildCollision(*options);
  if(args[0]=="build-far-tiles")
    return buildFarTiles(*options);
  return timeWorld(*options);
  }

}

#include "worldfartilebundle.h"

#include "gothicglb.h"
#include "physics/worldcloth.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

static_assert(sizeof(wft::Tile)==64 && offsetof(wft::Tile,min)==8 &&
              offsetof(wft::Tile,cellFirst)==32 && offsetof(wft::Tile,vertexFirst)==40 &&
              offsetof(wft::Tile,triangleFirst)==48 && offsetof(wft::Tile,maxErrorCm)==56);
static_assert(sizeof(wft::Vertex)==36);
static_assert(sizeof(wft::Triangle)==16);

struct HeaderMetadata {
  std::vector<wft::Tile>     tiles;
  std::vector<uint32_t>      tileCells;
  std::vector<wcb::Material> materials;
  std::vector<uint8_t>       strings;
  };

constexpr char magic[4] = {'G','W','F','T'};
constexpr char what[]   = "far tiles bundle";

enum Section : uint32_t {
  Tiles=1, TileCells=2, Vertices=3, Triangles=4, Materials=5, Strings=6, SectionEnd=7
  };

constexpr wcb::SectionSpec specs[] = {
  {"tiles",      sizeof(wft::Tile)},
  {"tile_cells", sizeof(uint32_t)},
  {"vertices",   sizeof(wft::Vertex)},
  {"triangles",  sizeof(wft::Triangle)},
  {"materials",  sizeof(wcb::Material)},
  {"strings",    1},
  };
static_assert(std::size(specs)==SectionEnd-1);

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("far tiles bundle: "+reason);
  }

std::string hex(const std::array<uint8_t,32>& hash) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(19);
  for(size_t i=0;i<8;++i) {
    out += digits[hash[i]>>4];
    out += digits[hash[i]&15];
    }
  return out+"...";
  }

void readExact(std::ifstream& in, uint64_t offset, void* dst, size_t size, const std::string& name, const char* part) {
  if(size==0)
    return;
  in.seekg(std::streamoff(offset), std::ios::beg);
  in.read(static_cast<char*>(dst), std::streamsize(size));
  if(!in || size_t(in.gcount())!=size)
    wcb::reject(what,name,part,"unexpected end of file while reading "+std::to_string(size)+" bytes");
  }

void validateHeaderAndMetadata(const wft::Header& head,
                               std::span<const wft::Tile> tiles,
                               std::span<const uint32_t> tileCells,
                               uint32_t totalVertices,
                               uint32_t totalTriangles,
                               std::span<const wcb::Material> materials,
                               std::span<const uint8_t> strings,
                               const std::string& name) {
  const auto bad = [&](const std::string& part, const std::string& reason) -> void {
    wcb::reject(what,name,part,reason);
    };
  if(head.tileCells==0 || head.tileCells>64)
    bad("header","tileCells out of range");
  for(size_t i=0;i<materials.size();++i) {
    if(!wcb::materialStringsFit(materials[i],strings.size()))
      bad("materials","string out of bounds at material "+std::to_string(i));
    }
  std::vector<uint8_t> seenCell(head.cells,0);
  for(size_t i=0;i<tiles.size();++i) {
    const auto& t = tiles[i];
    if(t.cellCount==0)
      bad("tiles","tile "+std::to_string(i)+" has no cells");
    if(t.cellFirst>tileCells.size() || t.cellCount>tileCells.size()-t.cellFirst)
      bad("tiles","cell range out of bounds at tile "+std::to_string(i));
    if(t.vertexFirst>totalVertices || t.vertexCount>totalVertices-t.vertexFirst)
      bad("tiles","vertex range out of bounds at tile "+std::to_string(i));
    if(t.triangleFirst>totalTriangles || t.triangleCount>totalTriangles-t.triangleFirst)
      bad("tiles","triangle range out of bounds at tile "+std::to_string(i));
    for(uint32_t k=0;k<t.cellCount;++k) {
      const uint32_t c = tileCells[t.cellFirst+k];
      if(c>=head.cells)
        bad("tile_cells","cell index out of range at tile "+std::to_string(i));
      if(seenCell[c]!=0)
        bad("tile_cells","duplicate cell index "+std::to_string(c));
      seenCell[c] = 1;
      }
    }
  }

void validateTileGeometry(const wft::Tile& tile, size_t tileIndex,
                          std::span<const wft::Triangle> tris,
                          size_t materialCount, const std::string& name) {
  for(size_t i=0;i<tris.size();++i) {
    const auto& tr = tris[i];
    if(tr.v[0]>=tile.vertexCount || tr.v[1]>=tile.vertexCount || tr.v[2]>=tile.vertexCount)
      wcb::reject(what,name,"triangles","vertex index out of bounds in tile "+std::to_string(tileIndex));
    if(tr.material>=materialCount)
      wcb::reject(what,name,"triangles","material index out of bounds in tile "+std::to_string(tileIndex));
    }
  }

wft::Header parseHeaderFields(const uint8_t* d, uint32_t& sectionCount, uint64_t& dirOffset) {
  wft::Header h;
  h.worldSize      = wcb::le64(d+24);
  h.worldCrc32     = wcb::le32(d+32);
  h.cells          = wcb::le32(d+36);
  h.tileCells      = wcb::le32(d+40);
  h.flags          = wcb::le32(d+44);
  h.clothAlgorithm = wcb::le32(d+48);
  std::memcpy(&h.targetErrorCm,d+52,4);
  std::memcpy(&h.maxErrorCm,d+56,4);
  sectionCount     = wcb::le32(d+60);
  std::memcpy(h.indexSha256.data(),d+64,32);
  std::memcpy(h.rulesSha256.data(),d+96,32);
  dirOffset        = wcb::le64(d+128);
  return h;
  }

}

fs::path cookedFarTilesPath(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir) {
  return cookedIndexPath(dir,overrideDir,outDir).parent_path()/wft::FileName;
  }

std::vector<uint8_t> encodeFarTileBundle(const FarTileBundleData& data) {
  if(data.header.tileCells==0 || data.header.tileCells>64)
    fail("tileCells out of range");
  for(size_t i=0;i<data.tiles.size();++i) {
    const auto& t = data.tiles[i];
    if(t.cellCount==0 || t.cellFirst>data.tileCells.size() || t.cellCount>data.tileCells.size()-t.cellFirst)
      fail("tile cell range out of bounds");
    if(t.vertexFirst>data.vertices.size() || t.vertexCount>data.vertices.size()-t.vertexFirst)
      fail("tile vertex range out of bounds");
    if(t.triangleFirst>data.triangles.size() || t.triangleCount>data.triangles.size()-t.triangleFirst)
      fail("tile triangle range out of bounds");
    for(uint32_t k=0;k<t.triangleCount;++k) {
      const auto& tr = data.triangles[t.triangleFirst+k];
      if(tr.v[0]>=t.vertexCount || tr.v[1]>=t.vertexCount || tr.v[2]>=t.vertexCount)
        fail("triangle vertex index out of range");
      if(tr.material>=data.materials.size())
        fail("triangle material index out of range");
      }
    }

  std::string strings;
  wcb::Writer w;
  w.out.insert(w.out.end(),magic,magic+4);
  w.u32(wft::Version);
  w.u32(wcb::ByteOrder);
  w.u32(wft::HeaderSize);
  w.u64(0); // file size patched after sections
  w.u64(data.header.worldSize);
  w.u32(data.header.worldCrc32);
  w.u32(data.header.cells);
  w.u32(data.header.tileCells);
  w.u32(data.header.flags);
  w.u32(data.header.clothAlgorithm);
  w.f32(data.header.targetErrorCm);
  w.f32(data.header.maxErrorCm);
  w.u32(SectionEnd-1);
  w.out.insert(w.out.end(),data.header.indexSha256.begin(),data.header.indexSha256.end());
  w.out.insert(w.out.end(),data.header.rulesSha256.begin(),data.header.rulesSha256.end());
  w.u64(wft::HeaderSize);
  w.u64(0);
  if(w.out.size()!=wft::HeaderSize)
    fail("header size mismatch");
  w.directory(SectionEnd-1);

  w.section(Tiles,sizeof(wft::Tile),data.tiles.size(),"tiles",[&]() {
    for(const auto& t:data.tiles) {
      w.i32(t.tileX);
      w.i32(t.tileZ);
      for(float f:t.min) w.f32(f);
      for(float f:t.max) w.f32(f);
      w.u32(t.cellFirst);
      w.u32(t.cellCount);
      w.u32(t.vertexFirst);
      w.u32(t.vertexCount);
      w.u32(t.triangleFirst);
      w.u32(t.triangleCount);
      w.f32(t.maxErrorCm);
      w.u32(t.reserved);
      }
    });
  w.section(TileCells,sizeof(uint32_t),data.tileCells.size(),"tile_cells",[&]() {
    for(uint32_t c:data.tileCells)
      w.u32(c);
    });
  w.section(Vertices,sizeof(wft::Vertex),data.vertices.size(),"vertices",[&]() {
    for(const auto& v:data.vertices) {
      w.f32(v.x);  w.f32(v.y);  w.f32(v.z);
      w.f32(v.nx); w.f32(v.ny); w.f32(v.nz);
      w.f32(v.u);  w.f32(v.v);
      w.u32(v.light);
      }
    });
  w.section(Triangles,sizeof(wft::Triangle),data.triangles.size(),"triangles",[&]() {
    for(const auto& tr:data.triangles) {
      w.u32(tr.v[0]);
      w.u32(tr.v[1]);
      w.u32(tr.v[2]);
      w.u32(tr.material);
      }
    });
  w.section(Materials,sizeof(wcb::Material),data.materials.size(),"materials",[&]() {
    for(const auto& [src,mat]:data.materials)
      w.material(src,mat,strings);
    });
  w.strings(Strings,strings);
  w.put64(16,w.out.size());
  return std::move(w.out);
  }

FarTileBundle FarTileBundle::open(std::span<const uint8_t> bytes, const std::string& name,
                                  std::shared_ptr<const void> owner) {
  wcb::checkPrologue(bytes,magic,wft::Version,wft::HeaderSize,alignof(wft::Tile),what,name);
  uint32_t sectionCount = 0;
  uint64_t dirOffset    = 0;

  FarTileBundle out;
  out.owner  = std::move(owner);
  out.source = name;
  out.head   = parseHeaderFields(bytes.data(),sectionCount,dirOffset);

  const auto views = wcb::readDirectory(bytes,wft::HeaderSize,sectionCount,dirOffset,specs,what,name);
  out.tileSpan      = wcb::view<wft::Tile>(bytes,views[Tiles-1]);
  out.tileCellSpan  = wcb::view<uint32_t>(bytes,views[TileCells-1]);
  out.vertexSpan    = wcb::view<wft::Vertex>(bytes,views[Vertices-1]);
  out.triangleSpan  = wcb::view<wft::Triangle>(bytes,views[Triangles-1]);
  out.materialSpan  = wcb::view<wcb::Material>(bytes,views[Materials-1]);
  out.stringSpan    = wcb::view<uint8_t>(bytes,views[Strings-1]);
  out.vertexSectionOffset   = views[Vertices-1].offset;
  out.vertexSectionCount    = views[Vertices-1].count;
  out.triangleSectionOffset = views[Triangles-1].offset;
  out.triangleSectionCount  = views[Triangles-1].count;

  validateHeaderAndMetadata(out.head,out.tileSpan,out.tileCellSpan,
                            out.vertexSectionCount,out.triangleSectionCount,
                            out.materialSpan,out.stringSpan,name);
  for(size_t i=0;i<out.tileSpan.size();++i) {
    const auto& t = out.tileSpan[i];
    validateTileGeometry(t,i,out.triangleSpan.subspan(t.triangleFirst,t.triangleCount),
                         out.materialSpan.size(),name);
    }
  return out;
  }

FarTileBundle FarTileBundle::read(const fs::path& path) {
  auto bytes = std::make_shared<std::vector<uint8_t>>(gothicglb::readFile(path));
  return open(*bytes,path.string(),bytes);
  }

FarTileBundle FarTileBundle::openHeader(const fs::path& path) {
  const std::string name = path.string();
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if(!in)
    wcb::reject(what,name,"file","cannot open");
  const auto endPos = in.tellg();
  if(endPos<std::streamoff(wft::HeaderSize))
    wcb::reject(what,name,"header","file is shorter than header");
  const uint64_t fileSize = uint64_t(endPos);

  std::vector<uint8_t> headBytes(wft::HeaderSize);
  readExact(in,0,headBytes.data(),headBytes.size(),name,"header");

  if(std::memcmp(headBytes.data(),magic,4)!=0)
    wcb::reject(what,name,"header","wrong magic");
  if(wcb::le32(headBytes.data()+4)!=wft::Version)
    wcb::reject(what,name,"header","unsupported version "+std::to_string(wcb::le32(headBytes.data()+4)));
  if(wcb::le32(headBytes.data()+8)!=wcb::ByteOrder)
    wcb::reject(what,name,"header","wrong byte order mark");
  if(wcb::le32(headBytes.data()+12)!=wft::HeaderSize)
    wcb::reject(what,name,"header","wrong header size");
  if(wcb::le64(headBytes.data()+16)!=fileSize)
    wcb::reject(what,name,"header","file size disagrees with header");

  uint32_t sectionCount = 0;
  uint64_t dirOffset    = 0;
  FarTileBundle out;
  out.filePath = path;
  out.source   = name;
  out.onDemand = true;
  out.head     = parseHeaderFields(headBytes.data(),sectionCount,dirOffset);

  if(sectionCount!=SectionEnd-1)
    wcb::reject(what,name,"directory","expected "+std::to_string(SectionEnd-1)+" sections");
  const uint64_t dirBytes = uint64_t(sectionCount)*wcb::EntrySize;
  if(dirOffset<wft::HeaderSize || dirOffset>fileSize || dirBytes>fileSize-dirOffset)
    wcb::reject(what,name,"directory","directory out of file bounds");

  std::vector<uint8_t> dirBuf(static_cast<size_t>(dirBytes));
  readExact(in,dirOffset,dirBuf.data(),dirBuf.size(),name,"directory");

  std::array<wcb::SectionView,SectionEnd-1> views {};
  std::array<bool,SectionEnd-1> seen {};
  for(uint32_t i=0;i<sectionCount;++i) {
    const uint8_t* e   = dirBuf.data()+size_t(i)*wcb::EntrySize;
    const uint32_t typ = wcb::le32(e+0);
    const uint32_t str = wcb::le32(e+4);
    const uint32_t cnt = wcb::le32(e+8);
    const uint32_t z   = wcb::le32(e+12);
    const uint64_t off = wcb::le64(e+16);
    const uint64_t len = wcb::le64(e+24);
    if(typ<1 || typ>=SectionEnd || seen[typ-1])
      wcb::reject(what,name,"directory","invalid or duplicate section type");
    if(z!=0 || str!=specs[typ-1].stride)
      wcb::reject(what,name,specs[typ-1].name,"unexpected stride or reserved field");
    if(off%wcb::SectionAlign!=0 || uint64_t(cnt)*uint64_t(str)!=len || off>fileSize || len>fileSize-off)
      wcb::reject(what,name,specs[typ-1].name,"section bounds or alignment invalid");
    seen[typ-1]  = true;
    views[typ-1] = {off,cnt};
    }

  auto meta = std::make_shared<HeaderMetadata>();
  meta->tiles.resize(views[Tiles-1].count);
  readExact(in,views[Tiles-1].offset,meta->tiles.data(),
            meta->tiles.size()*sizeof(wft::Tile),name,"tiles");
  meta->tileCells.resize(views[TileCells-1].count);
  readExact(in,views[TileCells-1].offset,meta->tileCells.data(),
            meta->tileCells.size()*sizeof(uint32_t),name,"tile_cells");
  meta->materials.resize(views[Materials-1].count);
  readExact(in,views[Materials-1].offset,meta->materials.data(),
            meta->materials.size()*sizeof(wcb::Material),name,"materials");
  meta->strings.resize(views[Strings-1].count);
  readExact(in,views[Strings-1].offset,meta->strings.data(),
            meta->strings.size(),name,"strings");

  out.owner         = meta;
  out.tileSpan      = meta->tiles;
  out.tileCellSpan  = meta->tileCells;
  out.materialSpan  = meta->materials;
  out.stringSpan    = meta->strings;
  out.vertexSectionOffset   = views[Vertices-1].offset;
  out.vertexSectionCount    = views[Vertices-1].count;
  out.triangleSectionOffset = views[Triangles-1].offset;
  out.triangleSectionCount  = views[Triangles-1].count;

  validateHeaderAndMetadata(out.head,out.tileSpan,out.tileCellSpan,
                            out.vertexSectionCount,out.triangleSectionCount,
                            out.materialSpan,out.stringSpan,name);
  return out;
  }

asset::Material FarTileBundle::material(size_t i) const {
  return wcb::readMaterial(materialSpan[i],stringSpan);
  }

std::vector<asset::Material> FarTileBundle::allMaterials() const {
  std::vector<asset::Material> out;
  out.reserve(materialSpan.size());
  for(size_t i=0;i<materialSpan.size();++i)
    out.push_back(material(i));
  return out;
  }

std::span<const uint32_t> FarTileBundle::cellsOf(size_t tileIndex) const {
  const auto& t = tileSpan[tileIndex];
  return tileCellSpan.subspan(t.cellFirst,t.cellCount);
  }

asset::WorldMesh FarTileBundle::readTileMesh(size_t tileIndex) const {
  if(tileIndex>=tileSpan.size())
    wcb::reject(what,source,"tiles","tile index out of bounds");
  const auto& t = tileSpan[tileIndex];

  std::vector<wft::Vertex>   localVerts;
  std::vector<wft::Triangle> localTris;
  std::span<const wft::Vertex>   verts;
  std::span<const wft::Triangle> tris;

  if(onDemand) {
    std::ifstream in(filePath, std::ios::binary);
    if(!in)
      wcb::reject(what,source,"file","cannot open for tile read");
    localVerts.resize(t.vertexCount);
    localTris.resize(t.triangleCount);
    readExact(in,vertexSectionOffset+uint64_t(t.vertexFirst)*sizeof(wft::Vertex),
              localVerts.data(),localVerts.size()*sizeof(wft::Vertex),source,"vertices");
    readExact(in,triangleSectionOffset+uint64_t(t.triangleFirst)*sizeof(wft::Triangle),
              localTris.data(),localTris.size()*sizeof(wft::Triangle),source,"triangles");
    validateTileGeometry(t,tileIndex,localTris,materialSpan.size(),source);
    verts = localVerts;
    tris  = localTris;
    } else {
    verts = vertexSpan.subspan(t.vertexFirst,t.vertexCount);
    tris  = triangleSpan.subspan(t.triangleFirst,t.triangleCount);
    }

  asset::WorldMesh mesh;
  mesh.vertices.resize(verts.size());
  mesh.features.resize(verts.size());
  for(size_t i=0;i<verts.size();++i) {
    const auto& v = verts[i];
    mesh.vertices[i] = {v.x,v.y,v.z};
    mesh.features[i] = {{v.u,v.v},v.light,{v.nx,v.ny,v.nz}};
    }

  // Only include materials actually referenced by this tile so PackedMesh stays compact.
  std::vector<uint32_t> matRemap(materialSpan.size(),wcb::None);
  mesh.polygons.vertex_indices.resize(tris.size()*3);
  mesh.polygons.feature_indices.resize(tris.size()*3);
  mesh.polygons.material_indices.resize(tris.size());
  mesh.polygons.lightmap_indices.assign(tris.size(),-1);
  mesh.polygons.flags.resize(tris.size());
  for(size_t i=0;i<tris.size();++i) {
    const auto& tr = tris[i];
    uint32_t localMat = matRemap[tr.material];
    if(localMat==wcb::None) {
      localMat = uint32_t(mesh.materials.size());
      matRemap[tr.material] = localMat;
      mesh.materials.push_back(material(tr.material));
      }
    for(unsigned c=0;c<3;++c) {
      mesh.polygons.vertex_indices[i*3+c]  = tr.v[c];
      mesh.polygons.feature_indices[i*3+c] = tr.v[c];
      }
    mesh.polygons.material_indices[i] = localMat;
    }
  return mesh;
  }

size_t FarTileBundle::memoryBytes() const {
  return tileSpan.size_bytes()+tileCellSpan.size_bytes()+
         vertexSpan.size_bytes()+triangleSpan.size_bytes()+
         materialSpan.size_bytes()+stringSpan.size_bytes();
  }

void checkFarTileBundle(const FarTileBundle& bundle, const CookedSet& set) {
  // A cell whose GLB changed after cooking reads its current GLB, so tiles cooked from the old
  // geometry would show pre-edit terrain at Far distances (as worldclothbundle.cpp rejects too).
  if(!set.stale.empty())
    fail(bundle.name()+" belongs to a cooked set with a changed chunk: "+set.stale);
  const auto& h = bundle.header();
  if(h.worldSize!=set.source.size || h.worldCrc32!=set.source.crc32)
    fail(bundle.name()+" names another source world than "+set.source.world);
  if(h.cells!=set.cells)
    fail(bundle.name()+" lists "+std::to_string(h.cells)+" cells, the cooked set "+std::to_string(set.cells));
  if(h.indexSha256!=set.indexSha256)
    fail(bundle.name()+" was cooked for index "+hex(h.indexSha256)+", loaded index is "+hex(set.indexSha256));
  if(h.clothAlgorithm!=WorldCloth::Algorithm)
    fail(bundle.name()+" uses cloth algorithm "+std::to_string(h.clothAlgorithm)+", this build uses "+
         std::to_string(WorldCloth::Algorithm));
  if(h.rulesSha256!=WorldCloth::rulesSha256())
    fail(bundle.name()+" was cooked with other cloth rules ("+hex(h.rulesSha256)+")");
  }

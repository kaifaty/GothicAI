#include "worldcollisionbundle.h"

#include "gothicglb.h"
#include "physics/worldcloth.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

static_assert(sizeof(wcol::Vertex)==12);
static_assert(sizeof(wcol::Triangle)==16);
static_assert(sizeof(wcol::Material)==16);
static_assert(sizeof(wcol::Cell)==56 && offsetof(wcol::Cell,triFirst)==8 &&
              offsetof(wcol::Cell,glbSize)==16 && offsetof(wcol::Cell,glbSha256)==24);

constexpr char magic[4] = {'G','W','C','O'};
constexpr char what[]   = "collision bundle";

enum Section : uint32_t {
  Vertices=1, Triangles=2, Materials=3, Strings=4, Cells=5, SectionEnd=6
  };

constexpr wcb::SectionSpec specs[] = {
  {"vertices",  sizeof(wcol::Vertex)},
  {"triangles", sizeof(wcol::Triangle)},
  {"materials", sizeof(wcol::Material)},
  {"strings",   1},
  {"cells",     sizeof(wcol::Cell)},
  };
static_assert(std::size(specs)==SectionEnd-1);

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("collision bundle: "+reason);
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

}

fs::path cookedCollisionPath(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir) {
  return cookedIndexPath(dir,overrideDir,outDir).parent_path()/wcol::FileName;
  }

std::vector<uint8_t> encodeCollisionBundle(const CollisionBundleData& data) {
  const auto& m = data.mesh;
  const auto& p = m.polygons;
  const size_t triCount = p.material_indices.size();
  if(p.vertex_indices.size()!=triCount*3)
    fail("triangle vertex index count does not match material index count");
  if(!data.cells.empty() && data.cells.size()!=data.header.cells)
    fail("cell metadata count differs from header cell count");
  for(size_t i=0;i<triCount;++i) {
    if(p.material_indices[i]>=m.materials.size())
      fail("triangle material index out of range");
    for(size_t c=0;c<3;++c)
      if(p.vertex_indices[i*3+c]>=m.vertices.size())
        fail("triangle vertex index out of range");
    }

  std::string strings;
  wcb::Writer w;
  w.out.insert(w.out.end(),magic,magic+4);
  w.u32(wcol::Version);
  w.u32(wcb::ByteOrder);
  w.u32(wcol::HeaderSize);
  w.u64(0); // file size patched after sections
  w.u64(data.header.worldSize);
  w.u32(data.header.worldCrc32);
  w.u32(data.header.cells);
  w.u32(data.header.flags);
  w.u32(data.header.clothAlgorithm);
  w.f32(data.header.targetErrorCm);
  w.f32(data.header.maxErrorCm);
  w.out.insert(w.out.end(),data.header.indexSha256.begin(),data.header.indexSha256.end());
  w.out.insert(w.out.end(),data.header.rulesSha256.begin(),data.header.rulesSha256.end());
  w.u32(SectionEnd-1);
  w.u32(0);
  w.u64(wcol::HeaderSize);
  w.u64(0);
  if(w.out.size()!=wcol::HeaderSize)
    fail("header size mismatch");
  w.directory(SectionEnd-1);

  w.section(Vertices,sizeof(wcol::Vertex),m.vertices.size(),"vertices",[&]() {
    for(const auto& v:m.vertices) {
      w.f32(v.x);
      w.f32(v.y);
      w.f32(v.z);
      }
    });
  w.section(Triangles,sizeof(wcol::Triangle),triCount,"triangles",[&]() {
    for(size_t i=0;i<triCount;++i) {
      w.u32(p.vertex_indices[i*3+0]);
      w.u32(p.vertex_indices[i*3+1]);
      w.u32(p.vertex_indices[i*3+2]);
      w.u32(p.material_indices[i]);
      }
    });
  w.section(Materials,sizeof(wcol::Material),m.materials.size(),"materials",[&]() {
    for(const auto& mat:m.materials) {
      const uint32_t off = wcb::count32(strings.size(),"strings");
      const uint32_t len = wcb::count32(mat.name.size(),"material name");
      strings.append(mat.name);
      w.u32(uint32_t(mat.group));
      w.u32(mat.disable_collision ? 1u : 0u);
      w.u32(off);
      w.u32(len);
      }
    });
  w.strings(Strings,strings);
  w.section(Cells,sizeof(wcol::Cell),data.cells.size(),"cells",[&]() {
    for(const auto& c:data.cells) {
      w.i32(c.x);
      w.i32(c.z);
      w.u32(c.triFirst);
      w.u32(c.triCount);
      w.u64(c.glbSize);
      w.out.insert(w.out.end(),c.glbSha256,c.glbSha256+32);
      }
    });
  w.put64(16,w.out.size());
  return std::move(w.out);
  }

CollisionBundle CollisionBundle::open(std::span<const uint8_t> bytes, const std::string& name,
                                      std::shared_ptr<const void> owner) {
  wcb::checkPrologue(bytes,magic,wcol::Version,wcol::HeaderSize,alignof(wcol::Cell),what,name);
  const auto bad = [&](const std::string& part, const std::string& reason) -> void {
    throw std::runtime_error(std::string(what)+" "+name+": "+part+": "+reason);
    };

  CollisionBundle out;
  out.owner  = std::move(owner);
  out.source = name;

  const auto* d = bytes.data();
  out.head.worldSize      = wcb::le64(d+24);
  out.head.worldCrc32     = wcb::le32(d+32);
  out.head.cells          = wcb::le32(d+36);
  out.head.flags          = wcb::le32(d+40);
  out.head.clothAlgorithm = wcb::le32(d+44);
  std::memcpy(&out.head.targetErrorCm,d+48,4);
  std::memcpy(&out.head.maxErrorCm,d+52,4);
  std::memcpy(out.head.indexSha256.data(),d+56,32);
  std::memcpy(out.head.rulesSha256.data(),d+88,32);
  const uint32_t sectionCount = wcb::le32(d+120);
  const uint64_t dirOffset    = wcb::le64(d+128);

  const auto views = wcb::readDirectory(bytes,wcol::HeaderSize,sectionCount,dirOffset,specs,what,name);
  out.vertexSpan   = wcb::view<wcol::Vertex>(bytes,views[Vertices-1]);
  out.triangleSpan = wcb::view<wcol::Triangle>(bytes,views[Triangles-1]);
  out.materialSpan = wcb::view<wcol::Material>(bytes,views[Materials-1]);
  out.stringSpan   = wcb::view<uint8_t>(bytes,views[Strings-1]);
  out.cellSpan     = wcb::view<wcol::Cell>(bytes,views[Cells-1]);

  if(!out.cellSpan.empty() && out.cellSpan.size()!=out.head.cells)
    bad("cells","cell count disagrees with header");
  for(size_t i=0;i<out.materialSpan.size();++i) {
    const auto& r = out.materialSpan[i].name;
    if(r.offset>out.stringSpan.size() || r.size>out.stringSpan.size()-r.offset)
      bad("materials","string out of bounds at material "+std::to_string(i));
    }
  const size_t nv = out.vertexSpan.size();
  const size_t nm = out.materialSpan.size();
  for(size_t i=0;i<out.triangleSpan.size();++i) {
    const auto& t = out.triangleSpan[i];
    if(t.v[0]>=nv || t.v[1]>=nv || t.v[2]>=nv)
      bad("triangles","vertex index out of bounds at triangle "+std::to_string(i));
    if(t.material>=nm)
      bad("triangles","material index out of bounds at triangle "+std::to_string(i));
    }
  for(size_t i=0;i<out.cellSpan.size();++i) {
    const auto& c = out.cellSpan[i];
    if(c.triFirst>out.triangleSpan.size() || c.triCount>out.triangleSpan.size()-c.triFirst)
      bad("cells","triangle range out of bounds at cell "+std::to_string(i));
    }
  return out;
  }

CollisionBundle CollisionBundle::read(const fs::path& path) {
  auto bytes = std::make_shared<std::vector<uint8_t>>(gothicglb::readFile(path));
  return open(*bytes,path.string(),bytes);
  }

std::string_view CollisionBundle::string(const wcb::StringRef& ref) const {
  return {reinterpret_cast<const char*>(stringSpan.data()+ref.offset),ref.size};
  }

asset::WorldMesh CollisionBundle::toWorldMesh() const {
  asset::WorldMesh mesh;
  mesh.vertices.resize(vertexSpan.size());
  for(size_t i=0;i<vertexSpan.size();++i)
    mesh.vertices[i] = {vertexSpan[i].x,vertexSpan[i].y,vertexSpan[i].z};

  mesh.materials.resize(materialSpan.size());
  for(size_t i=0;i<materialSpan.size();++i) {
    auto& dst = mesh.materials[i];
    dst.name              = std::string(string(materialSpan[i].name));
    dst.group             = asset::MaterialGroup(materialSpan[i].group);
    dst.disable_collision = materialSpan[i].disableCollision!=0;
    }

  const size_t nt = triangleSpan.size();
  mesh.polygons.vertex_indices.resize(nt*3);
  mesh.polygons.material_indices.resize(nt);
  for(size_t i=0;i<nt;++i) {
    const auto& t = triangleSpan[i];
    mesh.polygons.vertex_indices[i*3+0] = t.v[0];
    mesh.polygons.vertex_indices[i*3+1] = t.v[1];
    mesh.polygons.vertex_indices[i*3+2] = t.v[2];
    mesh.polygons.material_indices[i]   = t.material;
    }
  return mesh;
  }

void checkCollisionBundle(const CollisionBundle& bundle, const CookedSet& set) {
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

#include "worldchunkmanifest.h"

#include <charconv>
#include <cstring>
#include <set>
#include <stdexcept>
#include <utility>

#include "gothicglb.h"
#include "worldchunksruntime.h"

namespace {

using namespace gothicglb;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world chunks: " + reason);
  }

constexpr int         formatVersion    = 2;
constexpr const char* manifestName     = "world.json";
constexpr const char* worldFormat      = "gothic-world";
constexpr const char* unreferencedName = "unreferenced.bin";
constexpr char        unreferencedMagic[4] = {'G','W','U','R'};

std::string cellName(ChunkId id) {
  return std::to_string(id.x) + "," + std::to_string(id.z);
  }

std::string meshName(const ChunkMeshRef& mesh) {
  return mesh.role==ChunkMeshRole::Draw ? "draw level " + std::to_string(mesh.level) : "collision";
  }

const Json* find(const Json& object, const char* name) {
  const auto at = object.FindMember(name);
  return at==object.MemberEnd() ? nullptr : &at->value;
  }

std::string chunkPath(std::string file) {
  const std::filesystem::path rel(file);
  // On Windows a rooted path without a drive can replace the catalogue directory.
  if(rel.has_root_path() || rel.empty() || file.find('\0')!=std::string::npos)
    fail("chunk path must be relative: " + file);
  for(const auto& part:rel)
    if(part=="..")
      fail("chunk path must stay inside the world directory: " + file);
  return file;
  }

ChunkId cellFromStem(const std::string& file) {
  const auto name = std::filesystem::path(file).stem().string();
  const auto separator = name.find('_');
  ChunkId id;
  if(separator!=std::string::npos) {
    const auto x = std::from_chars(name.data(),name.data()+separator,id.x);
    const auto z = std::from_chars(name.data()+separator+1,name.data()+name.size(),id.z);
    if(x.ec==std::errc{} && x.ptr==name.data()+separator && z.ec==std::errc{} && z.ptr==name.data()+name.size())
      return id;
    }
  fail("chunk file name is not <x>_<z>: " + file);
  }

ChunkCell stringEntry(const Json& value) {
  auto file = chunkPath(jsonToString(value,"chunks"));
  ChunkCell cell;
  cell.id = cellFromStem(file);
  cell.meshes.push_back({std::move(file),ChunkMeshRole::Draw,0});
  return cell;
  }

ChunkMeshRef meshEntry(const Json& value, const std::string& where) {
  if(!value.IsObject())
    fail(where + ": a mesh must be an object");
  const auto* file = find(value,"file");
  if(file==nullptr || !file->IsString())
    fail(where + ": a mesh needs a file string");
  ChunkMeshRef mesh;
  mesh.file = chunkPath(jsonToString(*file,"file"));
  const auto* role  = find(value,"role");
  const auto* level = find(value,"level");
  const auto  name  = role!=nullptr && role->IsString() ? jsonToString(*role,"role") : std::string();
  if(name=="draw") {
    mesh.role = ChunkMeshRole::Draw;
    if(level!=nullptr) {
      if(!level->IsInt() || level->GetInt()<0)
        fail(where + ": level of " + mesh.file + " must be a non-negative integer");
      mesh.level = level->GetInt();
      }
    }
  else if(name=="collision") {
    mesh.role = ChunkMeshRole::Collision;
    if(level!=nullptr)
      fail(where + ": collision mesh " + mesh.file + " has a level");
    }
  else {
    fail(where + ": unknown role '" + name + "' of " + mesh.file + " (draw or collision)");
    }
  return mesh;
  }

ChunkCell objectEntry(const Json& value, rapidjson::SizeType entry) {
  const auto where = "chunks entry " + std::to_string(entry);
  const auto* id = find(value,"cell");
  if(id==nullptr || !id->IsArray() || id->Size()!=2 || !(*id)[0].IsInt() || !(*id)[1].IsInt())
    fail(where + ": cell must be two integers [x, z]");
  ChunkCell cell;
  cell.id = {(*id)[0].GetInt(),(*id)[1].GetInt()};
  const auto at = where + ", cell " + cellName(cell.id);
  const auto* meshes = find(value,"meshes");
  if(meshes==nullptr || !meshes->IsArray())
    fail(at + ": meshes must be an array");
  for(const auto& item:meshes->GetArray()) {
    auto mesh = meshEntry(item,at);
    for(const auto& other:cell.meshes)
      if(other.role==mesh.role && other.level==mesh.level)
        fail(at + ": two " + meshName(mesh) + " meshes, " + other.file + " and " + mesh.file);
    cell.meshes.push_back(std::move(mesh));
    }
  (void)cell.drawFile(); // throws without a draw level 0 mesh
  return cell;
  }

}

const std::string& ChunkCell::drawFile() const {
  for(const auto& mesh:meshes)
    if(mesh.role==ChunkMeshRole::Draw && mesh.level==0)
      return mesh.file;
  fail("cell " + cellName(id) + " has no draw level 0 mesh");
  }

const std::string* ChunkCell::collisionFile() const {
  for(const auto& mesh:meshes)
    if(mesh.role==ChunkMeshRole::Collision)
      return &mesh.file;
  return nullptr;
  }

// Edited GLB records are appended without a source index in the cooked catalogue.
// Match only a texture replacement, using the same rule for both load paths.
asset::Material WorldCellManifest::withLandscapeHints(asset::Material edited) const {
  const auto texture=std::move(edited.texture);
  const asset::Material* match=nullptr;
  for(const auto& source:materials) {
    if(source.name!=edited.name)
      continue;
    edited.texture=source.texture;
    if(!gothicglb::sameMaterial(source,edited))
      continue;
    if(match && (match->landscapeClass!=source.landscapeClass || match->landscapeTileCm!=source.landscapeTileCm)) {
      match=nullptr;
      break;
      }
    match=&source;
    }
  edited.texture=texture;
  if(match) {
    edited.landscapeClass=match->landscapeClass;
    edited.landscapeTileCm=match->landscapeTileCm;
    }
  return edited;
  }

WorldCellManifest readWorldChunkManifest(const std::filesystem::path& dir) {
  const auto bytes = readFile(dir/manifestName);
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag>(reinterpret_cast<const char*>(bytes.data()),bytes.size());
  if(doc.HasParseError() || !doc.IsObject())
    fail("invalid " + (dir/manifestName).string());
  if(jsonToString(member(doc,"format"),"format")!=worldFormat)
    fail("not a converted world: " + dir.string());
  if(jsonToInt(member(doc,"version"),"version")!=formatVersion)
    fail("unsupported world format version in " + dir.string());
  WorldCellManifest m;
  const auto& s = member(doc,"source");
  m.source.world = jsonToString(member(s,"world"),"world");
  m.source.size  = uint64_t(jsonToInt(member(s,"size"),"size"));
  m.source.crc32 = uint32_t(jsonToInt(member(s,"crc32"),"crc32"));
  const auto chunkSize=jsonToInt(member(doc,"chunk_size_cm"),"chunk_size_cm");
  if(chunkSize<=0 || chunkSize>INT32_MAX)
    fail("chunk_size_cm outside positive 32-bit range");
  m.chunkSize    = int32_t(chunkSize);
  m.triangles    = uint64_t(jsonToInt(member(doc,"triangles"),"triangles"));
  const auto& c  = member(doc,"chunks");
  if(!c.IsArray())
    fail("chunks must be an array");
  std::set<std::pair<int32_t,int32_t>> seen;
  for(rapidjson::SizeType i=0; i<c.Size(); ++i) {
    ChunkCell cell;
    if(c[i].IsString())
      cell = stringEntry(c[i]);
    else if(c[i].IsObject())
      cell = objectEntry(c[i],i);
    else
      fail("chunks entry " + std::to_string(i) + " must be a string or an object");
    if(!seen.emplace(cell.id.x,cell.id.z).second)
      fail("cell " + cellName(cell.id) + " is listed twice (chunks entry " + std::to_string(i) + ")");
    m.chunks.push_back(cell.drawFile());
    m.cells.push_back(std::move(cell));
    }
  m.vertices = uint64_t(jsonToInt(member(doc,"vertices"),"vertices"));
  m.features = uint64_t(jsonToInt(member(doc,"features"),"features"));
  if(jsonToString(member(doc,"unreferenced"),"unreferenced")!=unreferencedName)
    fail("unexpected unreferenced file name");
  const auto& mats = member(doc,"materials");
  if(!mats.IsArray())
    fail("materials must be an array");
  for(rapidjson::SizeType i=0; i<mats.Size(); ++i) {
    if(jsonToInt(member(mats[i],"index"),"index")!=int64_t(i))
      fail("materials must be listed in source order");
    m.materials.push_back(materialFromJson(mats[i]));
    }
  const auto prepared=dir/"world-preparation.json";
  if(std::filesystem::exists(prepared)) {
    const auto data=readFile(prepared);
    rapidjson::Document hints;
    hints.Parse<rapidjson::kParseFullPrecisionFlag>(reinterpret_cast<const char*>(data.data()),data.size());
    if(!hints.IsObject() || member(hints,"source_crc")!=m.source.crc32 || !member(hints,"physics_streaming").IsBool())
      fail("invalid or stale world preparation");
    m.physicsStreaming=hints["physics_streaming"].GetBool();
    const auto& rates=member(hints,"rotations_per_second");
    const auto& classes=member(hints,"landscape");
    if(!rates.IsObject() || !classes.IsArray() || classes.Size()!=m.materials.size())
      fail("invalid world preparation tables");
    for(const auto& rate:rates.GetObject()) {
      if(!rate.value.IsNumber() || !std::isfinite(rate.value.GetFloat()) || rate.value.GetFloat()<=0 ||
         !m.rotationsPerSecond.emplace(rate.name.GetString(),rate.value.GetFloat()).second)
        fail("invalid rotation rate");
      }
    for(rapidjson::SizeType i=0;i<classes.Size();++i) {
      const auto& row=classes[i];
      if(!row.IsArray() || row.Size()!=2 || !row[0].IsUint() || row[0].GetUint()>uint32_t(LandscapeBlend::Class::RockStripBoth) ||
         !row[1].IsUint() || row[1].GetUint()==0 || row[1].GetUint()>UINT16_MAX)
        fail("invalid prepared landscape material");
      m.materials[i].landscapeClass=LandscapeBlend::Class(row[0].GetUint());
      m.materials[i].landscapeTileCm=uint16_t(row[1].GetUint());
      }
    }
  return m;
  }

void readWorldUnreferenced(const std::filesystem::path& dir, std::vector<asset::Vec3>& vertices,
                           std::vector<asset::VertexFeature>& features,
                           std::vector<char>& vertexSet, std::vector<char>& featureSet, bool keepFeatures) {
  const auto bin = readFile(dir/unreferencedName);
  size_t o = 0;
  auto u32 = [&]() {
    if(o+4>bin.size())
      fail("unreferenced.bin is truncated");
    const uint32_t v = uint32_t(bin[o]) | (uint32_t(bin[o+1])<<8) | (uint32_t(bin[o+2])<<16) | (uint32_t(bin[o+3])<<24);
    o += 4;
    return v;
    };
  auto f32 = [&]() {
    const uint32_t v = u32();
    float f;
    std::memcpy(&f,&v,sizeof(f));
    return f;
    };
  if(bin.size()<4 || std::memcmp(bin.data(),unreferencedMagic,4)!=0)
    fail("unreferenced.bin has a wrong header");
  o = 4;
  if(u32()!=uint32_t(formatVersion))
    fail("unreferenced.bin has another version");
  const uint32_t nv = u32(), nf = u32();
  for(uint32_t i=0; i<nv; ++i) {
    const auto id = u32();
    if(id>=vertices.size())
      fail("unreferenced vertex out of range");
    const float x = f32(), y = f32(), z = f32();
    vertices[id] = {x,y,z};
    vertexSet[id] = 1;
    }
  for(uint32_t i=0; i<nf; ++i) {
    const auto id = u32();
    if(!keepFeatures) {
      if(o+24>bin.size())
        fail("unreferenced.bin is truncated");
      o += 24;
      continue;
      }
    if(id>=features.size())
      fail("unreferenced feature out of range");
    asset::VertexFeature f;
    f.texture.x = f32();
    f.texture.y = f32();
    f.light     = u32();
    f.normal.x  = f32();
    f.normal.y  = f32();
    f.normal.z  = f32();
    features[id] = f;
    featureSet[id] = 1;
    }
  if(o!=bin.size())
    fail("unreferenced.bin has trailing bytes");
  }

// Declared in worldchunksruntime.h; defined here, beside the other runtime helpers, to keep the reader's file to the reader.
std::string compareWorldMeshes(const asset::WorldMesh& e, const asset::WorldMesh& a) {
  if(e.materials.size()!=a.materials.size())
    return "materials: " + std::to_string(e.materials.size()) + " vs " + std::to_string(a.materials.size());
  for(size_t i=0; i<e.materials.size(); ++i)
    if(!sameMaterial(e.materials[i],a.materials[i]))
      return "material " + std::to_string(i) + " (" + e.materials[i].name + ") differs";
  if(e.vertices.size()!=a.vertices.size())
    return "vertices: " + std::to_string(e.vertices.size()) + " vs " + std::to_string(a.vertices.size());
  for(size_t i=0; i<e.vertices.size(); ++i)
    for(unsigned ax=0; ax<3; ++ax)
      if(bits(e.vertices[i][ax])!=bits(a.vertices[i][ax]))
        return "vertex " + std::to_string(i) + " differs";
  if(e.features.size()!=a.features.size())
    return "features: " + std::to_string(e.features.size()) + " vs " + std::to_string(a.features.size());
  for(size_t i=0; i<e.features.size(); ++i) {
    const auto& x = e.features[i];
    const auto& y = a.features[i];
    if(bits(x.texture.x)!=bits(y.texture.x) || bits(x.texture.y)!=bits(y.texture.y) || x.light!=y.light ||
       bits(x.normal.x)!=bits(y.normal.x) || bits(x.normal.y)!=bits(y.normal.y) || bits(x.normal.z)!=bits(y.normal.z))
      return "feature " + std::to_string(i) + " differs";
    }
  const auto& p = e.polygons;
  const auto& q = a.polygons;
  if(p.material_indices!=q.material_indices)
    return "polygon materials differ";
  if(p.vertex_indices!=q.vertex_indices)
    return "polygon vertex indices differ";
  if(p.feature_indices!=q.feature_indices)
    return "polygon feature indices differ";
  if(p.lightmap_indices!=q.lightmap_indices)
    return "polygon lightmap indices differ";
  if(p.flags.size()!=q.flags.size())
    return "polygon flags differ in count";
  for(size_t i=0; i<p.flags.size(); ++i)
    if(!(p.flags[i]==q.flags[i]))
      return "polygon flags " + std::to_string(i) + " differ";
  return {};
  }

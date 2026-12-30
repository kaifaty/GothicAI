#include "worldcollisionpages.h"

#include "physics/worldcloth.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

namespace {
namespace fs = std::filesystem;
using Digest = CollisionPages::Digest;
using Cell = std::pair<int32_t,int32_t>;
using Coverage = std::pair<Cell,Cell>;
using Point = asset::Vec3;
using Bytes = std::span<const uint8_t>;

constexpr uint32_t Version = 1;
constexpr size_t FooterBytes = 48; // GWCP, version, catalogue length, SHA-256
constexpr size_t VertexBytes = 16, TriangleBytes = 20;

void check(bool valid,const char* reason) {
  if(!valid)
    throw std::runtime_error(std::string("collision pages: ")+reason);
  }

Cell cellOf(double x,double z) {
  const auto coord=[](double v) {
    const auto c=std::floor(v/ChunkId::Size);
    check(c>=INT32_MIN && c<=INT32_MAX,"coordinate outside chunk grid");
    return int32_t(c);
    };
  return {coord(x),coord(z)};
  }

void extend(asset::Aabb& box,Point p) {
  box.min={std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};
  box.max={std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};
  }

Coverage cellsOf(const asset::Aabb& box) {
  return {cellOf(box.min.x,box.min.z),cellOf(box.max.x,box.max.z)};
  }

Point translated(Point p,Point delta) {
  return {p.x+delta.x,p.y+delta.y,p.z+delta.z};
  }

void writePoint(wcb::Writer& w,Point p) {
  w.f32(p.x);
  w.f32(p.y);
  w.f32(p.z);
  }

void writeString(wcb::Writer& w,const std::string& value) {
  w.u32(wcb::count32(value.size(),"collision string"));
  w.out.insert(w.out.end(),value.begin(),value.end());
  }

// Keep a ledge's riser with the incident tread triangles. Only join real
// vertical steps: joining every steep slope links entire mountain ranges.
std::vector<uint32_t> faceGroups(const asset::WorldMesh& mesh) {
  const auto& p=mesh.polygons;
  const auto count=wcb::count32(p.material_indices.size(),"collision faces");
  std::vector<uint32_t> parent(count);
  std::iota(parent.begin(),parent.end(),0u);
  const auto root=[&](uint32_t t) {
    while(t!=parent[t]) {
      parent[t]=parent[parent[t]];
      t=parent[t];
      }
    return t;
    };
  std::unordered_map<uint64_t,uint32_t> first;
  first.reserve(size_t(count)*2);
  std::vector<bool> wall(count);
  const auto vertical=[](Point a,Point b) { return a.x==b.x && a.z==b.z && a.y!=b.y; };
  for(uint32_t t=0;t<count;++t) {
    const auto* v=p.vertex_indices.data()+size_t(t)*3;
    const auto& a=mesh.vertices[v[0]];
    const auto& b=mesh.vertices[v[1]];
    const auto& c=mesh.vertices[v[2]];
    wall[t]=vertical(a,b) || vertical(b,c) || vertical(c,a);
    const auto& mat=mesh.materials[p.material_indices[t]];
    if(mat.disable_collision || mat.group==asset::MaterialGroup::WATER)
      continue;
    for(unsigned i=0;i<3;++i) {
      const auto lo=std::min(v[i],v[(i+1)%3]),hi=std::max(v[i],v[(i+1)%3]);
      const auto& u=mesh.vertices[lo];
      const auto& w=mesh.vertices[hi];
      if(u.x==w.x && u.z==w.z)
        continue;
      const auto [it,inserted]=first.emplace((uint64_t(lo)<<32)|hi,t);
      if(inserted)
        continue;
      const auto other=it->second;
      if(wall[t]!=wall[other] || (wall[t] && u.y!=w.y)) {
        const auto l=root(t),r=root(other);
        parent[std::max(l,r)]=std::min(l,r);
        }
      }
    }
  for(uint32_t i=0;i<count;++i)
    parent[i]=root(i);
  return parent;
  }

struct Part {
  std::vector<uint32_t> faces, vertices;
  };

std::map<Coverage,Part> partition(const asset::WorldMesh& mesh) {
  const auto& p=mesh.polygons;
  const auto nv=wcb::count32(mesh.vertices.size(),"collision vertices");
  check(p.vertex_indices.size()==3*p.material_indices.size(),"invalid face length");
  for(const auto& v:mesh.vertices) {
    check(std::isfinite(v.y),"non-finite vertex");
    cellOf(v.x,v.z);
    }
  for(const auto v:p.vertex_indices)
    check(v<nv,"invalid source vertex");
  for(const auto m:p.material_indices)
    check(m<mesh.materials.size(),"invalid material");
  const auto group=faceGroups(mesh);
  std::vector<asset::Aabb> bounds(group.size());
  std::vector<bool> used(nv);
  for(uint32_t t=0;t<group.size();++t) {
    const auto* v=p.vertex_indices.data()+size_t(t)*3;
    auto& box=bounds[group[t]];
    if(group[t]==t)
      box={mesh.vertices[v[0]],mesh.vertices[v[0]]};
    for(unsigned i=0;i<3;++i) {
      used[v[i]]=true;
      extend(box,mesh.vertices[v[i]]);
      }
    }
  // Equal projected cell ranges share one block. A query on a seam should
  // not pull in the entire interior of the neighbouring cell.
  std::map<Coverage,Part> parts;
  for(uint32_t t=0;t<group.size();++t)
    parts[cellsOf(bounds[group[t]])].faces.push_back(t);
  // Exact D4 retains vertices left unused by cloth extraction.
  for(uint32_t i=0;i<nv;++i) {
    if(used[i])
      continue;
    const auto cell=cellOf(mesh.vertices[i].x,mesh.vertices[i].z);
    parts[{cell,cell}].vertices.push_back(i);
    }
  return parts;
  }

void encodePart(wcb::Writer& file,wcb::Writer& index,const asset::WorldMesh& mesh,Part& part) {
  std::unordered_map<uint32_t,uint32_t> local;
  for(const auto face:part.faces)
    for(size_t i=0;i<3;++i) {
      const auto v=mesh.polygons.vertex_indices[size_t(face)*3+i];
      if(local.emplace(v,uint32_t(part.vertices.size())).second)
        part.vertices.push_back(v);
      }

  const size_t start=file.out.size();
  file.u32(wcb::count32(part.vertices.size(),"block vertices"));
  file.u32(wcb::count32(part.faces.size(),"block faces"));
  const auto& first=mesh.vertices[part.vertices.front()];
  asset::Aabb bounds{first,first};
  for(const auto v:part.vertices) {
    file.u32(v);
    writePoint(file,mesh.vertices[v]);
    extend(bounds,mesh.vertices[v]);
    }
  for(const auto t:part.faces) {
    file.u32(t);
    for(size_t i=0;i<3;++i)
      file.u32(local.at(mesh.polygons.vertex_indices[size_t(t)*3+i]));
    file.u32(mesh.polygons.material_indices[t]);
    }
  const auto hash=sha256Bytes(Bytes(file.out).subspan(start));
  writePoint(index,bounds.min);
  writePoint(index,bounds.max);
  index.u64(start);
  index.u64(file.out.size()-start);
  index.out.insert(index.out.end(),hash.begin(),hash.end());
  }

std::vector<uint8_t> readAt(std::ifstream& input,uint64_t offset,uint64_t bytes) {
  check(bytes<=SIZE_MAX && bytes<=uint64_t(std::numeric_limits<std::streamsize>::max()),"range too large");
  input.seekg(std::streamoff(offset));
  if(!input)
    throw std::ios_base::failure("collision pages: seek failed");
  std::vector<uint8_t> data(static_cast<size_t>(bytes));
  input.read(reinterpret_cast<char*>(data.data()),std::streamsize(bytes));
  if(input.bad())
    throw std::ios_base::failure("collision pages: read failed");
  check(bool(input),"truncated file");
  return data;
  }

struct Cursor {
  Bytes bytes;

  Bytes take(size_t n) {
    check(n<=bytes.size(),"truncated record");
    const auto data=bytes.first(n);
    bytes=bytes.subspan(n);
    return data;
    }
  uint32_t u32() { return wcb::le32(take(4).data()); }
  uint64_t u64() { return wcb::le64(take(8).data()); }
  float f32() { return std::bit_cast<float>(u32()); }
  Point point() {
    Point p{f32(),f32(),f32()};
    check(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z),"invalid position");
    return p;
    }
  Digest hash() {
    Digest d;
    const auto data=take(d.size());
    std::copy(data.begin(),data.end(),d.begin());
    return d;
    }
  std::string string() {
    const auto data=take(u32());
    return {reinterpret_cast<const char*>(data.data()),data.size()};
    }
  };

struct Face {
  uint32_t source,vertex[3],material;
  };

}

bool CollisionPages::cook(const CookedSet& set,const asset::WorldMesh& mesh,const Digest& source) {
  check(set.stale.empty(),"stale source set");
  auto parts=partition(mesh);
  wcb::Writer data,index;
  writeString(index,set.source.world);
  index.u64(set.source.size);
  index.u32(set.source.crc32);
  index.u32(wcb::count32(set.cells,"source cells"));
  index.u32(ChunkId::Size);
  index.u32(WorldCloth::Algorithm);
  const auto rules=WorldCloth::rulesSha256();
  for(const auto& hash:{set.indexSha256,rules,source})
    index.out.insert(index.out.end(),hash.begin(),hash.end());
  index.u32(wcb::count32(mesh.vertices.size(),"source vertices"));
  index.u32(wcb::count32(mesh.polygons.material_indices.size(),"source faces"));
  index.u32(wcb::count32(mesh.materials.size(),"materials"));
  index.u32(wcb::count32(parts.size(),"blocks"));
  for(const auto& material:mesh.materials) {
    index.u32(uint32_t(material.group));
    index.u32(material.disable_collision ? 1u : 0u);
    writeString(index,material.name);
    }
  for(auto& entry:parts)
    encodePart(data,index,mesh,entry.second);

  const auto hash=sha256Bytes(index.out);
  data.out.insert(data.out.end(),index.out.begin(),index.out.end());
  data.out.insert(data.out.end(),{'G','W','C','P'});
  data.u32(Version);
  data.u64(index.out.size());
  data.out.insert(data.out.end(),hash.begin(),hash.end());
  return writeCookedFile(set.index.parent_path()/FileName,data.out,{},[&](const fs::path& staged) {
    const auto pages=openFile(staged,set,&source);
    check(pages.identity()==hash,"staging catalogue changed");
    const auto all=pages.readAll();
    check(all.mesh.vertices==mesh.vertices &&
          all.mesh.polygons.vertex_indices==mesh.polygons.vertex_indices &&
          all.mesh.polygons.material_indices==mesh.polygons.material_indices,"staging geometry changed");
    });
  }

CollisionPages CollisionPages::open(const CookedSet& set,const Digest* expectedSource) {
  return openFile(set.index.parent_path()/FileName,set,expectedSource);
  }

CollisionPages CollisionPages::openFile(const fs::path& path,const CookedSet& set,const Digest* expectedSource) {
  check(set.stale.empty(),"source cells changed");
  std::ifstream input(path,std::ios::binary|std::ios::ate);
  if(!input)
    throw std::runtime_error("collision pages: cannot open "+path.string());
  const auto end=input.tellg();
  check(end>=std::streamoff(FooterBytes),"missing footer");
  const auto tail=uint64_t(end)-FooterBytes;
  const auto footer=readAt(input,tail,FooterBytes);
  Cursor suffix{footer};
  check(suffix.u32()==0x50435747 && suffix.u32()==Version,"unsupported footer or version");
  const auto length=suffix.u64();
  check(length<=tail,"invalid catalogue length");
  const auto start=tail-length;
  CollisionPages out;
  out.sources.push_back({path});
  out.metadataBytes=length+FooterBytes;
  out.catalogueHash=suffix.hash();
  const auto bytes=readAt(input,start,length);
  check(sha256Bytes(bytes)==out.catalogueHash,"catalogue checksum mismatch");
  Cursor in{bytes};
  check(in.string()==set.source.world && in.u64()==set.source.size && in.u32()==set.source.crc32 &&
        in.u32()==set.cells && in.u32()==ChunkId::Size,"world or grid changed");
  check(in.u32()==WorldCloth::Algorithm,"cloth algorithm changed");
  check(in.hash()==set.indexSha256,"source index changed");
  check(in.hash()==WorldCloth::rulesSha256(),"cloth rules changed");
  const auto source=in.hash();
  check(!expectedSource || *expectedSource==source,"collision source changed");
  out.vertexCount=in.u32();
  out.triangleCount=in.u32();
  const auto nm=in.u32(),nb=in.u32();
  check(nm<=in.bytes.size()/12,"invalid material count");
  for(uint32_t i=0;i<nm;++i) {
    auto& mat=out.materials.emplace_back();
    const auto group=in.u32(),disabled=in.u32();
    check((group<=uint32_t(asset::MaterialGroup::CLAY) || group==uint32_t(asset::MaterialGroup::NONE)) &&
          disabled<=1,"invalid material");
    mat.group=asset::MaterialGroup(group);
    mat.disable_collision=disabled!=0;
    mat.name=in.string();
    }
  uint64_t position=0;
  Coverage previous;
  for(uint32_t i=0;i<nb;++i) {
    auto& block=out.entries.emplace_back();
    block.bounds={in.point(),in.point()};
    const auto& lo=block.bounds.min;
    const auto& hi=block.bounds.max;
    check(lo.x<=hi.x && lo.y<=hi.y && lo.z<=hi.z,"inverted bounds");
    if(i==0)
      out.worldBounds=block.bounds;
    extend(out.worldBounds,lo);
    extend(out.worldBounds,hi);
    block.offset=in.u64();
    block.bytes=in.u64();
    block.sha256=in.hash();
    check(block.offset==position && block.bytes>=8 && block.bytes<=start-position,"bad block range");
    position+=block.bytes;
    const auto range=cellsOf(block.bounds);
    check(i==0 || previous<range,"unordered or duplicate block");
    previous=range;
    const auto [x0,z0]=range.first;
    const auto [x1,z1]=range.second;
    const int64_t width=int64_t(x1)-x0+1,depth=int64_t(z1)-z0+1;
    check(width<=65536/depth,"block spans too many cells");
    for(int64_t x=x0;x<=x1;++x)
      for(int64_t z=z0;z<=z1;++z)
        out.coverage[{int32_t(x),int32_t(z)}].push_back(i);
    }
  check(position==start && in.bytes.empty(),"incomplete directory");
  return out;
  }

void CollisionPages::attach(CollisionPages other,Point delta) {
  check(!entries.empty() && !other.entries.empty() && other.sources.size()==1,
        "expected a single-region catalogue to append");
  check(std::isfinite(delta.x) && std::isfinite(delta.y) && std::isfinite(delta.z),"invalid translation");
  check(other.entries.size()<=UINT32_MAX-entries.size() && other.materials.size()<=UINT32_MAX-materials.size() &&
        other.vertexCount<=UINT32_MAX-vertexCount && other.triangleCount<=UINT32_MAX-triangleCount,
        "combined ID space exhausted");
  sources.push_back({std::move(other.sources.front().file),delta,uint32_t(entries.size()),vertexCount,
                     triangleCount,uint32_t(materials.size())});
  // Use translated geometry bounds. A triangle can span several ownership cells.
  for(auto block:other.entries) {
    block.bounds={translated(block.bounds.min,delta),translated(block.bounds.max,delta)};
    const auto [lo,hi]=cellsOf(block.bounds);
    const int64_t width=int64_t(hi.first)-lo.first+1,depth=int64_t(hi.second)-lo.second+1;
    check(width<=262144/depth,"translated block spans too many cells");
    for(int64_t x=lo.first;x<=hi.first;++x)
      for(int64_t z=lo.second;z<=hi.second;++z)
        coverage[{int32_t(x),int32_t(z)}].push_back(uint32_t(entries.size()));
    extend(worldBounds,block.bounds.min);
    extend(worldBounds,block.bounds.max);
    entries.push_back(block);
    }
  materials.insert(materials.end(),other.materials.begin(),other.materials.end());
  vertexCount+=other.vertexCount;
  triangleCount+=other.triangleCount;
  metadataBytes+=other.metadataBytes;
  wcb::Writer key;
  key.out.insert(key.out.end(),catalogueHash.begin(),catalogueHash.end());
  key.out.insert(key.out.end(),other.catalogueHash.begin(),other.catalogueHash.end());
  writePoint(key,delta);
  catalogueHash=sha256Bytes(key.out);
  }

std::vector<uint32_t> CollisionPages::select(ChunkId lo,ChunkId hi) const {
  std::vector<uint32_t> ids;
  for(auto it=coverage.lower_bound({lo.x,lo.z});it!=coverage.end() && it->first.first<=hi.x;++it)
    if(it->first.second>=lo.z && it->first.second<=hi.z)
      ids.insert(ids.end(),it->second.begin(),it->second.end());
  std::sort(ids.begin(),ids.end());
  ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
  return ids;
  }

std::vector<uint32_t> CollisionPages::select(std::span<const ChunkId> cells) const {
  std::vector<uint32_t> ids;
  for(const auto& cell:cells) {
    const auto it=coverage.find({cell.x,cell.z});
    if(it!=coverage.end())
      ids.insert(ids.end(),it->second.begin(),it->second.end());
    }
  std::sort(ids.begin(),ids.end());
  ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
  return ids;
  }

CollisionPages::Region CollisionPages::read(std::span<const uint32_t> selection) const {
  auto result=decode(selection);
  result.mesh.materials=materials;
  return result;
  }

CollisionPages::Region CollisionPages::readBlock(uint32_t id) const {
  return decode(std::array{id});
  }

CollisionPages::Region CollisionPages::decode(std::span<const uint32_t> selection) const {
  Region result;
  if(selection.empty())
    return result;
  // A separate handle per request keeps worker seeks independent. A replacement
  // after open() must still match each digest in the caller's pinned catalogue.
  std::ifstream input;
  std::unordered_map<uint32_t,uint32_t> local;
  std::vector<Face> faces;
  uint32_t previous=0;
  size_t region=0;
  for(const auto id:selection) {
    check(id<entries.size() && (result.bytesRead==0 || previous<id),"invalid block selection");
    // Selections are ordered and may skip a whole region, including the primary.
    while(region+1<sources.size() && id>=sources[region+1].firstBlock)
      ++region;
    const auto& origin=sources[region];
    if(!input.is_open() || previous<origin.firstBlock) {
      input=std::ifstream(origin.file,std::ios::binary);
      if(!input)
        throw std::ios_base::failure("collision pages: cannot reopen file");
      }
    previous=id;
    const auto* next=region+1<sources.size() ? &sources[region+1] : nullptr;
    const auto vertices=(next ? next->firstVertex : vertexCount)-origin.firstVertex;
    const auto triangles=(next ? next->firstFace : triangleCount)-origin.firstFace;
    const auto materialCount=(next ? next->firstMaterial : materials.size())-origin.firstMaterial;
    const auto& block=entries[id];
    const auto data=readAt(input,block.offset,block.bytes);
    result.bytesRead+=data.size();
    if(sha256Bytes(data)!=block.sha256)
      throw std::runtime_error("collision pages: checksum mismatch at block "+std::to_string(id));
    Cursor in{data};
    const auto nv=in.u32(),nt=in.u32();
    check(nv>0 && nv<=vertices && nt<=triangles &&
          uint64_t(nv)*VertexBytes+uint64_t(nt)*TriangleBytes==in.bytes.size(),"invalid block counts");
    if(selection.size()==1) {
      // The window retains many single blocks. Keep their source ID arrays
      // at the measured size, and avoid rehashing while decoding each block.
      result.vertices.reserve(nv);
      result.mesh.vertices.reserve(nv);
      local.reserve(nv);
      faces.reserve(nt);
      }
    std::vector<uint32_t> source(nv);
    for(auto& v:source) {
      v=in.u32();
      auto p=in.point();
      check(v<vertices,"invalid source vertex");
      v+=origin.firstVertex;
      if(region!=0)
        p=translated(p,origin.shift);
      const auto [it,inserted]=local.emplace(v,uint32_t(result.vertices.size()));
      if(inserted) {
        result.vertices.push_back(v);
        result.mesh.vertices.push_back(p);
        } else {
        check(result.mesh.vertices[it->second]==p,"inconsistent shared vertex");
        }
      }
    for(uint32_t i=0;i<nt;++i) {
      auto& face=faces.emplace_back();
      face.source=in.u32();
      check(face.source<triangles,"invalid source face");
      face.source+=origin.firstFace;
      for(auto& v:face.vertex) {
        const auto index=in.u32();
        check(index<nv,"invalid local vertex");
        v=source[index];
        }
      face.material=in.u32();
      check(face.material<materialCount,"invalid face material");
      face.material+=origin.firstMaterial;
      }
    }
  // Recover the source order before PK_Physic groups materials and resolves
  // coincident faces. Memory for a partial read scales with selected blocks.
  auto points=std::move(result.mesh.vertices);
  std::sort(result.vertices.begin(),result.vertices.end());
  result.mesh.vertices.reserve(result.vertices.size());
  for(const auto v:result.vertices) {
    auto& index=local.at(v);
    result.mesh.vertices.push_back(points[index]);
    index=uint32_t(result.mesh.vertices.size()-1);
    }
  std::sort(faces.begin(),faces.end(),[](const Face& a,const Face& b) { return a.source<b.source; });
  auto& polygons=result.mesh.polygons;
  result.triangles.reserve(faces.size());
  polygons.material_indices.reserve(faces.size());
  polygons.vertex_indices.reserve(faces.size()*3);
  for(const auto& face:faces) {
    check(result.triangles.empty() || result.triangles.back()!=face.source,"face has multiple owners");
    result.triangles.push_back(face.source);
    for(const auto v:face.vertex)
      polygons.vertex_indices.push_back(local.at(v));
    polygons.material_indices.push_back(face.material);
    }
  return result;
  }

CollisionPages::Region CollisionPages::readAll() const {
  std::vector<uint32_t> ids(entries.size());
  std::iota(ids.begin(),ids.end(),0u);
  auto region=read(ids);
  check(region.vertices.size()==vertexCount && region.triangles.size()==triangleCount,"incomplete geometry");
  return region;
  }

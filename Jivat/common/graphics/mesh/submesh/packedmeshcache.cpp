#include "packedmesh.h"

#include "basemesh.h"
#include "gothicglb.h"
#include "sha256.h"
#if CONTENT_CONVERT_PACKED_MESH
#include "gltfmesh.h"
#include "resourcecook.h"
#endif

#include <Tempest/MemReader>
#include <meshoptimizer.h>
#include <set>
#include <cctype>
#include <miniz.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <iostream>
#include <cstring>
#include <stdexcept>
#include <fstream>
#include <mutex>
#include <map>

namespace {
namespace fs=std::filesystem;
using Bytes=std::span<const uint8_t>;
using Digest=std::array<char,64>;
using Vertex=PackedMesh::Vertex;
using Cluster=PackedMesh::Cluster;

// The archive index is checked before any mesh is decoded. Bump both tags together
// when packing rules, vertex layout or the set of archive payloads changes.
constexpr uint32_t packingRevision=uint32_t('1')<<24;

// Little endian, no pointers or native size_t.
// Each stream has a byte count. Meshlets determine the decoded sizes of all four arrays.
struct Header {
  uint32_t magic=0x004d5047 | packingRevision; // GPM + revision
  Digest source{};
  uint32_t codec=0, meshlets=0, materials=0;
  Tempest::Vec3 bounds[2]{};
  };
static_assert(std::endian::native==std::endian::little && sizeof(Header)==104);
static_assert(sizeof(Vertex)==36 && sizeof(Cluster)==16 && PackedMesh::MaxVert==64 && PackedMesh::MaxPrim==64);

void check(bool ok) {
  if(!ok) throw std::runtime_error("invalid static PackedMesh cache");
  }

struct Reader {
  Bytes data;
  Bytes take(size_t n) {
    check(n<=data.size());
    auto bytes=data.first(n);
    data=data.subspan(n);
    return bytes;
    }
  template<class T> T get() {
    static_assert(std::is_trivially_copyable_v<T>);
    T item;
    std::memcpy(&item,take(sizeof(T)).data(),sizeof(T));
    return item;
    }
  Bytes block() { return take(get<uint32_t>()); }
  };

uint32_t checksum(Bytes bytes) {
  return uint32_t(mz_crc32(0,bytes.data(),bytes.size()));
  }

template<class T>
void copy(std::vector<T>& dst,size_t count,Bytes src) {
  static_assert(std::is_trivially_copyable_v<T>);
  check(src.size()==count*sizeof(T));
  dst.resize(count);
  if(!src.empty()) std::memcpy(dst.data(),src.data(),src.size());
  }

}

namespace {
using Clock=std::chrono::steady_clock;
constexpr uint32_t maxRecord=256u*1024*1024;

// GPA1 ends with a checksummed table of contiguous GPM1 and DDT1 records, keyed by source SHA-256.
// Offsets are implicit so corrupt sizes cannot create overlapping ranges.
struct Entry {
  Digest source;
  uint32_t size;
  };
struct Footer {
  uint32_t magic=0x00415047 | packingRevision, count=0, crc=0; // GPA + revision
  };
static_assert(sizeof(Entry)==68 && sizeof(Footer)==12);

Bytes tableBytes(const std::vector<Entry>& entries) {
  return {reinterpret_cast<const uint8_t*>(entries.data()),entries.size()*sizeof(Entry)};
  }
}

class PackedMeshCache {
  public:
    fs::path directory;
    std::ifstream archive;
    std::mutex cursor;
    struct Range { uint64_t offset; uint32_t size; };
    std::map<std::string,Range,std::less<>> index;

    std::vector<uint8_t> read(std::string_view digest) {
      auto it=index.find(digest);
      if(it==index.end()) return {};
      std::vector<uint8_t> bytes(it->second.size);
      // Serialize just the shared cursor. Validate and decode on the requesting thread.
      std::lock_guard guard(cursor);
      archive.seekg(std::streamoff(it->second.offset));
      archive.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()));
      return bytes;
      }
  };

namespace {
std::vector<Entry> openArchive(PackedMeshCache& cache,const fs::path& path) {
  auto& in=cache.archive;
  in.exceptions(std::ios::failbit|std::ios::badbit);
  in.open(path,std::ios::binary|std::ios::ate);
  const auto length=std::streamoff(in.tellg());
  check(length>=std::streamoff(sizeof(Footer)));
  Footer footer;
  in.seekg(length-std::streamoff(sizeof(Footer)));
  in.read(reinterpret_cast<char*>(&footer),sizeof(footer));
  check(footer.magic==Footer{}.magic && footer.count>0 && footer.count<=1000000);
  const uint64_t size=uint64_t(footer.count)*sizeof(Entry);
  check(size+sizeof(Footer)<=uint64_t(length));
  const uint64_t end=uint64_t(length)-sizeof(Footer)-size;
  in.seekg(std::streamoff(end));
  std::vector<Entry> entries(footer.count);
  in.read(reinterpret_cast<char*>(entries.data()),std::streamsize(size));
  check(checksum(tableBytes(entries))==footer.crc);
  uint64_t offset=0;
  for(const auto& entry:entries) {
    check(entry.size>=sizeof(Header)+4 && entry.size<=maxRecord && entry.size<=end-offset);
    check(cache.index.emplace(std::string(entry.source.data(),64),PackedMeshCache::Range{offset,entry.size}).second);
    offset+=entry.size;
    }
  check(offset==end);
  return entries;
  }
}

std::shared_ptr<PackedMeshCache> PackedMesh::openCache(const fs::path& path) {
  auto cache=std::make_shared<PackedMeshCache>();
  if(fs::is_directory(path))
    cache->directory=path;
  else
    openArchive(*cache,path);
  return cache;
  }

std::unique_ptr<PackedMesh> PackedMesh::readCache(PackedMeshCache& cache,const fs::path& file,
                                                  std::string_view digest,CacheTiming* timing) {
  auto start=timing ? Clock::now() : Clock::time_point{};
  auto mark=[&] {
    auto now=Clock::now();
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(now-start).count();
    start=now;
    return ns;
    };
  std::vector<uint8_t> bytes;
  if(cache.directory.empty()) {
    bytes=cache.read(digest);
    if(bytes.empty()) return {};
    } else {
    const auto path=cache.directory/file.filename().replace_extension(".gpm");
    if(!fs::exists(path)) return {};
    const auto size=fs::file_size(path);
    check(size<=maxRecord);
    std::ifstream in(path,std::ios::binary);
    in.exceptions(std::ios::badbit|std::ios::failbit);
    if(timing) timing->openNs=mark();
    bytes.resize(size_t(size));
    in.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(size));
    }
  if(timing) timing->readNs=mark();
  auto result=decodeCache(bytes,digest);
  if(timing) timing->decodeNs=mark();
  return result;
  }

std::unique_ptr<PackedMesh> PackedMesh::decodeCache(Bytes bytes,std::string_view digest) {
  Reader r{bytes};
  const auto crc=r.get<uint32_t>();
  check(checksum(r.data)==crc);
  const auto header=r.get<Header>();
  if(header.magic!=Header{}.magic || std::string_view(header.source.data(),64)!=digest) return {};
  const size_t n=header.meshlets;
  check(header.codec<=1 && n<=65536 && header.materials>0 && header.materials<=65536);
  auto mesh=std::unique_ptr<PackedMesh>(new PackedMesh());
  std::copy_n(header.bounds,2,mesh->mBbox);
  auto v=r.block(), i=r.block();
  copy(mesh->indices8,n*MaxPrim*4,r.block());
  copy(mesh->meshletBounds,n,r.block());
  if(header.codec==0) {
    copy(mesh->vertices,n*MaxVert,v);
    copy(mesh->indices,n*MaxInd,i);
    } else {
    check(n>0);
    mesh->vertices.resize(n*MaxVert);
    mesh->indices.resize(n*MaxInd);
    check(meshopt_decodeVertexBuffer(mesh->vertices.data(),mesh->vertices.size(),sizeof(Vertex),v.data(),v.size())==0);
    check(meshopt_decodeIndexSequence(mesh->indices.data(),mesh->indices.size(),sizeof(uint32_t),i.data(),i.size())==0);
    }
  for(size_t j=0;j<mesh->indices.size();++j)
    check(mesh->indices[j]/MaxVert==j/MaxInd);
  for(size_t j=0;j<mesh->indices8.size();++j)
    check(mesh->indices8[j]<MaxVert || (j%(MaxPrim*4)==MaxPrim*4-1 && mesh->indices8[j]==MaxVert));
  size_t offset=0;
  for(uint32_t j=0;j<header.materials;++j) {
    auto& sub=mesh->subMeshes.emplace_back();
    sub.iboOffset=offset;
    sub.iboLength=r.get<uint32_t>();
    check(sub.iboLength%MaxInd==0 && sub.iboLength<=mesh->indices.size()-offset);
    offset+=sub.iboLength;
    sub.texel.uvPerMetre=r.get<float>();
    sub.texel.min=r.get<Tempest::Vec3>();
    sub.texel.max=r.get<Tempest::Vec3>();
    sub.texel.flat=r.get<uint32_t>()!=0;
    auto text=r.block();
    rapidjson::Document json;
    json.Parse<rapidjson::kParseFullPrecisionFlag>(reinterpret_cast<const char*>(text.data()),text.size());
    check(!json.HasParseError() && json.IsObject());
    sub.material=gothicglb::materialFromJson(json);
    }
  check(offset==mesh->indices.size() && r.data.empty());
  return mesh;
  }

namespace {
constexpr uint32_t tailMagic=0x31544444; // DDT1
constexpr uint32_t tailSkip=2; // The default first request. Finer requests still read the source.

Tempest::Pixmap mipChain(Bytes bytes,uint32_t skip) {
  Tempest::MemReader input(bytes.data(),bytes.size());
  auto pixels=Tempest::Pixmap::loadDdsMipTail(input,skip);
  if(!pixels.isEmpty()) return pixels;
  // Both dimensions must stay >= 64 when skipping a level.
  Tempest::MemReader full(bytes.data(),bytes.size());
  return Tempest::Pixmap::loadDdsMipTail(full,0);
  }
}

PackedMesh::TextureTail PackedMesh::readTextureTail(PackedMeshCache& cache,std::string_view digest,uint32_t skip) {
  if(skip<tailSkip || !cache.directory.empty()) return {};
  auto bytes=cache.read(digest);
  if(bytes.empty()) return {};
  Reader r{bytes};
  const auto crc=r.get<uint32_t>();
  check(checksum(r.data)==crc && r.get<uint32_t>()==tailMagic);
  const auto source=r.get<Digest>();
  check(std::string_view(source.data(),source.size())==digest);
  TextureTail tail;
  tail.width=r.get<uint32_t>();
  tail.height=r.get<uint32_t>();
  tail.levels=r.get<uint32_t>();
  tail.pixels=mipChain(r.data,skip-tailSkip);
  check(tail.levels>=tail.pixels.mipCount() && tail.levels<=32);
  const auto first=tail.levels-tail.pixels.mipCount();
  check(first<=skip && tail.width>>first==tail.pixels.w() && tail.height>>first==tail.pixels.h());
  return tail;
  }

#if CONTENT_CONVERT_PACKED_MESH
void PackedMesh::verifyCache(const fs::path& path) {
  PackedMeshCache cache;
  const auto entries=openArchive(cache,path);
  // Both GPM and DDT records start with a CRC, magic and source digest.
  // Scan in file order without decoding meshes or loading textures.
  cache.archive.seekg(0);
  std::vector<uint8_t> bytes;
  for(const auto& entry:entries) {
    bytes.resize(entry.size);
    cache.archive.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()));
    Reader r{bytes};
    const auto crc=r.get<uint32_t>();
    check(checksum(r.data)==crc);
    const auto magic=r.get<uint32_t>();
    check(magic==Header{}.magic || magic==tailMagic);
    check(r.get<Digest>()==entry.source);
    }
  }

namespace {
struct Writer {
  std::vector<uint8_t> data;
  template<class T> void put(const T& item) {
    static_assert(std::is_trivially_copyable_v<T>);
    auto p=reinterpret_cast<const uint8_t*>(&item);
    data.insert(data.end(),p,p+sizeof(T));
    }
  template<class T> void block(const T& src) {
    const auto size=src.size()*sizeof(src[0]);
    check(size<=UINT32_MAX);
    put(uint32_t(size));
    if(size==0) return;
    auto p=reinterpret_cast<const uint8_t*>(src.data());
    data.insert(data.end(),p,p+size);
    }
  };

std::vector<uint8_t> encode(const PackedMesh& mesh,std::string_view digest,bool compress) {
  Writer out;
  out.put(uint32_t(0));
  auto [lo,hi]=mesh.bbox();
  Header h;
  check(digest.size()==h.source.size());
  std::copy(digest.begin(),digest.end(),h.source.begin());
  h.codec=compress && !mesh.indices.empty();
  h.meshlets=uint32_t(mesh.meshletBounds.size());
  h.materials=uint32_t(mesh.subMeshes.size());
  h.bounds[0]=lo;
  h.bounds[1]=hi;
  out.put(h);
  if(h.codec) {
    const auto& v=mesh.vertices;
    const auto& i=mesh.indices;
    std::vector<uint8_t> tmp(meshopt_encodeVertexBufferBound(v.size(),sizeof(Vertex)));
    tmp.resize(meshopt_encodeVertexBuffer(tmp.data(),tmp.size(),v.data(),v.size(),sizeof(Vertex)));
    check(!tmp.empty());
    out.block(tmp);
    tmp.resize(meshopt_encodeIndexSequenceBound(i.size(),v.size()));
    tmp.resize(meshopt_encodeIndexSequence(tmp.data(),tmp.size(),i.data(),i.size()));
    check(!tmp.empty());
    out.block(tmp);
    } else {
    out.block(mesh.vertices);
    out.block(mesh.indices);
    }
  out.block(mesh.indices8);
  out.block(mesh.meshletBounds);
  for(size_t j=0;j<mesh.subMeshes.size();++j) {
    const auto& sub=mesh.subMeshes[j];
    out.put(uint32_t(sub.iboLength));
    out.put(sub.texel.uvPerMetre);
    out.put(sub.texel.min);
    out.put(sub.texel.max);
    out.put(uint32_t(sub.texel.flat));
    out.block(gothicglb::materialJson(sub.material,j));
    }
  auto crc=checksum(Bytes(out.data).subspan(4));
  std::memcpy(out.data.data(),&crc,sizeof(crc));
  return std::move(out.data);
  }
}

namespace {
// Keep the original chain metadata for streaming. The embedded DDS starts at
// the retained level and contains the original BC blocks without recompression.
std::vector<uint8_t> encodeTail(Bytes bytes,const Digest& digest) {
  auto pixels=mipChain(bytes,tailSkip);
  check(bytes.size()>=128 && pixels.dataSize()<=UINT32_MAX);
  // Legacy DDS magic + DDS_HEADER. Update height, width, mip count and linear size.
  std::array<uint32_t,32> header;
  std::memcpy(header.data(),bytes.data(),sizeof(header));
  Writer out;
  out.put(uint32_t(0));
  out.put(tailMagic);
  out.put(digest);
  out.put(header[4]);
  out.put(header[3]);
  out.put(std::max(1u,header[7]));
  header[4]=pixels.w();
  header[3]=pixels.h();
  header[7]=pixels.mipCount();
  header[5]=uint32_t(((pixels.w()+3)/4)*((pixels.h()+3)/4)*Tempest::Pixmap::blockSizeForFormat(pixels.format()));
  out.put(header);
  const auto* data=static_cast<const uint8_t*>(pixels.data());
  out.data.insert(out.data.end(),data,data+pixels.dataSize());
  const auto crc=checksum(Bytes(out.data).subspan(4));
  std::memcpy(out.data.data(),&crc,sizeof(crc));
  return std::move(out.data);
  }
}

static std::vector<fs::path> sortedFiles(const fs::path& folder,std::string_view extension) {
  std::vector<fs::path> files;
  for(const auto& item:fs::directory_iterator(folder))
    if(item.path().extension()==extension && item.is_regular_file())
      files.push_back(item.path());
  std::sort(files.begin(),files.end());
  return files;
  }

void PackedMesh::cookCache(const fs::path& meshes,const fs::path& output,bool compress,
                           const fs::path& cookRoot,bool author) {
  Clock::duration read{},pack{},load{};
  size_t count=0,sourceBytes=0,packedBytes=0;
  const bool archive=output.extension()==".gpa";
  if((!cookRoot.empty() && !archive) || (author && cookRoot.empty()))
    throw std::runtime_error("resource compilation requires a cook root and a GPA archive");
  std::ofstream out;
  std::vector<Entry> entries;
  struct Expected { fs::path file; std::string source, packed; };
  std::vector<Expected> expected;
  std::map<std::string,std::string> unique;
  std::set<std::string> textures;
  std::vector<std::pair<fs::path,std::string>> tails;
  auto writeRecord=[&](const std::string& hash,Bytes data) {
    Entry e{};
    check(hash.size()==e.source.size() && data.size()<=maxRecord);
    std::copy(hash.begin(),hash.end(),e.source.begin());
    e.size=uint32_t(data.size());
    entries.push_back(e);
    out.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size()));
    };
  auto fingerprint=[](Bytes bytes) {
    Sha256 sha;
    sha.update(bytes.data(),bytes.size());
    return sha.finish();
    };
  if(archive) {
    if(fs::exists(output)) throw std::runtime_error("choose a new PackedMesh archive path");
    if(output.has_parent_path()) fs::create_directories(output.parent_path());
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(output,std::ios::binary);
    } else {
    fs::create_directories(output);
    }
  const auto files=sortedFiles(meshes,".glb");
  if(files.empty()) throw std::runtime_error("no mesh GLBs found");
  auto materialIds=[](const PackedMesh& mesh) {
    std::vector<std::string> ids;
    for(const auto& sub:mesh.subMeshes) {
      // StaticMesh resolves every named slot, including empty index ranges.
      if(sub.material.texture.empty()) continue;
      auto& key=ids.emplace_back(sub.material.texture);
      for(auto& c:key) c=char(std::toupper(uint8_t(c)));
      }
    return ids;
    };
  auto collectTextures=[&](const auto& ids) {
    for(const auto& key:ids)
      if(key.ends_with(".TGA")) textures.insert(key.substr(0,key.size()-4));
    };
  auto convert=[&](const fs::path& path,Bytes bytes,const std::string& hash) {
    const auto begin=Clock::now();
    std::vector<uint8_t> parsed;
    auto source=author ? loadGltfMesh(path,&parsed) : readBaseMesh(path,&parsed);
    if(!std::ranges::equal(parsed,bytes))
      throw std::runtime_error("mesh changed during preparation: "+path.string());
    const auto decoded=Clock::now();
    PackedMesh original(source,PK_Visual,author);
    const auto packed=Clock::now();
    read+=decoded-begin;
    pack+=packed-decoded;
    auto data=encode(original,hash,compress);
    check(data.size()<=maxRecord);
    auto uncompressed=fingerprint(encode(original,hash,false));
    if(cookRoot.empty()) {
      expected.push_back({path,hash,std::move(uncompressed)});
      if(archive) collectTextures(materialIds(original));
      } else {
      // Check the codec before publishing a reusable block, not just after assembling the archive.
      auto mesh=decodeCache(data,hash);
      if(!mesh || fingerprint(encode(*mesh,hash,false))!=uncompressed)
        throw std::runtime_error("PackedMesh round trip failed: "+path.string());
      }
    return data;
    };
  ResourceCook::Snapshot snapshot;
  auto id=[](const fs::path& path) {
    const auto name=path.filename().u8string();
    return std::string(name.begin(),name.end());
    };
  if(!cookRoot.empty()) {
    std::vector<ResourceCook::Input> inputs;
    const auto schema=std::string("GPM")+char(packingRevision>>24);
    for(const auto& file:files)
      inputs.push_back({id(file),"mesh","packedmesh-1",schema,compress ? "meshopt" : "raw",file,{},{}});
    snapshot=ResourceCook::build(cookRoot,author ? "author" : "base",inputs,
      [&](const auto& input,Bytes bytes,const auto&) {
        return convert(input.source,bytes,fingerprint(bytes));
        },{},[&](std::string_view hash,Bytes bytes) {
        const auto mesh=decodeCache(bytes,hash);
        check(mesh!=nullptr);
        return materialIds(*mesh);
        }).snapshot;
    }
  for(const auto& path:files) {
    std::string hash;
    std::vector<uint8_t> data;
    if(!cookRoot.empty()) {
      const auto name=id(path);
      const auto& record=snapshot.records.at(name);
      hash=record.sourceHash;
      data=snapshot.read(name);
      sourceBytes+=size_t(fs::file_size(path));
      expected.push_back({path,hash,record.digest});
      if(archive) collectTextures(record.references);
      } else {
      const auto bytes=gothicglb::readFile(path);
      hash=fingerprint(bytes);
      data=convert(path,bytes,hash);
      sourceBytes+=bytes.size();
      }
    ++count;
    if(archive) {
      auto [it,inserted]=unique.emplace(hash,expected.back().packed);
      check(it->second==expected.back().packed);
      if(!inserted) continue;
      writeRecord(hash,data);
      } else {
      gothicglb::writeFile(output/path.filename().replace_extension(".gpm"),data.data(),data.size());
      }
    packedBytes+=data.size();
    }
  if(archive) {
    const auto folder=fs::canonical(meshes).parent_path()/"textures";
    if(fs::is_directory(folder)) {
      for(const auto& path:sortedFiles(folder,".dds")) {
        if(!textures.contains(path.stem().string())) continue;
        const auto bytes=gothicglb::readFile(path);
        const auto hash=fingerprint(bytes);
        if(!unique.try_emplace(hash).second) continue;
        Digest digest;
        check(hash.size()==digest.size());
        std::copy(hash.begin(),hash.end(),digest.begin());
        auto data=encodeTail(bytes,digest);
        writeRecord(hash,data);
        packedBytes+=data.size();
        tails.emplace_back(path,hash);
        }
      }
    Footer footer;
    check(entries.size()<=1000000);
    footer.count=uint32_t(entries.size());
    const auto table=tableBytes(entries);
    footer.crc=checksum(table);
    out.write(reinterpret_cast<const char*>(table.data()),std::streamsize(table.size()));
    out.write(reinterpret_cast<const char*>(&footer),sizeof(footer));
    out.close();
    packedBytes+=table.size()+sizeof(footer);
    }
  auto cache=openCache(output);
  for(auto& item:expected) {
    const auto before=Clock::now();
    if(!cookRoot.empty()) {
      if(fingerprint(cache->read(item.source))!=item.packed)
        throw std::runtime_error("PackedMesh archive differs from compiled block: "+item.file.string());
      load+=Clock::now()-before;
      continue;
      }
    auto checkMesh=readCache(*cache,item.file,item.source,nullptr);
    load+=Clock::now()-before;
    if(!checkMesh || fingerprint(encode(*checkMesh,item.source,false))!=item.packed)
      throw std::runtime_error("PackedMesh round trip failed: "+item.file.string());
    }
  for(const auto& [path,hash]:tails) {
    const auto bytes=gothicglb::readFile(path);
    for(uint32_t skip:{tailSkip,255u}) {
      auto original=mipChain(bytes,skip);
      auto tail=readTextureTail(*cache,hash,skip);
      auto& pixels=tail.pixels;
      if(pixels.format()!=original.format() || pixels.w()!=original.w() || pixels.h()!=original.h() ||
         pixels.mipCount()!=original.mipCount() || pixels.dataSize()!=original.dataSize() ||
         std::memcmp(pixels.data(),original.data(),pixels.dataSize())!=0)
        throw std::runtime_error("DDS tail round trip failed: "+path.string());
      }
    }
  std::cout << "verified_dds=" << tails.size() << '\n';
  auto ms=[](auto t){return std::chrono::duration<double,std::milli>(t).count();};
  std::cout << "verified=" << count << " glb_bytes=" << sourceBytes << " cache_bytes=" << packedBytes
            << " read_ms=" << ms(read) << " pack_ms=" << ms(pack) << " cache_ms=" << ms(load) << '\n';
  }
#endif

#include "worldentities.h"

#include "sha256.h"
#include "worldchunkbinary.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <mutex>
#include <stdexcept>

namespace WorldEntities {
namespace {
namespace fs=std::filesystem;
using Bytes=std::vector<uint8_t>;
using View=std::span<const uint8_t>;

constexpr uint32_t ArchiveMagic=0x31414357; // WCA1
constexpr uint32_t LayerMagic  =0x314c4357; // WCL1
constexpr uint32_t MaxIndex=512u*1024*1024, MaxBlock=256u*1024*1024;
constexpr size_t KeySize=64, FooterSize=12, RangeSize=12, LayerEntrySize=24;

void require(bool ok,const char* why) {
  if(!ok) throw std::runtime_error(std::string("component archive: ")+why);
  }

uint32_t crc(View bytes) {return worldChunkCrc32(bytes.data(),bytes.size());}

std::string digest(View bytes) {
  return Sha256::hash({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
  }

bool validKey(std::string_view key) {
  return key.size()==KeySize && key.find_first_not_of("0123456789abcdef")==key.npos;
  }

struct Writer {
  std::ofstream out;
  wcb::Writer index;
  uint64_t cursor=0;

  Writer(const fs::path& file,std::string_view key) {
    require(validKey(key),"invalid fingerprint");
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(file,std::ios::binary);
    index.u32(wcb::ByteOrder);
    index.out.insert(index.out.end(),key.begin(),key.end());
    }

  void append(View payload) {
    require(!payload.empty() && payload.size()<=MaxBlock,"bad record length");
    index.u64(cursor);
    index.u32(uint32_t(payload.size()));
    out.write(reinterpret_cast<const char*>(payload.data()),std::streamsize(payload.size()));
    cursor+=payload.size();
    }

  void finish(uint32_t magic) {
    require(index.out.size()<=MaxIndex,"index too large");
    const auto size=uint32_t(index.out.size()), checksum=crc(index.out);
    index.u32(magic);
    index.u32(size);
    index.u32(checksum);
    out.write(reinterpret_cast<const char*>(index.out.data()),std::streamsize(index.out.size()));
    out.close();
    }
  };

template<class Write,class Verify>
void publish(const fs::path& file,Write write,Verify verify) {
  require(!fs::exists(file),"destination already exists");
  auto staging=file;
  staging+=".tmp";
  require(fs::create_directories(staging),"staging directory exists");
  const auto next=staging/"archive";
  try {
    write(next);
    verify(next);
    fs::rename(next,file);
    }
  catch(...) {
    std::error_code ec;
    fs::remove(next,ec);
    fs::remove(staging,ec);
    throw;
    }
  std::error_code ec;
  fs::remove(staging,ec);
  }

Bytes readRange(std::ifstream& in,uint64_t offset,uint32_t size,uint32_t expected,
                const std::atomic_bool* cancelled,const char* why,std::mutex* cursor=nullptr) {
  require(size<=MaxBlock,why);
  Bytes bytes(size);
  uint32_t hash=0;
  for(size_t pos=0;pos<size;) {
    if(cancelled && cancelled->load(std::memory_order_relaxed)) return {};
    const size_t n=std::min<size_t>(64*1024,size-pos);
    {
    std::unique_lock<std::mutex> lock;
    if(cursor) lock=std::unique_lock(*cursor);
    in.clear();
    in.seekg(std::streamoff(offset+pos));
    in.read(reinterpret_cast<char*>(bytes.data()+pos),std::streamsize(n));
    require(bool(in),why);
    }
    hash=worldChunkCrc32(bytes.data()+pos,n,hash);
    pos+=n;
    }
  require(hash==expected,why);
  return bytes;
  }

}

// Keep a single handle to one generation. Only seek/read is serialized.
struct Catalogue::Archive {
  std::ifstream file;
  std::mutex cursor;
  uint64_t end=0;

  Bytes open(const fs::path& path,uint32_t magic,std::string_view key) {
    require(validKey(key),"invalid fingerprint");
    file.rdbuf()->pubsetbuf(nullptr,0); // Do not read ahead into unrelated payloads.
    file.open(path,std::ios::binary|std::ios::ate);
    const auto length=std::streamoff(file.tellg());
    require(length>=std::streamoff(FooterSize),"truncated footer");
    std::array<uint8_t,FooterSize> footer{};
    file.seekg(length-std::streamoff(FooterSize));
    file.read(reinterpret_cast<char*>(footer.data()),FooterSize);
    require(file && wcb::le32(footer.data())==magic,"unsupported version");
    const auto size=wcb::le32(footer.data()+4);
    require(size>=KeySize+8 && size<=MaxIndex && uint64_t(size)+FooterSize<=uint64_t(length),"invalid index length");
    end=uint64_t(length)-FooterSize-size;
    Bytes index(size);
    file.seekg(std::streamoff(end));
    file.read(reinterpret_cast<char*>(index.data()),size);
    require(file && crc(index)==wcb::le32(footer.data()+8),"index CRC mismatch");
    require(wcb::le32(index.data())==wcb::ByteOrder && std::equal(key.begin(),key.end(),index.begin()+4),"wrong base or byte order");
    return index;
    }

  uint64_t range(const uint8_t* data,uint32_t size,uint64_t& next) const {
    const auto offset=wcb::le64(data);
    require(offset==next && size && size<=MaxBlock && size<=end-next &&
            wcb::le32(data+8)==size,"invalid record range");
    next+=size;
    return offset;
    }
  };

Bytes Catalogue::pageBytes(const Page& page) const {
  if(!inlinePages.empty()) {
    const auto bytes=View(inlinePages).subspan(size_t(page.offset),page.size);
    return {bytes.begin(),bytes.end()};
    }
  constexpr auto why="bad placement page";
  if(archive) return readRange(archive->file,page.offset,page.size,page.checksum,nullptr,why,&archive->cursor);
  std::ifstream file(root/"pages.bin",std::ios::binary);
  return readRange(file,page.offset,page.size,page.checksum,nullptr,why);
  }

Bytes Catalogue::blockBytes(const Block& part,const std::atomic_bool* cancelled) const {
  const auto it=layers.find(size_t(&part-directory.data()));
  const auto& owner=it==layers.end() ? archive : it->second.file;
  if(owner) return readRange(owner->file,part.offset,part.size,part.checksum,cancelled,"bad block",&owner->cursor);
  std::ifstream file(root/blockFile(part.kind),std::ios::binary);
  return readRange(file,part.offset,part.size,part.checksum,cancelled,"bad block");
  }

void Catalogue::verify() const {
  for(const auto& page:locations) details(page.cell);
  for(const auto& part:directory) read(part.kind,part.cell);
  }

void Catalogue::pack(const fs::path& file,const WorldChunkManifest& world,std::string_view fingerprint) const {
  require(layers.empty(),"cannot repack applied layers");
  publish(file,[&](const auto& next) {
    Writer writer(next,fingerprint);
    const auto index=indexBytes();
    require(index.size()<=MaxIndex,"WENT index too large");
    writer.index.u32(uint32_t(index.size()));
    writer.index.out.insert(writer.index.out.end(),index.begin(),index.end());
    for(const auto& page:locations) writer.append(pageBytes(page));
    for(const auto& part:directory) writer.append(blockBytes(part,nullptr));
    writer.finish(ArchiveMagic);
    },[&](const auto& next) {openArchive(next,world,fingerprint).verify();});
  }

Catalogue Catalogue::openArchive(const fs::path& file,const WorldChunkManifest& world,std::string_view fingerprint) {
  auto owner=std::make_shared<Archive>();
  const auto bytes=owner->open(file,ArchiveMagic,fingerprint);
  const auto size=wcb::le32(bytes.data()+4+KeySize);
  auto ranges=View(bytes).subspan(8+KeySize);
  require(size<=ranges.size(),"bad WENT size");
  auto result=decode(file,world,ranges.first(size),true);
  result.archive=owner;
  ranges=ranges.subspan(size);
  require(ranges.size()==RangeSize*(result.locations.size()+result.directory.size()),"wrong range count");
  uint64_t next=0;
  const auto bind=[&](auto& entry) {
    entry.offset=owner->range(ranges.data(),entry.size,next);
    ranges=ranges.subspan(RangeSize);
    };
  for(auto& page:result.locations) bind(page);
  for(auto& part:result.directory) bind(part);
  require(next==owner->end,"unexpected payload");
  return result;
  }

// A layer addresses a slot in the exact canonical base directory. The directory
// digest binds (kind, cell), ordered owners, defaults and original block CRCs.
void Catalogue::writeLayer(const fs::path& file,const Catalogue& replacement) const {
  require(layers.empty(),"layers must target the original catalogue");
  require(rows.size()==replacement.rows.size() && locations.size()==replacement.locations.size() &&
          directory.size()==replacement.directory.size(),"different placement set");
  auto normalized=replacement;
  for(size_t i=0;i<directory.size();++i) {
    normalized.directory[i].size=directory[i].size;
    normalized.directory[i].checksum=directory[i].checksum;
    }
  const auto base=indexBytes();
  require(normalized.indexBytes()==base,"different owners, placement or defaults");
  publish(file,[&](const auto& next) {
    Writer writer(next,digest(base));
    const auto at=writer.index.out.size();
    writer.index.u32(0);
    uint32_t changed=0;
    for(size_t i=0;i<directory.size();++i) {
      const auto& part=replacement.directory[i];
      auto bytes=replacement.blockBytes(part,nullptr);
      if(bytes==blockBytes(directory[i],nullptr)) continue;
      writer.index.u32(uint32_t(i));
      writer.index.u32(part.size);
      writer.index.u32(part.checksum);
      writer.append(bytes);
      ++changed;
      }
    require(changed!=0,"empty layer");
    writer.index.put32(at,changed);
    writer.finish(LayerMagic);
    },[&](const auto& next) {auto copy=*this;copy.applyLayer(next);});
  }

void Catalogue::applyLayer(const fs::path& file) {
  const auto binding=layerBase.empty() ? digest(indexBytes()) : layerBase;
  auto owner=std::make_shared<Archive>();
  const auto bytes=owner->open(file,LayerMagic,binding);
  const auto count=wcb::le32(bytes.data()+KeySize+4);
  require(count>0 && count<=directory.size() && uint64_t(count)*LayerEntrySize==bytes.size()-KeySize-8,
          "invalid layer size");
  auto staged=*this;
  uint64_t next=0;
  size_t previous=0;
  for(size_t i=0;i<count;++i) {
    const auto* record=bytes.data()+KeySize+8+i*LayerEntrySize;
    const auto slot=wcb::le32(record);
    require(slot<directory.size() && (!i || slot>previous),"unknown or duplicate layer block");
    previous=slot;
    auto& part=staged.directory[slot];
    // Compare each override with the immutable base, including when a later
    // package supersedes an earlier block and restores some of its owners.
    if(auto it=staged.layers.find(slot);it!=staged.layers.end()) {
      part=std::move(it->second.original);
      staged.layers.erase(it);
      }
    const auto original=staged.read(part.kind,part.cell);
    auto& layer=staged.layers[slot];
    layer.original=part;
    layer.file=owner;
    part.size=wcb::le32(record+4);
    part.checksum=wcb::le32(record+8);
    part.offset=owner->range(record+12,part.size,next);
    const auto entries=staged.read(part.kind,part.cell);
    for(size_t j=0;j<entries.size();++j)
      if(entries[j].value!=original[j].value) layer.changed.push_back(entries[j].entity);
    }
  require(next==owner->end,"unexpected layer payload");
  staged.layerBase=binding;
  *this=std::move(staged);
  }

bool Catalogue::overridden(Kind kind,uint32_t owner) const {
  if(layers.empty()) return false;
  const auto* part=block(kind,rows.at(owner).cell);
  if(!part) return false;
  auto it=layers.find(size_t(part-directory.data()));
  return it!=layers.end() && std::binary_search(it->second.changed.begin(),it->second.changed.end(),owner);
  }

// SDK placement order and world-space transforms come from the public input.
// Resolve typed values by stable ID before installing the scene.
void Catalogue::applyTo(std::span<Placement> placements) const {
  require(placements.size()==rows.size(),"stale SDK catalogue");
  std::vector<Placement*> targets(rows.size());
  for(auto& p:placements) {
    const auto* row=find(p.key);
    require(row,"unknown SDK placement");
    auto& target=targets[size_t(row-rows.data())];
    require(!target,"duplicate SDK placement");
    target=&p;
    }
  for(const auto& part:directory)
    for(auto& entry:read(part.kind,part.cell)) {
      auto& parts=targets[entry.entity]->components;
      const auto it=std::find_if(parts.begin(),parts.end(),[&](const auto& c){return c.index()==entry.value.index();});
      require(it!=parts.end() && (*it==entry.value || overridden(part.kind,entry.entity)),"stale SDK component");
      *it=std::move(entry.value);
      }
  }
}

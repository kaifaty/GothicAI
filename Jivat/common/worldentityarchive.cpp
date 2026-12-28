#include "worldentities.h"

#include "sha256.h"
#include "worldchunkbinary.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

// A published file can be replaced while the previous world is retiring.
// Never evict and reopen by name: a handle pins exactly one generation.
constexpr uint64_t MaxHandles=128;
std::atomic_uint64_t handles{0};

class RangeFile {
  public:
    RangeFile()=default;
    RangeFile(const RangeFile&)=delete;
    RangeFile& operator=(const RangeFile&)=delete;
    ~RangeFile() {
#ifdef _WIN32
      if(file==INVALID_HANDLE_VALUE) return;
      ::CloseHandle(file);
#else
      if(file<0) return;
      ::close(file);
#endif
      --handles;
      }

    void open(const fs::path& path) {
      auto used=handles.load();
      do {
        require(used<MaxHandles,"open file limit exceeded");
        } while(!handles.compare_exchange_weak(used,used+1));
#ifdef _WIN32
      file=::CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
      if(file==INVALID_HANDLE_VALUE) {
        const auto error=::GetLastError();
        --handles;
        throw std::system_error(int(error),std::system_category(),"open component file");
        }
#else
      file=::open(path.c_str(),O_RDONLY|O_CLOEXEC);
      if(file<0) {
        const int error=errno;
        --handles;
        throw std::system_error(error,std::generic_category(),"open component file");
        }
#endif
      }

    uint64_t size() const {
#ifdef _WIN32
      LARGE_INTEGER length{};
      require(::GetFileSizeEx(file,&length) && length.QuadPart>=0,"cannot size file");
      return uint64_t(length.QuadPart);
#else
      struct stat info{};
      require(::fstat(file,&info)==0 && info.st_size>=0,"cannot size file");
      return uint64_t(info.st_size);
#endif
      }

    // A short read is a failed range. Keep its actual byte count for diagnostics.
    bool readAt(uint64_t offset,std::span<uint8_t> dst,uint64_t& reads,uint64_t& bytes) const {
#ifdef _WIN32
      OVERLAPPED op{};
      op.Offset=DWORD(offset);
      op.OffsetHigh=DWORD(offset>>32);
      op.hEvent=::CreateEventW(nullptr,TRUE,FALSE,nullptr);
      if(!op.hEvent) return false;
      DWORD n=0;
      ++reads;
      const bool started=::ReadFile(file,dst.data(),DWORD(dst.size()),nullptr,&op) || ::GetLastError()==ERROR_IO_PENDING;
      const bool ok=started && ::GetOverlappedResult(file,&op,&n,TRUE);
      ::CloseHandle(op.hEvent);
      if(!ok) return false;
#else
      ssize_t n=0;
      do {
        ++reads;
        n=::pread(file,dst.data(),dst.size(),off_t(offset));
        } while(n<0 && errno==EINTR);
      if(n<0) return false;
#endif
      bytes+=uint64_t(n);
      return size_t(n)==dst.size();
      }

  private:
#ifdef _WIN32
    HANDLE file=INVALID_HANDLE_VALUE;
#else
    int file=-1;
#endif
  };

Bytes readRange(const RangeFile& in,uint64_t offset,uint32_t size,uint32_t expected,
                const std::atomic_bool* cancelled,const char* why) {
  require(size<=MaxBlock,why);
  Bytes bytes(size);
  uint32_t hash=0;
  uint64_t reads=0,total=0;
  for(size_t pos=0;pos<size;) {
    if(cancelled && cancelled->load(std::memory_order_relaxed)) return {};
    const size_t n=std::min<size_t>(64*1024,size-pos);
    require(in.readAt(offset+pos,std::span(bytes).subspan(pos,n),reads,total),why);
    hash=worldChunkCrc32(bytes.data()+pos,n,hash);
    pos+=n;
    }
  require(hash==expected,why);
  return bytes;
  }

}

uint64_t Catalogue::openHandles() { return handles.load(); }

struct Catalogue::Archive {
  RangeFile file;
  uint64_t end=0;

  Bytes open(const fs::path& path,uint32_t magic,std::string_view key) {
    require(validKey(key),"invalid fingerprint");
    file.open(path);
    const auto length=file.size();
    require(length>=FooterSize,"truncated footer");
    std::array<uint8_t,FooterSize> footer{};
    uint64_t reads=0,total=0;
    require(file.readAt(length-FooterSize,footer,reads,total) && wcb::le32(footer.data())==magic,"unsupported version");
    const auto size=wcb::le32(footer.data()+4);
    require(size>=KeySize+8 && size<=MaxIndex && uint64_t(size)+FooterSize<=uint64_t(length),"invalid index length");
    end=uint64_t(length)-FooterSize-size;
    Bytes index(size);
    require(file.readAt(end,index,reads,total) && crc(index)==wcb::le32(footer.data()+8),"index CRC mismatch");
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
  if(archive) return readRange(archive->file,page.offset,page.size,page.checksum,nullptr,why);
  RangeFile file;
  file.open(root/"pages.bin");
  return readRange(file,page.offset,page.size,page.checksum,nullptr,why);
  }

const Catalogue::Archive* Catalogue::ownerOf(const Block& part) const {
  const auto it=layers.find(size_t(&part-directory.data()));
  return it==layers.end() ? archive.get() : it->second.file.get();
  }

Bytes Catalogue::blockBytes(const Block& part,const std::atomic_bool* cancelled) const {
  if(auto* owner=ownerOf(part)) return readRange(owner->file,part.offset,part.size,part.checksum,cancelled,"bad block");
  RangeFile file;
  file.open(root/blockFile(part.kind));
  return readRange(file,part.offset,part.size,part.checksum,cancelled,"bad block");
  }

bool Catalogue::adjacent(const Block& left,const Block& right) const {
  if(left.offset+left.size!=right.offset || block(left.kind,left.cell)!=&left ||
     block(right.kind,right.cell)!=&right) return false;
  const auto* file=ownerOf(left);
  return file==ownerOf(right) && (file || left.kind==right.kind);
  }

void Catalogue::readBatch(std::span<ReadPart> parts,std::span<uint8_t> buffer,uint64_t& reads,uint64_t& bytes) const {
  const auto stopped=[](const ReadPart& p) {
    return p.cancelled && p.cancelled->load(std::memory_order_relaxed);
    };
  const Block* previous=nullptr;
  size_t available=buffer.size();
  for(auto& part:parts) {
    require(part.block && part.entries && part.error,"invalid read destination");
    const auto& b=*part.block;
    require(previous ? adjacent(*previous,b) : block(b.kind,b.cell)==&b,"invalid block sequence");
    require(b.size<=MaxBlock && b.size<=available,"invalid batch length");
    available-=b.size;
    previous=&b;
    part.transferred=0;
    part.entries->clear();
    part.error->clear();
    }

  // Recheck cancellation after dispatch. A withdrawn middle range splits
  // the transfer, while its neighbours still get independent CRC checks.
  RangeFile loose;
  const RangeFile* file=nullptr;
  while(!parts.empty()) {
    if(stopped(parts.front())) {
      parts=parts.subspan(1);
      continue;
      }
    const Block& first=*parts.front().block;
    if(!file) {
      if(auto* owner=ownerOf(first)) file=&owner->file;
      else {
        loose.open(root/blockFile(first.kind));
        file=&loose;
        }
      }
    size_t count=1,length=first.size;
    while(count<parts.size() && !stopped(parts[count]))
      length+=parts[count++].block->size;
    const auto group=parts.first(count);
    parts=parts.subspan(count);
    const auto before=bytes;
    size_t pos=0;
    while(pos<length) {
      if(pos && std::all_of(group.begin(),group.end(),stopped)) break;
      const auto n=std::min<size_t>(length-pos,1024*1024);
      if(!file->readAt(first.offset+pos,buffer.subspan(pos,n),reads,bytes)) break;
      pos+=n;
      }
    auto received=bytes-before;
    for(auto& part:group) {
      const Block& b=*part.block;
      part.transferred=std::min<uint64_t>(received,b.size);
      received-=part.transferred;
      if(stopped(part)) continue;
      try {
        require(part.transferred==b.size,"bad block: short range read");
        const auto data=buffer.subspan(size_t(b.offset-first.offset),b.size);
        uint32_t hash=0;
        for(size_t i=0;i<data.size() && !stopped(part);i+=64*1024)
          hash=worldChunkCrc32(data.data()+i,std::min<size_t>(64*1024,data.size()-i),hash);
        if(stopped(part)) continue;
        require(hash==b.checksum,"bad block: CRC mismatch");
        *part.entries=decodeBlock(b,data,part.cancelled);
        }
      catch(const std::exception& e) { *part.error=e.what(); }
      }
    }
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

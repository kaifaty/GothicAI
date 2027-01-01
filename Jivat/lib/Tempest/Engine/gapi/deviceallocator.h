#pragma once

#include <cstdint>
#include <forward_list>
#include <mutex>
#include <algorithm>

namespace Tempest {
namespace Detail {

template<class MemoryProvider>
class DeviceAllocator {
  struct Page;
  struct Block;
  public:
    enum {
      DEFAULT_PAGE_SIZE=128*1024*1024
      };
    using Memory=typename MemoryProvider::DeviceMemory;
    static const constexpr Memory null=Memory{};

    explicit DeviceAllocator(MemoryProvider& device):device(device){}

    DeviceAllocator(const DeviceAllocator&)=delete;

    ~DeviceAllocator(){
      for(auto& i:pages)
        device.free(i.memory,i.allSize,i.typeId);
      }

    struct Allocation {
      Page*  page  =nullptr;
      size_t offset=0,size=0;
      };

    Allocation alloc(size_t size, size_t align, uint32_t heapId, uint32_t typeId, bool hostVisible,
                     uint32_t pageSize=0, bool oldestFirst=false) {
      std::lock_guard<std::mutex> guard(sync);
      for(auto& i:pages){
        if(i.heapId==heapId && i.allocated+size<=i.allSize){
          auto ret=i.alloc(size,align,device);
          if(ret.page!=nullptr)
            return ret;
          }
        }
      return rawAlloc(size,align,heapId,typeId,hostVisible,pageSize==0 ? defPageSize : pageSize,oldestFirst);
      }

    void free(const Allocation& a){
      std::lock_guard<std::mutex> guard(sync);
      a.page->free(a);
      if(a.page->allocated==0 && !keepEmpty){
        device.free(a.page->memory,a.page->allSize,a.page->typeId);
        pages.remove(*a.page);
        }
      }

    Allocation dedicatedAlloc(size_t size, size_t align, uint32_t heapId, uint32_t typeId, bool hostVisible) {
      std::lock_guard<std::mutex> guard(sync);
      return rawAlloc(size,align,heapId,typeId,hostVisible,0);
      }

    // Bytes held but not allocated, as add(typeId, bytes): the free space in each page, then what the provider keeps
    // outside the pages (provider.held(add): a freed page it holds for reuse). Under the allocator's lock.
    template<class F>
    void unused(F add) {
      std::lock_guard<std::mutex> guard(sync);
      for(auto& i:pages)
        add(i.typeId,uint64_t(i.allSize-i.allocated));
      device.held(add);
      }

    // With `keep` a page that became empty waits for the next allocation instead of going back to the driver.
    // Without it the empty pages go back now, and the others when they become empty.
    void setKeepEmpty(bool keep) {
      std::lock_guard<std::mutex> guard(sync);
      keepEmpty = keep;
      if(keep)
        return;
      pages.remove_if([this](Page& p) {
        if(p.allocated!=0)
          return false;
        device.free(p.memory,p.allSize,p.typeId);
        return true;
        });
      }

    struct Usage {
      size_t pages=0;
      size_t held=0, used=0; // bytes
      };
    Usage usage() {
      std::lock_guard<std::mutex> guard(sync);
      Usage u;
      for(auto& i:pages) {
        ++u.pages;
        u.held += i.allSize;
        u.used += i.allocated;
        }
      return u;
      }

    void setDefaultPageSize(uint32_t sz) {
      defPageSize = sz;
      }

  private:
    Allocation rawAlloc(size_t size, size_t align, uint32_t heapId, uint32_t typeId, bool hostVisible, uint32_t minPageSize, bool oldestFirst=false){
      const uint32_t pgSize = std::max(minPageSize,uint32_t(size));
      Page pg(pgSize);
      pg.memory      = device.alloc(pg.allSize,typeId);
      pg.typeId      = typeId;
      pg.heapId      = heapId;
      pg.hostVisible = hostVisible;
      if(pg.memory==null)
        return Allocation();
      // Append only on a miss. First fit then fills holes in older pages
      // before splitting the contiguous space in the newest page.
      auto pos = pages.before_begin();
      if(oldestFirst)
        for(auto it=pages.begin(); it!=pages.end(); ++it)
          pos = it;
      try {
        pos = pages.insert_after(pos,std::move(pg));
        }
      catch(...){
        device.free(pg.memory,pg.allSize,pg.typeId);
        throw;
        }
      return pos->alloc(size,align,device);
      }

    void       freeDevMemory(Memory mem){
      return device.free(mem);
      }

    MemoryProvider&         device;
    std::mutex              sync;
    std::forward_list<Page> pages;
    uint32_t                defPageSize = DEFAULT_PAGE_SIZE;
    bool                    keepEmpty   = false;
  };

template<class MemoryProvider>
struct DeviceAllocator<MemoryProvider>::Block {
  Block*   next  =nullptr;
  uint32_t size  =0;
  uint32_t offset=0;
  };

template<class MemoryProvider>
struct DeviceAllocator<MemoryProvider>::Page : Block {
  using    Block::next;
  using    Block::size;
  using    Block::offset;

  Memory     memory = null;
  std::mutex mmapSync;
  uint32_t   typeId      = 0;
  uint32_t   heapId      = 0;
  uint32_t   allSize     = 0;
  uint32_t   allocated   = 0;
  bool       hostVisible = false;

  Page(uint32_t sz) noexcept {
    size   =sz;
    allSize=sz;
    }

  Page(Page&& p) noexcept {
    std::swap(next,p.next);
    size  =p.size;
    offset=p.offset;
    std::swap(memory,p.memory);
    typeId      = p.typeId;
    heapId      = p.heapId;
    allSize     = p.allSize;
    hostVisible = p.hostVisible;
    }

  ~Page(){
    Block* b=next;
    while(b!=nullptr){
      Block* p=b->next;
      delete b;
      b=p;
      }
    }

  Page& operator=(Page&& p) noexcept {
    std::swap(next,p.next);
    size  =p.size;
    offset=p.offset;
    std::swap(memory,p.memory);
    typeId      = p.typeId;
    heapId      = p.heapId;
    allSize     = p.allSize;
    hostVisible = p.hostVisible;
    return *this;
    }

  bool operator==(const Page& other) const noexcept {
    return memory==other.memory;
    }

  Allocation alloc(size_t size,size_t align,MemoryProvider& /*prov*/) noexcept {
    Block* b = this;

    while(b!=nullptr) {
      if(size<=b->size) {
        size_t padding = b->offset%align;
        if(padding==0 && size==b->size) {
          return alloc(*b,size);
          }
        if(padding==0) {
          return alloc(*b,size);
          }

        padding = align-padding;
        // the padding stays a free block, also when the rest is taken whole
        if(size+padding<=b->size){
          Block* bp = new(std::nothrow) Block();
          if(bp!=nullptr) {
            bp->next=b->next;
            b->next =bp;

            bp->size  =uint32_t(b->size-padding);
            bp->offset=uint32_t(b->offset+padding);
            b->size   =uint32_t(padding);

            return alloc(*bp,size);
            }
          }
        }
      b = b->next;
      }
    return Allocation{};
    }

  Allocation alloc(Block& b, size_t size) noexcept {
    Allocation a;
    a.offset=b.offset;
    a.page  =this;
    a.size  =size;

    b.offset +=uint32_t(size);
    b.size   -=uint32_t(size);
    allocated+=uint32_t(size);
    return a;
    }

  void free(const Allocation& a) noexcept {
    allocated -= uint32_t(a.size);

    Block* b=this;
    while(b!=nullptr && (b->offset+b->size)<a.offset)
      b=b->next;

    if(b->offset+b->size==a.offset){
      b->size+=uint32_t(a.size);
      mergeWithNext(b);
      return;
      }
    if(b->offset==a.offset+a.size){
      b->offset=uint32_t(a.offset);
      b->size +=uint32_t(a.size);
      return;
      }

    Block* r=new(std::nothrow) Block();
    if(r==nullptr)
      return; // no error, but sort of leak in Page
    *r=*b;
    b->next  =r;
    b->size  =uint32_t(a.size);
    b->offset=uint32_t(a.offset);
    }

  void mergeWithNext(Block* b) noexcept {
    while(b->next!=nullptr){
      if(b->offset+b->size==b->next->offset){
        auto rm=b->next;
        b->size+=b->next->size;
        b->next=b->next->next;
        delete rm;
        } else {
        return;
        }
      }
    }
  };
}}


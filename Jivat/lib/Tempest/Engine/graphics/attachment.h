#pragma once

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/Swapchain>
#include <Tempest/Texture2d>
#include <Tempest/Except>

namespace Tempest {

template<class T> T textureCast(Attachment& s);
template<class T> T textureCast(const Attachment& s);

class TransientHeap final {
  public:
    TransientHeap()=default;
    TransientHeap(TransientHeap&&)=default;
    ~TransientHeap()=default;
    TransientHeap& operator=(TransientHeap&&)=default;

    bool     isEmpty()       const { return impl.handler==nullptr; }
    size_t   byteSize()      const { return impl.handler ? impl.handler->byteSize() : 0; }
    uint32_t memoryTypeBit() const { return impl.handler ? impl.handler->memoryTypeBit() : 0; }

  private:
    explicit TransientHeap(AbstractGraphicsApi::PTransientHeap&& h):impl(std::move(h)) {}

    AbstractGraphicsApi::PTransientHeap impl;

  friend class Tempest::Device;
  };

class Attachment final {
  public:
    Attachment()=default;
    Attachment(Attachment&&)=default;
    ~Attachment()=default;
    Attachment& operator=(Attachment&&)=default;

    int              w() const;
    int              h() const;
    Size             size() const;
    bool             isEmpty() const;

  private:
    Attachment(Texture2d&& t):tImpl(std::move(t)){}
    Attachment(AbstractGraphicsApi::Swapchain* sw, uint32_t id);

    struct SwImage {
      AbstractGraphicsApi::Swapchain* swapchain = nullptr;
      uint32_t                        id        = 0;
      };
    Texture2d tImpl;
    SwImage   sImpl;

  friend class Tempest::Device;
  friend class Tempest::Swapchain;
  friend class Encoder<Tempest::CommandBuffer>;

  template<class T> friend T textureCast(Attachment& a);
  template<class T> friend T textureCast(const Attachment& a);
  };

template<>
inline Texture2d& textureCast<Texture2d&>(Attachment& a) {
  if(a.sImpl.swapchain)
    throw BadTextureCastException("Cannot cast swapchain image to Texture2d");
  return a.tImpl;
  }

template<>
inline const Texture2d& textureCast<const Texture2d&>(Attachment& a) {
  if(a.sImpl.swapchain)
    throw BadTextureCastException("Cannot cast swapchain image to Texture2d");
  return a.tImpl;
  }

template<>
inline const Texture2d& textureCast<const Texture2d&>(const Attachment& a) {
  if(a.sImpl.swapchain)
    throw BadTextureCastException("Cannot cast swapchain image to Texture2d");
  return a.tImpl;
  }
}

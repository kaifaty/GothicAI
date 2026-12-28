#pragma once

#include <Tempest/AbstractGraphicsApi>
#include <Metal/Metal.hpp>
#include "nsptr.h"
#include "utility/spinlock.h"
#include <mutex>

namespace Tempest {
namespace Detail {

class MtDevice;
class MtTransientHeap;
struct MtFence;

class MtTexture : public Tempest::AbstractGraphicsApi::Texture {
  public:
    MtTexture(MtDevice &d,
              const uint32_t w, const uint32_t h, const uint32_t depth, uint32_t mips, TextureFormat frm, bool storageTex);
    MtTexture(MtDevice &d, MtTransientHeap& heap, size_t offset,
              const uint32_t w, const uint32_t h, TextureFormat frm);
    MtTexture(MtDevice &d, const Pixmap& pm, uint32_t mips, TextureFormat frm, bool wait = true);
    ~MtTexture();

    static AbstractGraphicsApi::AttachmentMemReq attachmentMemReq(MtDevice& d, TextureFormat frm,
                                                                  uint32_t w, uint32_t h);

    NonUniqResId syncId() const override { return NonUniqResId::I_None; }
    uint32_t     mipCount() const override;
    bool         uploadReady() override;

    void     readPixels(Pixmap& out, TextureFormat frm,
                        const uint32_t w, const uint32_t h, uint32_t mip);
    uint32_t bitCount();

    MTL::Texture&       view(ComponentMapping m, uint32_t mipLevel);

    MtDevice&                             dev;
    AbstractGraphicsApi::PTransientHeap   heapOwner;
    NsPtr<MTL::Buffer>                    linearMem;
    NsPtr<MTL::Texture>                   impl;
    const uint32_t      mipCnt = 0;

  private:
    void createCompressedTexture(MTL::Texture& val, const Pixmap& p, TextureFormat frm, uint32_t mipCnt);
    void createRegularTexture(MTL::Texture& val, const Pixmap& p);

    NsPtr<MTL::Texture>  alloc(TextureFormat frm, const uint32_t w, const uint32_t h, const uint32_t d,
                               const uint32_t mips,
                               MTL::StorageMode smode, MTL::TextureUsage umode,
                               std::unique_lock<std::mutex>* uploadGuard = nullptr);

    struct View {
      ComponentMapping    m;
      uint32_t            mip = uint32_t(0);
      NsPtr<MTL::Texture> v;
      };
    std::shared_ptr<MtFence> uploadFence;
    Detail::SpinLock  syncViews;
    std::vector<View> extViews;
  };

}
}

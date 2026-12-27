#pragma once

#if defined(TEMPEST_BUILD_DLSS)

#include <Tempest/AbstractGraphicsApi>
#include "vulkan_sdk.h"

#include <memory>
#include <vector>

namespace Tempest {
namespace Detail {

class VDevice;
class VTexture;
class VCommandBuffer;

// NVIDIA DLSS Super Resolution behind Encoder::upscaleTemporal. The only file that knows the NGX SDK is vdlss.cpp.
// The SDK is proprietary: cmake/Dlss.cmake downloads it into the build directory, it never enters the repository.
// OPENGOTHIC_DLSS=0 leaves NGX unloaded, OPENGOTHIC_DLSS_LOG=1 sends its own messages to the log.
class VDlss {
  public:
    // What NGX wants enabled, out of what the system has. Nothing on a system without NVIDIA's driver.
    static void instanceExtensions(const std::vector<VkExtensionProperties>& available, std::vector<const char*>& ext);
    static bool deviceExtensions  (VkInstance instance, VkPhysicalDevice pdev,
                                   const std::vector<VkExtensionProperties>& available, std::vector<const char*>& ext);

    // null where DLSS cannot run: the reason is in the log
    static std::unique_ptr<VDlss> create(VDevice& device);
    ~VDlss();

    // Records the upscale; the inputs are in their default layout with their writes visible to compute, and so are
    // they after it. False if NGX refused: `dst` is untouched then.
    // Leaves foreign pipelines and descriptors bound on `cmd`.
    TemporalRange range(Size output, TemporalMode mode);
    bool evaluate(VCommandBuffer& encoder, VkCommandBuffer cmd, VTexture& color, VTexture& depth, VTexture& motion, VTexture& dst,
                  const TemporalUpscaleDesc& desc);

  private:
    struct Impl;
    explicit VDlss(std::unique_ptr<Impl>&& impl);

    std::unique_ptr<Impl> impl;
  };

}}

#endif

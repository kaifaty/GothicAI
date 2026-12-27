#if defined(TEMPEST_BUILD_VULKAN) && defined(TEMPEST_BUILD_DLSS)

#include "vdlss.h"

#include "vdevice.h"
#include "vcommandbuffer.h"
#include "vtexture.h"

#include <Tempest/Log>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_params.h>
#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers_vk.h>

using namespace Tempest;
using namespace Tempest::Detail;

namespace {

// NGX wants an identifier of the project, any GUID that stays the same
constexpr const char* ProjectId     = "8d2f6c1e-5b7a-4e39-9c40-6f1a7be2d953";
constexpr const char* EngineVersion = "1.0";

bool envFlag(const char* name, bool def) {
  const char* v = std::getenv(name);
  if(v==nullptr || *v=='\0')
    return def;
  return std::string_view(v)!="0";
  }

bool enabled() {
  static const bool on = envFlag("OPENGOTHIC_DLSS",true);
  return on;
  }

std::string resultName(NVSDK_NGX_Result r) {
  // the names are ASCII
  std::string ret;
  if(const wchar_t* w = GetNGXResultAsString(r))
    for(; *w!=L'\0'; ++w)
      ret.push_back(*w<128 ? char(*w) : '?');
  return ret;
  }

void NVSDK_CONV ngxLog(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {
  static const bool on = envFlag("OPENGOTHIC_DLSS_LOG",false);
  if(!on || message==nullptr)
    return;
  std::string_view m = message;
  while(!m.empty() && (m.back()=='\n' || m.back()=='\r'))
    m.remove_suffix(1);
  Log::i("ngx: ", std::string(m));
  }

std::filesystem::path executableDir() {
  std::error_code ec;
#if defined(_WIN32)
  std::wstring buf(32768,L'\0');
  const DWORD  len = GetModuleFileNameW(nullptr,buf.data(),DWORD(buf.size()));
  buf.resize(len);
  return std::filesystem::path(buf).parent_path();
#else
  return std::filesystem::read_symlink("/proc/self/exe",ec).parent_path();
#endif
  }

// What every NGX entry point is told about the application; NGX keeps the pointers
struct AppInfo {
  AppInfo() {
    std::error_code ec;
    libDir = executableDir().wstring();
    // NGX requires a writable directory, though with the callback as the only sink it logs nothing there
    auto dir = std::filesystem::temp_directory_path(ec)/"tempest-ngx";
    std::filesystem::create_directories(dir,ec);
    dataDir = dir.wstring();

    paths[0]                                    = libDir.c_str();
    common.PathListInfo.Path                    = paths;
    common.PathListInfo.Length                  = 1;
    common.LoggingInfo.LoggingCallback          = ngxLog;
    common.LoggingInfo.MinimumLoggingLevel      = NVSDK_NGX_LOGGING_LEVEL_ON;
    common.LoggingInfo.DisableOtherLoggingSinks = true;

    discovery.SDKVersion                          = NVSDK_NGX_Version_API;
    discovery.FeatureID                           = NVSDK_NGX_Feature_SuperSampling;
    discovery.Identifier.IdentifierType           = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    discovery.Identifier.v.ProjectDesc.ProjectId  = ProjectId;
    discovery.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM;
    discovery.Identifier.v.ProjectDesc.EngineVersion = EngineVersion;
    discovery.ApplicationDataPath                 = dataDir.c_str();
    discovery.FeatureInfo                         = &common;
    }

  static const AppInfo& inst() {
    static const AppInfo info;
    return info;
    }

  std::wstring                   libDir, dataDir;
  const wchar_t*                 paths[1]  = {};
  NVSDK_NGX_FeatureCommonInfo    common    = {};
  NVSDK_NGX_FeatureDiscoveryInfo discovery = {};
  };

bool contains(const std::vector<const char*>& list, const char* name) {
  return std::any_of(list.begin(),list.end(),[&](const char* i) { return std::strcmp(i,name)==0; });
  }

// Adds what is wanted and present; false when something is missing
bool addExtensions(const VkExtensionProperties* want, uint32_t count,
                   const std::vector<VkExtensionProperties>& available, std::vector<const char*>& ext) {
  bool all = true;
  for(uint32_t i=0; i<count; ++i) {
    const char* name = want[i].extensionName;
    if(contains(ext,name))
      continue;
    // the two generations of one extension exclude each other, and NGX takes either
    if(std::strcmp(name,VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)==0 &&
       contains(ext,VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME))
      continue;
    auto it = std::find_if(available.begin(),available.end(),[&](const VkExtensionProperties& p) {
      return std::strcmp(p.extensionName,name)==0;
      });
    if(it==available.end()) {
      Log::i("dlss: the driver has no ", name);
      all = false;
      continue;
      }
    ext.push_back(it->extensionName); // the caller's list outlives the creation of the instance or device
    }
  return all;
  }

unsigned renderPreset() {
  // K: the transformer model NVIDIA defaults to for Quality and Balanced; its L and M are tuned for RTX 40 and newer.
  // OPENGOTHIC_DLSS_PRESET=J..M picks another, =0 leaves the choice to the library
  static const unsigned preset = [] {
    const char* e = std::getenv("OPENGOTHIC_DLSS_PRESET");
    if(e==nullptr || *e=='\0')
      return unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_K);
    if(*e>='J' && *e<='M')
      return unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_J) + unsigned(*e-'J');
    return unsigned(NVSDK_NGX_DLSS_Hint_Render_Preset_Default);
    }();
  return preset;
  }

struct Mode {
  NVSDK_NGX_PerfQuality_Value value;
  const char*                 name;
  TemporalMode               key;
  };

constexpr Mode modes[] = {
  {NVSDK_NGX_PerfQuality_Value_DLAA,             "dlaa", TemporalMode::Native},
  {NVSDK_NGX_PerfQuality_Value_MaxQuality,       "quality", TemporalMode::Quality},
  {NVSDK_NGX_PerfQuality_Value_Balanced,         "balanced", TemporalMode::Balanced},
  {NVSDK_NGX_PerfQuality_Value_MaxPerf,          "performance", TemporalMode::Performance},
  {NVSDK_NGX_PerfQuality_Value_UltraPerformance, "ultra performance", TemporalMode::UltraPerformance},
  };

struct Extent {
  uint32_t w = 0, h = 0;
  bool operator == (const Extent&) const = default;
  bool fits(const Extent& in) const { return w<=in.w && h<=in.h; }
  };

}

struct VDlss::Impl {
  explicit Impl(VDevice& device):device(device) {}
  ~Impl();

  struct Feature {
    NVSDK_NGX_Handle* handle        = nullptr;
    TemporalMode      requested = TemporalMode::Auto;
    Extent            out, min, max;            // the inputs it takes without starting over: min..max
    bool              depthReversed = false;
    };

  bool init();
  bool range(const Extent& out, NVSDK_NGX_PerfQuality_Value mode, Extent& optimal, Extent& min, Extent& max);
  bool ensureFeature(TemporalMode requested, VkCommandBuffer cmd, const Extent& in, const Extent& maxIn, const Extent& out, bool depthReversed);
  void releaseFeature();
  bool failed(const char* what, NVSDK_NGX_Result r);

  VDevice&             device;
  std::mutex           sync;                 // NGX is not thread safe
  bool                 initialized = false;
  NVSDK_NGX_Parameter* params      = nullptr;
  Feature              feature;
  std::string          lastError;            // a failure repeats every frame, its message does not
  };

VDlss::Impl::~Impl() {
  // ~VDevice has waited for the GPU
  releaseFeature();
  if(params!=nullptr)
    NVSDK_NGX_VULKAN_DestroyParameters(params);
  if(initialized)
    NVSDK_NGX_VULKAN_Shutdown1(device.device.impl);
  }

bool VDlss::Impl::failed(const char* what, NVSDK_NGX_Result r) {
  auto msg = std::string(what)+": "+resultName(r);
  if(msg!=lastError)
    Log::e("dlss: ", msg);
  lastError = std::move(msg);
  return false;
  }

bool VDlss::Impl::init() {
  const auto& app = AppInfo::inst();
  auto r = NVSDK_NGX_VULKAN_Init_with_ProjectID(ProjectId,NVSDK_NGX_ENGINE_TYPE_CUSTOM,EngineVersion,app.dataDir.c_str(),
                                                device.instance,device.physicalDevice,device.device.impl,
                                                vkGetInstanceProcAddr,vkGetDeviceProcAddr,&app.common);
  if(NVSDK_NGX_FAILED(r))
    return failed("not available, init",r);
  initialized = true;

  r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&params);
  if(NVSDK_NGX_FAILED(r)) {
    params = nullptr;
    return failed("not available, capabilities",r);
    }

  int needsDriver = 0, available = 0;
  NVSDK_NGX_Parameter_GetI(params,NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver,&needsDriver);
  if(needsDriver!=0) {
    unsigned major = 0, minor = 0;
    NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor,&major);
    NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor,&minor);
    Log::e("dlss: not available, needs the driver ", major, ".", minor, " or newer");
    return false;
    }
  NVSDK_NGX_Parameter_GetI(params,NVSDK_NGX_Parameter_SuperSampling_Available,&available);
  if(available==0) {
    int why = 0;
    NVSDK_NGX_Parameter_GetI(params,NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult,&why);
    return failed("not available, super sampling",NVSDK_NGX_Result(why));
    }
  return true;
  }

bool VDlss::Impl::range(const Extent& out, NVSDK_NGX_PerfQuality_Value mode, Extent& optimal, Extent& min, Extent& max) {
  // NGX_DLSS_GET_OPTIMAL_SETTINGS of nvsdk_ngx_helpers.h, which would bring the D3D and CUDA headers in
  void* callback = nullptr;
  NVSDK_NGX_Parameter_GetVoidPointer(params,NVSDK_NGX_Parameter_DLSSOptimalSettingsCallback,&callback);
  if(callback==nullptr)
    return false;
  NVSDK_NGX_Parameter_SetUI(params,NVSDK_NGX_Parameter_Width, out.w);
  NVSDK_NGX_Parameter_SetUI(params,NVSDK_NGX_Parameter_Height,out.h);
  NVSDK_NGX_Parameter_SetI (params,NVSDK_NGX_Parameter_PerfQualityValue,mode);
  NVSDK_NGX_Parameter_SetI (params,NVSDK_NGX_Parameter_RTXValue,0);
  if(NVSDK_NGX_FAILED(PFN_NVSDK_NGX_DLSS_GetOptimalSettingsCallback(callback)(params)))
    return false;

  optimal = {};
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_OutWidth, &optimal.w);
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_OutHeight,&optimal.h);
  min = max = optimal;
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Width, &max.w);
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Height,&max.h);
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Width, &min.w);
  NVSDK_NGX_Parameter_GetUI(params,NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Height,&min.h);
  if(min.w==0 || min.h==0 || !min.fits(optimal) || !optimal.fits(max))
    min = max = optimal;
  return optimal.w>0 && optimal.h>0; // 0: the mode is switched off for this output
  }

void VDlss::Impl::releaseFeature() {
  if(feature.handle!=nullptr)
    NVSDK_NGX_VULKAN_ReleaseFeature(feature.handle);
  feature = Feature();
  }

TemporalRange VDevice::temporalRange(Size output, TemporalMode mode) {
  return dlss ? dlss->range(output,mode) : TemporalRange{};
  }

TemporalRange VDlss::range(Size output, TemporalMode mode) {
  std::lock_guard<std::mutex> guard(impl->sync);
  for(auto& m:modes) {
    if(m.key!=mode)
      continue;
    if(mode==TemporalMode::Native)
      return {output,output,output};
    const Extent out = {uint32_t(output.w),uint32_t(output.h)};
    Extent opt,lo,hi;
    if(!impl->range(out,m.value,opt,lo,hi) || !opt.fits(out))
      break;
    Log::i("dlss: requested ",m.name,", optimal ",opt.w,"x",opt.h,", range ",lo.w,"x",lo.h,"..",hi.w,"x",hi.h);
    return {{int(opt.w),int(opt.h)}, {int(lo.w),int(lo.h)}, {int(hi.w),int(hi.h)}};
    }
  return {};
  }

bool VDlss::Impl::ensureFeature(TemporalMode requested, VkCommandBuffer cmd, const Extent& in, const Extent& maxIn, const Extent& out,
                                bool depthReversed) {
  if(feature.handle!=nullptr && feature.out==out && feature.requested==requested && feature.depthReversed==depthReversed &&
     feature.min.fits(in) && in.fits(feature.max))
    return true;

  // The mode whose own size is the nearest to ours, among those that take all we may give it
  // DLAA has a fixed 1:1 input. Never let a dynamic resolution range select it.
  const Mode* mode = nullptr;
  Extent      min;
  uint32_t    best = uint32_t(-1);
  for(auto& m:modes) {
    if(requested!=TemporalMode::Auto && requested!=m.key)
      continue;
    if(m.value==NVSDK_NGX_PerfQuality_Value_DLAA) {
      if(in==out && maxIn==out) {
        mode = &m;
        min  = out;
        break;
        }
      continue;
      }
    Extent optimal, lo, hi;
    if(!range(out,m.value,optimal,lo,hi) || !lo.fits(in) || !maxIn.fits(hi))
      continue;
    const uint32_t d = optimal.w>maxIn.w ? optimal.w-maxIn.w : maxIn.w-optimal.w;
    if(d<best) {
      best = d;
      mode = &m;
      min  = lo;
      }
    }
  if(mode==nullptr) {
    auto msg = "no mode for "+std::to_string(in.w)+"x"+std::to_string(in.h)+" -> "+std::to_string(out.w)+"x"+std::to_string(out.h);
    if(msg!=lastError)
      Log::e("dlss: ", msg);
    lastError = std::move(msg);
    return false;
    }

  if(feature.handle!=nullptr) {
    // frames in flight still use its images; a change of the output's size, not of every frame
    device.waitIdle();
    releaseFeature();
    }

  const unsigned preset = renderPreset();
  for(auto* name:{NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                  NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                  NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance})
    NVSDK_NGX_Parameter_SetUI(params,name,preset);

  // Made for the largest input: the smaller ones of a dynamic scale then keep its memory and its history
  NVSDK_NGX_DLSS_Create_Params create = {};
  create.Feature.InWidth            = maxIn.w;
  create.Feature.InHeight           = maxIn.h;
  create.Feature.InTargetWidth      = out.w;
  create.Feature.InTargetHeight     = out.h;
  create.Feature.InPerfQualityValue = mode->value;
  // linear HDR; motion of the input's size, without the jitter
  create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                                NVSDK_NGX_DLSS_Feature_Flags_AutoExposure |
                                (depthReversed ? NVSDK_NGX_DLSS_Feature_Flags_DepthInverted : 0);

  const auto started = std::chrono::steady_clock::now();
  NVSDK_NGX_Handle* handle = nullptr;
  const auto r = NGX_VULKAN_CREATE_DLSS_EXT1(device.device.impl,cmd,1,1,&handle,params,&create);
  if(NVSDK_NGX_FAILED(r) || handle==nullptr)
    return failed("create",r);
  feature.handle        = handle;
  feature.requested     = requested;
  feature.out           = out;
  feature.min           = min;
  feature.max           = maxIn;
  feature.depthReversed = depthReversed;

  // the creation may record uploads
  VkMemoryBarrier mb = {};
  mb.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
  mb.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  mb.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&mb,0,nullptr,0,nullptr);

  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
  Log::i("dlss: ", mode->name, ", ", min.w, "x", min.h, "..", maxIn.w, "x", maxIn.h, " -> ", out.w, "x", out.h,
         ", preset = ", preset, ", made in ", int64_t(ms), " ms");
  return true;
  }

VDlss::VDlss(std::unique_ptr<Impl>&& impl):impl(std::move(impl)) {
  }

VDlss::~VDlss() {
  }

void VDlss::instanceExtensions(const std::vector<VkExtensionProperties>& available, std::vector<const char*>& ext) {
  if(!enabled())
    return;
  uint32_t               count = 0;
  VkExtensionProperties* want  = nullptr;
  if(NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&AppInfo::inst().discovery,&count,&want)) ||
     want==nullptr)
    return; // no NVIDIA driver, or no library: create() says so for the device
  addExtensions(want,count,available,ext);
  }

bool VDlss::deviceExtensions(VkInstance instance, VkPhysicalDevice pdev,
                             const std::vector<VkExtensionProperties>& available, std::vector<const char*>& ext) {
  if(!enabled())
    return false;
  VkPhysicalDeviceProperties prop = {};
  vkGetPhysicalDeviceProperties(pdev,&prop);
  if(prop.vendorID!=0x10DE)
    return false;

  uint32_t               count = 0;
  VkExtensionProperties* want  = nullptr;
  const auto r = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance,pdev,&AppInfo::inst().discovery,&count,&want);
  if(NVSDK_NGX_FAILED(r) || (count>0 && want==nullptr)) {
    Log::e("dlss: not available, device extensions: ", resultName(r));
    return false;
    }
  auto add = ext;
  if(!addExtensions(want,count,available,add))
    return false;
  ext = std::move(add);
  return true;
  }

std::unique_ptr<VDlss> VDlss::create(VDevice& device) {
  const auto started = std::chrono::steady_clock::now();
  auto       impl    = std::make_unique<Impl>(device);
  if(!impl->init())
    return nullptr;
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
  Log::i("dlss: available, NGX made in ", int64_t(ms), " ms");
  return std::unique_ptr<VDlss>(new VDlss(std::move(impl)));
  }

bool VDlss::evaluate(VCommandBuffer& encoder, VkCommandBuffer cmd, VTexture& color, VTexture& depth, VTexture& motion, VTexture& dst,
                     const TemporalUpscaleDesc& desc) {
  std::lock_guard<std::mutex> guard(impl->sync);

  const Extent in    = {desc.inputW, desc.inputH};
  const Extent maxIn = {std::max(desc.maxInputW,desc.inputW), std::max(desc.maxInputH,desc.inputH)};
  const Extent out   = {desc.outputW, desc.outputH};
  if(!impl->ensureFeature(desc.mode,cmd,in,maxIn,out,desc.depthReversed))
    return false;

  if(desc.reset && envFlag("OPENGOTHIC_DLSS_LOG",false))
    Log::i("dlss: reset input ",in.w,"x",in.h,", jitter ",desc.jitterX,",",desc.jitterY,
           ", motion scale ",desc.motionScaleX,",",desc.motionScaleY,", auto exposure, pre-exposure ",desc.preExposure);

  // NGX samples its inputs in SHADER_READ_ONLY_OPTIMAL and writes the output in GENERAL (DLSS guide, 3.4). The depth
  // and storage images rest in another layout here: over and back.
  VTexture*            inputs[] = {&color, &depth, &motion};
  VkImageMemoryBarrier img[3]   = {};
  uint32_t             count    = 0;
  for(auto* t:inputs) {
    if(t->defaultLayout()==VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
      continue;
    auto& b = img[count++];
    b.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcAccessMask       = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask       = VK_ACCESS_SHADER_READ_BIT;
    b.oldLayout           = t->defaultLayout();
    b.newLayout           = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image               = t->impl;
    b.subresourceRange    = t->createInfo(nullptr,uint32_t(-1),false).subresourceRange;
    if(t->format==VK_FORMAT_D24_UNORM_S8_UINT || t->format==VK_FORMAT_D32_SFLOAT_S8_UINT || t->format==VK_FORMAT_D16_UNORM_S8_UINT)
      b.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
    }
  if(count>0)
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,count,img);

  const auto wrap = [](VTexture& t, const Extent& size, bool write) {
    const auto view = t.createInfo(nullptr,uint32_t(-1),false);
    return NVSDK_NGX_Create_ImageView_Resource_VK(t.imgView,t.impl,view.subresourceRange,t.format,size.w,size.h,write);
    };
  auto rColor  = wrap(color, in, false);
  auto rDepth  = wrap(depth, in, false);
  auto rMotion = wrap(motion,in, false);
  auto rOut    = wrap(dst,   out,true);

  NVSDK_NGX_VK_DLSS_Eval_Params eval = {};
  eval.Feature.pInColor          = &rColor;
  eval.Feature.pInOutput         = &rOut;
  eval.pInDepth                  = &rDepth;
  eval.pInMotionVectors          = &rMotion;
  eval.InJitterOffsetX           = desc.jitterX;
  eval.InJitterOffsetY           = desc.jitterY;
  eval.InRenderSubrectDimensions = {in.w, in.h};
  eval.InReset                   = desc.reset ? 1 : 0;
  eval.InMVScaleX                = desc.motionScaleX;
  eval.InMVScaleY                = desc.motionScaleY;
  eval.InPreExposure             = desc.preExposure;
  eval.InExposureScale           = 1.f;
  eval.InFrameTimeDeltaInMsec    = desc.deltaTimeSec*1000.f;
  // No reactive mask: NVIDIA says not to give one to the current models (DLSS guide, 3.15)
  encoder.setDebugMarker("Upscale-NGX");
  const auto r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd,impl->feature.handle,impl->params,&eval);
  encoder.setDebugMarker("Upscale-restore");

  for(uint32_t i=0; i<count; ++i) {
    std::swap(img[i].oldLayout,img[i].newLayout);
    img[i].srcAccessMask = 0;
    img[i].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    }
  if(count>0)
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,count,img);

  if(NVSDK_NGX_FAILED(r))
    return impl->failed("evaluate",r);
  return true;
  }

#endif

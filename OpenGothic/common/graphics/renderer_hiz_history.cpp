#include "renderer.h"
#include "resources.h"

#include <Tempest/Log>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "frameprofile.h"
#include "renderer_internal.h"
#include "treeboughrender.h"
#include "treeboughdraw.h"

using namespace Tempest;

void Renderer::prepareHistoryVerify() {
  // The following tick may advance the bench script while these commands are being recorded.
  auto* bench = BenchProbe::get();
  if(treeHistory.verifyFailed && bench!=nullptr)
    bench->historyVerifyComplete(false);
  treeHistory.verifyFailed = false;
  const bool verifyView = !settings.pathTraceEnabled && !taa.shot && treeProbe==nullptr && !captureLandscapeDepth;
  treeHistory.request = verifyView && bench!=nullptr ? bench->historyVerifyRequest() : BenchProbe::HistoryVerifyRequest{};
  if(treeHistory.request.finish)
    bench->historyVerifyComplete(treeHistory.verify.finish());
  }

void Renderer::readBoughHiZDepth(uint8_t fId) {
  auto& diag = boughHiZDiag;
  if(diag.proofStamp==0 || diag.proofSlot!=fId)
    return;

  // drawScene is called after the fence for this frame slot has completed.
  const size_t pixelBytes = diag.proofPixelBytes;
  const size_t depthBytes = diag.proofPixels*pixelBytes;
  const size_t stride = (depthBytes+3u)&~size_t(3u);
  std::vector<std::byte> bytes(stride+depthBytes);
  Resources::device().readBytes(diag.proofDepth, bytes.data(), bytes.size());
  size_t different = 0;
  for(size_t i=0; i<depthBytes; i+=pixelBytes)
    different += std::memcmp(bytes.data()+i, bytes.data()+stride+i, pixelBytes)!=0;
  Log::i("bough_hiz_depth stamp_ns=", diag.proofStamp, " compared_pixels=", diag.proofPixels,
         " different_pixels=", different);
  diag.proofStamp = 0;
  Resources::recycle(std::move(diag.proofDepth));
  Resources::recycle(std::move(diag.referenceDepth));
  }

void Renderer::drawTreeHistory(Encoder<CommandBuffer>& cmd, uint8_t fId, WorldView& view,
                                const BenchProbe::HistoryVerifyRequest& requested) {
  using Draw = DrawCommands::HistoryDraw;
  auto& commands = view.treeHistoryCommands();
  const bool coveragePair = requested.segment=="coverage" && TreeBough::coverageEnabled() &&
                            commands.hasPendingBoughExpansion() && FrameProfile::enabled();
  const auto request = coveragePair ? BenchProbe::HistoryVerifyRequest{} : requested;
  const bool reset = !treeHistory.valid || !camHistory.continuous || !commands.hasHistory();
  const float quantization = zBufferFormat==TextureFormat::Depth16 ? 1.f/65535.f :
                             zBufferFormat==TextureFormat::Depth24x8 ? 1.f/16777215.f : 0.f;
  static const uint32_t diagnosticEvery = [] {
    const auto* env = std::getenv("OPENGOTHIC_BOUGH_HIZ_DIAG_EVERY");
    if(env==nullptr)
      return 0u;
    uint32_t every = 0;
    const auto* end = env+std::strlen(env);
    const auto parsed = std::from_chars(env, end, every);
    return parsed.ec==std::errc() && parsed.ptr==end ? every : 0u;
    }();
  auto& diag = boughHiZDiag;
  const bool sampleBough = diagnosticEvery!=0 && !reset && diag.valid && commands.hasPendingBoughExpansion() &&
                           diag.frames++%diagnosticEvery==0;
  const bool verifyBough = sampleBough && !request && !coveragePair && !diag.proved &&
                           (!FrameProfile::enabled() || FrameProfile::hasSample());

  commands.prepareHistoryPayload(requested || verifyBough);
  commands.classifyHistory(cmd, textureCast<const Texture2d&>(hiz.hiZ), quantization, false, reset);
  if(!reset)
    commands.compactHistory(cmd, true);

  if(request || !reset) {
    cmd.setDebugMarker("HiZ-history-depth");
    if(request) {
      auto& owners = usesAttachment(treeHistory.earlyOwners, TextureFormat::R32U, zbuffer.size());
      cmd.setFramebuffer({{owners, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
      } else {
      cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
      }
    if(!reset) {
      const auto draw = request ? Draw::EarlyVerify : Draw::Early;
      uint32_t skipSkinEarly = 0u;
      if(!request && visBuffer.activeThisFrame() && VisBuffer::skinVisBufferEnabled()) {
        uint32_t totalMaxClusters = 0u;
        skipSkinEarly = commands.collectSkinnedVisCmds(skinVisCmdsScratch, VisBuffer::MaxSkinnedClusters,
                                                       DrawCommands::hiddenTypes, totalMaxClusters);
        }
      commands.drawCommon(cmd, SceneGlobals::V_Main, Material::Solid, draw, skipSkinEarly);
      commands.drawCommon(cmd, SceneGlobals::V_Main, Material::AlphaTest, draw);
      }
    }

  if(verifyBough || coveragePair) {
    // Seed a separate target while the early command list is still available.
    auto& reference = usesZBuffer(diag.referenceDepth, zBufferFormat, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()));
    std::swap(reference, zbuffer);
    drawHiZ(cmd, view);
    cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
    if(!reset) {
      commands.drawCommon(cmd, SceneGlobals::V_Main, Material::Solid, Draw::Early);
      commands.drawCommon(cmd, SceneGlobals::V_Main, Material::AlphaTest, Draw::Early);
      }
    std::swap(reference, zbuffer);
    }

  if(request) {
    cmd.setFramebuffer({});
    cmd.setBinding(0, zbuffer, Sampler::nearest());
    cmd.setBinding(1, usesImage2d(treeHistory.earlyDepth, TextureFormat::R32F, zbuffer.size()));
    cmd.setPipeline(shaders.ssaoDepth);
    cmd.dispatchThreads(zbuffer.size());
    }

  auto pyramidW = RendererInternal::nextPot(uint32_t(zbuffer.w()));
  auto pyramidH = RendererInternal::nextPot(uint32_t(zbuffer.h()));
  while(pyramidW>128 || pyramidH>128) {
    pyramidW = std::max(1u, pyramidW/2);
    pyramidH = std::max(1u, pyramidH/2);
    }
  const auto* grassHiZ = &textureCast<const Texture2d&>(hiz.hiZ);
  if(!reset) {
    auto& pyramid = usesImage2d(treeHistory.pyramid, TextureFormat::R32F, pyramidW, pyramidH, true);
    buildHiZ(cmd, &pyramid);
    grassHiZ = &textureCast<const Texture2d&>(pyramid);
    commands.classifyHistory(cmd, *grassHiZ, quantization, true, false);
    }
  const auto mode = reset ? Draw::Unfiltered : Draw::Filtered;
  StorageBuffer previousCoverage;
  if(coveragePair) {
    auto& owners = usesAttachment(treeHistory.referenceOwners, TextureFormat::R32U, zbuffer.size());
    view.prepareGrass(cmd, fId, *grassHiZ, reset ? 0.f : quantization);
    std::swap(diag.referenceDepth,zbuffer);
    previousCoverage = TreeBoughRender::withReferenceCut(cmd,commands,!reset,[&] {
      drawGBuffer(cmd,fId,view,mode,&owners);
      cmd.setFramebuffer({});
      });
    std::swap(diag.referenceDepth,zbuffer);
    }
  commands.finishBoughVisibility(cmd, fId, !reset);
  if(!reset)
    commands.compactHistory(cmd, false);

  // The reference pass and the live pass draw the same prepared grass.
  if(!coveragePair)
    view.prepareGrass(cmd, fId, *grassHiZ, reset ? 0.f : quantization);
  if(request) {
    auto& reference = usesZBuffer(treeHistory.referenceDepth, zBufferFormat, uint32_t(zbuffer.w()), uint32_t(zbuffer.h()));
    auto& owners = usesAttachment(treeHistory.referenceOwners, TextureFormat::R32U, zbuffer.size());
    auto& scene = view.sceneGlobals();
    auto& globals = scene.uboGlobal[SceneGlobals::V_Main];
    auto probe = scene.treeHistoryReferenceUbo();
    // Replay the ordinary occluders and pMain on the unfiltered list. The 3a probe
    // records owners in the normal target, so pMain keeps its usual attachments.
    cmd.setGraphicsDescriptorArrayReuse(false);
    std::swap(reference, zbuffer);
    drawHiZ(cmd, view);
    std::swap(owners, gbufNormal);
    std::swap(probe, globals);
    drawGBuffer(cmd, fId, view);
    cmd.setGraphicsDescriptorArrayReuse(view.drawBuckets().textureBankRebuilt());
    std::swap(probe, globals);
    std::swap(owners, gbufNormal);
    std::swap(reference, zbuffer);
    Resources::recycle(std::move(probe));
    }

  size_t proofStride = 0;
  if(verifyBough) {
    // Both GBuffer passes see the same camera, grass, early depth and final draw lists.
    std::swap(diag.referenceDepth, zbuffer);
    drawGBuffer(cmd, fId, view, mode, &treeHistory.winners);
    std::swap(diag.referenceDepth, zbuffer);
    diag.proofPixels = size_t(zbuffer.w())*size_t(zbuffer.h());
    diag.proofPixelBytes = zBufferFormat==TextureFormat::Depth16 ? sizeof(uint16_t) : sizeof(uint32_t);
    const size_t depthBytes = diag.proofPixels*diag.proofPixelBytes;
    proofStride = (depthBytes+3u)&~size_t(3u);
    diag.proofDepth = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, proofStride+depthBytes);
    cmd.setFramebuffer({});
    cmd.copy(textureCast<const Texture2d&>(diag.referenceDepth), 0, diag.proofDepth, 0);
    }
  if(diagnosticEvery!=0 && !diag.finalPyramid.isEmpty()) {
    const auto stamp = sampleBough ? std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch()).count() : 0;
    if(commands.diagnoseBoughVisibility(cmd, fId, textureCast<const Texture2d&>(diag.finalPyramid),
                                        diag.previousViewProject, verifyBough, uint64_t(stamp)) && verifyBough) {
      diag.proofSlot = fId;
      diag.proofStamp = uint64_t(stamp);
      diag.proved = true;
      }
    }

  drawGBuffer(cmd, fId, view, mode, &treeHistory.winners);
  if(verifyBough && diag.proofStamp!=0) {
    cmd.setFramebuffer({});
    cmd.copy(textureCast<const Texture2d&>(zbuffer), 0, diag.proofDepth, proofStride);
    }
  if(diagnosticEvery!=0) {
    // hiz.hiZ is rebuilt from the early occluders each frame. Preserve the finished
    // opaque depth separately together with the jittered projection that produced it.
    auto& pyramid = usesImage2d(diag.finalPyramid, TextureFormat::R32F, pyramidW, pyramidH, true);
    buildHiZ(cmd, &pyramid);
    diag.previousViewProject = view.sceneGlobals().viewProject();
    diag.valid = true;
    }
  const auto& winners = textureCast<const Texture2d&>(treeHistory.winners);
  if(coveragePair) {
    const uint32_t taaFrame = taa.active ? taa.frame-1u : uint32_t(-1);
    const uint32_t phase = taa.active ? taaFrame % (temporal.active ? temporal.phases : Taa::Phases) : uint32_t(-1);
    TreeBoughRender::compareCoverage(cmd,commands,fId,textureCast<const Texture2d&>(diag.referenceDepth),
                                     textureCast<const Texture2d&>(treeHistory.referenceOwners),
                                     textureCast<const Texture2d&>(zbuffer),winners,previousCoverage,requested.number,taaFrame,phase);
    Resources::recycle(std::move(previousCoverage));
    }
  commands.finishHistory(cmd, winners, fId);
  treeHistory.valid = true;
  if(request) {
    treeHistory.verify.compare(cmd, shaders.hizHistoryVerify, request,
                               textureCast<const Texture2d&>(treeHistory.earlyDepth),
                               textureCast<const Texture2d&>(treeHistory.earlyOwners),
                               textureCast<const Texture2d&>(treeHistory.referenceDepth),
                               textureCast<const Texture2d&>(treeHistory.referenceOwners),
                               textureCast<const Texture2d&>(zbuffer), winners,
                               commands.historyStatus(), commands.historyClusterCount(), reset);
    }
  }

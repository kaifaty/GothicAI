#include "loadprobe.h"

#include "resources.h"
#include "itemloadprobe.h"
#include "routineloadprobe.h"
#include "npcloadprobe.h"
#include "placementloadprobe.h"

#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace LoadProbe {

double peakRssMb() {
#if defined(__linux__)
  if(FILE* f = std::fopen("/proc/self/status", "r")) {
    char line[256];
    while(std::fgets(line, sizeof(line), f) != nullptr) {
      if(std::strncmp(line, "VmHWM:", 6) == 0) {
        unsigned long long kb = 0;
        if(std::sscanf(line + 6, "%llu", &kb) == 1) {
          std::fclose(f);
          return static_cast<double>(kb) / 1024.0;
          }
        }
      }
    std::fclose(f);
    }
  rusage usage{};
  if(::getrusage(RUSAGE_SELF, &usage) == 0 && usage.ru_maxrss > 0)
    return static_cast<double>(usage.ru_maxrss) / 1024.0;
  return 0.0;
#elif defined(__APPLE__)
  rusage usage{};
  if(::getrusage(RUSAGE_SELF, &usage) == 0 && usage.ru_maxrss > 0)
    return static_cast<double>(usage.ru_maxrss) / 1048576.0;
  return 0.0;
#else
  return 0.0;
#endif
  }

bool postLoadMallocTrimEnabled() {
  if(const char* val = std::getenv("JIVAT_MALLOC_TRIM"); val != nullptr && val[0] != '\0')
    return std::strcmp(val, "0") != 0;
  if(const char* val = std::getenv("OPENGOTHIC_MALLOC_TRIM"); val != nullptr && val[0] != '\0')
    return std::strcmp(val, "0") != 0;
  return true;
  }

PostLoadTrimSkipReason evaluatePostLoadTrimPolicy(const PostLoadTrimRequest& request, bool glibcPlatform) {
  if(!request.isLoad)
    return PostLoadTrimSkipReason::NotWorldLoad;
  if(!request.succeeded)
    return PostLoadTrimSkipReason::LoadFailed;
  if(!request.gameParity)
    return PostLoadTrimSkipReason::NonParity;
  if(!postLoadMallocTrimEnabled())
    return PostLoadTrimSkipReason::DisabledByEnv;
  if(!glibcPlatform)
    return PostLoadTrimSkipReason::UnsupportedPlatform;
  return PostLoadTrimSkipReason::None;
  }

PostLoadTrimResult reclaimPostLoadMemory(const PostLoadTrimRequest& request) {
#if defined(__GLIBC__)
  constexpr bool kIsGlibc = true;
#else
  constexpr bool kIsGlibc = false;
#endif
  const PostLoadTrimSkipReason skip = evaluatePostLoadTrimPolicy(request, kIsGlibc);
  if(skip != PostLoadTrimSkipReason::None)
    return {.trimmed = false, .skipReason = skip};

#if defined(__GLIBC__)
  double preRss = 0.0;
  double preFp = 0.0;
  processMb(preRss, preFp);
  const double prePeak = peakRssMb();

  const auto started = std::chrono::steady_clock::now();
  const int rc = ::malloc_trim(0);
  const double trimMs = std::chrono::duration<double, std::milli>(
    std::chrono::steady_clock::now() - started).count();

  double postRss = 0.0;
  double postFp = 0.0;
  processMb(postRss, postFp);
  const double postPeak = peakRssMb();

  PostLoadTrimMetrics metrics{};
  metrics.trimMs    = trimMs;
  metrics.peakRssMb = std::max(prePeak, postPeak);
  metrics.preRssMb  = preRss;
  metrics.postRssMb = postRss;
#if __GLIBC_PREREQ(2, 33)
  const struct mallinfo2 mi = ::mallinfo2();
  metrics.uordblksBytes = static_cast<uint64_t>(mi.uordblks);
  metrics.hblkhdBytes   = static_cast<uint64_t>(mi.hblkhd);
#endif

  char line[256];
  std::snprintf(line, sizeof(line),
                "malloc_trim after world load: %.3f ms peak_rss_mb=%.3f pre_rss_mb=%.3f "
                "post_rss_mb=%.3f uordblks_bytes=%llu hblkhd_bytes=%llu",
                metrics.trimMs, metrics.peakRssMb, metrics.preRssMb, metrics.postRssMb,
                static_cast<unsigned long long>(metrics.uordblksBytes),
                static_cast<unsigned long long>(metrics.hblkhdBytes));
  Tempest::Log::i(line);
  return {.trimmed = true, .skipReason = PostLoadTrimSkipReason::None, .trimReturn = rc, .metrics = metrics};
#else
  return {.trimmed = false, .skipReason = PostLoadTrimSkipReason::UnsupportedPlatform};
#endif
  }

static void markMalloc(std::string_view stage, double elapsed) {
  const auto mb = mallocBytes();
  char buf[256];
  std::snprintf(buf,sizeof(buf),
                "[loadprobe-malloc] stage=%.*s t_ms=%.1f malloc_in_use_mb=%.3f malloc_allocated_mb=%.3f "
                "uordblks_bytes=%llu hblkhd_bytes=%llu peak_rss_mb=%.3f",
                static_cast<int>(stage.size()),stage.data(),elapsed,
                static_cast<double>(mb.inUse)/1048576.0,static_cast<double>(mb.allocated)/1048576.0,
                static_cast<unsigned long long>(mb.inUse),
                static_cast<unsigned long long>(mb.mmapBytes),
                peakRssMb());
  Tempest::Log::i(buf);
  }

void mark(std::string_view stage, double stageMs, std::string_view extra) {
  if(!enabled())
    return;
  const double elapsed = msSince(origin());
  Routines::mark(stage);
  Npcs::mark(stage);
  Placement::mark(stage);
  if(stage=="session_begin") {
    Items::constructors=0;
    Items::constructorNs=0;
    }
  char itemLine[224];
  std::snprintf(itemLine,sizeof(itemLine),"[loadprobe-items] stage=%.*s vm_constructors=%llu vm_ms=%.6f",
                int(stage.size()),stage.data(),(unsigned long long)Items::constructors.load(),
                double(Items::constructorNs.load())/1e6);
  Tempest::Log::i(itemLine);
#if defined(__APPLE__) || defined(__linux__)
  if(stage=="session_begin" || stage=="change_begin") {
    double load[3]={};
    if(::getloadavg(load,3)==3) {
      char line[160];
      std::snprintf(line,sizeof(line),"[loadprobe-host] load_1=%.2f load_5=%.2f load_15=%.2f",load[0],load[1],load[2]);
      Tempest::Log::i(line);
      }
    }
#endif
  double rss=0, fp=0;
  processMb(rss,fp);
  size_t stagingCount=0, stagingBytes=0;
  tempestProbeUploadBuffers(stagingCount,stagingBytes);
  // Extra fields in order: landscape (main line), vob_near=... (vob
  // streaming), npc_full=... (NPC simulation tiers, world/npcsimtier.h).
  const auto npcStart=extra.find("npc_full=");
  const auto logicStart=extra.find("npc_logic_samples=");
  const auto beforeNpc=extra.substr(0,npcStart);
  const auto vobStart=beforeNpc.find("vob_near=");
  const auto landscapeExtra=beforeNpc.substr(0,vobStart);
  char buf[512];
  std::snprintf(buf,sizeof(buf),
                "[loadprobe] stage=%.*s stage_ms=%.1f t_ms=%.1f rss_mb=%.1f footprint_mb=%.1f gpu_mb=%.1f "
                "tex_n=%llu tex_mb=%.1f tex_ms=%.1f %.*s",
                int(stage.size()),stage.data(),stageMs,elapsed,rss,fp,
                double(tempestProbeGpuBytes())/1048576.0,
                (unsigned long long)texCount.load(),double(texBytes.load())/1048576.0,double(texNs.load())/1e6,
                int(landscapeExtra.size()),landscapeExtra.empty() ? "" : landscapeExtra.data());
  Tempest::Log::i(buf);
  // Tempest's log line is limited to 255 bytes. Keep the vob and NPC
  // measurements in short records with the same timestamp as the checkpoint.
  const auto records=[&](const char* tag, std::string_view fields) {
    while(!fields.empty() && fields.back()==' ')
      fields.remove_suffix(1);
    while(!fields.empty()) {
      size_t count=fields.size();
      if(count>150) {
        const auto space=fields.rfind(' ',150);
        count=(space==std::string_view::npos || space==0) ? 150 : space;
        }
      std::snprintf(buf,sizeof(buf),"[%s] stage=%.*s t_ms=%.1f %.*s",tag,
                    int(stage.size()),stage.data(),elapsed,int(count),fields.data());
      Tempest::Log::i(buf);
      fields.remove_prefix(count);
      if(!fields.empty())
        fields.remove_prefix(1);
      }
    };
  if(vobStart!=std::string_view::npos)
    records("loadprobe-vob-streaming",beforeNpc.substr(vobStart));
  if(npcStart!=std::string_view::npos)
    records("loadprobe-npc-tier",extra.substr(npcStart,logicStart==std::string_view::npos ? logicStart : logicStart-npcStart));
  if(logicStart!=std::string_view::npos)
    records("loadprobe-npc-logic",extra.substr(logicStart));
  const auto textures = Resources::textureStats();
  char textureBuf[512];
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_live_bytes=%llu tex_retired_bytes=%llu "
                "tex_peak_bytes=%llu tex_live_n=%llu tex_evicted=%llu tex_reloaded=%llu",
                int(stage.size()),stage.data(),elapsed,
                (unsigned long long)textures.liveBytes,(unsigned long long)textures.retiredBytes,
                (unsigned long long)textures.peakBytes,(unsigned long long)textures.count,
                (unsigned long long)textures.evicted,(unsigned long long)textures.reloaded);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_full_bytes=%llu tex_tail_bytes=%llu "
                "tex_promoted=%llu tex_demoted=%llu tex_promotion_queue=%llu tex_near_tail_n=%llu tex_near_tail_seconds=%.9g",
                int(stage.size()),stage.data(),elapsed,
                (unsigned long long)textures.fullBytes,(unsigned long long)textures.tailBytes,
                (unsigned long long)textures.promoted,(unsigned long long)textures.demoted,
                (unsigned long long)textures.promotionQueue,(unsigned long long)textures.nearTailCount,textures.nearTailSeconds);
  Tempest::Log::i(textureBuf);
  const char* textureSources[]={"base","hd","material","other"};
  for(size_t i=0;i<textures.sourceBytes.size();++i) {
    std::snprintf(textureBuf,sizeof(textureBuf),
                  "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_source_%s_bytes=%llu tex_source_%s_full_bytes=%llu",
                  int(stage.size()),stage.data(),elapsed,textureSources[i],(unsigned long long)textures.sourceBytes[i],
                  textureSources[i],(unsigned long long)textures.sourceFullBytes[i]);
    Tempest::Log::i(textureBuf);
    }
  std::snprintf(textureBuf,sizeof(textureBuf),"[loadprobe-textures] stage=%.*s t_ms=%.1f tex_full_ring2_bytes=%llu",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)textures.fullRing2Bytes);
  Tempest::Log::i(textureBuf);
  const auto& level = textures.levelBytes;
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_level0_bytes=%llu tex_level1_bytes=%llu tex_level2_bytes=%llu "
                "tex_level3_bytes=%llu tex_level4_bytes=%llu tex_level5_bytes=%llu",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)level[0],(unsigned long long)level[1],
                (unsigned long long)level[2],(unsigned long long)level[3],(unsigned long long)level[4],(unsigned long long)level[5]);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_shortfall_n=%llu tex_shortfall_seconds=%.9g tex_loads=%llu",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)textures.shortfallCount,textures.shortfallSeconds,
                (unsigned long long)textures.loadsInFlight);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_jumps=%llu tex_jumps_open=%llu tex_jump_sync_max_ms=%.9g "
                "tex_jump_zero_max_ms=%.9g",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)textures.jumps,(unsigned long long)textures.jumpsOpen,
                textures.jumpSyncMsMax,textures.jumpZeroMsMax);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f "
                "tex_landscape_bytes=%llu tex_landscape_n=%llu tex_static_bytes=%llu tex_static_n=%llu",
                int(stage.size()),stage.data(),elapsed,
                (unsigned long long)textures.categoryBytes[0],(unsigned long long)textures.categoryCount[0],
                (unsigned long long)textures.categoryBytes[1],(unsigned long long)textures.categoryCount[1]);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f "
                "tex_dynamic_bytes=%llu tex_dynamic_n=%llu tex_other_bytes=%llu tex_other_n=%llu",
                int(stage.size()),stage.data(),elapsed,
                (unsigned long long)textures.categoryBytes[2],(unsigned long long)textures.categoryCount[2],
                (unsigned long long)textures.categoryBytes[3],(unsigned long long)textures.categoryCount[3]);
  Tempest::Log::i(textureBuf);
  // The memory budget and the stage above the target (texturebudget.h); tex_target_source: TextureBudget::Source.
  // Tempest::Log breaks a line past 255 bytes and the summary drops the rest, so each line stays well below that.
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_device_budget_bytes=%llu tex_device_usage_bytes=%llu "
                "tex_device_shared=%d tex_device_measured=%d",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)textures.device.budget,
                (unsigned long long)textures.device.usage,int(textures.device.shared),int(textures.device.measured));
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_target_bytes=%llu tex_target_source=%d tex_budget_bytes=%llu",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)textures.targetBytes,int(textures.targetSource),
                (unsigned long long)textures.budgetBytes);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_stage=%u tex_stage_deepest=%u tex_stage_bytes0=%llu "
                "tex_stage_bytes=%llu",
                int(stage.size()),stage.data(),elapsed,textures.stage,textures.stageDeepest,
                (unsigned long long)textures.stageBytes0,(unsigned long long)textures.stageBytes);
  Tempest::Log::i(textureBuf);
  // Step 4 (textureflow.h): the shortfall's texture-seconds by state, the visible shortfall (reserve 0), the loads
  // in flight and their bytes, the latency demand -> publication, the wait for a slot and the bursts, since the start.
  const auto& flow = textures.flow;
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_shortfall_wait_seconds=%.9g tex_shortfall_read_seconds=%.9g "
                "tex_shortfall_upload_seconds=%.9g",
                int(stage.size()),stage.data(),elapsed,flow.seconds[TextureFlow::Waiting],flow.seconds[TextureFlow::Reading],
                flow.seconds[TextureFlow::Uploading]);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_shortfall_publish_seconds=%.9g tex_shortfall_stale_seconds=%.9g "
                "tex_shortfall_wait_n=%llu",
                int(stage.size()),stage.data(),elapsed,flow.seconds[TextureFlow::Publishing],flow.seconds[TextureFlow::Stale],
                (unsigned long long)flow.count[TextureFlow::Waiting]);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_visible_shortfall_n=%llu tex_visible_shortfall_seconds=%.9g "
                "tex_load_bytes=%llu tex_short_entries=%llu",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)flow.visible,flow.visibleSeconds,
                (unsigned long long)flow.bytesInFlight,(unsigned long long)flow.entries);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_latency_n=%llu tex_latency_p50_ms=%.1f tex_latency_p90_ms=%.1f "
                "tex_latency_max_ms=%.1f",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)flow.latencyN,flow.latencyP50,flow.latencyP90,
                flow.latencyMax);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_wait_p50_ms=%.1f tex_wait_p90_ms=%.1f tex_wait_max_ms=%.1f "
                "tex_bursts=%llu tex_burst_p90=%.0f tex_burst_max=%u",
                int(stage.size()),stage.data(),elapsed,flow.waitP50,flow.waitP90,flow.waitMax,
                (unsigned long long)flow.bursts,flow.burstP90,flow.burstMax);
  Tempest::Log::i(textureBuf);
  std::snprintf(textureBuf,sizeof(textureBuf),
                "[loadprobe-textures] stage=%.*s t_ms=%.1f tex_ahead_n=%llu tex_ahead_seconds=%.9g tex_lookahead_ms=%.1f "
                "tex_publications=%llu tex_publish_ms=%.9g",
                int(stage.size()),stage.data(),elapsed,(unsigned long long)flow.ahead,flow.aheadSeconds,1000*flow.horizon,
                (unsigned long long)flow.publications,flow.publishMs);
  Tempest::Log::i(textureBuf);
  // seconds on each stage reached so far, four a line
  for(uint32_t first=0; first<=textures.stageDeepest && first<textures.stageSeconds.size(); first+=4) {
    int at=std::snprintf(textureBuf,sizeof(textureBuf),"[loadprobe-textures] stage=%.*s t_ms=%.1f",
                         int(stage.size()),stage.data(),elapsed);
    for(uint32_t i=first; i<first+4 && i<=textures.stageDeepest && i<textures.stageSeconds.size(); ++i)
      if(at>0 && size_t(at)<sizeof(textureBuf))
        at+=std::snprintf(textureBuf+at,sizeof(textureBuf)-size_t(at)," tex_stage%u_seconds=%.9g",i,textures.stageSeconds[i]);
    Tempest::Log::i(textureBuf);
    }
  std::snprintf(buf,sizeof(buf),
                "[loadprobe-metal] stage=%.*s t_ms=%.1f staging_n=%zu staging_bytes=%zu",
                int(stage.size()),stage.data(),elapsed,stagingCount,stagingBytes);
  Tempest::Log::i(buf);
  markMalloc(stage,elapsed);
  }

}

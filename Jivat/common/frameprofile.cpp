#include "frameprofile.h"

#if defined(JIVAT_ENABLE_FRAME_PROFILE) && JIVAT_ENABLE_FRAME_PROFILE

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>

namespace {
constexpr size_t Zones=size_t(FrameProfile::Zone::Count), Amounts=size_t(FrameProfile::Amount::Count), MaxActors=20;
constexpr size_t LiveSlots=512, MaxAttempts=262144;
// five events a load; a flythrough on textures four times larger makes about 4000 loads
constexpr size_t MaxTextureEvents=100000;
const char* textureNames[]={"read","upload","complete","ready","publish"};
const char* names[]={"tick","finish_step","camera","observations","bench","fence_poll","recycle","ui",
  "encode","submit","present","limiter","world_logic","prepare","physics","sync","world_misc",
  "parallel_animation","native_export","forced_sync_animation","actor_animation_elapsed_sum","pose_elapsed_sum","palette_elapsed_sum",
  "storage_join","storage_commit","storage_pack","storage_dispatch","storage_grow","storage_upload_execution_elapsed",
  "bodynet","cloth","water","destruction","ai_bridge","sound","vob_sound_load",
  "texture_update","texture_demand_elapsed_sum","bindless_rebuild","bindless_patch",
  "npc_full_tick","npc_simplified_tick","npc_logic_shadow",
  "encode_shadows","encode_main","encode_water","encode_post","encode_ui",
  "animation_npc_pass","melee_shadow","melee_contacts","interactive_animation","logical_body_sync",
  "pfx_prepare","upload_wait","rt_scene",
  "npc_pre_tick","npc_sort","npc_policy","collision_zones","interactive_tick","triggers_tick","npc_tick_near","npc_perception",
  "npc_animation_catchup",
  "world_pre_frame","visuals_prepare","wind_prepare","morph_prepare","strands_prepare","trees_prepare","levels_prepare","prepare_uniforms",
  "storage_plan_scan","storage_plan_copy","storage_plan_history","clusters_commit","houses_tick","lights_tick","grass_update","commit_ubo",
  "visibility_cpu","lighting_prep","gbuffer_record","sky_prepare",
  "encode_record","bucket_publish","pfx_tick",
  "encode_hiz","encode_vsm","encode_visbuffer","encode_gbuffer_draws","encode_grass_draw","encode_pfx_draw",
  "encode_pre_shadow","encode_lighting_inner",
  "falls_skin","falls_wait","falls_miss","falls_discard","falls_allocate",
  "falls_upload","falls_wake","shore_map","river_map","npc_faces",
  "record_join","landscape_update","pipe_prepare","pipe_submit","pipe_present",
  "water_setup","water_record","water_contacts","water_prepare","water_visual","water_foam","water_basins","water_impact_jobs",
  "land_publish","land_release","vob_publish","vob_release",
  "animation_dispatch","npc_update","npc_sfx","npc_pfx","sound_buffer_load","vk_frame_wait","vk_frame_retire"};
static_assert(sizeof(names)/sizeof(names[0])==Zones,"FrameProfile::Zone names mismatch");
const char* amountNames[Amounts]={"palette_calls","palette_bytes","identical_calls","identical_bytes",
  "patch_calls","patch_bytes","patch_blocks","grow_bytes","upload_execution_bytes","draw_calls","dispatch_calls",
  "bindless_texture_slots","bindless_buffer_slots","bindless_patched_slots",
  "npc_full","npc_simplified","npc_tier_transitions",
  "npc_logic_samples","npc_logic_body_mismatch","npc_logic_weapon_mismatch",
  "npc_logic_early","npc_logic_late","npc_logic_events","npc_logic_event_mismatch",
  "npc_logic_wait_early","npc_logic_wait_late","npc_logic_reanchored","npc_logic_body_samples","npc_logic_weapon_samples",
  "npc_anim_deferred","npc_anim_catchup","npc_anim_sync_on_read","npc_tail_shadow","npc_tail_logic","npc_tail_full",
  "rt_tlas_builds","rt_dirty_slots","gi_probes_live","gi_probes_traced","gi_probes_from_hits","gi_probes_freed",
  "gi_probes_relit","gi_probes_integrated",
  "main_clusters","main_meshlets","main_canopy_clusters","main_canopy_meshlets",
  "mesh_level0","mesh_level1","mesh_level2","mesh_level3","mesh_level4","mesh_impostors",
  "hiz_history_early_clusters","hiz_history_early_meshlets","hiz_history_tested_clusters",
  "hiz_history_rejected_clusters","hiz_history_rejected_meshlets",
  "tree_bough_nodes","tree_bough_source_cards","tree_bough_parent_cards","tree_bough_triangles","tree_bough_height_mpx",
  "tree_bough_active_bands","tree_bough_version_pairs","tree_bough_band_triangles","tree_level_bands","tree_shadow_bands",
  "npc_simplified_ticked","npc_simplified_deferred","npc_simplified_native",
  "society_anim_deferred","society_anim_catchup","society_npc_tick_skipped","npc_late_pose_candidates",
  "npc_idle_wheel_deferred","npc_tier_candidates","npc_policy_candidates",
  "npc_rest_routine_deferred","npc_rest_routine_deadline",
  "wind_computed","wind_skipped",
  "interactive_parked",
  "objects_levels_n","objects_tree_n","tree_fade_computed","tree_fade_skipped","levels_computed","levels_skipped",
  "lod_cache_mismatch","storage_growths","levels_verified","buckets_total","buckets_refreshed",
  "physics_demand_queries","physics_demand_outside","physics_demand_wakes","physics_demand_elapsed_ns",
  "falls_read_ns","falls_check_ns","falls_bytes","falls_site_mask","falls_phase",
  "falls_phase_extra","falls_detail_mask","falls_resident_bytes",
  "falls_slot","pipe_frame","npc_far_tiny","npc_far_small","npc_far_large",
  "npc_far_pinned","water_steps","water_hits","water_flying","water_task_ns",
  "falls_sources","falls_scratch_bytes","falls_output_bytes","npc_update_max_ns","npc_simplified_max_ns"};
uint64_t ns() {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
  }
struct ZoneCounter {
  // Offsets from the attempt's start, in ns. Zero is a valid offset.
  std::atomic<uint32_t> sum{0}, calls{0};
  // Low half is the earliest start, high half the latest end. Publish
  // both together so a single scope takes just one compare/exchange.
  std::atomic<uint64_t> bounds{UINT32_MAX};
  };
struct WideZone {
  uint64_t sum=0, calls=0, first=UINT64_MAX, last=0;
  };
struct AnimationCounter {
  std::atomic<uint64_t> sum{0}, calls{0};
  };
struct TextureRecord {
  std::atomic<uint64_t> begin{0}, end{0};
  FrameProfile::TextureActivity activity=FrameProfile::TextureActivity::Read;
  };
// Keep repeated marker strings in the recorder, including for late callbacks.
struct RecordedPass {
  const std::string* type;
  const std::string* labels;
  uint64_t gpuNs, vertexNs, fragmentNs, drawCalls, dispatchCalls;
  bool valid, async;
  uint64_t beginNs;
  };

struct Header {
  uint64_t begin=0,end=0,observer=0,dt=0,frame=0;
  uint8_t commandId=0;
  uint32_t flags=0;
  FrameProfile::Outcome outcome=FrameProfile::Outcome::Unfinished;
  char segment[64]={};
  };
struct Record : Header {
  ZoneCounter zones[Zones];
  AnimationCounter npcAnimation[16];
  std::atomic<uint64_t> amounts[Amounts]{};
  std::atomic<uint64_t> gpuNs{0};
  std::atomic<uint32_t> gpuBuffers{0}, gpuCompleted{0}, gpuValid{0};
  std::atomic<uint64_t> asyncNs{0};
  std::atomic<uint32_t> asyncBuffers{0}, asyncCompleted{0}, asyncValid{0};
  std::atomic<uint64_t> triangles{0};
  std::atomic<uint32_t> geometryBuffers{0}, geometryCompleted{0}, geometryValid{0};
  std::mutex detailMutex;
  std::unique_ptr<WideZone[]> wide;
  std::vector<RecordedPass> gpuPasses;

  void addZone(size_t index,uint64_t start,uint64_t stop) {
    auto& z=zones[index];
    const auto elapsed=stop-start;
    const auto sum=elapsed+z.sum.fetch_add(uint32_t(elapsed),std::memory_order_relaxed);
    const auto calls=z.calls.fetch_add(1,std::memory_order_relaxed);
    if(stop-begin<UINT32_MAX) {
      const auto a=uint32_t(start-begin), b=uint32_t(stop-begin);
      auto bounds=z.bounds.load(std::memory_order_relaxed);
      for(;;) {
        const auto first=std::min(a,uint32_t(bounds));
        const auto last=std::max(b,uint32_t(bounds>>32));
        const auto next=(uint64_t(last)<<32)|first;
        if(next==bounds || z.bounds.compare_exchange_weak(bounds,next,std::memory_order_relaxed))
          break;
        }
      if(sum<=UINT32_MAX && calls!=UINT32_MAX)
        return;
      }
    // Slow frames and overlapping worker sums can exceed 2^32 ns. Keep
    // the carries and full timestamps only for attempts that need them.
    std::lock_guard guard(detailMutex);
    if(!wide)
      wide=std::make_unique<WideZone[]>(Zones);
    auto& w=wide[index];
    w.sum+=sum-uint32_t(sum);
    if(calls==UINT32_MAX)
      w.calls+=uint64_t(1)<<32;
    w.first=std::min(w.first,start);
    w.last=std::max(w.last,stop);
    }

  WideZone zoneAt(size_t index) const {
    auto value=wide ? wide[index] : WideZone{};
    const auto& z=zones[index];
    value.sum+=z.sum.load();
    value.calls+=z.calls.load();
    const auto bounds=z.bounds.load();
    const auto first=uint32_t(bounds);
    if(first!=UINT32_MAX) {
      value.first=std::min(value.first,begin+first);
      value.last=std::max(value.last,begin+(bounds>>32));
      }
    if(value.first==UINT64_MAX) value.first=0;
    return value;
    }
  };
// Only plain values cross the scratch file. The mutex, atomics and callback
// addresses belong to live slots and never escape into the saved image.
struct Snapshot : Header {
  WideZone zones[Zones];
  uint64_t amounts[Amounts], animation[16][2];
  uint64_t gpuNs, triangles, asyncNs;
  uint32_t gpuBuffers, asyncBuffers;
  bool gpuDone, geometryDone, asyncDone;
  size_t passes;

  void read(const Record& r) {
    static_cast<Header&>(*this)=r;
    for(size_t i=0;i<Zones;++i)
      zones[i]=r.zoneAt(i);
    for(size_t i=0;i<Amounts;++i)
      amounts[i]=r.amounts[i].load(std::memory_order_relaxed);
    for(size_t i=0;i<16;++i) {
      animation[i][0]=r.npcAnimation[i].calls.load(std::memory_order_relaxed);
      animation[i][1]=r.npcAnimation[i].sum.load(std::memory_order_relaxed);
      }
    const auto completed=r.gpuCompleted.load(std::memory_order_acquire);
    gpuBuffers=r.gpuBuffers.load(std::memory_order_relaxed);
    gpuDone=gpuBuffers>0 && completed==gpuBuffers && r.gpuValid.load()==gpuBuffers;
    gpuNs=gpuDone ? r.gpuNs.load() : 0;
    const auto finished=r.geometryCompleted.load(std::memory_order_acquire);
    const auto submitted=r.geometryBuffers.load(std::memory_order_relaxed);
    geometryDone=submitted>0 && finished==submitted && r.geometryValid.load()==submitted;
    triangles=r.triangles.load();
    const auto asyncCompleted=r.asyncCompleted.load(std::memory_order_acquire);
    asyncBuffers=r.asyncBuffers.load(std::memory_order_relaxed);
    asyncDone=asyncBuffers>0 && asyncCompleted==asyncBuffers && r.asyncValid.load()==asyncBuffers;
    asyncNs=asyncDone ? r.asyncNs.load() : 0;
    passes=r.gpuPasses.size();
    }
  };

struct Slot {
  // A published attempt owns one reference until the next attempt. Other
  // threads must pin it before touching any field that can be recycled.
  std::atomic<uint32_t> users{0};
  size_t index=0;
  std::optional<Record> record;

  void release() { users.fetch_sub(1,std::memory_order_release); }
  };

Slot* acquire(const std::atomic<Slot*>& source) {
  while(auto* slot=source.load(std::memory_order_acquire)) {
    auto n=slot->users.load(std::memory_order_relaxed);
    while(n!=0) {
      if(!slot->users.compare_exchange_weak(n,n+1,std::memory_order_acquire))
        continue;
      if(source.load(std::memory_order_acquire)==slot)
        return slot;
      slot->release();
      break;
      }
    }
  return nullptr;
  }

// A delayed submission may keep an early slot live while later rows spill.
// Keep a small index to replay the CSV in the original order at shutdown.
struct Location {
  Slot* live=nullptr;
  std::fpos_t position{};
  };

struct PassData {
  size_t typeSize, labelSize;
  uint64_t gpuNs, vertexNs, fragmentNs, drawCalls, dispatchCalls;
  bool valid, async;
  uint64_t beginNs;
  };

struct Archive {
  std::FILE* file=nullptr;
  std::vector<Location> rows;

  bool store(const Slot& slot, const std::string& path) {
    if(file==nullptr) {
#ifdef _WIN32
      // The Windows CRT tmpfile uses the drive root, often read-only.
      // Create exclusively beside the requested output and delete on close.
      file=std::fopen((path+".spool").c_str(),"w+bxD");
#else
      (void)path;
      file=std::tmpfile();
#endif
      if(file==nullptr)
        return false;
      std::setvbuf(file,nullptr,_IOFBF,256*1024);
      }
    auto& row=rows[slot.index];
    Snapshot s;
    s.read(*slot.record);
    if(std::fgetpos(file,&row.position)!=0 || std::fwrite(&s,sizeof(s),1,file)!=1)
      return false;
    for(const auto& p:slot.record->gpuPasses) {
      const PassData pass{p.type->size(),p.labels->size(),p.gpuNs,p.vertexNs,p.fragmentNs,p.drawCalls,p.dispatchCalls,p.valid,p.async,p.beginNs};
      if(std::fwrite(&pass,sizeof(pass),1,file)!=1 ||
         std::fwrite(p.type->data(),1,pass.typeSize,file)!=pass.typeSize ||
         std::fwrite(p.labels->data(),1,pass.labelSize,file)!=pass.labelSize)
        return false;
      }
    row.live=nullptr;
    return true;
    }

  bool load(size_t i, Snapshot& s, std::vector<FrameProfile::GpuPass>& passes) {
    const auto& row=rows[i];
    if(row.live!=nullptr) {
      auto& r=*row.live->record;
      std::lock_guard guard(r.detailMutex);
      s.read(r);
      passes.clear();
      passes.reserve(s.passes);
      for(const auto& p:r.gpuPasses)
        passes.push_back({*p.type,*p.labels,p.gpuNs,p.vertexNs,p.fragmentNs,p.drawCalls,p.dispatchCalls,p.valid,p.async,p.beginNs});
      return true;
      }
    if(std::fsetpos(file,&row.position)!=0 || std::fread(&s,sizeof(s),1,file)!=1)
      return false;
    passes.resize(s.passes);
    for(auto& p:passes) {
      PassData pass;
      if(std::fread(&pass,sizeof(pass),1,file)!=1)
        return false;
      p={std::string(pass.typeSize,'\0'),std::string(pass.labelSize,'\0'),
         pass.gpuNs,pass.vertexNs,pass.fragmentNs,pass.drawCalls,pass.dispatchCalls,pass.valid,pass.async,pass.beginNs};
      if(std::fread(p.type.data(),1,pass.typeSize,file)!=pass.typeSize ||
         std::fread(p.labels.data(),1,pass.labelSize,file)!=pass.labelSize)
        return false;
      }
    return true;
    }
  };

struct Recorder {
  std::mutex passMutex;
  std::unordered_set<std::string> passNames;
  std::string path;
  std::unique_ptr<Slot[]> slots;
  Archive archive;
  size_t next=0;
  bool failed=false;
  std::unique_ptr<TextureRecord[]> textures;
  std::atomic<size_t> textureCount{0}, textureOverflow{0};
  size_t count=0,overflow=0;
  std::atomic<uint32_t> graphicsBits{0}, asyncBits{0};
  std::atomic<bool> closed{false};
  std::atomic<Slot*> current{nullptr};
  std::atomic<Slot*> latest{nullptr};
  std::array<const Npc*,MaxActors> actors{};
  size_t actorCount=0;
  Recorder() {
    const auto* value=std::getenv("JIVAT_FRAME_PROFILE");
    if(value!=nullptr && value[0]!=0) {
      path=value;
      slots=std::make_unique<Slot[]>(LiveSlots);
      textures=std::make_unique<TextureRecord[]>(MaxTextureEvents);
      }
    }
  Slot* start() {
    if(count==MaxAttempts || failed)
      return nullptr;
    for(size_t n=0;n<LiveSlots;++n) {
      auto& slot=slots[next];
      next=(next+1)%LiveSlots;
      if(slot.users.load(std::memory_order_acquire)!=0)
        continue;
      if(slot.record && !archive.store(slot,path)) {
        std::perror("Cannot spool frame profile");
        failed=true;
        return nullptr;
        }
      slot.record.emplace();
      slot.index=count++;
      archive.rows.emplace_back().live=&slot;
      slot.users.store(1,std::memory_order_release);
      return &slot;
      }
    // Never block rendering on a stalled worker or GPU completion.
    return nullptr;
    }
  void flush() {
    if(path.empty() || closed.exchange(true)) return;
    const auto closedAt=ns();
    current.store(nullptr,std::memory_order_relaxed); latest.store(nullptr,std::memory_order_relaxed);
    if(archive.file!=nullptr && std::fflush(archive.file)!=0) {
      std::perror("Cannot finish frame profile spool");
      ++overflow;
      }
    auto* gpu=std::fopen((path+".gpu.csv").c_str(),"w");
    if(gpu!=nullptr)
      std::fprintf(gpu,"attempt,cmd_id,segment,frame,encoder,type,labels,gpu_ns,vertex_ns,fragment_ns,draw_calls,dispatch_calls,valid,queue,begin_ns\n");
    if(auto* file=std::fopen(path.c_str(),"w")) {
      std::fprintf(file,"attempt,cmd_id,dt,segment,frame,begin_ns,observer_ns,end_ns,outcome,flags,overflow");
      for(const auto* name:names) std::fprintf(file,",%s_ns,%s_calls,%s_first_ns,%s_last_ns",name,name,name,name);
      for(const auto* name:amountNames) std::fprintf(file,",%s",name);
      for(const auto* tier:{"full","simplified"})
        for(const auto* policy:{"player","normal","far","far2"})
          for(const auto* visible:{"out","in"})
            std::fprintf(file,",npc_anim_%s_%s_%s_n,npc_anim_%s_%s_%s_ns",tier,policy,visible,tier,policy,visible);
      std::fprintf(file,",gpu_ns,gpu_done,gpu_buffers,triangles,geometry_done,"
                        "async_ns,async_done,async_buffers,gpu_timestamp_bits,async_timestamp_bits\n");
      Snapshot r;
      std::vector<FrameProfile::GpuPass> passes;
      for(size_t i=0;i<count;++i) {
        if(!archive.load(i,r,passes)) {
          std::perror("Cannot read frame profile spool");
          r=Snapshot{};
          passes.clear();
          ++overflow;
          }
        std::fprintf(file,"%zu,%u,%llu,%s,%llu,%llu,%llu,%llu,%u,%u,%zu",i,unsigned(r.commandId),
          (unsigned long long)r.dt,r.segment,(unsigned long long)r.frame,(unsigned long long)r.begin,
          (unsigned long long)r.observer,(unsigned long long)r.end,unsigned(r.outcome),r.flags,overflow);
        for(const auto& z:r.zones)
          std::fprintf(file,",%llu,%llu,%llu,%llu",(unsigned long long)z.sum,
            (unsigned long long)z.calls,(unsigned long long)z.first,(unsigned long long)z.last);
        for(const auto amount:r.amounts) std::fprintf(file,",%llu",(unsigned long long)amount);
        for(const auto& cell:r.animation)
          std::fprintf(file,",%llu,%llu",(unsigned long long)cell[0],(unsigned long long)cell[1]);
        std::fprintf(file,",%llu,%u,%u,%llu,%u",(unsigned long long)r.gpuNs,unsigned(r.gpuDone),
                     unsigned(r.gpuBuffers),(unsigned long long)r.triangles,unsigned(r.geometryDone));
        std::fprintf(file,",%llu,%u,%u,%u,%u\n",(unsigned long long)r.asyncNs,unsigned(r.asyncDone),
                     unsigned(r.asyncBuffers),graphicsBits.load(),asyncBits.load());
        if(gpu==nullptr)
          continue;
        for(size_t j=0;j<passes.size();++j) {
          const auto& p=passes[j];
          std::fprintf(gpu,"%zu,%u,%s,%llu,%zu,%s,\"",i,unsigned(r.commandId),r.segment,(unsigned long long)r.frame,j,p.type.c_str());
          for(char ch:p.labels) {
            if(ch=='\"') std::fputc('\"',gpu);
            std::fputc(ch,gpu);
            }
          std::fprintf(gpu,"\",%llu,%llu,%llu,%llu,%llu,%u,%s,",(unsigned long long)p.gpuNs,
                       (unsigned long long)p.vertexNs,(unsigned long long)p.fragmentNs,
                       (unsigned long long)p.drawCalls,(unsigned long long)p.dispatchCalls,unsigned(p.valid),
                       p.async ? "async" : "graphics");
          if(p.beginNs!=UINT64_MAX)
            std::fprintf(gpu,"%llu",(unsigned long long)p.beginNs);
          std::fputc('\n',gpu);
          }
        }
      std::fclose(file);
      }
    if(auto* file=std::fopen((path+".texture.csv").c_str(),"w")) {
      std::fprintf(file,"event,kind,begin_ns,end_ns,complete,overflow\n");
      const auto events=std::min(textureCount.load(),MaxTextureEvents);
      for(size_t i=0;i<events;++i) {
        const auto& event=textures[i];
        const auto begin=event.begin.load(std::memory_order_acquire);
        if(begin==0 || begin>closedAt)
          continue;
        const auto end=event.end.load(std::memory_order_acquire);
        std::fprintf(file,"%zu,%s,%llu,%llu,%u,%zu\n",i,textureNames[size_t(event.activity)],
                     (unsigned long long)begin,(unsigned long long)(end!=0 ? end : closedAt),
                     unsigned(end!=0),textureOverflow.load());
        }
      std::fclose(file);
      }
    if(gpu!=nullptr)
      std::fclose(gpu);
    if(archive.file!=nullptr)
      std::fclose(archive.file);
    std::vector<Location>().swap(archive.rows);
    }
  };
// Process-lifetime storage protects a late async upload scope during shutdown.
// The bounded diagnostic buffer is explicitly flushed after rendering stops.
Recorder& recorder() { static Recorder* value=new Recorder; return *value; }

// A captured context owns its slot until the recording thread drops it.
static thread_local Slot* t_profileRecord = nullptr;
static Slot* curRecord() {
  if(t_profileRecord==nullptr)
    return acquire(recorder().current);
  t_profileRecord->users.fetch_add(1,std::memory_order_relaxed);
  return t_profileRecord;
  }
TextureRecord* textureRecord(FrameProfile::TextureActivity activity) {
  auto& recorder=::recorder();
  if(recorder.textures==nullptr || recorder.closed.load())
    return nullptr;
  const auto index=recorder.textureCount.fetch_add(1,std::memory_order_relaxed);
  if(index>=MaxTextureEvents) {
    recorder.textureOverflow.fetch_add(1,std::memory_order_relaxed);
    return nullptr;
    }
  auto* record=&recorder.textures[index];
  record->activity=activity;
  record->begin.store(ns(),std::memory_order_release);
  return record;
  }
thread_local unsigned actorDepth=0;
thread_local unsigned frameFenceDepth=0;
}

bool FrameProfile::enabled() { return !recorder().path.empty() && !recorder().closed.load(); }
bool FrameProfile::frameFenceActive() { return frameFenceDepth!=0; }
bool FrameProfile::actorContext() { return actorDepth>0; }
bool FrameProfile::watchedActor(const Npc* actor) {
  const auto& r=recorder();
  if(r.path.empty() || r.closed.load() || actor==nullptr) return false;
  for(size_t i=0;i<r.actorCount;++i) if(r.actors[i]==actor) return true;
  return false;
  }
void FrameProfile::setActors(const std::vector<Npc*>& actors) {
  auto& r=recorder(); if(r.path.empty() || r.closed.load()) return;
  r.actorCount=std::min(actors.size(),MaxActors);
  for(size_t i=0;i<r.actorCount;++i) r.actors[i]=actors[i];
  }
void FrameProfile::observer(uint64_t dt, std::chrono::steady_clock::time_point now) {
  auto* slot=recorder().current.load(std::memory_order_acquire);
  if(slot==nullptr) return;
  auto& r=*slot->record;
  r.dt=dt; r.observer=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
  }
void FrameProfile::sample(std::string_view segment, uint64_t frame) {
  auto* slot=recorder().current.load(std::memory_order_acquire);
  if(slot==nullptr) return;
  auto& r=*slot->record;
  const auto length=std::min(segment.size(),sizeof(r.segment)-1);
  std::memcpy(r.segment,segment.data(),length); r.segment[length]=0; r.frame=frame;
  }
bool FrameProfile::hasSample() {
  auto* slot=acquire(recorder().current);
  if(slot==nullptr) return false;
  const bool result=slot->record->segment[0]!=0;
  slot->release();
  return result;
  }
void* FrameProfile::captureContext() { return curRecord(); }
void FrameProfile::adoptContext(void* record) { t_profileRecord=static_cast<Slot*>(record); }
void FrameProfile::dropContext() {
  if(t_profileRecord!=nullptr)
    t_profileRecord->release();
  t_profileRecord=nullptr;
  }

FrameProfile::Scope::Scope(Zone zone, bool include):zone(zone) {
  if(!include || !enabled()) return;
  record=curRecord();
  if(record==nullptr && zone==Zone::StorageUploadWorker)
    record=acquire(recorder().latest);
  if(record!=nullptr) begin=ns();
  if(record!=nullptr && zone==Zone::FencePoll) ++frameFenceDepth;
  if(record!=nullptr && zone==Zone::ActorAnimationCpu) { ++actorDepth; inActor=true; }
  }
FrameProfile::Scope::~Scope() {
  finish();
  }
void FrameProfile::Scope::finish() {
  if(record==nullptr) return;
  auto& slot=*static_cast<Slot*>(record);
  slot.record->addZone(size_t(zone),begin,ns());
  slot.release();
  if(zone==Zone::FencePoll) --frameFenceDepth;
  if(inActor) { --actorDepth; inActor=false; }
  record=nullptr;
  }
void FrameProfile::Scope::add(Amount amount,uint64_t value) {
  if(record!=nullptr) static_cast<Slot*>(record)->record->amounts[size_t(amount)].fetch_add(value,std::memory_order_relaxed);
  }
FrameProfile::Attempt::Attempt(uint8_t commandId) {
  auto& r=recorder(); if(r.path.empty() || r.closed.load()) return;
  auto* slot=r.start();
  if(slot==nullptr) { ++r.overflow; return; }
  record=slot;
  slot->record->begin=ns();
  slot->record->commandId=commandId;
  r.current.store(slot,std::memory_order_release);
  if(auto* previous=r.latest.exchange(slot,std::memory_order_acq_rel))
    previous->release();
  }
FrameProfile::Attempt::~Attempt() {
  if(record==nullptr) return;
  recorder().current.store(nullptr,std::memory_order_release);
  static_cast<Slot*>(record)->record->end=ns();
  }
void FrameProfile::Attempt::simulation(uint64_t dt) { if(record!=nullptr) static_cast<Slot*>(record)->record->dt=dt; }
void FrameProfile::Attempt::outcome(Outcome value) { if(record!=nullptr) static_cast<Slot*>(record)->record->outcome=value; }
void FrameProfile::Attempt::flag(Flag value) { if(record!=nullptr) static_cast<Slot*>(record)->record->flags|=uint32_t(value); }
static void recordPeak(std::atomic<uint64_t>& peak,uint64_t value) {
  auto prev=peak.load(std::memory_order_relaxed);
  while(prev<value && !peak.compare_exchange_weak(prev,value,std::memory_order_relaxed)) {}
  }

void FrameProfile::add(Amount amount,uint64_t value) {
  if(!enabled()) return;
  auto* slot=curRecord();
  if(slot==nullptr && amount==Amount::UploadBytes) slot=acquire(recorder().latest);
  if(slot!=nullptr) {
    auto& counter=slot->record->amounts[size_t(amount)];
    if(amount==Amount::NpcSimplifiedMaxNs)
      recordPeak(counter,value);
    else
      counter.fetch_add(value,std::memory_order_relaxed);
    slot->release();
    }
  }
void FrameProfile::npcAnimation(size_t tier,size_t policy,bool visible, std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point stop) {
  if(!enabled()) return;
  if(auto* slot=curRecord()) {
    using namespace std::chrono;
    const auto first=uint64_t(duration_cast<nanoseconds>(start.time_since_epoch()).count());
    const auto last=uint64_t(duration_cast<nanoseconds>(stop.time_since_epoch()).count());
    const auto elapsedNs=last-first;
    slot->record->addZone(size_t(Zone::NpcUpdate),first,last);
    recordPeak(slot->record->amounts[size_t(Amount::NpcUpdateMaxNs)],elapsedNs);
    auto& cell=slot->record->npcAnimation[(tier*4+policy)*2+size_t(visible)];
    cell.calls.fetch_add(1,std::memory_order_relaxed);
    cell.sum.fetch_add(elapsedNs,std::memory_order_relaxed);
    slot->release();
    }
  }
void FrameProfile::flush() { recorder().flush(); }

FrameProfile::TextureWork::TextureWork(TextureActivity activity):record(textureRecord(activity)) {
  }
FrameProfile::TextureWork::~TextureWork() {
  finish();
  }
void FrameProfile::TextureWork::finish() {
  if(record==nullptr)
    return;
  static_cast<TextureRecord*>(record)->end.store(ns(),std::memory_order_release);
  record=nullptr;
  }
void FrameProfile::textureEvent(TextureActivity activity) {
  if(auto* record=textureRecord(activity))
    record->end.store(record->begin.load(std::memory_order_relaxed),std::memory_order_release);
  }

void* FrameProfile::gpuSubmitted() {
  if(!enabled()) return nullptr;
  // The recording thread may submit while the main thread is already on the next attempt.
  auto* slot=curRecord();
  if(slot!=nullptr) slot->record->gpuBuffers.fetch_add(1,std::memory_order_relaxed);
  return slot;
  }
void FrameProfile::gpuCompleted(void* record, double startSeconds, double endSeconds) {
  const bool valid=std::isfinite(startSeconds) && std::isfinite(endSeconds) && startSeconds>0 && endSeconds>=startSeconds;
  gpuCompletedNs(record,valid ? uint64_t((endSeconds-startSeconds)*1e9) : 0,valid);
  }
void FrameProfile::gpuCompletedNs(void* record, uint64_t gpuNs, bool valid) {
  if(record==nullptr || recorder().closed.load()) return;
  auto& slot=*static_cast<Slot*>(record);
  auto& r=*slot.record;
  if(valid) {
    r.gpuNs.fetch_add(gpuNs,std::memory_order_relaxed);
    r.gpuValid.fetch_add(1,std::memory_order_relaxed);
    }
  r.gpuCompleted.fetch_add(1,std::memory_order_release);
  slot.release();
  }

void FrameProfile::gpuQueues(uint32_t graphicsBits, uint32_t asyncBits) {
  recorder().graphicsBits.store(graphicsBits);
  recorder().asyncBits.store(asyncBits);
  }
void FrameProfile::asyncSubmitted(void* record, void* passRecord) {
  if(passRecord!=nullptr)
    static_cast<Slot*>(passRecord)->users.fetch_add(1,std::memory_order_relaxed);
  if(record==nullptr || recorder().closed.load()) return;
  auto& slot=*static_cast<Slot*>(record);
  slot.users.fetch_add(1,std::memory_order_relaxed);
  slot.record->asyncBuffers.fetch_add(1,std::memory_order_relaxed);
  }
void FrameProfile::asyncCompletedNs(void* record, uint64_t gpuNs, bool valid) {
  if(record==nullptr || recorder().closed.load()) return;
  auto& slot=*static_cast<Slot*>(record);
  auto& r=*slot.record;
  if(valid) {
    r.asyncNs.fetch_add(gpuNs,std::memory_order_relaxed);
    r.asyncValid.fetch_add(1,std::memory_order_relaxed);
    }
  r.asyncCompleted.fetch_add(1,std::memory_order_release);
  slot.release();
  }

void* FrameProfile::geometrySubmitted() {
  if(!enabled()) return nullptr;
  auto* slot=curRecord();
  if(slot!=nullptr) slot->record->geometryBuffers.fetch_add(1,std::memory_order_relaxed);
  return slot;
  }

void FrameProfile::geometryCompleted(void* record, uint64_t triangles, bool valid) {
  if(record==nullptr || recorder().closed.load()) return;
  auto& slot=*static_cast<Slot*>(record);
  auto& r=*slot.record;
  if(valid) {
    r.triangles.fetch_add(triangles,std::memory_order_relaxed);
    r.geometryValid.fetch_add(1,std::memory_order_relaxed);
    }
  r.geometryCompleted.fetch_add(1,std::memory_order_release);
  slot.release();
  }

void* FrameProfile::gpuPassesSubmitted() {
  if(!enabled()) return nullptr;
  return curRecord();
  }

void FrameProfile::gpuPassesCompleted(void* record, std::vector<GpuPass>&& passes) {
  if(record==nullptr || recorder().closed.load()) return;
  auto& slot=*static_cast<Slot*>(record);
  auto& r=*slot.record;
  {
    auto& rec=recorder();
    std::scoped_lock guard(r.detailMutex,rec.passMutex);
    r.gpuPasses.reserve(r.gpuPasses.size()+passes.size());
    for(auto& p:passes) {
      // Rehashing an unordered_set preserves pointers to its elements.
      const auto* type=&*rec.passNames.insert(std::move(p.type)).first;
      const auto* labels=&*rec.passNames.insert(std::move(p.labels)).first;
      r.gpuPasses.push_back({type,labels,p.gpuNs,p.vertexNs,p.fragmentNs,p.drawCalls,p.dispatchCalls,p.valid,p.async,p.beginNs});
      }
  }
  slot.release();
  }

#endif

#include "worldview.h"
#include "worldview_internal.h"

#include "componentqueue.h"
#include "graphics/streamedvisual.h"
#include "loadprobe.h"
#include "resources.h"
#include "shaders.h"
#include "world/chunkresidency.h"
#include "worldentities.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

WorldView::VobStreaming::VobStreaming(ChunkResidency& residency, VisualObjects& visuals)
    : residency(residency), visuals(visuals) {
  const auto* flag=std::getenv("OPENGOTHIC_VOB_STREAMING");
  enabled=flag==nullptr || std::strcmp(flag,"0")!=0;
  subscription=residency.subscribe([this](ChunkId id, ChunkResidency::State, ChunkResidency::State) {
    auto found=chunks.find({id.x,id.z});
    if(found!=chunks.end())
      transition(found->first,found->second,this->residency.desired(id,found->second.state));
    });
  }

WorldView::VobStreaming::~VobStreaming() {
  residency.unsubscribe(subscription);
  if(cameraSubscription) residency.unsubscribe(cameraSubscription);
  for(auto& [id,chunk]:chunks)
    for(size_t i=0;i<chunk.size();++i)
      resolve(chunk,i).streamView=nullptr;
  }

ChunkResidency::State WorldView::VobStreaming::desired(Key id, ChunkResidency::State previous) const {
  // Arrival is an explicit demand for the destination even while the
  // camera is still displaying the departure effect.
  const ChunkId cell{id.first,id.second};
  return id.component && !preparingArrival ? residency.cameraDesired(cell,previous) : residency.desired(cell,previous);
  }

void WorldView::VobStreaming::watchCamera() {
  if(cameraSubscription) return;
  cameraSubscription=residency.subscribeView([this] {
    for(auto& [id,chunk]:chunks) {
      if(!id.component) continue;
      const auto next=desired(id,chunk.state);
      // Camera demand can stay Outside while the hero walks away.
      if(next!=chunk.state || (chunk.keepModels && !keepModels(id,next)))
        transition(id,chunk,next);
      }
    });
  }

bool WorldView::VobStreaming::keepModels(Key id, ChunkResidency::State next) const {
  // Use the existing Near window, including its exit margin. Never load a
  // model for the hero alone. Hidden instances have separate limits.
  using State=ChunkResidency::State;
  return runtime && id.component && next==State::Outside &&
         residency.desired({id.first,id.second},State::Outside)==State::Near;
  }

bool WorldView::VobStreaming::publish(Chunk& chunk, StreamedVisual& visual, bool required) {
  if(visual.isViewPublished())
    return true;
  LoadProbe::Publication::Bind bind(publication);
  const bool wasMissing=visual.isViewMissing();
  const auto before=ChunkResidency::Clock::now();
  if(!visual.createView(required)) return false;
  chunk.unpublished-=visual.isViewPublished();
  chunk.missing-=wasMissing && !visual.isViewMissing();
  auto& stats=residency.vobStats();
  const double ms=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-before).count();
  ++stats.vobCreated;
  stats.vobDrawInstances+=visual.viewNodesCount();
  stats.vobPublicationMs+=ms;
  stats.vobCreateMs+=ms;
  return true;
  }

void WorldView::VobStreaming::release(Chunk& chunk, StreamedVisual& visual, bool keepModel) {
  if(!visual.isViewPublished()) {
    if(!keepModel && !visual.entityKey.empty()) visual.releaseView(false);
    return;
    }
  const bool wasMissing=visual.isViewMissing();
  visual.releaseView(keepModel);
  chunk.missing+=!wasMissing && visual.isViewMissing();
  ++chunk.unpublished;
  ++residency.vobStats().vobReleased;
  }

bool WorldView::VobStreaming::publishCell(Chunk& chunk, Queue::Time deadline) {
  // Ordinary slices keep their per-object deadline. Group required
  // placements only, and include activation in the publication timer.
  const bool hiding=chunk.state==ChunkResidency::State::Outside;
  if((hiding ? chunk.keepModels : deadline==Queue::Time::max()) &&
     !chunk.components.empty() && chunk.size()-chunk.cursor>=2) {
    VisualObjects::StaticBatch batch(visuals,chunk.size()-chunk.cursor);
    const bool done=advanceCell(chunk,deadline);
    const auto before=ChunkResidency::Clock::now();
    LoadProbe::Publication::Bind bind(publication);
    batch.activate();
    const double ms=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-before).count();
    if(!hiding) {
      residency.vobStats().vobPublicationMs+=ms;
      residency.vobStats().vobCreateMs+=ms;
      }
    return done;
    }
  return advanceCell(chunk,deadline);
  }

bool WorldView::VobStreaming::advanceCell(Chunk& chunk, Queue::Time deadline) {
  while(chunk.cursor<chunk.size() && Queue::Clock::now()<deadline) {
    auto& visual=resolve(chunk,chunk.cursor);
    if(chunk.state==ChunkResidency::State::Outside)
      release(chunk,visual,chunk.keepModels);
    else if(!publish(chunk,visual,deadline==Queue::Time::max()))
      return false;
    ++chunk.cursor;
    }
  if(chunk.cursor<chunk.size()) return false;
  chunk.ticket=0;
  chunk.queued=false;
  return true;
  }

void WorldView::VobStreaming::submit(Key id, Chunk& chunk) {
  using State=ChunkResidency::State;
  const auto reason=chunk.state==State::Near ? Queue::Reason::NearView : Queue::Reason::View;
  const int priority=chunk.state==State::Outside ? INT32_MIN : -int(std::min<uint32_t>(
                       residency.textureDistance({id.first,id.second}),INT32_MAX));
  chunk.ticket=runtime->schedule(WorldEntities::Kind::Model,reason,priority,
    [weak=weak_from_this(),id](Queue::Time deadline) {
      auto self=weak.lock();
      return !self || self->publishCell(self->chunks.at(id),deadline);
      });
  }

void WorldView::VobStreaming::queue(Key id, Chunk& chunk) {
  chunk.cursor=0;
  if(chunk.queued)
    return;
  chunk.queued=true;
  if(runtime) submit(id,chunk);
  else pending.push_back(id);
  }

void WorldView::VobStreaming::transition(Key id, Chunk& chunk, ChunkResidency::State next) {
  chunk.state=next;
  if(!enabled)
    return;
  if(runtime) {
    chunk.keepModels=keepModels(id,next);
    if(chunk.ticket) runtime->cancel(chunk.ticket);
    chunk.ticket=0;
    chunk.queued=false;
    if(chunk.size()) queue(id,chunk);
    return;
    }
  const bool immediate = !preparingArrival && (firstUpdate || residency.viewJumped());
  if(next==ChunkResidency::State::Near) {
    if(immediate) {
      for(size_t i=0;i<chunk.size();++i)
        publish(chunk,resolve(chunk,i));
      } else {
      queue(id,chunk);
      }
    }
  else if(next==ChunkResidency::State::Outside) {
    if(immediate) {
      for(size_t i=0;i<chunk.size();++i)
        release(chunk,resolve(chunk,i));
      } else {
      queue(id,chunk);
      }
    }
  else {
    queue(id,chunk);
    }
  }

size_t WorldView::VobStreaming::pickNextPending() const {
  size_t bestIdx = 0;
  uint8_t bestTier = 3;
  uint32_t bestDist = UINT32_MAX;
  for(size_t i=0; i<pending.size(); ++i) {
    const auto key = pending[i];
    const auto found = chunks.find(key);
    if(found==chunks.end())
      return i;
    const auto st = found->second.state;
    // Priority: Near publish (0) -> Far publish (1) -> Outside release (2)
    const uint8_t tier = st==ChunkResidency::State::Near ? 0u : (st==ChunkResidency::State::Far ? 1u : 2u);
    const uint32_t dist = residency.textureDistance({key.first, key.second});
    if(tier < bestTier || (tier == bestTier && dist < bestDist)) {
      bestIdx  = i;
      bestTier = tier;
      bestDist = dist;
      if(bestTier==0 && bestDist==0)
        break;
      }
    }
  return bestIdx;
  }

void WorldView::VobStreaming::prepare() {
  if(!started) {
    firstUpdateTime=previousUpdate=ChunkResidency::Clock::now();
    started=true;
    }
  residency.vobStats().vobPublicationMs=0;
  if(workQueued || pending.empty())
    return;
  workQueued=true;
  // A frame owns one cooperative slice prioritized by Near -> Far -> Outside and distance.
  // Retain only the small cell cursor between slices so a dense city cell never stalls a frame.
  residency.enqueue([weak=weak_from_this()](ChunkResidency::Clock::time_point deadline) {
    auto self=weak.lock();
    if(!self)
      return true;
    while(!self->pending.empty() && ChunkResidency::Clock::now()<deadline) {
      const size_t idx = self->pickNextPending();
      const auto key = self->pending[idx];
      auto found = self->chunks.find(key);
      if(found==self->chunks.end()) {
        self->pending[idx] = self->pending.back();
        self->pending.pop_back();
        continue;
        }
      auto& chunk = found->second;
      if(!self->publishCell(chunk,deadline))
        break;
      self->pending[idx] = self->pending.back();
      self->pending.pop_back();
      }
    self->workQueued=false;
    return true;
    });
  }

void WorldView::VobStreaming::finish() {
  const auto now=ChunkResidency::Clock::now();
  if(!started) {
    firstUpdateTime=previousUpdate=now;
    started=true;
    }
  auto& stats=residency.vobStats();
  forecast.clear();
  stats.vobNear=stats.vobFar=stats.vobOutside=stats.vobPending=stats.vobNearMissing=0;
  for(auto& [key,chunk]:chunks) {
    const auto next=desired(key,chunk.state);
    if(next!=chunk.state)
      transition(key,chunk,next);
    if(runtime && chunk.queued && !chunk.ticket) submit(key,chunk);
    if(runtime && enabled && key.component) {
      // Keep the forecast through the handoff until real publication
      // reaches the placement. Never activate draws on prediction alone.
      if(next==ChunkResidency::State::Outside)
        chunk.predicted=residency.predicts({key.first,key.second},preparingArrival);
      else if(!chunk.queued)
        chunk.predicted=false;
      if(chunk.predicted) {
        for(size_t i=next==ChunkResidency::State::Outside ? 0 : chunk.cursor;
            i<chunk.size() && forecast.size()<32;++i) {
          const auto name=resolve(chunk,i).coldModel();
          if(!name.empty() && std::find(forecast.begin(),forecast.end(),name)==forecast.end())
            forecast.push_back(name);
          }
        }
      }
    switch(chunk.state) {
      case ChunkResidency::State::Near: stats.vobNear+=chunk.size(); break;
      case ChunkResidency::State::Far: stats.vobFar+=chunk.size(); break;
      case ChunkResidency::State::Outside: stats.vobOutside+=chunk.size(); break;
      }
    if(chunk.state==ChunkResidency::State::Outside)
      continue;
    stats.vobPending+=chunk.unpublished;
    if(chunk.state==ChunkResidency::State::Near)
      stats.vobNearMissing+=chunk.missing;
    }
  if(LoadProbe::enabled()) publication.flush(stats.vobPublicationMs);
  stats.vobNearMissingSeconds+=double(stats.vobNearMissing)*std::chrono::duration<double>(now-previousUpdate).count();
  previousUpdate=now;
  if(stats.vobPending==0 && stats.vobReadyMs<0)
    stats.vobReadyMs=std::chrono::duration<double,std::milli>(now-firstUpdateTime).count();
  firstUpdate=false;
  }

size_t WorldView::VobStreaming::waiting() const {
  if(!runtime) return pending.size();
  return size_t(std::count_if(chunks.begin(),chunks.end(),[](const auto& entry){ return entry.second.queued; }));
  }

bool WorldView::VobStreaming::ready() const {
  return residency.stats().vobPending==0 && !workQueued && waiting()==0;
  }

std::string WorldView::VobStreaming::waitState() const {
  return "pending="+std::to_string(residency.stats().vobPending)+" queued="+std::to_string(int(workQueued))+
         " cells="+std::to_string(waiting());
  }

void WorldView::startVobStreaming(ChunkResidency& residency) {
  vobStreaming=std::make_shared<VobStreaming>(residency,visuals);
  }

void WorldView::retireStatic(std::shared_ptr<ProtoMesh> model) {
  for(const auto& mesh:model->attach) {
    visuals.invalidate(mesh);
    if(Shaders::options().doRtScene) sGlobal.rtScene.forget(mesh);
    }
  // Recording has joined. GPU work from previous frames may still own the
  // vertex buffers, BLAS, impostor textures and tree pages.
  Resources::recycle(std::move(model));
  }

void WorldView::setComponentQueue(WorldEntities::ComponentQueue* queue) {
  if(vobStreaming) vobStreaming->runtime=queue;
  }

void WorldView::addVob(StreamedVisual& visual, ChunkId id) {
  if(!vobStreaming)
    return;
  if(!visual.entityKey.empty() && !vobStreaming->entities.emplace(visual.entityKey,&visual).second)
    throw std::runtime_error("duplicate static visual: "+std::string(visual.entityKey));
  visual.streamView=this;
  visual.streamCell=id;
  auto& streaming=*vobStreaming;
  const auto key=VobStreaming::key(id,visual);
  if(key.component) streaming.watchCamera();
  auto& chunk=streaming.chunks[key];
  if(key.component) chunk.components.push_back(visual.entityKey);
  else chunk.visuals.push_back(&visual);
  chunk.unpublished+=!visual.isViewPublished();
  chunk.missing+=visual.isViewMissing();
  chunk.cursor=0;
  const auto next=streaming.desired(key,chunk.state);
  if(streaming.runtime && streaming.enabled) {
    if(chunk.state!=next)
      streaming.transition(key,chunk,next);
    else if((next!=ChunkResidency::State::Outside)!=visual.isViewPublished())
      streaming.queue(key,chunk);
    else if(key.component && next==ChunkResidency::State::Outside && !chunk.keepModels)
      visual.releaseView(false);
    return;
    }
  chunk.state=next;
  if(!streaming.enabled || chunk.state==ChunkResidency::State::Near)
    streaming.publish(chunk,visual);
  else if(chunk.state==ChunkResidency::State::Far)
    streaming.queue(key,chunk);
  }

void WorldView::removeVob(StreamedVisual& visual, bool release) {
  auto& streaming=*vobStreaming;
  auto& chunk=streaming.chunks.at(VobStreaming::key(visual.streamCell,visual));
  if(release)
    streaming.release(chunk,visual);
  chunk.unpublished-=!visual.isViewPublished();
  chunk.missing-=visual.isViewMissing();
  auto erase=[](auto& entries,auto value) {
    auto it=std::find(entries.begin(),entries.end(),value);
    *it=entries.back();
    entries.pop_back();
    };
  if(visual.entityKey.empty()) erase(chunk.visuals,&visual);
  else {
    erase(chunk.components,visual.entityKey);
    streaming.entities.erase(visual.entityKey);
    }
  chunk.cursor=0;
  if(streaming.runtime && !chunk.size()) {
    if(chunk.ticket) streaming.runtime->cancel(chunk.ticket);
    chunk.ticket=0;
    chunk.queued=false;
    }
  visual.streamView=nullptr;
  }

void WorldView::moveVob(StreamedVisual& visual, ChunkId id) {
  removeVob(visual,false);
  addVob(visual,id);
  auto& chunk=vobStreaming->chunks.at(VobStreaming::key(id,visual));
  if(!vobStreaming->runtime && vobStreaming->enabled && chunk.state==ChunkResidency::State::Outside)
    vobStreaming->release(chunk,visual);
  }

void WorldView::replaceVob(StreamedVisual& previous, StreamedVisual& next) {
  auto& chunk=vobStreaming->chunks.at(VobStreaming::key(previous.streamCell,previous));
  if(previous.entityKey.empty())
    *std::find(chunk.visuals.begin(),chunk.visuals.end(),&previous)=&next;
  next.streamView=this;
  next.streamCell=previous.streamCell;
  next.entityKey=std::exchange(previous.entityKey,{});
  if(!next.entityKey.empty())
    vobStreaming->entities.at(next.entityKey)=&next;
  previous.streamView=nullptr;
  }

std::span<const std::string_view> WorldView::predictedModels() const {
  if(!vobStreaming) return {};
  return vobStreaming->forecast;
  }

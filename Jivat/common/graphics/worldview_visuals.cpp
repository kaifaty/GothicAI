#include "worldview.h"
#include "worldview_internal.h"

#include "frameprofile.h"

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
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

WorldView::VisualStreaming::VisualStreaming(ChunkResidency& residency, VisualObjects& visuals, Queue& queue)
    : runtime(&queue), residency(residency), visuals(visuals) {
  subscription=residency.subscribe([this](ChunkId id, ChunkResidency::State, ChunkResidency::State) {
    auto found=chunks.find({id.x,id.z});
    if(found!=chunks.end())
      transition(found->first,found->second,this->residency.desired(id,found->second.state));
    });
  }

WorldView::VisualStreaming::~VisualStreaming() {
  residency.unsubscribe(subscription);
  if(cameraSubscription) residency.unsubscribe(cameraSubscription);
  for(auto& [id,chunk]:chunks)
    for(size_t i=0;i<chunk.size();++i)
      resolve(chunk,i).streamView=nullptr;
  }

ChunkResidency::State WorldView::VisualStreaming::desired(Key id, ChunkResidency::State previous) const {
  // Arrival is an explicit demand for the destination even while the
  // camera is still displaying the departure effect.
  const ChunkId cell{id.first,id.second};
  return id.component && !preparingArrival ? residency.cameraDesired(cell,previous) : residency.desired(cell,previous);
  }

void WorldView::VisualStreaming::watchCamera() {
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

bool WorldView::VisualStreaming::keepModels(Key id, ChunkResidency::State next) const {
  // Use the existing Near window, including its exit margin. Never load a
  // model for the hero alone. Hidden instances have separate limits.
  using State=ChunkResidency::State;
  return id.component && next==State::Outside &&
         residency.desired({id.first,id.second},State::Outside)==State::Near;
  }

bool WorldView::VisualStreaming::publish(Chunk& chunk, StreamedVisual& visual, bool required) {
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

void WorldView::VisualStreaming::release(Chunk& chunk, StreamedVisual& visual, bool keepModel) {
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

bool WorldView::VisualStreaming::publishCell(Key id, Queue::Time deadline) {
  // Ordinary slices keep their per-object deadline. Group required
  // placements only, and include activation in the publication timer.
  auto& chunk=chunks.at(id);
  const bool hiding=chunk.state==ChunkResidency::State::Outside;
  FrameProfile::Scope timing(hiding ? FrameProfile::Zone::VobRelease : FrameProfile::Zone::VobPublish);
  if((hiding ? chunk.keepModels : deadline==Queue::Time::max()) &&
     id.component && chunk.size()-chunk.cursor>=2) {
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

bool WorldView::VisualStreaming::advanceCell(Chunk& chunk, Queue::Time deadline) {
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

void WorldView::VisualStreaming::submit(Key id, Chunk& chunk) {
  using State=ChunkResidency::State;
  const auto reason=chunk.state==State::Near ? Queue::Reason::NearView : Queue::Reason::View;
  const int priority=chunk.state==State::Outside ? INT32_MIN : -int(std::min<uint32_t>(
                       residency.textureDistance({id.first,id.second}),INT32_MAX));
  chunk.ticket=runtime->schedule(WorldEntities::Kind::Model,reason,priority,
    [weak=weak_from_this(),id](Queue::Time deadline) {
      auto self=weak.lock();
      return !self || self->publishCell(id,deadline);
      });
  }

void WorldView::VisualStreaming::queue(Key id, Chunk& chunk) {
  chunk.cursor=0;
  if(chunk.queued)
    return;
  chunk.queued=true;
  submit(id,chunk);
  }

void WorldView::VisualStreaming::transition(Key id, Chunk& chunk, ChunkResidency::State next) {
  chunk.state=next;
  chunk.keepModels=keepModels(id,next);
  if(chunk.ticket) runtime->cancel(chunk.ticket);
  chunk.ticket=0;
  chunk.queued=false;
  if(chunk.size()) queue(id,chunk);
  }

void WorldView::VisualStreaming::prepare() {
  if(!started) {
    firstUpdateTime=previousUpdate=ChunkResidency::Clock::now();
    started=true;
    }
  residency.vobStats().vobPublicationMs=0;
  }

void WorldView::VisualStreaming::finish() {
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
    if(chunk.queued && !chunk.ticket) submit(key,chunk);
    if(key.component) {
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
  }

size_t WorldView::VisualStreaming::waiting() const {
  return size_t(std::count_if(chunks.begin(),chunks.end(),[](const auto& entry){ return entry.second.queued; }));
  }

bool WorldView::VisualStreaming::ready() const {
  return residency.stats().vobPending==0 && waiting()==0;
  }

std::string WorldView::VisualStreaming::waitState() const {
  return "pending="+std::to_string(residency.stats().vobPending)+
         " cells="+std::to_string(waiting());
  }

void WorldView::startVisualStreaming(ChunkResidency& residency, WorldEntities::ComponentQueue& queue) {
  visualStreaming=std::make_shared<VisualStreaming>(residency,visuals,queue);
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

void WorldView::detachVisualQueue() {
  // The world destroys its queue before the view. Remaining visuals only unregister.
  if(visualStreaming) visualStreaming->runtime=nullptr;
  }

size_t WorldView::VisualStreaming::slot(const Chunk& chunk, const StreamedVisual& visual) const {
  const size_t i=visual.entityKey.empty() ?
      size_t(std::find(chunk.visuals.begin(),chunk.visuals.end(),&visual)-chunk.visuals.begin()) :
      entities.at(visual.entityKey);
  if(i>=chunk.size() || chunk.visuals[i]!=&visual)
    throw std::logic_error("stale visual cell slot");
  return i;
  }

void WorldView::addStreamedVisual(StreamedVisual& visual, ChunkId id) {
  if(!visualStreaming)
    return;
  auto& streaming=*visualStreaming;
  const auto key=VisualStreaming::key(id,visual);
  if(key.component) streaming.watchCamera();
  auto& chunk=streaming.chunks[key];
  if(key.component && !streaming.entities.emplace(visual.entityKey,chunk.size()).second)
    throw std::runtime_error("duplicate static visual: "+std::string(visual.entityKey));
  try {
    chunk.visuals.push_back(&visual);
    }
  catch(...) {
    if(key.component) streaming.entities.erase(visual.entityKey);
    throw;
    }
  visual.streamView=this;
  visual.streamCell=id;
  chunk.unpublished+=!visual.isViewPublished();
  chunk.missing+=visual.isViewMissing();
  chunk.cursor=0;
  const auto next=streaming.desired(key,chunk.state);
  if(chunk.state!=next)
    streaming.transition(key,chunk,next);
  else if((next!=ChunkResidency::State::Outside)!=visual.isViewPublished())
    streaming.queue(key,chunk);
  else if(key.component && next==ChunkResidency::State::Outside && !chunk.keepModels)
    visual.releaseView(false);
  }

void WorldView::removeStreamedVisual(StreamedVisual& visual, bool release) {
  auto& streaming=*visualStreaming;
  auto& chunk=streaming.chunks.at(VisualStreaming::key(visual.streamCell,visual));
  const size_t i=streaming.slot(chunk,visual);
  if(release)
    streaming.release(chunk,visual);
  chunk.unpublished-=!visual.isViewPublished();
  chunk.missing-=visual.isViewMissing();
  if(i!=chunk.size()-1) {
    auto* tail=chunk.visuals.back();
    chunk.visuals[i]=tail;
    if(!tail->entityKey.empty()) streaming.entities.at(tail->entityKey)=i;
    }
  chunk.visuals.pop_back();
  if(!visual.entityKey.empty()) streaming.entities.erase(visual.entityKey);
  chunk.cursor=0;
  if(streaming.runtime && !chunk.size()) {
    if(chunk.ticket) streaming.runtime->cancel(chunk.ticket);
    chunk.ticket=0;
    chunk.queued=false;
    }
  visual.streamView=nullptr;
  }

void WorldView::moveStreamedVisual(StreamedVisual& visual, ChunkId id) {
  removeStreamedVisual(visual,false);
  addStreamedVisual(visual,id);
  }

void WorldView::replaceStreamedVisual(StreamedVisual& previous, StreamedVisual& next) {
  auto& chunk=visualStreaming->chunks.at(VisualStreaming::key(previous.streamCell,previous));
  chunk.visuals[visualStreaming->slot(chunk,previous)]=&next;
  next.streamView=this;
  next.streamCell=previous.streamCell;
  next.entityKey=std::exchange(previous.entityKey,{});
  previous.streamView=nullptr;
  }

std::span<const std::string_view> WorldView::predictedModels() const {
  if(!visualStreaming) return {};
  return visualStreaming->forecast;
  }

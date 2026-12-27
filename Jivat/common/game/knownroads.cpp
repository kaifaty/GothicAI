#include "knownroads.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <stdexcept>

using Tempest::Vec3;

namespace {
struct Projection final {
  Vec3 point = {};
  size_t segment = 0;
  double alongCm = 0;
  double distanceCm = 0;
  };

void rebuildSegmentCache(const std::vector<Vec3>& line, KnownRoads::Guidance::SegmentCache& cache) {
  cache.segments.clear();
  cache.endArcD.clear();
  cache.endArcF.clear();
  cache.totalLengthD = 0;
  cache.totalLengthF = 0;
  cache.polylineData = line.data();
  cache.pointCount = line.size();
  if(line.empty()) {
    cache.frontPoint = {};
    cache.backPoint = {};
    return;
    }
  cache.frontPoint = line.front();
  cache.backPoint = line.back();
  if(line.size()<2)
    return;
  const size_t segCount = line.size()-1;
  cache.segments.reserve(segCount);
  cache.endArcD.reserve(segCount);
  cache.endArcF.reserve(segCount);
  double arcD = 0;
  double arcF = 0;
  for(size_t i=0; i<segCount; ++i) {
    const auto edge = line[i+1]-line[i];
    const float quadLen = edge.quadLength();
    const double lenD = std::sqrt(double(quadLen));
    const double lenF = double(edge.length());
    KnownRoads::Guidance::SegmentCache::Segment seg;
    seg.edge = edge;
    seg.quadLen = quadLen;
    seg.arcD = arcD;
    seg.lenD = lenD;
    seg.arcF = arcF;
    seg.lenF = lenF;
    cache.segments.push_back(seg);
    arcD += lenD;
    arcF += lenF;
    cache.endArcD.push_back(arcD);
    cache.endArcF.push_back(arcF);
    }
  cache.totalLengthD = arcD;
  cache.totalLengthF = arcF;
  }

void ensureSegmentCache(KnownRoads::Guidance& guidance, bool verifyEdges = false) {
  const auto& line = guidance.polyline;
  auto& cache = guidance.segmentCache;
  bool valid = cache.pointCount==line.size() && cache.polylineData==line.data();
  if(valid && !line.empty())
    valid = (cache.frontPoint==line.front() && cache.backPoint==line.back());
  if(valid) {
    if(line.size()>=2) {
      valid = cache.segments.size()+1==line.size() &&
              cache.endArcD.size()==cache.segments.size() &&
              cache.endArcF.size()==cache.segments.size();
      }
    else {
      valid = cache.segments.empty() && cache.endArcD.empty() && cache.endArcF.empty() &&
              cache.totalLengthD==0 && cache.totalLengthF==0;
      }
    }
  if(valid && verifyEdges && line.size()>=2) {
    for(size_t i=0; i<cache.segments.size(); ++i) {
      if(line[i+1]-line[i]!=cache.segments[i].edge) {
        valid = false;
        break;
        }
      }
    }
  if(!valid)
    rebuildSegmentCache(line,cache);
  }

Projection project(const std::vector<Vec3>& line, KnownRoads::Guidance::SegmentCache& cache, const Vec3& position) {
  if(line.empty())
    return {};
  bool cacheRebuilt = false;
  for(;;) {
    Projection result;
    result.point = line.front();
    double best = double((position-line.front()).quadLength());
    bool restarted = false;
    for(size_t i=0; i+1<line.size(); ++i) {
      const auto edge = line[i+1]-line[i];
      if(!cacheRebuilt && edge!=cache.segments[i].edge) {
        cacheRebuilt = true;
        rebuildSegmentCache(line,cache);
        restarted = true;
        break;
        }
      const auto& seg = cache.segments[i];
      const double squared = double(seg.quadLen);
      const double length = seg.lenD;
      const auto delta = position-line[i];
      const double dot = double(delta.x)*seg.edge.x+double(delta.y)*seg.edge.y+double(delta.z)*seg.edge.z;
      const double t = squared>0 ? std::clamp(dot/squared,0.,1.) : 0.;
      const auto point = line[i]+seg.edge*float(t);
      const double distance = double((point-position).quadLength());
      // Strict comparison preserves the earliest projection at crossings.
      if(distance<best) {
        best = distance;
        result.point = point;
        result.segment = i;
        result.alongCm = seg.arcD+t*length;
        }
      }
    if(!restarted) {
      result.distanceCm = std::sqrt(best);
      return result;
      }
    }
  }

struct Sample final {
  double alongCm = 0;
  double distanceCm = 0;
  };

// Progress on the route: the closest local minimum of the distance within
// [fromCm, toCm], never below floorCm. A minimum pinned at the forward edge is
// a later stretch beyond the window and does not count: progress cannot creep
// there window by window, even while the actor stands still.
double windowProgress(const std::vector<Vec3>& line, KnownRoads::Guidance::SegmentCache& cache,
                      const Vec3& position, double fromCm, double toCm, double floorCm) {
  if(line.empty())
    return floorCm;
  if(line.size()==1)
    return std::max(floorCm,0.);
  if(!(fromCm<=toCm))
    return floorCm;

  const size_t segCount = line.size()-1;
  bool retried = false;
  for(;;) {
    bool restarted = false;
    bool hasPrev = false;
    Sample prev = {};
    bool prevLeft = false;
    bool hasBest = false;
    Sample best = {};
    const auto emit = [&](double along, const Vec3& point) {
      if(hasPrev && !(along>prev.alongCm))
        return;
      const Sample cur{along,std::sqrt(double((point-position).quadLength()))};
      if(!hasPrev) {
        prev = cur;
        prevLeft = true;
        hasPrev = true;
        return;
        }
      const bool prevRight = prev.distanceCm<=cur.distanceCm;
      if(prevLeft && prevRight && (!hasBest || prev.distanceCm<best.distanceCm)) {
        best = prev;
        hasBest = true;
        }
      prevLeft = (cur.distanceCm<=prev.distanceCm);
      prev = cur;
      };

    const auto it0 = std::lower_bound(cache.endArcD.begin(),cache.endArcD.end(),fromCm);
    const size_t i0 = size_t(it0-cache.endArcD.begin());
    for(size_t i=i0; i<segCount && cache.segments[i].arcD<=toCm; ++i) {
      const auto edge = line[i+1]-line[i];
      if(!retried && edge!=cache.segments[i].edge) {
        retried = true;
        rebuildSegmentCache(line,cache);
        restarted = true;
        break;
        }
      const auto& seg = cache.segments[i];
      const double along = seg.arcD;
      const double length = seg.lenD;
      const double from = std::max(along,fromCm), to = std::min(along+length,toCm);
      const auto at = [&](double distance) {
        return length>0 ? line[i]+seg.edge*float(std::clamp((distance-along)/length,0.,1.)) : line[i];
        };
      if(from<=to) {
        emit(from,at(from));
        if(seg.quadLen>0) {
          const auto delta = position-line[i];
          const double foot = along+(double(delta.x)*seg.edge.x+double(delta.y)*seg.edge.y+double(delta.z)*seg.edge.z)/double(seg.quadLen)*length;
          if(foot>from && foot<to)
            emit(foot,at(foot));
          }
        emit(to,at(to));
        }
      }
    if(!restarted) {
      if(hasPrev) {
        const bool lastRight = prev.alongCm>=cache.totalLengthD-.01;
        if(prevLeft && lastRight && (!hasBest || prev.distanceCm<best.distanceCm)) {
          best = prev;
          hasBest = true;
          }
        }
      return hasBest ? std::max(floorCm,best.alongCm) : floorCm;
      }
    }
  }

Vec3 pointAt(const std::vector<Vec3>& line, const KnownRoads::Guidance::SegmentCache& cache, double distance) {
  if(line.empty())
    return {};
  if(line.size()<=1 || cache.endArcF.empty() || std::isnan(distance))
    return line.back();
  const auto it = std::upper_bound(cache.endArcF.begin(),cache.endArcF.end(),std::max(0.,distance));
  if(it==cache.endArcF.end())
    return line.back();
  const size_t i = size_t(it-cache.endArcF.begin());
  const auto& seg = cache.segments[i];
  return line[i]+seg.edge*float((distance-seg.arcF)/seg.lenF);
  }

// The actor has cut a loop of the road: the closest point of the whole route
// lies later than the window's projection and closer to the actor. Progress
// takes it only through a straight passage the caller's memory has seen free;
// a stretch behind a seen wall or out of sight stays outside the window.
bool catchUpWithProjection(const std::vector<Vec3>& line, const KnownRoads::Guidance::SegmentCache& cache,
                           const Vec3& position, double& progressCm,
                           const KnownRoads::PassageCheck& passage, const Projection& whole) {
  if(!passage || line.size()<2)
    return false;
  const double current = double((pointAt(line,cache,progressCm)-position).length());
  // One centimetre keeps rounding of the same point from counting as a later stretch.
  if(whole.alongCm<=progressCm+1. || whole.distanceCm+1.>=current)
    return false;
  if(passage(position,whole.point)!=KnownRoads::Passage::Free)
    return false;
  progressCm = whole.alongCm;
  return true;
  }

bool catchUp(const std::vector<Vec3>& line, KnownRoads::Guidance::SegmentCache& cache,
             const Vec3& position, double& progressCm, const KnownRoads::PassageCheck& passage) {
  if(!passage || line.size()<2)
    return false;
  const auto whole = project(line,cache,position);
  return catchUpWithProjection(line,cache,position,progressCm,passage,whole);
  }
}

KnownRoads::KnownRoads(std::vector<Node> nodes, std::vector<Edge> edges)
  : graphNodes(std::move(nodes)), graphEdges(std::move(edges)),
    adjacency(graphNodes.size()), majorNodes(graphNodes.size(),0) {
  for(size_t i=0; i<graphNodes.size(); ++i) {
    const auto& p = graphNodes[i].position;
    if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
      throw std::invalid_argument("KnownRoads: non-finite node position");
    }
  for(size_t i=0; i<graphEdges.size(); ++i) {
    const auto& edge = graphEdges[i];
    if(edge.a>=graphNodes.size() || edge.b>=graphNodes.size() ||
       !std::isfinite(edge.lengthCm) || edge.lengthCm<0)
      throw std::invalid_argument("KnownRoads: invalid graph edge");
    adjacency[edge.a].push_back(i);
    if(edge.b!=edge.a)
      adjacency[edge.b].push_back(i);
    if(edge.major)
      majorNodes[edge.a] = majorNodes[edge.b] = 1;
    }
  }

size_t KnownRoads::other(size_t edge, size_t node) const {
  const auto& e = graphEdges[edge];
  return e.a==node ? e.b : e.a;
  }

void KnownRoads::validate(const Knowledge& knowledge) const {
  if(knowledge.nodes.size()!=graphNodes.size() || knowledge.edges.size()!=graphEdges.size())
    throw std::invalid_argument("KnownRoads: knowledge belongs to another graph");
  }

size_t KnownRoads::nearest(const Vec3& position) const {
  size_t result = invalid;
  double best = std::numeric_limits<double>::infinity();
  for(size_t i=0; i<graphNodes.size(); ++i) {
    const double distance = double((graphNodes[i].position-position).quadLength());
    if(distance<best) {
      result = i;
      best = distance;
      }
    }
  return result;
  }

void KnownRoads::SearchScratch::prepare(size_t nodeCount) {
  if(seenStamp.size()!=nodeCount) {
    seenStamp.assign(nodeCount,0);
    distance.resize(nodeCount);
    previous.resize(nodeCount);
    visited.reserve(nodeCount);
    heap.reserve(nodeCount);
    seeds.reserve(nodeCount);
    stamp = 0;
    }
  if(stamp==std::numeric_limits<uint32_t>::max()) {
    std::fill(seenStamp.begin(),seenStamp.end(),uint32_t(0));
    stamp = 0;
    }
  ++stamp;
  visited.clear();
  heap.clear();
  }

void KnownRoads::search(const Seeds& seeds, const std::vector<uint8_t>* allowed,
                        bool majorOnly, double limit, SearchScratch& scratch) const {
  scratch.prepare(graphNodes.size());
  const double inf = std::numeric_limits<double>::infinity();
  using Entry = std::pair<double,size_t>;
  const std::greater<Entry> cmp{};
  for(const auto& seed:seeds) {
    if(seed.first>=graphNodes.size() || seed.second>limit)
      continue;
    const bool isSeen = scratch.seenStamp[seed.first]==scratch.stamp;
    const double curDist = isSeen ? scratch.distance[seed.first] : inf;
    if(seed.second>=curDist)
      continue;
    if(!isSeen) {
      scratch.seenStamp[seed.first] = scratch.stamp;
      scratch.previous[seed.first] = invalid;
      scratch.visited.push_back(seed.first);
      }
    scratch.distance[seed.first] = seed.second;
    scratch.heap.push_back({seed.second,seed.first});
    std::push_heap(scratch.heap.begin(),scratch.heap.end(),cmp);
    }
  while(!scratch.heap.empty()) {
    std::pop_heap(scratch.heap.begin(),scratch.heap.end(),cmp);
    const auto current = scratch.heap.back();
    scratch.heap.pop_back();
    if(current.first!=scratch.distance[current.second])
      continue;
    for(size_t id:adjacency[current.second]) {
      const auto& edge = graphEdges[id];
      if((majorOnly && !edge.major) || (allowed!=nullptr && !(*allowed)[id]))
        continue;
      const size_t next = other(id,current.second);
      const double distance = current.first+double(edge.lengthCm);
      if(distance>limit)
        continue;
      const bool isSeen = scratch.seenStamp[next]==scratch.stamp;
      const double curDist = isSeen ? scratch.distance[next] : inf;
      if(distance>=curDist)
        continue;
      if(!isSeen) {
        scratch.seenStamp[next] = scratch.stamp;
        scratch.visited.push_back(next);
        }
      scratch.distance[next] = distance;
      scratch.previous[next] = id;
      scratch.heap.push_back({distance,next});
      std::push_heap(scratch.heap.begin(),scratch.heap.end(),cmp);
      }
    }
  }

void KnownRoads::learnNeighborhood(Knowledge& knowledge, const std::vector<size_t>& centers,
                                   SearchScratch& scratch, std::vector<size_t>* learnedNodes,
                                   bool markNodes) const {
  scratch.seeds.clear();
  for(size_t node:centers)
    if(node<graphNodes.size())
      scratch.seeds.push_back({node,0});
  search(scratch.seeds,nullptr,false,neighborhoodCm,scratch);
  if(learnedNodes!=nullptr) {
    learnedNodes->clear();
    learnedNodes->reserve(scratch.visited.size());
    }
  for(size_t u:scratch.visited) {
    if(scratch.seenStamp[u]!=scratch.stamp || !std::isfinite(scratch.distance[u]))
      continue;
    if(markNodes)
      knowledge.nodes[u] = 1;
    if(learnedNodes!=nullptr)
      learnedNodes->push_back(u);
    for(size_t id:adjacency[u]) {
      const size_t v = other(id,u);
      if(scratch.seenStamp[v]==scratch.stamp && std::isfinite(scratch.distance[v]))
        knowledge.edges[id] = 1;
      }
    }
  }

void KnownRoads::learnPath(Knowledge& knowledge, const SearchScratch& scratch, size_t end) const {
  if(end>=graphNodes.size() || scratch.seenStamp[end]!=scratch.stamp ||
     !std::isfinite(scratch.distance[end]))
    return;
  knowledge.nodes[end] = 1;
  while(scratch.previous[end]!=invalid) {
    const size_t id = scratch.previous[end];
    knowledge.edges[id] = 1;
    end = other(id,end);
    knowledge.nodes[end] = 1;
    }
  }

void KnownRoads::learnMajor(Knowledge& knowledge, const std::vector<size_t>& neighborhoodNodes,
                            size_t spawn, SearchScratch& scratch) const {
  scratch.seeds.clear();
  for(size_t u:neighborhoodNodes)
    if(u<graphNodes.size())
      scratch.seeds.push_back({u,0});
  if(scratch.seeds.empty() && spawn<graphNodes.size())
    scratch.seeds.push_back({spawn,0});
  // The radius is distance along WayMatrix, even where a short non-major
  // segment separates road classifications. Only major edges are learned;
  // nearby disconnected road fragments do not imply knowledge of the seam.
  search(scratch.seeds,nullptr,false,majorRangeCm,scratch);
  for(size_t u:scratch.visited) {
    if(scratch.seenStamp[u]!=scratch.stamp || !std::isfinite(scratch.distance[u]))
      continue;
    if(majorNodes[u])
      knowledge.nodes[u] = 1;
    for(size_t id:adjacency[u]) {
      const auto& edge = graphEdges[id];
      if(!edge.major)
        continue;
      const size_t v = other(id,u);
      if(scratch.seenStamp[v]==scratch.stamp && std::isfinite(scratch.distance[v]))
        knowledge.edges[id] = 1;
      }
    }
  }

KnownRoads::Knowledge KnownRoads::build(const std::vector<size_t>& routineNodes,
                                      const Vec3& spawn, bool stranger) const {
  Knowledge result;
  result.nodes.assign(graphNodes.size(),0);
  result.edges.assign(graphEdges.size(),0);
  std::vector<size_t> routine;
  routine.reserve(routineNodes.size());
  for(size_t node:routineNodes)
    if(node<graphNodes.size())
      routine.push_back(node);
  result.stranger = stranger || routine.empty();
  const size_t arrival = nearest(spawn);
  SearchScratch scratch;
  if(result.stranger) {
    const std::vector<size_t> emptyNeighborhood;
    learnMajor(result,emptyNeighborhood,arrival,scratch);
    return result;
    }

  std::vector<size_t> neighborhoodNodes;
  learnNeighborhood(result,routine,scratch,&neighborhoodNodes);
  for(size_t i=0; i<routine.size(); ++i) {
    const size_t next = routine[(i+1)%routine.size()];
    if(routine[i]==next)
      continue;
    scratch.seeds.clear();
    scratch.seeds.push_back({routine[i],0});
    search(scratch.seeds,nullptr,false,std::numeric_limits<double>::infinity(),scratch);
    learnPath(result,scratch,next);
    }
  learnMajor(result,neighborhoodNodes,arrival,scratch);
  return result;
  }

bool KnownRoads::add(Knowledge& knowledge, const std::vector<size_t>& destinationNodes) const {
  validate(knowledge);
  SearchScratch scratch;
  std::vector<size_t> destNodes;
  learnNeighborhood(knowledge,destinationNodes,scratch,&destNodes,false);

  scratch.seeds.clear();
  for(size_t i=0; i<graphNodes.size(); ++i)
    if(knowledge.nodes[i] && majorNodes[i])
      scratch.seeds.push_back({i,0});
  search(scratch.seeds,nullptr,true,std::numeric_limits<double>::infinity(),scratch);
  size_t end = invalid;
  double best = std::numeric_limits<double>::infinity();
  for(size_t u:destNodes) {
    if(!majorNodes[u] || scratch.seenStamp[u]!=scratch.stamp)
      continue;
    const double d = scratch.distance[u];
    if(!std::isfinite(d))
      continue;
    if(d<best || (d==best && u<end)) {
      best = d;
      end = u;
      }
    }
  learnPath(knowledge,scratch,end);
  for(size_t u:destNodes)
    knowledge.nodes[u] = 1;
  return end!=invalid;
  }

void KnownRoads::pathInto(const Knowledge& knowledge, const Vec3& start, const Vec3& goal,
                          Path& result, const PassageCheck& passage, size_t departure,
                          SearchScratch& scratch) const {
  validate(knowledge);
  result.nodes.clear();
  result.edges.clear();
  result.lengthCm = 0;
  result.remainingCm = 0;
  result.startOffsetCm = 0;
  result.direction = {};
  result.goalInKnown = false;
  result.startSkipped = 0;
  result.startFallback = false;
  result.startDeparture = false;

  size_t begin = invalid;
  double closestStart = std::numeric_limits<double>::infinity();
  std::array<std::pair<double,size_t>,startCandidates> candidates{};
  size_t candidateCount = 0;
  for(size_t i=0; i<graphNodes.size(); ++i) {
    if(!knowledge.nodes[i])
      continue;
    const double distance = double((graphNodes[i].position-start).quadLength());
    if(passage) {
      const std::pair<double,size_t> entry{distance,i};
      if(candidateCount<startCandidates) {
        candidates[candidateCount++] = entry;
        std::push_heap(candidates.begin(),candidates.begin()+std::ptrdiff_t(candidateCount));
        }
      else if(entry<candidates.front()) {
        std::pop_heap(candidates.begin(),candidates.begin()+std::ptrdiff_t(candidateCount));
        candidates[candidateCount-1] = entry;
        std::push_heap(candidates.begin(),candidates.begin()+std::ptrdiff_t(candidateCount));
        }
      }
    if(distance<closestStart) {
      closestStart = distance;
      begin = i;
      }
    }
  if(passage && begin!=invalid) {
    // The closest node memory does not close off; ties keep the lower ID, as above.
    std::sort_heap(candidates.begin(),candidates.begin()+std::ptrdiff_t(candidateCount));
    result.startFallback = true;
    for(size_t k=0; k<candidateCount; ++k) {
      if(passage(start,graphNodes[candidates[k].second].position)==Passage::Closed) {
        ++result.startSkipped;
        continue;
        }
      begin = candidates[k].second;
      closestStart = candidates[k].first;
      result.startFallback = false;
      break;
      }
    if(result.startFallback) {
      result.startSkipped = 0;
      // Every candidate is behind a seen hazard: go back to where the walker
      // left its previous route; it has walked from there itself.
      if(departure<graphNodes.size() && knowledge.nodes[departure]) {
        begin = departure;
        closestStart = double((graphNodes[departure].position-start).quadLength());
        result.startDeparture = true;
        }
      }
    }
  if(begin==invalid) {
    const auto offset = goal-start;
    result.remainingCm = double(offset.length());
    if(result.remainingCm>0)
      result.direction = offset/float(result.remainingCm);
    return;
    }
  result.startOffsetCm = std::sqrt(closestStart);
  scratch.seeds.clear();
  scratch.seeds.push_back({begin,0});
  search(scratch.seeds,&knowledge.edges,false,std::numeric_limits<double>::infinity(),scratch);
  size_t end = begin;
  double closestGoal = std::numeric_limits<double>::infinity();
  for(size_t i=0; i<graphNodes.size(); ++i) {
    if(!knowledge.nodes[i])
      continue;
    const double distance = double((graphNodes[i].position-goal).quadLength());
    if(distance<=1.)
      result.goalInKnown = true;
    if(scratch.seenStamp[i]!=scratch.stamp || !std::isfinite(scratch.distance[i]))
      continue;
    if(distance<closestGoal) {
      closestGoal = distance;
      end = i;
      }
    }
  result.lengthCm = scratch.distance[end];
  result.remainingCm = std::sqrt(closestGoal);
  if(result.remainingCm>0)
    result.direction = (goal-graphNodes[end].position)/float(result.remainingCm);
  result.nodes.push_back(end);
  while(scratch.previous[end]!=invalid) {
    const size_t id = scratch.previous[end];
    result.edges.push_back(id);
    end = other(id,end);
    result.nodes.push_back(end);
    }
  std::reverse(result.nodes.begin(),result.nodes.end());
  std::reverse(result.edges.begin(),result.edges.end());
  }

KnownRoads::Path KnownRoads::path(const Knowledge& knowledge, const Vec3& start, const Vec3& goal,
                                  const PassageCheck& passage, size_t departure) const {
  Path result;
  SearchScratch scratch;
  pathInto(knowledge,start,goal,result,passage,departure,scratch);
  return result;
  }

void KnownRoads::updateGuidance(const Knowledge& knowledge, const Vec3& position,
                               const Vec3& goal, Guidance& guidance, const PassageCheck& passage) const {
  validate(knowledge);
  guidance.rebuilt = false;
  guidance.caughtUp = false;
  guidance.projectionRejected = false;
  bool rebuild = !guidance.initialized || (goal-guidance.goal).quadLength()>.0001f;
  if(!rebuild && !guidance.polyline.empty()) {
    ensureSegmentCache(guidance,guidance.beyondKnown);
    if(!guidance.beyondKnown) {
      // Deviation is measured from the whole familiar route, as before.
      const Projection whole = project(guidance.polyline,guidance.segmentCache,position);
      rebuild = whole.distanceCm>guidanceReplanCm;
      // Pure-pursuit window: progress moves continuously along the route and
      // cannot skip to a later stretch that merely passes nearby.
      if(!rebuild) {
        guidance.progressCm = windowProgress(guidance.polyline,guidance.segmentCache,position,
                                             guidance.progressCm-guidanceWindowCm,
                                             guidance.progressCm+guidanceWindowCm,guidance.progressCm);
        guidance.caughtUp = catchUpWithProjection(guidance.polyline,guidance.segmentCache,position,
                                                  guidance.progressCm,passage,whole);
        }
      }
    else {
      guidance.progressCm = windowProgress(guidance.polyline,guidance.segmentCache,position,
                                           guidance.progressCm-guidanceWindowCm,
                                           guidance.progressCm+guidanceWindowCm,guidance.progressCm);
      }
    }
  if(rebuild) {
    // The last node of the previous route that progress has passed, for the
    // same goal: where the walker left that route.
    size_t departure = invalid;
    if(guidance.initialized && (goal-guidance.goal).quadLength()<=.0001f && !guidance.route.nodes.empty()) {
      ensureSegmentCache(guidance);
      size_t at = 0;
      if(!guidance.segmentCache.endArcF.empty()) {
        const auto it = std::upper_bound(guidance.segmentCache.endArcF.begin(),
                                         guidance.segmentCache.endArcF.end(),guidance.progressCm);
        at = size_t(it-guidance.segmentCache.endArcF.begin());
        }
      departure = guidance.route.nodes[std::min(at,guidance.route.nodes.size()-1)];
      }
    guidance.route.nodes.clear();
    guidance.route.edges.clear();
    guidance.polyline.clear();
    guidance.segmentCache.segments.clear();
    guidance.segmentCache.endArcD.clear();
    guidance.segmentCache.endArcF.clear();
    guidance.segmentCache.totalLengthD = 0;
    guidance.segmentCache.totalLengthF = 0;
    guidance.segmentCache.polylineData = nullptr;
    guidance.segmentCache.pointCount = 0;
    guidance.segmentCache.frontPoint = {};
    guidance.segmentCache.backPoint = {};
    guidance.goal = goal;
    guidance.carrot = {};
    guidance.progressCm = 0;
    guidance.knownLengthCm = 0;
    guidance.remainingKnownCm = 0;
    guidance.initialized = true;
    guidance.beyondKnown = false;
    guidance.rebuilt = true;
    guidance.caughtUp = false;
    guidance.projectionRejected = false;

    SearchScratch scratch;
    pathInto(knowledge,position,goal,guidance.route,passage,departure,scratch);
    guidance.polyline.reserve(guidance.route.nodes.size());
    for(const auto node:guidance.route.nodes)
      guidance.polyline.push_back(graphNodes[node].position);
    rebuildSegmentCache(guidance.polyline,guidance.segmentCache);
    guidance.knownLengthCm = guidance.segmentCache.totalLengthF;
    // The actor stands at startOffsetCm from the first node: its projection
    // can be at most that far along the route, plus one window.
    if(!guidance.polyline.empty()) {
      guidance.progressCm = windowProgress(guidance.polyline,guidance.segmentCache,position,0,
                                           guidance.route.startOffsetCm+guidanceWindowCm,0);
      // The start node is on this side of every seen hazard, but the actor's
      // projection need not be: a stretch behind a seen wall is not progress.
      if(passage && guidance.progressCm>0 &&
         passage(position,pointAt(guidance.polyline,guidance.segmentCache,guidance.progressCm))==Passage::Closed) {
        guidance.progressCm = 0;
        guidance.projectionRejected = true;
        }
      guidance.caughtUp = catchUp(guidance.polyline,guidance.segmentCache,position,guidance.progressCm,passage);
      }
    }
  guidance.remainingKnownCm = std::max(0.,guidance.knownLengthCm-guidance.progressCm);
  // The terminal handoff is permanent for this episode: the subsequent
  // approach to the goal must not replan back to the familiar endpoint.
  guidance.beyondKnown = guidance.beyondKnown || guidance.remainingKnownCm<=guidanceLookaheadCm;
  guidance.carrot = guidance.beyondKnown ? goal :
      pointAt(guidance.polyline,guidance.segmentCache,guidance.progressCm+guidanceLookaheadCm);
  }

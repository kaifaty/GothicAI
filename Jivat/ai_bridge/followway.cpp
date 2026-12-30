#include "followway.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <unordered_map>
#include <utility>

#include "game/movealgo.h"
#include "physics/dynamicworld.h"
#include "world/aiqueue.h"
#include "world/objects/npc.h"
#include "world/waypath.h"
#include "world/waypoint.h"
#include "world/world.h"

using namespace Tempest;

namespace {

constexpr float    Moved       = 75;    // cm: less in StuckMs is no way made
constexpr uint64_t StuckMs     = 2000;
constexpr float    OneSpot     = 250;   // cm: thrown about by people it stays within this
constexpr uint64_t OneSpotMs   = 4000;
constexpr uint64_t SlideMs     = 3000;  // it moves, but no nearer to the next point: along a shut door and the wall
constexpr uint64_t LookMs      = 250;
constexpr uint64_t UnseenMs    = 500;   // the leader is round a corner
constexpr uint64_t UnseenNearMs = 2000;  // he is near: a doorpost hides him, going on brings him in sight
constexpr float    UnseenWay   = 2.f;   // then by the waynet, if it is not so many times longer
constexpr float    ShortWay    = 1000;  // cm: this is never too long
constexpr uint64_t WaitMs      = 6000;  // for a man in the way to go
constexpr float    WaitWay     = 1000;  // cm: a way round that is longer only by this is taken at once
constexpr uint64_t SolidMs     = 60000; // a shut passage out of sight is tried again after this
constexpr uint64_t UnknownMs   = 10000; // nothing was found there
constexpr float    LookRange   = 1500;  // cm: sees a passage open again
constexpr float    AheadCm     = 60;    // cm before it: what it stands against
constexpr float    PeopleAhead = 180, PeopleOnEdge = 300; // cm: who are in the way; they throw it aside
constexpr float    EdgeRadius  = 100, StartRadius = 45, PersonRadius = 80; // cm
constexpr float    StartRange  = 1500;  // cm: the waynet's points it may start from
constexpr size_t   StartCount  = 10;
constexpr float    LongestWay  = 30000; // cm
constexpr float    LeaderMoved = 1000;  // cm: the way is looked for anew

float flat(const Vec3& a, const Vec3& b) {
  return std::hypot(a.x-b.x,a.z-b.z);
  }

// The nearest point of a segment on the map.
Vec3 onSegment(const Vec3& a, const Vec3& b, const Vec3& p) {
  const auto  d  = b-a;
  const float qd = d.x*d.x+d.z*d.z;
  const float t  = qd>0 ? std::clamp(((p.x-a.x)*d.x+(p.z-a.z)*d.z)/qd,0.f,1.f) : 0.f;
  return a+d*t;
  }

// Nothing solid between two places on the floor, at the shin and at the chest. People do not count.
bool isFree(const World& world, const Vec3& a, const Vec3& b) {
  for(const float y:{40.f,110.f})
    if(world.physic()->ray(a+Vec3(0,y,0),b+Vec3(0,y,0)).hasCol)
      return false;
  return true;
  }

// Who stand on a stretch of the way.
std::vector<Vec3> standOn(World& world, const Vec3& a, const Vec3& b, const Npc& npc, const Npc& leader) {
  std::vector<Vec3> ret;
  world.detectNpc((a+b)*0.5f,(b-a).length()*0.5f+PersonRadius,[&](Npc& n) {
    if(&n==&npc || &n==&leader || n.isDown() || n.isDead())
      return;
    const auto at = n.position(), p = onSegment(a,b,at);
    if(flat(at,p)<PersonRadius && std::abs(at.y-p.y)<150.f)
      ret.push_back(at);
    });
  return ret;
  }

}

const char* FollowWay::text() const {
  switch(st) {
    case State::Straight: break;
    case State::Around:   return "goes round";
    case State::Waiting:  return "somebody is in the way";
    case State::Closed:   return "no way: the passage is shut";
    }
  return "";
  }

bool FollowWay::isClosed(const Vec3& a, const Vec3& b, bool start) const {
  for(const auto& s:spots) {
    const auto  p = onSegment(a,b,s.at);
    const float d = flat(p,s.at);
    if(std::abs(p.y-s.at.y)>200.f || d>=s.radius)
      continue;
    const auto to = s.at-a, way = b-a;
    if(!start || to.x*way.x+to.z*way.z>0) // from the place itself it may go away
      return true;
    }
  return false;
  }

// The shortest way by the waynet to the point nearest the leader, past the closed places; its length or -1.
float FollowWay::findWay(World& world, const Npc& npc, const Npc& leader) {
  way.clear();
  const auto* goal = world.findWayPoint(leader.position(),[&](const WayPoint& p) {
    return p.isConnected() && leader.canRayHitPoint(p.position(),true);
    });
  if(goal==nullptr)
    return -1;

  const auto pos = npc.position();
  std::vector<std::pair<float,const WayPoint*>> begin;
  world.forEachWayPoint([&](const WayPoint& p) {
    const float d = (p.groundPos-pos).length();
    if(d<StartRange && p.isConnected())
      begin.emplace_back(d,&p);
    });
  std::sort(begin.begin(),begin.end());

  struct Node final { float len=0; const WayPoint* from=nullptr; };
  using Open = std::pair<float,const WayPoint*>;
  std::unordered_map<const WayPoint*,Node> best;
  std::priority_queue<Open,std::vector<Open>,std::greater<Open>> open;
  size_t found = 0;
  for(const auto& [d,p]:begin) {
    if(isClosed(pos,p->groundPos,true) || !isFree(world,pos,p->groundPos))
      continue;
    best[p] = {d,nullptr};
    open.emplace(d,p);
    if(++found==StartCount)
      break;
    }
  while(!open.empty()) {
    const auto [len,p] = open.top();
    open.pop();
    if(len>best[p].len)
      continue;
    if(p==goal) {
      for(const WayPoint* i=p; i!=nullptr; i=best[i].from)
        way.push_back(i);
      std::reverse(way.begin(),way.end());
      return len;
      }
    if(len>LongestWay)
      break;
    for(const auto& c:p->connections()) {
      if(c.point==nullptr || isClosed(p->groundPos,c.point->groundPos,false))
        continue;
      const float next = len+(c.point->position()-p->position()).length();
      const auto  it   = best.find(c.point);
      if(it!=best.end() && it->second.len<=next)
        continue;
      best[c.point] = {next,p};
      open.emplace(next,c.point);
      }
    }
  return -1;
  }

// Takes the way found by the waynet. The engine walks the shortest way between two points itself, so only the points
// where this one differs are given: it does not stop at each.
bool FollowWay::go(World& world, Npc& npc, const Npc& leader, uint64_t now, float longest) {
  leaderAt = leader.position();
  const float len = findWay(world,npc,leader);
  if(len<0 || len>longest) {
    way.clear();
    return false;
    }
  if(way.size()==1 && MoveAlgo::isClose(npc,*way[0])) {
    way.clear();
    return false;
    }
  stop(npc,now);
  st = State::Around;
  npc.aiPush(AiQueue::aiGoToPoint(*way[0]));
  for(size_t i=0; i+1<way.size();) {
    size_t to = i+1;
    for(size_t j=i+2; j<way.size(); ++j) {
      auto   path = world.wayTo(*way[i],*way[j]);
      size_t k    = i;
      while(k<=j && path.pop()==way[k])
        ++k;
      if(k<=j)
        break;
      to = j;
      }
    npc.aiPush(AiQueue::aiGoToPoint(*way[to]));
    i = to;
    }
  return true;
  }

void FollowWay::stop(Npc& npc, uint64_t now) {
  npc.clearAiQueue();
  npc.clearGoTo();
  movedFrom = npc.position();
  movedAt   = now;
  nextAt    = 0;
  }

void FollowWay::straight(Npc& npc, const Npc& leader, float dist, uint64_t now) {
  if(st!=State::Straight) {
    stop(npc,now);
    st = State::Straight;
    }
  way.clear();
  nearest  = dist;
  nearerAt = now;
  }

// What it stands against is closed for the ways looked for next. If it is not still, only people count: they throw it
// about on one spot, but it also turns round on one.
void FollowWay::stuck(World& world, const Npc& npc, const Npc& leader, bool still, uint64_t now) {
  const auto pos  = npc.position();
  Vec3       from = pos, to = leader.position();
  bool       edge = false;
  if(st==State::Around && !way.empty()) {
    const auto next = std::find(way.begin(),way.end(),npc.currentWayPoint());
    edge = next!=way.end() && next!=way.begin();
    if(edge)
      from = (*(next-1))->groundPos;
    to = (edge ? *next : way[0])->groundPos;
    }
  auto dir = to-pos;
  dir.y = 0;
  if(dir.quadLength()<1.f)
    return;
  dir = Vec3::normalize(dir);

  Spot s;
  s.from = from;
  s.to   = to;
  s.person = true;
  s.radius = PersonRadius;
  s.until  = now+SolidMs;
  const auto begin  = edge ? onSegment(from,to,pos) : pos;
  const auto ahead  = to-begin;
  const float look  = (edge ? PeopleOnEdge : PeopleAhead)/std::max(1.f,ahead.length());
  const auto people = standOn(world,begin,begin+ahead*std::min(1.f,look),npc,leader);
  for(const auto& at:people) {
    s.at = at;
    spots.push_back(s);
    }
  if(!people.empty() || !still || st!=State::Around)
    return; // straight against a wall: says nothing about the passages beside
  s.person = false;
  s.at     = edge ? onSegment(from,to,pos+dir*AheadCm) : pos+dir*AheadCm;
  s.radius = edge ? EdgeRadius : StartRadius;
  s.seen   = !isFree(world,from,to);
  s.until  = now+(s.seen ? SolidMs : UnknownMs);
  spots.push_back(s);
  }

// True if a closed place is open again.
bool FollowWay::forgetOpen(World& world, const Npc& npc, const Npc& leader, uint64_t now) {
  const auto pos = npc.position();
  return std::erase_if(spots,[&](const Spot& s) {
    if(now>=s.until)
      return true;
    if((s.at-pos).length()>LookRange)
      return false;
    return s.person ? standOn(world,s.at,s.at,npc,leader).empty() : s.seen && isFree(world,s.from,s.to);
    })>0;
  }

void FollowWay::update(World& world, Npc& npc, Npc& leader, float dist, float near, uint64_t now) {
  const auto pos = npc.position();
  if(movedAt==0 || npc.haveOutput() || (pos-movedFrom).quadLength()>=Moved*Moved) {
    movedFrom = pos;
    movedAt   = now;
    }
  if(spotAt==0 || npc.haveOutput() || (pos-spotFrom).quadLength()>=OneSpot*OneSpot) {
    spotFrom = pos;
    spotAt   = now;
    }
  if(nearerAt==0 || dist<nearest-Moved) {
    nearest  = dist;
    nearerAt = now;
    }
  if(npc.haveOutput())
    nextAt = 0;
  if(npc.haveOutput() || (now<lookAt && lookAt<=now+LookMs))
    return;
  lookAt = now+LookMs;

  const bool opened = forgetOpen(world,npc,leader,now);
  const bool inSight = isFree(world,pos,leader.position()) && !isClosed(pos,leader.position(),true);
  if(inSight) {
    if(st!=State::Straight)
      straight(npc,leader,dist,now);
    nearest  = dist;
    nearerAt = now;
    }
  if(inSight || npc.canRayHitPoint(leader.position()+Vec3(0,150,0),true)) {
    seenAt = now;
    if(dist<=near) {
      reset();
      seenAt = now;
      return;
      }
    }

  if(st==State::Waiting || st==State::Closed) { // stands on purpose
    spotFrom = pos;
    spotAt   = now;
    }
  if(st==State::Waiting) {
    if(now<waitUntil && std::any_of(spots.begin(),spots.end(),[](const Spot& s) { return s.person; }))
      return;
    if(!go(world,npc,leader,now)) {
      if(opened)
        straight(npc,leader,dist,now); else
        st = State::Closed;
      }
    return;
    }
  if(st==State::Closed) {
    if(!opened && (leader.position()-leaderAt).length()<LeaderMoved)
      return;
    if(!go(world,npc,leader,now) && spots.empty())
      straight(npc,leader,dist,now);
    return;
    }

  if(st==State::Around && opened && go(world,npc,leader,now))
    return; // it may be the shorter way
  if(st==State::Straight && now>=seenAt+(dist<=near ? UnseenNearMs : UnseenMs)) {
    seenAt = now;
    if(go(world,npc,leader,now,std::max(dist*UnseenWay,ShortWay)))
      return;
    }
  if(st==State::Straight && dist<=near)
    return; // behind a wall, and there is no short way to him

  if(const auto* p = npc.currentWayPoint(); st==State::Around && p!=nullptr) {
    const float d = flat(p->groundPos,pos);
    if(p!=next || nextAt==0 || d<nextNearest-Moved) {
      next        = p;
      nextNearest = d;
      nextAt      = now;
      }
    }
  const bool slides = st==State::Around && nextAt!=0 && now>=nextAt+SlideMs;
  const bool still  = npc.isAiBusy() && (now>=movedAt+StuckMs || slides);
  const bool pushed = npc.isAiBusy() && now>=spotAt+OneSpotMs;
  const bool lost   = st==State::Straight && now>=nearerAt+StuckMs; // slides along a wall, he is behind it
  const size_t before = spots.size();
  if(still || pushed) {
    spotFrom = pos;
    spotAt   = now;
    stuck(world,npc,leader,still,now);
    }
  if(still || lost || spots.size()>before) {
    if(spots.size()>before && spots.back().person) {
      const float round = findWay(world,npc,leader);
      if(round<0 || round>dist+WaitWay) {
        stop(npc,now);
        st        = State::Waiting;
        leaderAt  = leader.position();
        waitUntil = now+WaitMs;
        return;
        }
      }
    if(go(world,npc,leader,now))
      return;
    if(still || !spots.empty())
      stop(npc,now);
    if(!spots.empty()) {
      st = State::Closed;
      return;
      }
    straight(npc,leader,dist,now);
    }
  if(npc.isAiBusy()) {
    if(st==State::Around && (leader.position()-leaderAt).length()>=LeaderMoved)
      go(world,npc,leader,now);
    return;
    }
  if(st==State::Around && !inSight && go(world,npc,leader,now))
    return; // he has gone on
  straight(npc,leader,dist,now);
  movedAt = now;
  npc.aiPush(AiQueue::aiGoToNpc(&leader));
  }

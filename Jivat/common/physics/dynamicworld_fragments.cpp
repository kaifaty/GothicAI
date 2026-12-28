#include "dynamicworld_internal.h"

#include "savearchive.h"
#include "game/physicssave.h"
#include "benchprobe.h"

#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <chrono>
#include <limits>

// Debris of a broken prop: its bond groups as native bodies, their motion, sync, cleanup and
// save (reports/physics/2026-11-destruction-bonds).

namespace DynamicWorldInternal {
// The pieces of each bond group of one break, in piece order; groups by index.
std::vector<std::vector<uint32_t>> fractureMembers(const std::vector<uint32_t>& pieceGroup) {
  std::vector<std::vector<uint32_t>> members;
  for(uint32_t i=0;i<pieceGroup.size();++i) {
    if(pieceGroup[i]>=members.size()) members.resize(pieceGroup[i]+1);
    members[pieceGroup[i]].push_back(i);
    }
  return members;
  }

// The native body of one bond group of a break, in the parent's pose. One piece keeps its own
// hull; several pieces share a compound of their hulls (pieces are in the visual's frame, so
// without offsets). Mass is the sum of the pieces' volume shares; friction, sound and buoyancy
// follow the material with the largest volume in the group.
std::unique_ptr<CollisionWorld::DynamicBody> addFragmentBody(CollisionWorld& world, const FractureMesh& mesh,
                                                             const std::vector<uint32_t>& members,
                                                             const Tempest::Matrix4x4& matrix, float parentMass,
                                                             asset::MaterialGroup parentMaterial, float parentFriction,
                                                             const std::string& visual, const JPH::GroupFilter* filter,
                                                             uint32_t breakGroup, uint32_t group, void* parent,
                                                             bool suspended) {
  float mass=0;
  std::vector<std::pair<asset::MaterialGroup,double>> volumes;
  for(const auto i:members) {
    const auto& piece=mesh.pieces[i];
    mass+=float(parentMass*piece.volume/mesh.volume);
    auto found=std::find_if(volumes.begin(),volumes.end(),[&](const auto& entry) { return entry.first==piece.group; });
    if(found==volumes.end()) volumes.emplace_back(piece.group,piece.volume);
    else found->second+=piece.volume;
    }
  auto dominant=volumes.front();
  for(const auto& entry:volumes)
    if(entry.second>dominant.second) dominant=entry;
  const auto material=mesh.version==3 ? dominant.first : parentMaterial;
  const float friction=mesh.version==3 ? DynamicWorld::materialFriction(material) : parentFriction;
  JPH::ShapeRefC shape=mesh.pieces[members.front()].hull;
  if(members.size()>1) {
    JPH::StaticCompoundShapeSettings compound;
    for(const auto i:members)
      for(const auto& hull:mesh.pieces[i].hulls)
        compound.AddShape(JPH::Vec3::sZero(),JPH::Quat::sIdentity(),hull);
    const auto result=compound.Create();
    if(result.HasError()) Tempest::Log::e("fracture: bond group of ",visual,": ",result.GetError().c_str());
    else shape=result.Get();
    }
  // Debris from the size that stops a blade blocks characters; smaller pieces take another layer that
  // their queries never collect. A body keeps its layer: only a remnant divides, into new bodies.
  const auto size=shape->GetLocalBounds().GetSize();
  float largest=0;
  for(int axis=0;axis<3;++axis) {
    const float scale=Tempest::Vec3(matrix.at(axis,0),matrix.at(axis,1),matrix.at(axis,2)).length();
    largest=std::max(largest,size[JPH::uint(axis)]*scale);
    }
  const int category=largest>=CollisionWorld::fragmentBlockSize ? DynamicWorld::C_Fragment : DynamicWorld::C_FragmentSmall;
  auto body=world.addDynamicBody(shape,matrix,friction,mass,category,false,suspended);
  if(filter!=nullptr) body->setFracturePiece(filter,breakGroup,group);
  // Blades, arrows and spells find the prop of a remnant by this payload.
  body->setPayload(parent,DynamicWorld::P_Fragment);
  body->setLabel(visual+" fragment");
  body->setNoiseProfile(impactMaterial(material),material,visual+" fragment");
  body->setBuoyancyFraction(vobBuoyancyFraction(material));
  return body;
  }

void launchFragment(CollisionWorld::DynamicBody& fragment, const std::vector<uint32_t>& members, const FractureMotion& motion,
                    const Tempest::Vec3& center, const Tempest::Vec3& velocity, const Tempest::Vec3& omega,
                    const Tempest::Vec3& point, const Tempest::Vec3& direction, size_t version, bool outward) {
  const auto hit=direction.quadLength()>1.e-12f ? Tempest::Vec3::normalize(direction) : Tempest::Vec3();
  const auto r=(fragment.centerOfMass()-center)*.01f;
  const Tempest::Vec3 tangential(omega.y*r.z-omega.z*r.y,omega.z*r.x-omega.x*r.z,omega.x*r.y-omega.y*r.x);
  if(members.size()>1) {
    // A joined group keeps the inherited motion and takes the blow by its own centre of
    // mass: no push from the prop's centre and no added spin.
    const float distance=(fragment.centerOfMass()-point).length();
    auto added=hit*(motion.hit*std::exp(-distance/motion.falloff));
    const float speed=added.length();
    if(speed>motion.cap) added*=motion.cap/speed;
    fragment.setVelocity(velocity+tangential*100.f+added,omega);
    return;
    }
  const size_t i=members.front();
  // A small separation velocity releases touching cut faces. Linear and
  // angular momentum inherited from the intact body remain the base motion.
  auto push=r.quadLength()>1.e-6f && outward ? Tempest::Vec3::normalize(r) : Tempest::Vec3();
  auto spin=Tempest::Vec3();
  if(version==3) {
    const float distance=(fragment.centerOfMass()-point).length();
    push=push*motion.outward+hit*(motion.hit*std::exp(-distance/motion.falloff));
    const float speed=push.length();
    if(speed>motion.cap) push*=motion.cap/speed;
    const Tempest::Vec3 axis(hit.y*r.z-hit.z*r.y,hit.z*r.x-hit.x*r.z,hit.x*r.y-hit.y*r.x);
    if(axis.quadLength()>1.e-12f)
      spin=Tempest::Vec3::normalize(axis)*(motion.spin*float(i%8+1)/8.f);
    }
  else push*=40.f;
  fragment.setVelocity(velocity+tangential*100.f+push,omega+spin);
  }
}

void DynamicWorld::breakMovableVob(BodyData& obj) {
  if(!obj.pendingBreak || obj.body==nullptr) return;
  const auto started=std::chrono::steady_clock::now();
  const auto matrix=obj.body->matrix();
  const auto velocity=obj.body->velocity(),omega=obj.body->angularVelocity();
  const auto center=obj.body->centerOfMass();
  const auto& mesh=*obj.movableShape->fracture;
  // Bonds of format 3 decide which pieces stay joined: the blow point in the visual's frame.
  std::vector<uint32_t> pieceGroup(mesh.pieces.size());
  for(uint32_t i=0;i<pieceGroup.size();++i) pieceGroup[i]=i;
  std::vector<bool> broken(mesh.bonds.size(),true);
  if(!mesh.bonds.empty()) {
    auto inverse=matrix;
    inverse.inverse();
    auto local=obj.breakPoint;
    inverse.project(local);
    const float reachScale = obj.burnBreak ? 1.65f : fractureFrostReachScale(obj.frostBrittle);
    pieceGroup=fractureGroups(mesh,movableVobs->fractureBonds,obj.breakHit,local,&broken,reachScale);
    }
  if(!obj.burnBreak && obj.frostBrittle>=0.35f && elemental!=nullptr)
    ++elemental->frostBreaks;
  const auto members=fractureMembers(pieceGroup);
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> fragments;
  fragments.reserve(members.size());
  const uint32_t breakGroup=mesh.version==3 ? world->newFractureGroup() : 0;
  const auto breakFilter=mesh.version==3 ? fractureGroupFilter(mesh,pieceGroup,uint32_t(members.size())) : nullptr;
  // All hulls, triangle data and GPU meshes are prepared while loading the
  // visual. The replacement only installs native bodies and transfers motion.
  float lift=0;
  for(uint32_t g=0;g<members.size();++g) {
    auto body=addFragmentBody(*world,mesh,members[g],matrix,obj.movableMass,obj.movableShape->material,
                              obj.movableShape->friction,obj.visual,breakFilter.GetPtr(),breakGroup,g,&obj);
    launchFragment(*body,members[g],movableVobs->fractureMotion,center,velocity,omega,obj.breakPoint,obj.breakDirection,mesh.version);
    if(obj.className=="fence") {
      // Fixed posts can extend through a one-sided terrain triangle. Release
      // the pieces together so lifting a post cannot ram it into a rail.
      JPH::Vec3 lo,hi;
      body->getAabb(lo,hi);
      const auto low=CollisionWorld::toCentimeters(lo);
      if(terrainReady(low,CollisionWorld::toCentimeters(hi)))
        for(const auto& hit:world->overlaps(*body,0,1u<<C_Landscape))
          if(hit.axis.y<=-.6f && hit.depth>0)
            lift=std::max(lift,hit.point2.y-low.y);
      }
    fragments.push_back(std::move(body));
    }
  for(auto& body:fragments) {
    if(lift>0)
      body->setPosition(body->position()+Tempest::Vec3(0,lift,0));
    // A character the new body appeared around passes it until they separate.
    world->passCharacterOverlaps(*body);
    }
  obj.current=matrix;
  obj.pose->transform=matrix;
  obj.pose->broken=true; // Existing pinned arrows invalidate this parent.
  obj.body.reset();
  obj.query.clear();
  obj.fragments=std::move(fragments);
  obj.fragmentGroup=std::move(pieceGroup);
  obj.fragmentBondBroken=std::move(broken);
  obj.fragmentCollisionGroup=breakGroup;
  obj.fragmentSleepTime.assign(obj.fragments.size(),-1);
  obj.fragmentPermanent.assign(obj.fragments.size(),false);
  obj.fragmentRemnant.assign(obj.fragments.size(),{});
  chooseLastingGroups(obj);
  obj.pendingBreak=false;
  obj.trace=obj.tilted=false;
  obj.fragmentsWereSleeping=false;
  emitBreakNoise(obj,center);
  if(auto* probe=BenchProbe::get(); probe!=nullptr && probe->active())
    probe->destructionBreak(reinterpret_cast<uintptr_t>(&obj),obj.fragmentGroup.size(),
                            float(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()),false);
  syncFragments(obj);
  }

void DynamicWorld::chooseLastingGroups(BodyData& obj) {
  // Keep stable piece and group indices throughout cleanup and save/load. The three largest
  // present groups by volume stay; equal volumes are ordered by group index (by smallest piece).
  // A group that drops out of the three starts the usual cleanup time from now.
  const auto& mesh=*obj.movableShape->fracture;
  std::vector<double> groupVolume(obj.fragments.size(),0.);
  for(size_t i=0;i<mesh.pieces.size() && i<obj.fragmentGroup.size();++i)
    if(obj.fragmentGroup[i]<groupVolume.size()) groupVolume[obj.fragmentGroup[i]]+=mesh.pieces[i].volume;
  std::vector<size_t> largest;
  for(size_t g=0;g<obj.fragments.size();++g)
    if(obj.fragments[g]!=nullptr) largest.push_back(g);
  std::stable_sort(largest.begin(),largest.end(),[&](size_t a,size_t b) {
    return groupVolume[a]>groupVolume[b];
    });
  std::vector<bool> lasting(obj.fragments.size(),false);
  for(size_t i=0;i<std::min(size_t(3),largest.size());++i)
    lasting[largest[i]]=true;
  for(size_t g=0;g<obj.fragments.size();++g) {
    if(obj.fragmentPermanent[g] && !lasting[g]) obj.fragmentSleepTime[g]=-1;
    obj.fragmentPermanent[g]=lasting[g];
    }
  }

void DynamicWorld::emitBreakNoise(const BodyData& obj, const Tempest::Vec3& center) {
  PhysicsNoise noise;
  noise.position=center;
  // Some wooden Gothic barrels label their source mesh as stone. Keep that
  // authored density/friction for physics, but use the destructible class for
  // the sound of the newly exposed material.
  const bool wooden=obj.fractureRule->className=="crate" || obj.fractureRule->className=="barrel" ||
                    obj.fractureRule->className=="fence";
  noise.material=wooden ? MAT_WOOD : MAT_CLAY;
  noise.surface=wooden ? asset::MaterialGroup::WOOD : asset::MaterialGroup::STONE;
  noise.what=obj.burnBreak ? (obj.visual+" burn break")
                           : (obj.frostBrittle>=0.35f ? (obj.visual+" frost break") : (obj.visual+" break"));
  noise.impulse=obj.breakImpulse;
  noise.volume=1.f;
  noise.radius=1600.f;
  noise.body=reinterpret_cast<uintptr_t>(&obj);
  world->emitPhysicsNoise(noise);
  }

void DynamicWorld::syncFragments(BodyData& obj) {
  if(obj.fragments.empty()) return;
  const bool sleeping=std::all_of(obj.fragments.begin(),obj.fragments.end(),[](const auto& body) {
    return body==nullptr || body->isSleeping();
    });
  if(sleeping && obj.fragmentsWereSleeping) return;
  obj.fragmentsWereSleeping=sleeping;
  if(!obj.fractureCallback) return;
  std::vector<Tempest::Matrix4x4> matrices;
  matrices.reserve(obj.fragmentGroup.size());
  // One matrix per piece: the body of its bond group.
  for(const auto group:obj.fragmentGroup) {
    const auto& body=obj.fragments[group];
    if(body!=nullptr) {
      matrices.push_back(body->matrix());
      }
    else {
      // Preserve the mesh batch-to-piece mapping while hiding retired pieces.
      auto hidden=Tempest::Matrix4x4::mkIdentity();
      hidden.translate(0,-10000000.f,0);
      matrices.push_back(hidden);
      }
    }
  obj.fractureCallback(true,matrices);
  }

void DynamicWorld::cleanupFragments(BodyData& obj) {
  bool changed=false;
  for(size_t i=0;i<obj.fragments.size();++i) {
    auto& body=obj.fragments[i];
    if(body==nullptr)
      continue;
    auto& since=obj.fragmentSleepTime[i];
    if(!body->isSleeping()) {
      since=-1;
      continue;
      }
    if(traceTime>=0 && (since<0 || traceTime<since))
      since=traceTime;
    const bool expired=since>=0 && traceTime>=since && traceTime-since>=30;
    const bool distant=!stream && hasFragmentObserver && (body->centerOfMass()-fragmentObserver).quadLength()>3000.f*3000.f;
    if(!obj.fragmentPermanent[i] && !obj.fragmentRemnant[i].pending && (expired || distant)) {
      // A group retires whole: every piece of it.
      if(auto* probe=BenchProbe::get(); probe!=nullptr && probe->active())
        for(size_t piece=0;piece<obj.fragmentGroup.size();++piece)
          if(obj.fragmentGroup[piece]==i)
            probe->destructionRetire(reinterpret_cast<uintptr_t>(&obj),piece,expired,
                                     hasFragmentObserver ? (body->centerOfMass()-fragmentObserver).length() : -1.f);
      body.reset();
      changed=true;
      }
    }
  if(changed)
    obj.fragmentsWereSleeping=false;
  }

namespace {
using Body=CollisionWorld::CollisionBody;

struct Motion {
  Tempest::Matrix4x4 matrix;
  Tempest::Vec3 linear,angular;
  Body::History history;
  bool asleep=false;

  static void write(SaveArchive& out,const Body& body) {
    out.write(body.matrix(),body.velocity(),body.angularVelocity(),body.isSleeping());
    PhysicsSave::writeHistory(out,body.history());
    }

  void read(SaveArchive& in,const Tempest::Matrix4x4& origin,const auto& platforms) {
    in.read(matrix,linear,angular,asleep);
    if(!PhysicsSave::validTransform(matrix) || !PhysicsSave::sameScale(matrix,origin) ||
       !PhysicsSave::validVelocity(linear) || !PhysicsSave::validVelocity(angular) ||
       !PhysicsSave::readHistory(in,history) ||
       (!history.support.key.empty() && !platforms.contains(history.support.key)))
      throw std::runtime_error("Invalid motion or support in dynamic group");
    }

  void restore(Body& body) const {
    body.restoreTransform(matrix,asleep);
    if(!asleep) body.setVelocity(linear,angular);
    body.restoreHistory(history);
    }
  };

bool changedGroup(const auto& obj) {
  if(obj.pose->broken || obj.pendingBreak || obj.frostBrittle>0 ||
     (obj.fractureRule && obj.health<obj.fractureRule->health)) return true;
  if(!obj.body) return false;
  const auto& body=*obj.body;
  if(!body.isSleeping() || body.support() || !PhysicsSave::sameTransform(obj.origin,body.matrix())) return true;
  const auto h=body.history();
  return obj.trace || !h.cause.empty() || h.touched || h.noise || h.wake || h.splash;
  }

int64_t readTime(uint64_t encoded) {
  if(encoded>uint64_t(INT64_MAX)+1) throw std::runtime_error("Invalid dynamic group time");
  return encoded==0 ? -1 : int64_t(encoded-1);
  }
}

// The intact hull and its destruction state are one component. A pending
// impact belongs to this snapshot, never to a particular Jolt allocation.
void DynamicWorld::saveDynamicGroups(SaveArchive& out) const {
  std::vector<const BodyData*> changed;
  for(const auto& [key,obj]:movableVobs->entities)
    if(obj->movableOwner && changedGroup(*obj)) changed.push_back(obj);
  out.setEntry("worlds/",out.worldName(),"/dynamic-groups");
  out.write(uint16_t(1),out.worldName(),uint32_t(changed.size()));
  for(const auto* obj:changed) {
    out.write(obj->key,obj->visual,obj->origin,obj->current,obj->trace,
              uint64_t(obj->traceTime)+1,obj->traceCulprit,obj->body!=nullptr);
    if(obj->body) Motion::write(out,*obj->body);
    out.write(obj->health,obj->frostBrittle,obj->burnBreak,obj->pendingBreak);
    if(obj->pendingBreak)
      out.write(uint8_t(obj->breakHit),obj->breakPoint,obj->breakDirection,obj->breakImpulse);
    out.write(uint32_t(obj->fragmentGroup.size()));
    for(auto g:obj->fragmentGroup) out.write(g);
    out.write(uint32_t(obj->fragmentBondBroken.size()));
    for(bool cut:obj->fragmentBondBroken) out.write(cut);
    out.write(uint32_t(obj->fragments.size()));
    for(size_t i=0;i<obj->fragments.size();++i) {
      const auto& body=obj->fragments[i];
      out.write(body!=nullptr,obj->fragmentPermanent[i],uint64_t(obj->fragmentSleepTime[i])+1);
      if(body) Motion::write(out,*body);
      const auto& remnant=obj->fragmentRemnant.at(i);
      out.write(remnant.damage,remnant.pending);
      if(remnant.pending)
        out.write(uint8_t(remnant.hit),remnant.point,remnant.direction,remnant.impulse);
      }
    }
  }

void DynamicWorld::loadDynamicGroups(SaveArchive& in) {
  if(!in.setEntry("worlds/",in.worldName(),"/dynamic-groups"))
    throw std::runtime_error("Missing dynamic groups");
  uint16_t schema=0;
  uint32_t count=0;
  std::string name;
  in.read(schema,name,count);
  if(schema!=1 || name!=in.worldName() || count>100000)
    throw std::runtime_error("Invalid dynamic group header");

  struct Group {
    BodyData* obj=nullptr;
    Tempest::Matrix4x4 pose;
    bool trace=false,burn=false;
    int64_t time=-1;
    std::string culprit;
    std::optional<Motion> intact;
    float health=0,frost=0;
    BodyData::Remnant hit;
    std::vector<uint32_t> parts;
    std::vector<bool> bonds,permanent;
    std::vector<int64_t> sleep;
    std::vector<std::optional<Motion>> debris;
    std::vector<BodyData::Remnant> remnants;
    };
  std::vector<Group> staged(count);
  std::set<std::string> seen;
  const auto readHit=[&](auto& hit) {
    in.read(hit.pending);
    if(!hit.pending) return;
    uint8_t kind=0;
    in.read(kind,hit.point,hit.direction,hit.impulse);
    if(kind>uint8_t(FractureHit::Spell) || !PhysicsSave::validVelocity(hit.point) ||
       !PhysicsSave::validVelocity(hit.direction) || !std::isfinite(hit.impulse))
      throw std::runtime_error("Invalid pending fracture");
    hit.hit=FractureHit(kind);
    };
  // Decode and validate the whole roster before resetting even one live body.
  for(auto& g:staged) {
    std::string key,visual;
    Tempest::Matrix4x4 origin;
    uint64_t time=0;
    bool intact=false;
    in.read(key,visual,origin,g.pose,g.trace,time,g.culprit,intact);
    auto match=movableVobs->entities.find(key);
    if(!seen.insert(key).second || match==movableVobs->entities.end() || !match->second->movableOwner ||
       match->second->visual!=visual || !PhysicsSave::sameTransform(match->second->origin,origin) ||
       !PhysicsSave::validTransform(g.pose) || !PhysicsSave::sameScale(g.pose,origin))
      throw std::runtime_error("Unknown or invalid dynamic placement: "+key);
    g.obj=match->second;
    g.time=readTime(time);
    if(intact) g.intact.emplace().read(in,origin,movableVobs->platforms);
    in.read(g.health,g.frost,g.burn);
    readHit(g.hit);
    uint32_t pieces=0,bonds=0,groups=0;
    in.read(pieces);
    if(pieces>64 || !(g.frost>=0 && g.frost<=1) || !(g.health>=0 && std::isfinite(g.health)) ||
       (g.obj->fractureRule && g.health>g.obj->fractureRule->health) ||
       (pieces && (intact || g.hit.pending)) || (g.hit.pending && (g.health>.001f || !intact)))
      throw std::runtime_error("Invalid dynamic damage state");
    g.parts.resize(pieces);
    for(auto& part:g.parts) in.read(part);
    in.read(bonds);
    if(bonds>1024 || (!pieces && bonds)) throw std::runtime_error("Invalid fracture bonds");
    for(size_t k=0;k<bonds;++k) {
      bool cut=false;
      in.read(cut);
      g.bonds.push_back(cut);
      }
    in.read(groups);
    if(groups>pieces) throw std::runtime_error("Invalid fragment count");
    std::vector<unsigned> used(groups);
    for(auto part:g.parts) {
      if(part>=groups) throw std::runtime_error("Invalid fragment membership");
      ++used[part];
      }
    g.debris.resize(groups);
    g.remnants.resize(groups);
    size_t permanent=0;
    for(size_t j=0;j<groups;++j) {
      bool present=false,lasting=false;
      in.read(present,lasting,time);
      g.sleep.push_back(readTime(time));
      g.permanent.push_back(lasting);
      permanent+=lasting;
      if(present) g.debris[j].emplace().read(in,origin,movableVobs->platforms);
      auto& hit=g.remnants[j];
      in.read(hit.damage);
      readHit(hit);
      if(!used[j] || (!present && (lasting || hit.pending)) || (hit.pending && used[j]<2) ||
         !(hit.damage>=0 && std::isfinite(hit.damage)))
        throw std::runtime_error("Invalid remnant");
      }
    if(!pieces || !movableVobs->destructionEnabled) continue;
    const auto& mesh=g.obj->movableShape->fracture;
    if(!mesh || !g.obj->fractureRule || pieces!=mesh->pieces.size() || bonds!=mesh->bonds.size() ||
       permanent!=std::min(3u,groups) || fractureComponents(*mesh,g.bonds)!=g.parts)
      throw std::runtime_error("Fracture layout mismatch: "+key);
    prepareMovableVobShape(*g.obj);
    if(!std::isfinite(g.obj->movableMass) || g.obj->movableMass<=0)
      throw std::runtime_error("Invalid fragment mass");
    }

  {
    MovableVobs::SlotIterGuard bodiesGuard(movableVobs->bodies,movableVobs->bodiesIterDepth,
                              movableVobs->bodiesDirty,&BodyData::bodySlot);
    for(size_t i=0;i<movableVobs->bodies.size();++i) {
      auto* obj=movableVobs->bodies[i];
      if(obj!=nullptr && !obj->key.empty() && changedGroup(*obj)) {
        movableVobs->untrack(*obj);
        rebuildMovableVob(*obj);
        }
      }
  }
  for(auto& g:staged) {
    auto& obj=*g.obj;
    if(g.parts.empty()) {
      if(movableVobs->destructionEnabled && obj.fractureRule) {
        obj.health=g.health;
        obj.frostBrittle=g.frost;
        obj.burnBreak=g.burn;
        }
      if(!obj.body || !g.intact) continue;
      if(movableVobs->enabled) {
        g.intact->restore(*obj.body);
        obj.trace=g.trace;
        obj.wasSleeping=false;
        syncMovableVob(obj);
        }
      if(movableVobs->destructionEnabled && g.hit.pending) {
        obj.pendingBreak=true;
        obj.breakHit=g.hit.hit;
        obj.breakPoint=g.hit.point;
        obj.breakDirection=g.hit.direction;
        obj.breakImpulse=g.hit.impulse;
        }
      if(!obj.wasSleeping || obj.pendingBreak) movableVobs->track(obj);
      }
    else {
      if(!movableVobs->destructionEnabled) continue;
      const auto& mesh=*obj.movableShape->fracture;
      const auto members=fractureMembers(g.parts);
      const auto group=mesh.version==3 ? world->newFractureGroup() : 0;
      const auto filter=mesh.version==3 ? fractureGroupFilter(mesh,g.parts,uint32_t(g.debris.size())) : nullptr;
      std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> bodies(g.debris.size());
      for(uint32_t i=0;i<bodies.size();++i) {
        if(!g.debris[i]) continue;
        auto& body=bodies[i];
        body=addFragmentBody(*world,mesh,members[i],g.debris[i]->matrix,obj.movableMass,obj.movableShape->material,
                             obj.movableShape->friction,obj.visual,filter.GetPtr(),group,i,&obj,stream!=nullptr);
        g.debris[i]->restore(*body);
        if(!stream) world->passCharacterOverlaps(*body);
        }
      obj.body.reset();
      obj.query.clear();
      obj.pose->transform=obj.current=g.pose;
      obj.pose->broken=true;
      obj.health=0;
      obj.trace=obj.tilted=obj.pendingBreak=false;
      obj.fragmentCollisionGroup=group;
      obj.fragments=std::move(bodies);
      obj.fragmentGroup=std::move(g.parts);
      obj.fragmentBondBroken=std::move(g.bonds);
      obj.fragmentSleepTime=std::move(g.sleep);
      obj.fragmentPermanent=std::move(g.permanent);
      obj.fragmentRemnant=std::move(g.remnants);
      obj.fragmentsWereSleeping=false;
      movableVobs->track(obj);
      syncFragments(obj);
      }
    obj.traceTime=g.time;
    obj.traceCulprit=std::move(g.culprit);
    restoreSupport(obj);
    if(stream) stream->changed(obj);
    if(g.parts.empty() && movableVobs->destructionEnabled && obj.fractureRule &&
       (obj.frostBrittle>0.f || obj.burnBreak) && !obj.pendingBreak &&
       obj.body!=nullptr && obj.body->resident()) {
      if(elemental==nullptr)
        elemental=std::make_unique<ElementalState>();
      elemental->activateProp(obj);
      }
    }
  }

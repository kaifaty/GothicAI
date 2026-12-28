#pragma once

#include "islandhero.h"
#include "islandworld.h"
#include "prediction.h"
#include "asset/worldmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/dynamicworld.h"
#include "physics/physicmeshshape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

namespace island_test {

inline void checkMovement(island::World& world) {
  using Tempest::Vec3;
  using State = island::Hero::State;
  const auto check = [](bool ok,const char* why) {
    if(!ok)
      throw std::runtime_error(why);
    };

  // Same offshore test area as the slope contract. A flat stone floor
  // ends at a vertical face 8 m from the origin, too high to step over.
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  mesh.vertices = {{0,0,-200},{800,0,-200},{800,0,200},{0,0,200},{800,300,-200},{800,300,200}};
  mesh.polygons.vertex_indices = {0,1,2, 0,2,3, 1,4,5, 1,5,2};
  mesh.polygons.material_indices = {0,0,0,0};
  std::unique_ptr<PhysicMeshShape> shape(PhysicMeshShape::load(PackedMesh(mesh,PackedMesh::PK_Physic)));
  auto at = Tempest::Matrix4x4::mkIdentity();
  at.translate(15000.f,300.f,14000.f);
  auto wall = world.physics().addStaticObj(shape.get(),at,"ISLAND_PREDICTION_WALL");
  check(!wall.isEmpty(),"Missing prediction wall");

  constexpr uint32_t Cut = 240;
  constexpr uint32_t Steps = 276;
  const auto duration = [](uint32_t i) { return i*1000/60-(i-1)*1000/60; };
  const auto command = [](uint32_t i) {
    PlayerCommand c;
    c.run = true;
    c.forward = i>210 ? 0.f : (i>60 && i<=90 ? -1.f : 1.f);
    c.jump = i==111;
    return c;
    };

  // Cache one authoritative trace. Both modes see exactly the same snapshots.
  island::Hero hero(world.physics(),Vec3(15100,305,14000),0);
  for(uint32_t i=1;i<=30;++i)
    hero.tick({},duration(i));
  check(hero.onGround() && std::abs(hero.position().y-300.f)<2.f,"Missing stone floor");
  std::array<State,Steps+1> host{};
  host[0] = hero.state();
  for(uint32_t i=1;i<=Steps;++i) {
    if(i==Cut)
      hero.teleport(Vec3(15350,305,14000),0);
    // One missing movement step forces a real nonzero correction.
    hero.tick(i==35 ? PlayerCommand{} : command(i),duration(i));
    host[i] = hero.state();
    }
  check(host[210].feet.x>15740.f && host[210].feet.x<15800.f &&
        std::abs(host[210].feet.x-host[200].feet.x)<1.f,"Hero failed to stop at the wall");
  check(host[130].feet.y>345.f && host[210].jumpCount==host[0].jumpCount+1 &&
        host[210].landCount==host[0].landCount+1,"Expected one jump and landing before teleport");

  // 60 Hz simulation, one snapshot per three commands. The trace is indexed
  // by processed input, so the delay already includes both directions.
  for(const uint32_t delay:{4u,10u})
    for(const uint32_t fps:{30u,60u,120u}) {
      uint32_t baselineStart = 0, baselineReverse = 0, baselineHolds = 0;
      double baselineJitter = 0;
      for(const bool predict:{false,true}) {
        Jivat::Network::Prediction history;
        const modkit::EntityId id{1};
        check(history.reset(1,id,0,0,hero,host[0]),"Missing initial state");
        std::vector<float> corrections;
        uint32_t first = 0, reverse = 0, holds = 0, samples = 0, jumpEvents = 0;
        double squared = 0;
        bool airborne = false;
        float previous = hero.position().x;
        uint32_t step = 0, epoch = 1;
        for(uint32_t frame=1;frame<=Steps*fps/60;++frame) {
          while(step<frame*60/fps) {
            ++step;
            if(predict) {
              check(history.record(step,command(step),duration(step)),"Prediction history gap");
              hero.tick(command(step),duration(step));
              }
            if(step<=delay || (step-delay)%3!=0)
              continue;
            const uint32_t ack = step-delay;
            if(ack==Cut) {
              ++epoch;
              // Drop every pending command from the old timeline. Advance
              // the new timeline to the present with neutral input.
              check(history.reset(epoch,id,ack,ack,hero,host[ack]),"Teleport reset failed");
              if(predict)
                for(uint32_t j=ack+1;j<=step;++j) {
                  check(history.record(j,{},duration(j)),"Missing neutral input");
                  hero.tick({},duration(j));
                  }
              check(std::abs(hero.position().x-15350.f)<1.f,"Blended teleport");
              continue;
              }
            const auto before = hero.position();
            if(predict)
              check(history.reconcile(epoch,id,ack,ack,hero,host[ack]),"Owner correction rejected");
            else
              hero.restore(host[ack]);
            corrections.push_back((hero.position()-before).length());
            }

          if(step>=210 && step<Cut)
            check(std::abs(hero.position().x-host[210].feet.x)<1.f,"Client crossed or left the wall");
          // Inspect the displayed end state once per presentation frame.
          // Replayed commands never dispatch a second presentation event.
          if(hero.jumping() && !airborne)
            ++jumpEvents;
          airborne = hero.jumping();
          const float dx = hero.position().x-previous;
          previous = hero.position().x;
          if(first==0 && dx>0.1f)
            first = frame;
          if(reverse==0 && frame>fps && dx< -0.1f)
            reverse = frame-fps;
          // Only count unobstructed straight segments after both modes
          // have caught up with each change in direction.
          if((step>15 && step<=57) || (step>75 && step<=87) || (step>105 && step<=150)) {
            ++samples;
            if(std::abs(dx)<0.1f)
              ++holds;
            const double error = std::abs(dx)-island::Hero::speed(true)*100./fps;
            squared += error*error;
            }
          }
        check(epoch==2 && (hero.position()-host.back().feet).length()<1.f,"Teleport did not converge");
        check(first && reverse && jumpEvents==1 && hero.jumps()==host[0].jumpCount+1,
              "Missing start, reversal or unique jump event");
        std::sort(corrections.begin(),corrections.end());
        const float p95 = corrections[(corrections.size()*95-1)/100];
        const double jitter = std::sqrt(squared/samples);
        std::printf("movement fps=%u rtt_ms=%.2f prediction=%d start_ms=%.2f reverse_ms=%.2f "
                    "p95_cm=%.3f max_cm=%.3f held=%u/%u jitter_cm=%.3f jump_events=%u\n",
                    fps,delay*1000./60,int(predict),first*1000./fps,reverse*1000./fps,
                    p95,corrections.back(),holds,samples,jitter,jumpEvents);
        if(!predict) {
          baselineStart = first;
          baselineReverse = reverse;
          baselineHolds = holds;
          baselineJitter = jitter;
          }
        else {
          check(first<baselineStart && reverse<baselineReverse,"No input latency improvement");
          check(holds<baselineHolds && jitter<baselineJitter,"No improvement in motion continuity");
          check(p95<1.f && corrections.back()>4.f && corrections.back()<7.f,"Unexpected replay correction");
          }
        }
      }
  }

}

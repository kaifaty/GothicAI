#include "attachmentgroup.h"

#include "resources.h"
#include "worldbase.h"
#include "world/chunkresidency.h"
#include "world/componentstream.h"
#include "world/world.h"
#include "world/worldsound.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

namespace {
Matrix4x4 matrix(const WorldEntities::Pose& pose) {
  const auto& r=pose.rotation;
  const auto& p=pose.position;
  return Matrix4x4(r[0].x,r[1].x,r[2].x,p.x,
                   r[0].y,r[1].y,r[2].y,p.y,
                   r[0].z,r[1].z,r[2].z,p.z,
                   0,0,0,1);
  }
}

AttachmentGroup::AttachmentGroup(World& world, std::string_view name, bool staticDraw)
  :world(world),definition(loadAttachments(name)),nodes(definition->nodes.size()),staticDraw(staticDraw) {
  for(size_t i=0;i<nodes.size();++i) {
    const auto& src=definition->nodes[i];
    auto& node=nodes[i];
    if(src.parent==UINT32_MAX) {
      // A stock root is the socket itself. Layer roots specify an offset from it.
      node.local=definition->slotLocal ? matrix(src.pose) : Matrix4x4::mkIdentity();
      } else {
      node.local=matrix(definition->nodes[src.parent].pose);
      node.local.inverse();
      node.local.mul(matrix(src.pose));
      if(!src.particle.empty())
        nodes[src.parent].hasFire=true;
      }
    }
  world.attachments.push_back(this);
  }

AttachmentGroup::~AttachmentGroup() {
  if(auto* queue=world.componentStream.get())
    for(auto& node:nodes)
      for(auto& request:node.requests)
        if(request.ticket) queue->cancel(request.ticket);
  std::erase(world.attachments,this);
  }

void AttachmentGroup::Node::move() {
  const auto pos=position();
  if(model) {
    model->setObjMatrix(transform);
    model->setTexturePosition(pos);
    }
  if(light) {
    light->setPosition(pos);
    light->setYaw(std::atan2(transform[0][2],transform[0][0]));
    }
  if(collision) collision->setObjMatrix(transform);
  if(particles) particles->setObjMatrix(transform);
  }

void AttachmentGroup::setObjMatrix(const Matrix4x4& socket) {
  for(size_t i=0;i<nodes.size();++i) {
    const auto& src=definition->nodes[i];
    auto& node=nodes[i];
    node.transform=src.parent==UINT32_MAX ? socket : nodes[src.parent].transform;
    node.transform.mul(node.local);
    node.transform.set(3,1,node.transform.at(3,1)+src.up);
    node.move();
    }
  if(!placed) {
    placed=true;
    tick();
    }
  }

void AttachmentGroup::tick() {
  if(!placed) return;
  using Queue=WorldEntities::ComponentQueue;
  using Kind=WorldEntities::Kind;
  using State=ChunkResidency::State;
  auto* queue=world.componentStream.get();
  const auto* residency=world.chunkResidency();
  for(size_t i=0;i<nodes.size();++i) {
    const auto& src=definition->nodes[i];
    auto& node=nodes[i];
    const auto pos=node.position();
    // Register the shape once. TerrainObjects owns body admission independently
    // of whether the model is drawn or the socket is in particle range.
    if(src.collision && !node.collision) {
      if(auto* mesh=Resources::loadMesh(src.mesh))
        node.collision.emplace(*mesh,*world.physic(),false,node.transform);
      }
    const auto previous=node.model || node.light ? State::Far : State::Outside;
    const auto state=residency ? residency->desired(ChunkId::fromPosition(pos.x,pos.z),previous) : State::Near;
    const bool visible=state!=State::Outside;
    const bool decal=src.sprite && src.facing==asset::SpriteAlignment::NONE;
    auto demand=[&](Part part,Kind kind,bool wanted,bool resident) {
      const auto reason=part==Voice ? Queue::Reason::Listener :
                        state==State::Near ? Queue::Reason::NearView : Queue::Reason::View;
      auto& request=node.requests[part];
      if(request.ticket) {
        if(wanted==request.wanted && reason==request.reason) return;
        queue->cancel(request.ticket);
        request.ticket=0;
        }
      if(wanted==resident) return;
      if(!queue) {
        apply(i,part,wanted);
        return;
        }
      request.reason=reason;
      request.wanted=wanted;
      request.ticket=queue->schedule(kind,reason,1,[this,i,part,wanted](Queue::Time) {
        nodes[i].requests[part].ticket=0;
        apply(i,part,wanted);
        return true;
        });
      };

    if(!src.mesh.empty() || decal)
      demand(Model,Kind::Model,visible,bool(node.model));
    if(src.light && (src.light->on || src.light->is_static))
      demand(Light,Kind::Light,visible,bool(node.light));
    if(!src.particle.empty() || (src.sprite && !decal))
      demand(Particles,Kind::Particle,world.isInPfxRange(pos),bool(node.particles));
    if(src.sound) {
      const bool wanted=world.sound()->wantsAttachment(*src.sound,pos);
      const bool playing=!node.voice.isEmpty();
      demand(Voice,Kind::Sound,wanted,playing);
      if(playing && wanted) world.sound()->updateAttachment(node.voice,*src.sound,pos);
      }
    }
  }

void AttachmentGroup::apply(size_t i,Part part,bool wanted) {
  // Resolve the live socket at publication. It can move while a ticket waits.
  auto& node=nodes[i];
  const auto& src=definition->nodes[i];
  switch(part) {
    case Model:
      if(!wanted) { node.model.reset(); return; }
      if(src.sprite && src.facing==asset::SpriteAlignment::NONE)
        node.model.emplace(world.addDecalView(*src.sprite));
      else if(auto* mesh=Resources::loadMesh(src.mesh))
        node.model.emplace(world.addStaticView(mesh,staticDraw));
      node.move();
      return;
    case Light: {
      if(!wanted) { node.light.reset(); return; }
      auto& light=node.light.emplace(world.addLight(*src.light));
      light.configureLamp(*src.light,src.lamp,node.hasFire);
      const float height=-node.local.at(3,1);
      if(src.parent!=UINT32_MAX && height>15 && height<140)
        light.setVolOffsetY(height);
      node.move();
      return;
      }
    case Particles:
      if(!wanted) { node.particles.reset(); return; }
      if(src.sprite)
        node.particles.emplace(world,*src.sprite,src.facing,src.bias);
      else
        node.particles.emplace(world,src.particle,src.lamp.flicker.active() ? &src.lamp.flicker : nullptr);
      node.particles->setObjMatrix(node.transform);
      node.particles->setLooped(true);
      node.particles->setActive(true);
      return;
    case Voice:
      world.sound()->updateAttachment(node.voice,*src.sound,node.position());
      return;
    case Count:
      break;
    }
  }

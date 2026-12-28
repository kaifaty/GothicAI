#pragma once

#include "world/mechanism.h"
#include "world/world.h"
#include "worldentities.h"

namespace WorldFixture {

inline std::shared_ptr<WorldEntities::SceneEntry> makeMob(World& world,uint32_t handle,std::string_view name,
                                                   float x,float y,float z,bool chest=false,float radius=10.f) {
  auto row=std::make_shared<WorldEntities::SceneEntry>();
  row->handle=handle;
  row->placement=WorldEntities::Key::placed(world.name(),"fixture",std::to_string(handle));
  row->role=chest ? WorldEntities::Role::Container : WorldEntities::Role::Use;
  row->use=std::make_shared<WorldEntities::UseDetails>();
  auto& interaction=world.mechanism(*row)->interaction.emplace();
  interaction.type=chest ? WorldEntities::Interaction::Container : WorldEntities::Interaction::Generic;
  interaction.name=name;
  interaction.states=1;
  row->name=name;
  row->position={x,y,z};
  row->bounds={{x-radius,y,z-radius},{x+radius,y+2*radius,z+radius}};
  row->visible=true;
  row->visual=std::make_shared<asset::Visual>();
  row->visual->type=asset::VisualType::UNKNOWN;
  return row;
  }

}

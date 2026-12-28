#include "fireplace.h"

#include "asset/worldtypes.h"

FirePlace::FirePlace(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& vob, Flags flags)
  : Interactive(parent,world,vob,flags){
  groupName = vob.use->group;
  fireSlot  = vob.use->socket;
  }

void FirePlace::load(Serialize& fin) {
  Interactive::load(fin);
  onStateChanged();
  }

void FirePlace::moveEvent() {
  Interactive::moveEvent();

  if(fire)
    fire->setObjMatrix(mapBone(fireSlot));
  }

void FirePlace::onStateChanged() {
  if(stateId()<=0 || groupName.empty()) {
    fire.reset();
    return;
    }
  if(!fire)
    fire=std::make_unique<AttachmentGroup>(world,groupName,false);
  fire->setObjMatrix(mapBone(fireSlot));
  }

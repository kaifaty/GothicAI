#pragma once

#include "sceneinstance.h"

#include "interactive.h"
#include "attachmentgroup.h"

class FirePlace : public Interactive {
  public:
    FirePlace(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& vob, Flags flags);

  protected:
    void  load(Serialize& fin) override;
    void  moveEvent() override;
    void  onStateChanged() override;

  private:
    std::unique_ptr<AttachmentGroup> fire;
    std::string groupName;
    std::string fireSlot;
  };


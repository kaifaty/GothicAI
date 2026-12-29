#pragma once

#include "graphics/objvisual.h"
#include "placedobject.h"

class StaticObj : public PlacedObject {
  public:
    StaticObj(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& vob, Flags flags);
    ~StaticObj();

    std::string_view schemeName() const noexcept { return scheme; }
    bool             applyMobStateSelf(int32_t st);
    void             collectMobStateReceivers(std::vector<Interactive*>& interactives,
                                              std::vector<StaticObj*>& animatedStatics) override;

  private:
    void  moveEvent() override;
    void  physicsMoveEvent() override;
    bool  hasDynamicBody() const override;
    void  fillAttachmentSnapshot(AttachmentSnapshot& out) const override;
    bool  setMobState(std::string_view scheme,int32_t st) override;

    Tempest::Matrix4x4 visualMatrix() const;

    ObjVisual   visual;
    DynamicWorldTypes::Item staticBody;
    bool        flameOut = false;          // a flame's decal whose lamps the house has put out (graphics/houselamps.h)
    bool        aquaticSuppressed = false; // legacy compound aquatic vob replaced by world-space AquaticField instances
    bool        forestSuppressed  = false; // legacy undergrowth vob replaced by world-space ForestField instances
    bool        duckweedSeatValid = false; // duckweed mat snapped onto the exact water height (strictly below lily pads)
    float       duckweedSeatY     = 0.f;
    // The authored PlacedObject transform remains the save identity and toggle-OFF pose.
    // DynamicWorld persists the simulated transform in an optional entry.
    DynamicWorldTypes::Item movable;
    std::string scheme;
  };


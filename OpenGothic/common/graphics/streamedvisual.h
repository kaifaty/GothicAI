#pragma once

#include "worldchunksruntime.h"

#include <cstddef>
#include <string_view>

class WorldView;

class StreamedVisual {
  public:
    virtual ~StreamedVisual() = default;
    // A cold model keeps the cell cursor until its CPU work completes.
    virtual std::string_view coldModel() const = 0;
    virtual bool createView(bool required) = 0;
    // A detached camera drops all draws. The hero's return cells can keep
    // an already prepared prototype until the hero also leaves.
    virtual void releaseView(bool keepModel) = 0;
    virtual bool isViewPublished() const = 0;
    virtual bool isViewMissing() const = 0;
    virtual size_t viewNodesCount() const = 0;
    virtual size_t probePhysicsBytes() const = 0;

  protected:
    WorldView* streamView = nullptr;
    std::string_view entityKey; // owned by the world's immutable registration
    ChunkId streamCell;

  friend class WorldView;
  };

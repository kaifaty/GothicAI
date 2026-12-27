#pragma once

#include "world.h"
#include "worldobjects.h"

class World::SaveItemRecordIndexScope final {
  public:
    explicit SaveItemRecordIndexScope(const World& w) noexcept;
    ~SaveItemRecordIndexScope() noexcept;

    SaveItemRecordIndexScope(const World&&) = delete;
    SaveItemRecordIndexScope(const SaveItemRecordIndexScope&) = delete;
    SaveItemRecordIndexScope& operator=(const SaveItemRecordIndexScope&) = delete;
    SaveItemRecordIndexScope(SaveItemRecordIndexScope&&) = delete;
    SaveItemRecordIndexScope& operator=(SaveItemRecordIndexScope&&) = delete;

  private:
    WorldObjects::SaveItemRecordIndexScope scope;
  };

#pragma once

#include "resources.h"

struct Resources::TextureReload {
  Tempest::Texture2d* identity = nullptr;
  struct Payload {
    Tempest::Texture2d texture;
    uint8_t level = 0;
    };
  std::future<Payload> pending;
  Tempest::Texture2d ready;
  uint8_t level = 0;  // asked for, then read
  bool lowering = false;
  std::weak_ptr<int> queued;
  // step 4: how far the worker is, and the bytes its payload will take
  std::shared_ptr<TextureFlow::Progress> progress = std::make_shared<TextureFlow::Progress>();
  uint64_t bytes = 0;
  };

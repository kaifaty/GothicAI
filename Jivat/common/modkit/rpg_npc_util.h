#pragma once

#include "game/gamerules.h"
#include "game/npcactivityhost.h"
#include "modkit/modhost.h"
#include "modkit/modkit_text.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace modkit::detail {

inline bool hasBodyState(const Npc& npc, BodyState bs) noexcept {
  return ActivityDefinitions::bodyStateContains(int32_t(npc.bodyState()), int32_t(bs));
  }

inline float distBetween(const Npc& a, const Npc& b) {
  return (a.position() - b.position()).length();
  }

inline int32_t distBetween(const Npc& a, const Npc* b) {
  if(b == nullptr)
    return std::numeric_limits<int32_t>::max();
  return int32_t((a.position() - b->position()).length());
  }

inline std::optional<size_t> lookupItemBySymbol(World& world, std::string_view sym) {
  if(const size_t id = world.rules().findSymbolIndex(sym); id != size_t(-1))
    return id;
  std::string_view ns = "base_gothic";
  if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr)
    ns = mh->registry()->activeGameNamespace();
  std::string cid;
  cid.reserve(ns.size() + 1u + sym.size());
  cid.append(ns);
  cid.push_back(':');
  for(char c : sym)
    cid.push_back(GothicText::asciiLower(c));
  const size_t id = world.rules().findSymbolIndex(cid);
  return id != size_t(-1) ? std::optional<size_t>(id) : std::nullopt;
  }

template <class CallbacksT>
inline uint32_t rollRng(World& world, const Npc& npc, uint32_t bound, const CallbacksT& cb) {
  if(bound == 0)
    return 0;
  if(cb.randFn)
    return cb.randFn(bound, &npc);
  return world.rules().rand(bound, &npc);
  }

} // namespace modkit::detail

#pragma once

#include "game/gamesession.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The headless host passes a base WebSocket URL and owns this connection
// within one game session. Recreate it after disconnection. Destroy it before
// the game session. Call all methods on the game thread using a monotonic clock.
class SessionSpeech final {
  public:
    using Listeners = std::function<std::vector<uint32_t>(modkit::EntityId)>;
    using Deliver = std::function<void(uint32_t,std::string_view,std::span<const uint8_t>)>;
    static constexpr uint64_t TimeoutMs = 30000;

    SessionSpeech(GameSession& game, std::string url);
    ~SessionSpeech();

    bool connected() const;
    size_t pending() const;
    // The host chooses the NPC, persona, audience and eligible connections.
    // Accept exactly one of UTF-8 text or mono 16 kHz signed 16-bit LE PCM.
    bool submit(uint32_t source, uint64_t sequence, modkit::EntityId npc,
                std::string_view persona, std::string_view name, GameSession::ReplyAudience audience,
                std::span<const uint32_t> listeners, std::string_view text,
                std::span<const uint8_t> pcm, uint64_t nowMs);
    // One callback per eligible connection. Views expire when the callback returns.
    void pump(uint64_t nowMs, const Listeners& listeners, const Deliver& deliver);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
  };

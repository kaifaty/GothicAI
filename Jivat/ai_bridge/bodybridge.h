#pragma once

#include <rapidjson/document.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

class Npc;
class World;

// Bridges real-time body observations and body control commands between the
// WebSocket transport and BodyObservations / BodyController.
class BodyBridge final {
  public:
    using SendFn     = std::function<void(std::string&&)>;
    using RawSendFn  = std::function<bool(std::string&&)>;
    using ResultFn   = std::function<void(std::string_view req, bool ok, std::string_view err, std::string_view value)>;
    using BusyFn     = std::function<bool(const Npc& npc, std::string_view symbol)>;

    void resetObservations();
    void finishReset(World* world);
    void onReconnect(World* world);
    void onDisconnect();
    void onStartLoading(bool connected, const SendFn& send);
    void onWatch(World& world, const rapidjson::Value& msg, const ResultFn& sendResult);
    void onControl(World& world, const rapidjson::Value& msg, const BusyFn& isConversationBusy,
                   const SendFn& send, const ResultFn& sendResult);
    // Flushes queued observations, controller events (only when non-empty), and policy reports.
    void flushTelemetry(size_t bufferedBytes, const RawSendFn& trySendRaw, const SendFn& send);

  private:
    uint64_t generation   = 0;
    bool     resetPending = false;
  };

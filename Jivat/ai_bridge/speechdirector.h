#pragma once

#include <Tempest/SoundEffect>
#include <rapidjson/document.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "chatoverlay.h"
#include "linelibrary.h"
#include "modkit/entityid.h"
#include "npcfind.h"
#include "playervoice.h"

class Npc;
class World;

// Owns spoken AI lines, streamed TTS voices, player PTT voice, subtitle/chat/deal UI,
// listener/thinker eye-contact state, and NPC-to-NPC accent listening.
class SpeechDirector final {
  public:
    using SendFn        = std::function<void(std::string&&)>;
    using ConnectedFn   = std::function<bool()>;
    using RefreshChronFn = std::function<void()>;

    SpeechDirector(SendFn send, ConnectedFn isConnected, RefreshChronFn refreshChronicle);

    void shutdown();
    void finishPlayerVoice() { playerVoice.finish(); }
    void onStartLoading();
    void onSessionUnload();
    void onDisconnect();

    void tick(World& world, uint64_t appTick);
    void tickChat(bool hideChat);

    // Host hooks for AI_Output external text and sound playback.
    bool lookupExternalMessage(std::string_view id, std::string_view& text, uint32_t& time);
    bool lookupExternalSound(std::string_view file, std::vector<uint8_t>& wav) const;
    bool isBusy() const;

    // Runtime story-graph lines voiced by the server.
    std::string storyLine(const std::string& npc, const std::string& text);
    void        askVoice(const std::string& line, const std::string& npc, const std::string& text);

    // Protocol message handlers.
    void onSay(World& world, const rapidjson::Value& msg, Npc* attachedNpc);
    void onSayAudio(World& world, const rapidjson::Value& msg);
    void onSayFace(World& world, const rapidjson::Value& msg);
    void onChatText(World& world, const rapidjson::Value& msg);
    void onChatStatus(World& world, const rapidjson::Value& msg);
    void onTranscript(const rapidjson::Value& msg);
    void onHush(World& world, const rapidjson::Value& msg);
    void onDealShow(World& world, const rapidjson::Value& msg);
    void onDealHide(std::string_view deal);
    void onFeatToast(const rapidjson::Value& msg);
    void onPttAudio(World& world, const rapidjson::Value& msg, uint64_t appTick);

    // Player speech, text chat, and debug deal queries.
    void        sendPtt(std::string_view type, std::string_view audio = {});
    void        submitChat(const std::string& text);
    std::string dealJson() const;
    std::string debugPressDeal();
    std::string debugDeclineDeal();
    void        ensureChat();

    // O(1) EntityId lookup with safe fallback to AiNpc::npcBySymbol on cache miss/invalidation.
    static Npc* resolveNpc(World& world, std::string_view symbol, modkit::EntityId& cachedId,
                           bool* missing = nullptr);

  private:
    struct Voice final {
      std::string                  line;
      std::string                  npc;
      modkit::EntityId             npcId;
      std::shared_ptr<VoiceBuffer> buf;
      Tempest::SoundEffect         effect;
      uint64_t                     startedAt  = 0;      // world ticks
      uint64_t                     drainedAt  = 0;      // app ticks
      bool                         sized      = false;  // the line got its real length
      bool                         overlay    = false;  // said on the move: no output barrier to correct
      bool                         npcMissing = false;  // fallback scan confirmed entity is gone
      };

    struct OriginalLine final {
      std::string npc, to, wireId;
      };

    struct Addressed final {
      std::string      to, line;    // the npc it is said to, the line
      modkit::EntityId npcId;       // cached EntityId of the speaker (map key)
      modkit::EntityId toId;        // cached EntityId of `to`
      uint64_t         until = 0;   // tick: no longer
      int32_t          heard = 0;   // accents it heard
      };

    static constexpr uint64_t ThinkMax = 12000;  // ms: no answer by then, it stops thinking

    void        voiceStoryLine(World& world, const rapidjson::Value& msg, std::string_view id);
    void        startVoice(const LineLibrary::Line& line);
    void        correctBarrier(World& world, Voice& v);
    void        tickVoices(World& world, uint64_t appTick);
    void        tickDeal(World& world);
    void        tickListener(World& world);
    void        tickAddressed(World& world);
    bool        canSpeak() const;
    std::string focusSymbol(World& world) const;
    Npc*        pickListener(World& world);
    void        onLineStarted(const LineLibrary::Line& line);
    void        onOriginalLine(std::string_view id);

    SendFn         send;
    ConnectedFn    isConnected;
    RefreshChronFn refreshChronicle;

    LineLibrary                                                                   lines;
    std::vector<Voice>                                                            voices;
    PlayerVoice                                                                   playerVoice;
    std::unordered_map<std::string,std::string,AiNpc::StringHash,AiNpc::StringEqual>  lastLine;
    std::unordered_set<std::string,AiNpc::StringHash,AiNpc::StringEqual>              voicing;
    std::unordered_map<std::string,OriginalLine,AiNpc::StringHash,AiNpc::StringEqual> originalLines;
    std::unique_ptr<ChatOverlay>                                                  chat;
    std::string                                                                   listener;
    modkit::EntityId                                                              listenerId;
    std::string                                                                   lastAddressee;
    modkit::EntityId                                                              lastAddresseeId;
    std::string                                                                   thinker;
    modkit::EntityId                                                              thinkerId;
    std::unordered_map<std::string,Addressed,AiNpc::StringHash,AiNpc::StringEqual>    addressed;
    bool                                                                          pttHeld     = false;
    uint64_t                                                                      listenUntil = 0;
    uint64_t                                                                      thinkUntil  = 0;
    uint64_t                                                                      graphLines  = 0;
  };

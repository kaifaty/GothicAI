#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

class Serialize;

// Tracks the AI memory branch of the current game session and synchronizes
// save/load branch records between the loading thread and the main thread.
class SessionBranch final {
  public:
    using SendFn = std::function<void(std::string&&)>;

    struct State final {
      std::string branch;
      std::string parent;
      int64_t     parentSeq = 0;
      int64_t     seq       = 0;
      std::string reason;
      };

    // Loading-thread save-game hooks.
    void writeSaveEntry(Serialize& fout);
    void onSessionStart(Serialize* fin);

    // Main-thread session lifecycle.
    bool beginStartLoading();
    bool isSaving() const { return saving; }
    bool finishSaved(const SendFn& send);
    // Consumes pending save/new-game state; returns true on a fresh new game.
    bool takePending(const SendFn& send, const std::function<void()>& onBranchStarted);
    void startBranch(std::string parent, int64_t parentSeq, std::string_view reason,
                     const SendFn& send, const std::function<void()>& onBranchStarted);
    void onReconnect(const SendFn& send);
    void onMemory(std::string_view branch, int64_t seq);
    void sendSession(const SendFn& send) const;

    const std::string& branch() const { return state.branch; }
    int64_t            seq()    const { return state.seq; }
    std::string        makeDeedId(uint64_t deedId) const {
      return state.branch + "/deed-" + std::to_string(deedId);
      }

  private:
    void updateSaveRecord();

    State       state;
    bool        saving = false;  // a save is in progress: the same world comes back
    std::mutex  saveSync;        // shared with the loading thread (save-game hooks)
    std::string saveRecord;      // written into the next save
    bool        pendingSession  = false;
    bool        pendingFromSave = false;
    std::string pendingParent;
    int64_t     pendingParentSeq = 0;
  };

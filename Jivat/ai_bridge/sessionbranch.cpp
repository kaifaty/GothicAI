#include "sessionbranch.h"

#include <Tempest/Log>

#include <rapidjson/document.h>

#include <stdexcept>
#include <utility>

#include "bridge_host.h"
#include "game/gamehost.h"
#include "game/serialize.h"
#include "jsonread.h"
#include "jsonwriter.h"

using namespace Tempest;

void SessionBranch::writeSaveEntry(Serialize& fout) {
  std::lock_guard<std::mutex> guard(saveSync);
  fout.setEntry(BridgeHost::SaveEntry);
  fout.write(saveRecord);
  }

void SessionBranch::onSessionStart(Serialize* fin) {
  std::string parent;
  int64_t parentSeq = 0;
  if(fin && fin->entrySize(BridgeHost::SaveEntry)) {
    if(!fin->setEntry(BridgeHost::SaveEntry))
      throw std::runtime_error("Empty AI session entry");
    std::string rec;
    fin->read(rec);
    if(fin->remainingBytes()!=0)
      throw std::runtime_error("Invalid AI session record length");
    if(!rec.empty()) {
      rapidjson::Document doc;
      doc.Parse(rec.c_str(),rec.size());
      parent = JsonRead::str(doc,"branch");
      if(doc.HasParseError() || parent.empty() || !doc.HasMember("seq") ||
         !doc["seq"].IsInt64() || doc["seq"].GetInt64()<0)
        throw std::runtime_error("Invalid AI session record");
      parentSeq = doc["seq"].GetInt64();
      }
    }
  std::lock_guard<std::mutex> guard(saveSync);
  pendingSession  = true;
  pendingFromSave = fin!=nullptr;
  pendingParent   = std::move(parent);
  pendingParentSeq = parentSeq;
  }

bool SessionBranch::beginStartLoading() {
  if(GameHost::inst().loadState()==GameHost::LoadState::Saving) {
    // the same session continues after saving: npc's stay attached
    saving = true;
    return true;
    }
  saving = false;
  return false;
  }

bool SessionBranch::finishSaved(const SendFn& send) {
  if(!saving)
    return false;
  saving = false;
  send(JsonWriter("saved").str("branch",state.branch).integer("seq",state.seq).finish());
  return true;
  }

bool SessionBranch::takePending(const SendFn& send, const std::function<void()>& onBranchStarted) {
  bool        pending  = false;
  bool        fromSave = false;
  std::string parent;
  int64_t parentSeq = 0;
  {
    std::lock_guard<std::mutex> guard(saveSync);
    std::swap(pending,pendingSession);
    fromSave = pendingFromSave;
    parent   = std::move(pendingParent);
    parentSeq = pendingParentSeq;
    }
  if(!pending) {
    // a world change: same line of play
    if(!state.branch.empty())
      return false;
    startBranch("",0,"new_game",send,onBranchStarted);
    return true;
    }
  startBranch(std::move(parent),parentSeq,fromSave ? "load" : "new_game",send,onBranchStarted);
  return !fromSave;
  }

void SessionBranch::startBranch(std::string parent, int64_t parentSeq, std::string_view reason,
                                const SendFn& send, const std::function<void()>& onBranchStarted) {
  state.branch    = BridgeHost::newBranchId();
  state.parent    = std::move(parent);
  state.parentSeq = state.parent.empty() ? 0 : parentSeq;
  state.seq       = state.parentSeq;
  state.reason    = std::string(reason);
  updateSaveRecord();
  if(state.parent.empty())
    Log::i("[ai] session ",state.branch," (",reason,")"); else
    Log::i("[ai] session ",state.branch," (",reason," from ",state.parent,"@",state.parentSeq,")");
  sendSession(send);
  if(onBranchStarted)
    onBranchStarted();
  }

void SessionBranch::onReconnect(const SendFn& send) {
  state.reason = "connect";
  sendSession(send);
  }

void SessionBranch::onMemory(std::string_view branch, int64_t seq) {
  if(branch==state.branch) {
    state.seq = seq;
    updateSaveRecord();
    }
  }

void SessionBranch::sendSession(const SendFn& send) const {
  if(state.branch.empty())
    return;
  JsonWriter j("session");
  j.str("branch",state.branch);
  if(!state.parent.empty())
    j.str("parent",state.parent).integer("parent_seq",state.parentSeq);
  j.str("reason",state.reason);
  send(j.finish());
  }

void SessionBranch::updateSaveRecord() {
  auto rec = JsonWriter("ai_session").str("branch",state.branch).integer("seq",state.seq).finish();
  std::lock_guard<std::mutex> guard(saveSync);
  saveRecord = std::move(rec);
  }

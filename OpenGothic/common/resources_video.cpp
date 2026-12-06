#include "resources.h"
#include "basestore.h"
#include "commandline.h"
#include "contentcensus.h"
#include "videodata.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

using namespace Tempest;

struct Resources::VideoBase {
  std::shared_ptr<std::atomic_bool> cancelled=std::make_shared<std::atomic_bool>(false);
  std::mutex sync;
  BaseStore::Selection selection;
  std::map<std::string,std::filesystem::path> files;
  bool ready=false;
  };

void Resources::stopVideoBase() {
  if(videoBase) videoBase->cancelled->store(true);
  if(videoWorker.joinable()) videoWorker.join();
  if(videoBase && videoBase->selection.publication.valid()) videoBase->selection.publication.wait();
  }

void Resources::startVideoBase() {
  if(inst->dev==nullptr) return;
  std::lock_guard<std::mutex> guard(inst->videoStartSync);
  if(inst->videoBase) return;
  inst->videoBase=std::make_shared<VideoBase>();
  const auto state=inst->videoBase;
  const auto gothic=std::filesystem::path(CommandLine::inst().rootPath());
  const auto mainBase=inst->automaticBase.path;
  inst->videoWorker=std::thread([state,gothic,mainBase] {
    try {
      auto selection=BaseStore::resolveVideos(gothic,mainBase,[](std::string_view message) {
        // Background selection diagnostics do not use the application's log callback.
        std::fprintf(stderr,"%.*s\n",int(message.size()),message.data());
        },state->cancelled);
      std::map<std::string,std::filesystem::path> files;
      for(const auto& entry:VideoData::readIndex(selection.path)) files.emplace(entry.source.name,selection.path/entry.file);
      std::lock_guard<std::mutex> guard(state->sync);
      state->selection=std::move(selection);
      state->files=std::move(files);
      state->ready=true;
      }
    catch(const std::exception& error) {
      if(!state->cancelled->load()) std::fprintf(stderr,"video base: preparation failed: %s\n",error.what());
      std::lock_guard<std::mutex> guard(state->sync);
      state->ready=true;
      }
    });
  }

std::unique_ptr<VideoData::Reader> Resources::loadVideo(std::string_view name) {
  startVideoBase();
  std::string key(name);
  for(auto& c:key) c=char(std::toupper(static_cast<unsigned char>(c)));
  std::filesystem::path path;
  bool ready=false;
  if(inst->videoBase) {
    std::lock_guard<std::mutex> guard(inst->videoBase->sync);
    ready=inst->videoBase->ready;
    auto found=inst->videoBase->files.find(key);
    if(found==inst->videoBase->files.end()) found=inst->videoBase->files.find(key+".BIK");
    if(found!=inst->videoBase->files.end()) path=found->second;
    }
  if(path.empty()) {
    if(std::filesystem::path(key).extension().empty()) key+=".BIK";
    // Requested by GOTHIC.DAT, with no source in the supported installation.
    static constexpr std::string_view absentFromInstallation[]={"ADDON_TITLE.BIK"};
    const bool absent=std::find(std::begin(absentFromInstallation),std::end(absentFromInstallation),key)!=std::end(absentFromInstallation);
    const char* reason=absent ? "absent from installation" :
                       ready ? "missing from video base" : "video base is still preparing";
    Log::i("video skipped: \"",name,"\": ",reason);
    if(inst->census) inst->census->missing(key,reason);
    return {};
    }
  return std::make_unique<VideoData::Reader>(path);
  }

void Resources::videoFrameRead(std::string_view name) {
  if(!inst->census || !inst->videoBase) return;
  std::string key(name);
  for(auto& c:key) c=char(std::toupper(static_cast<unsigned char>(c)));
  std::lock_guard<std::mutex> guard(inst->videoBase->sync);
  auto found=inst->videoBase->files.find(key);
  if(found==inst->videoBase->files.end()) found=inst->videoBase->files.find(key+".BIK");
  if(found!=inst->videoBase->files.end())
    inst->census->replaced(found->first,"base/videos/"+found->second.filename().string());
  }

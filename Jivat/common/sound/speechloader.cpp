#include "speechloader.h"
#include "graphics/mesh/lipsynctrack.h"

#include <Tempest/Log>

#include <system_error>

SpeechLoader::~SpeechLoader() {
  shutdown();
  }

void SpeechLoader::shutdown() {
  {
    std::lock_guard<std::mutex> guard(sync);
    stop = true;
    tasks.clear();
    }
  wake.notify_all();
  if(th.joinable())
    th.join();
  }

bool SpeechLoader::request(std::string_view cue, const std::function<Job()>& open) {
  {
    std::lock_guard<std::mutex> guard(sync);
    if(auto it=lines.find(cue); it!=lines.end()) {
      it->second.used = ++clock;
      return it->second.line!=nullptr;
      }
    }
  Job job = open();
  std::lock_guard<std::mutex> guard(sync);
  if(job && !stop && !th.joinable()) {
    try {
      th = std::thread([this]{ run(); });
      }
    catch(const std::system_error&) {
      return true; // no thread to be had: the line is loaded in place when it is spoken
      }
    }
  auto& e = lines[std::string(cue)];
  e.used  = ++clock;
  if(!job || stop) {
    e.line = std::make_shared<const Line>();
    trim();
    return true;
    }
  tasks.push_back({std::string(cue),std::move(job),epoch});
  wake.notify_one();
  return false;
  }

std::shared_ptr<const SpeechLoader::Line> SpeechLoader::find(std::string_view cue) {
  std::lock_guard<std::mutex> guard(sync);
  auto it = lines.find(cue);
  if(it==lines.end())
    return nullptr;
  it->second.used = ++clock;
  return it->second.line;
  }

void SpeechLoader::clear() {
  std::lock_guard<std::mutex> guard(sync);
  ++epoch;
  tasks.clear();
  lines.clear();
  }

void SpeechLoader::trim() {
  while(lines.size()>MaxLines) {
    auto old = lines.end();
    for(auto it=lines.begin(); it!=lines.end(); ++it)
      if(it->second.line!=nullptr && (old==lines.end() || it->second.used<old->second.used))
        old = it;
    if(old==lines.end())
      return;  // all of them on their way
    lines.erase(old);
    }
  }

void SpeechLoader::run() {
  std::unique_lock<std::mutex> lock(sync);
  while(true) {
    wake.wait(lock,[this]{ return stop || !tasks.empty(); });
    if(stop)
      return;
    Task task = std::move(tasks.front());
    tasks.erase(tasks.begin());
    lock.unlock();

    std::shared_ptr<const Line> line;
    try {
      auto sound = task.job();
      auto lips  = sound.isEmpty() ? nullptr : LipSync::Track::fromSound(sound,task.cue);
      line = std::make_shared<const Line>(std::move(sound),std::move(lips));
      }
    catch(const std::exception& e) {
      // The npc must not wait for ever: the line is here, without its sound
      Tempest::Log::e("unable to load speech \"",task.cue,"\": ",e.what());
      line = std::make_shared<const Line>();
      }

    lock.lock();
    if(task.epoch!=epoch)
      continue;
    if(auto it=lines.find(task.cue); it!=lines.end()) {
      it->second.line = std::move(line);
      it->second.used = ++clock;
      trim();
      }
    }
  }

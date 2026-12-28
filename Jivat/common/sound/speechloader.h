#pragma once

#include <Tempest/Sound>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "graphics/mesh/lipsync.h"

// The recorded lines on their way to an npc's mouth: the file is read, decoded and measured for the lips on a thread
// of its own, not in the frame the npc begins to speak. The line stays in the queue of the npc until it is here
// (Npc::performOutput); its length (messageTime) and its sound (WorldSound::addDlgSound) are then taken from here.
class SpeechLoader final {
  public:
    struct Line final {
      Line() = default;
      explicit Line(Tempest::Sound&& snd, std::shared_ptr<LipSync::Track> lips = nullptr)
        :sound(std::move(snd)), lips(std::move(lips)) {}
      Tempest::Sound                  sound;  // empty: there is no such sound
      std::shared_ptr<LipSync::Track> lips;   // finished, never written again: npcs saying the same line share it
      };
    // reads and decodes the sound, on the thread of the loader; empty: there is nothing to read
    using Job = std::function<Tempest::Sound()>;

    SpeechLoader() = default;
    SpeechLoader(const SpeechLoader&) = delete;
    ~SpeechLoader();

    // true: the line is here. false: it is on its way, ask again. `open` is called at once, for a new line only
    bool                        request(std::string_view cue, const std::function<Job()>& open);
    // nullptr: not asked for, or on its way
    std::shared_ptr<const Line> find(std::string_view cue);
    // the sounds may have changed: forgets the lines, those on their way too
    void                        clear();
    // No line is on its way any more, nor will be
    void                        shutdown();

    static constexpr size_t MaxLines = 32;

  private:
    struct Entry final {
      std::shared_ptr<const Line> line;     // nullptr: on its way
      uint64_t                    used = 0;
      };
    struct Task final {
      std::string cue;
      Job         job;
      uint64_t    epoch = 0;
      };

    void run();
    void trim();

    std::mutex                              sync;
    std::condition_variable                 wake;
    std::map<std::string,Entry,std::less<>> lines;
    std::vector<Task>                       tasks;
    uint64_t                                clock = 0;
    uint64_t                                epoch = 0;
    bool                                    stop  = false;
    std::thread                             th;
  };

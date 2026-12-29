#pragma once

#include "records/definitions.h"

#include <Tempest/SoundDevice>
#include <Tempest/SoundEffect>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

class StreamMusicProvider;

class GameMusic final {
  public:
    GameMusic();
    GameMusic(const GameMusic&) = delete;
    ~GameMusic();

    static GameMusic& inst();

    enum Music : uint8_t {
      SysLoading
      };

    enum Tags : uint8_t {
      Day = 0,
      Ngt = 1<<0,

      Std = 0,
      Fgt = 1<<1,
      Thr = 1<<2
      };

    static Tags mkTags(Tags daytime, Tags mode);

    void      setEnabled(bool e);
    bool      isEnabled() const;
    void      playStartup(const std::filesystem::path& path);
    void      setMusic(Music m);
    void      setMusic(const Def::MusicTheme& theme, Tags t);
    void      stopMusic();

    const Def::MusicTheme& currentTheme() const { return currentMusic.theme; }
    Tags                   currentTags()  const { return currentMusic.tags;  }

  private:
    void      setupSettings();

    static GameMusic* instance;

    struct {
      Def::MusicTheme theme = {};
      Tags            tags  = Tags::Std;
      } currentMusic;

    std::unique_ptr<Tempest::SoundDevice> device;
    Tempest::SoundEffect sound;
    StreamMusicProvider* impl = nullptr;
    bool                 silentEnabled = false;
  };

class StreamMusicProvider final : public Tempest::SoundProducer {
  public:
    struct TrackStream;

    StreamMusicProvider(uint16_t rate = 44100, uint16_t channels = 2);
    ~StreamMusicProvider() override;

    void playStartup(const std::filesystem::path& path);
    void playTheme(const Def::MusicTheme& theme,
                   GameMusic::Tags tags,
                   uint64_t loopStartMs = 0,
                   uint64_t loopEndMs   = 0);

    // Synchronous open for direct contract testing of .ogg/.wav streaming, loop wrap & crossfade.
    bool playFile(const std::filesystem::path& path,
                  float volume = 1.0f,
                  bool loop = true,
                  Def::MusicTransitionType transType = Def::MusicTransitionType::IMMEDIATE,
                  uint64_t loopStartMs = 0,
                  uint64_t loopEndMs   = 0);

    void stopTheme();
    void setEnabled(bool e);
    bool isEnabled() const;

    void renderSound(int16_t* out, size_t n) override;

  private:
    struct ThemeRequest {
      Def::MusicTheme theme;
      GameMusic::Tags tags = GameMusic::Tags::Day;
      uint64_t        loopStartMs = 0;
      uint64_t        loopEndMs   = 0;
      uint64_t        version     = 0;
      std::vector<uint32_t> phraseEndsMs;
      };

    struct PreparedTrack {
      std::unique_ptr<TrackStream> stream;
      Def::MusicTransitionType     transType = Def::MusicTransitionType::MEASURE;
      GameMusic::Tags              tags      = GameMusic::Tags::Day;
      uint64_t                     version   = 0;
      std::string                  name;
      float                        volume    = 1.0f;
      bool                         sameFile  = false;
      std::optional<uint64_t>      switchFrame;
      };

    static size_t crossfadeFrames(uint16_t rate, Def::MusicTransitionType type);
    void          loaderMain();
    void          stopLoader();
    void          prepareTheme(const ThemeRequest& request);
    void          pauseTheme();
    void          cancelTheme();

    uint16_t                       sampleRate = 44100;
    std::atomic_bool               enable{true};
    std::atomic_bool               themeStopped{false};

    std::mutex                     pendingSync;
    std::condition_variable        pendingChanged;
    std::thread                    loader;
    bool                           quitting       = false;
    bool                           hasPending     = false;
    bool                           stopPending    = false;
    uint64_t                       requestVersion = 0;
    uint64_t                       appliedVersion = 0;
    GameMusic::Tags                pendingTags    = GameMusic::Tags::Day;
    GameMusic::Tags                currentTags    = GameMusic::Tags::Day;
    uint64_t                       pendingLoopStartMs   = 0;
    uint64_t                       pendingLoopEndMs     = 0;
    uint64_t                       activeLoopStartFrame = 0;
    uint64_t                       activeLoopEndFrame   = 0;
    std::optional<Def::MusicTheme> pendingMusic;
    std::vector<uint32_t>          pendingPhraseEnds;
    std::string                    activePath;
    std::string                    benchmarkTheme;

    std::unique_ptr<TrackStream>   pendingStartup;
    std::unique_ptr<TrackStream>   startup;
    std::unique_ptr<PreparedTrack> ready;
    std::unique_ptr<TrackStream>   active;
    std::unique_ptr<TrackStream>   fadingOut;
    size_t                         fadePos = 0;
    size_t                         fadeLen = 0;

    std::vector<int16_t>           scratchA;
    std::vector<int16_t>           scratchB;
  };

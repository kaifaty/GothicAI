#pragma once

#include "componentstream.h"
#include "game/gametime.h"
#include "worldsound.h"

// Component-profile input for WorldSound. The session owns the listener and
// audio device. Destroy the component stream before this owner and the device.
class WorldSound::Components final {
  public:
    using Stream=WorldEntities::ComponentStream;
    using Id=WorldEntities::EntityId;
    struct Stats {
      size_t sources=0, requested=0, prepared=0, voices=0, pcm=0, peakPcm=0;
      uint64_t reads=0, starts=0, stopped=0, discarded=0, failures=0;
      bool reading=false;
      };
    Components(WorldEntities::Simulation& game,Tempest::SoundDevice& device);
    explicit Components(WorldSound& sound);
    ~Components();
    void request(Stream& stream);
    void update(Stream& stream,const gtime& time,Stream::Frame budget);

    Stream::Owner owner();
    void tick(Stream& stream,const Tempest::Vec3& listener,const gtime& time,Stream::Frame budget);
    Stats stats() const;
    std::string error(Id id) const;

  private:
    friend struct WorldSoundContract;
    struct OrderedEntry final {
      Id       id{};
      bool     audible=false;
      uint32_t order=0;
      };
    struct TicketSnapshot final {
      Id             id{};
      Stream::Ticket ticket=0;
      bool           audible=false;
      };
    Components(WorldEntities::Simulation& game,Tempest::SoundDevice* device,WorldSound* live);
    void requestAt(Stream& stream,const Tempest::Vec3& listener,bool enabled);
    void applyLocationChanges(std::span<const Stream::SoundLocation> batch,bool reset,Stream* stream=nullptr);
    void snapshotOrder(std::vector<OrderedEntry>& out) const;
    void snapshotTickets(std::vector<TicketSnapshot>& out) const;
    void setLiveVoiceForTest(Id id,bool active);

    struct Impl;
    std::unique_ptr<Impl> impl;
  };

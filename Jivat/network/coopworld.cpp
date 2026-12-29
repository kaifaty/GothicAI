#include "coopworld.h"

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "game/slotpublication.h"
#include "gothic.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/waypoint.h"
#include "world/world.h"

#include <Tempest/File>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace Jivat::Network {

struct CoopWorld::Impl {
  struct Member {
    uint32_t route = 0;
    bool bound = false;
    modkit::EntityId body{};
    };

  std::string package;
  const char* args[5];
  CommandLine command;
  Resources resources;
  Gothic gothic;
  std::unique_ptr<GameSession> session;
  std::array<Member,4> members{};

  Impl(const std::string& dir,const std::string& resume)
    :package(dir),args{"jivat-coop","--game",package.c_str(),"-nomenu","-nointro"},command(5,args) {
    gothic.setupGlobalScripts();
    if(!gothic.isStandaloneGame() || !Resources::hasWorld(gothic.defaultWorld()))
      throw std::runtime_error("Expected a prepared standalone game with world chunks");
    if(resume.empty()) {
      session = std::make_unique<GameSession>(std::string(gothic.defaultWorld()),gothic.createStandaloneRules(),
                                              GameSession::Mode::Server);
      return;
      }

    // Relative regional blocks belong to the source slot, even when saving to a new one.
    Tempest::RFile file(resume);
    Serialize in(file,resume);
    session = std::make_unique<GameSession>(in,gothic.createStandaloneRules(),GameSession::Mode::Server);
    for(const auto& [id,body]:session->participantActors()) {
      if(!id || id>members.size())
        throw std::runtime_error("Saved participant does not fit the co-op roster");
      members[id-1] = {0,true,body};
      }
    }
  };

CoopWorld::CoopWorld(const std::string& dir,const std::string& resume)
  :impl(std::make_unique<Impl>(dir,resume)) {
  }

CoopWorld::~CoopWorld() = default;

uint8_t CoopWorld::known() const {
  uint8_t mask = 0;
  for(size_t i=0;i<impl->members.size();++i)
    if(impl->members[i].bound)
      mask |= uint8_t(1u<<i);
  return mask;
  }

uint64_t CoopWorld::bodyId(uint32_t id) const {
  if(!id || id>impl->members.size())
    return 0;
  const auto& member = impl->members[id-1];
  return member.bound ? member.body.raw : 0;
  }

bool CoopWorld::join(uint32_t id) {
  if(id==0 || id>impl->members.size())
    return false;
  auto& member = impl->members[id-1];
  if(member.route)
    return false;
  auto& session = *impl->session;
  // Slot 1 is reserved for a local camera. The network identity is independent of the slot.
  const auto slot = PlayerId(id+1);
  if(member.bound) {
    // Rejoining must never create a second body, even if the actor is in transit.
    member.route = session.reconnectInput(slot,id);
    auto* actor = session.world()->player(slot);
    return member.route!=0 && actor && actor->entityId()==member.body;
    }

  auto& world = *session.world();
  if(!member.body) {
    const auto symbol = session.rules()->findSymbolIndex(impl->gothic.defaultPlayer());
    if(symbol==size_t(-1))
      throw std::runtime_error("Missing player archetype");
    const auto start = world.startPoint().position() + Tempest::Vec3{200.f*float(id)-500.f,160.f,0.f};
    auto* actor = world.addNpc(symbol,start);
    if(!actor)
      return false;
    member.body = actor->entityId();
    }
  auto* actor = world.activeActor(member.body);
  if(!actor || !world.assignPlayer(slot,*actor))
    return false;
  member.route = session.bindInput(slot,id,1);
  if(!member.route) {
    world.releasePlayer(slot);
    return false;
    }
  member.bound = true;
  return true;
  }

void CoopWorld::leave(uint32_t id) {
  if(id==0 || id>impl->members.size())
    return;
  auto& member = impl->members[id-1];
  if(member.route && impl->session->disconnectInput(member.route))
    member.route = 0;
  }

void CoopWorld::tick(uint64_t ms) {
  impl->session->advanceServer(ms,{});
  }

uint32_t CoopWorld::elapsed() const {
  return uint32_t(impl->session->tickCount()/1000);
  }

void CoopWorld::save(const std::string& path) {
  SaveGameHeader::requireWritable(path,nullptr);
  const std::filesystem::path slot(std::u8string(path.begin(),path.end()));
  SlotPublication publication(slot);
  // Another server may have published this slot since we started.
  if(std::filesystem::exists(std::filesystem::symlink_status(slot)))
    throw std::runtime_error("Co-op save path already occupied");
  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter writer(bytes);
    Serialize out(writer,&publication);
    impl->session->save(out,"Co-op",Tempest::Pixmap{});
  }
  Tempest::MemReader reader(bytes);
  Serialize in(reader,path);
  SaveGameHeader::load(in,nullptr).requireCompatible();
  GameSession::checkPackages(in);
  if(!in.setEntry("game/session") || (known() && !in.setEntry("game/participants")))
    throw std::runtime_error("Missing co-op session or participants in save");
  publication.commit(bytes);
  }

}

#include "menubackdrop.h"

#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/gamesession.h"
#include "resources.h"
#include "settings.h"
#include "ui/menuhero.h"
#include "ui/menuscenes.h"
#include "utils/workers.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/Application>
#include <Tempest/Log>

#include <algorithm>
#include <cstdlib>
#include <random>
#include <stdexcept>

using namespace Tempest;

namespace {
struct Cancelled : std::runtime_error {
  Cancelled():std::runtime_error("cancelled") {}
  };

// the stop flag of the load this thread runs
thread_local const std::atomic_bool* loadStop = nullptr;

// The fade in, ms of the world and not of the clock: the first frame of a cold launch may take seconds, and the hero
// would still be falling to the ground after it. The screen stays dark until he stands, but not longer than SettleLimit.
constexpr uint64_t    FadeDelay = 200, FadeTime = 1200, FadeEnd = FadeDelay+FadeTime, SettleLimit = 3000;
std::atomic_bool      awaited{false};      // the world has not been shown yet
std::atomic<uint64_t> faded{FadeEnd};      // since the fade began

void endFade() {
  awaited.store(false);
  faded.store(FadeEnd);
  }
}

MenuBackdrop::MenuBackdrop() = default;

MenuBackdrop::~MenuBackdrop() {
  cancel();
  }

bool MenuBackdrop::availableFor(const modkit::UiScreenDef* screen) {
  if(const char* v = std::getenv("OPENGOTHIC_MENU_WORLD"); v!=nullptr && std::string_view(v)=="0")
    return false;
  return screen!=nullptr && !screen->disabled && !screen->backScenes.empty() && !screen->backWorld.empty() &&
         Resources::hasWorld(screen->backWorld);
  }

bool MenuBackdrop::isLoadingThread() {
  return loadStop!=nullptr;
  }

void MenuBackdrop::checkpoint() {
  if(loadStop!=nullptr && loadStop->load())
    throw Cancelled();
  }

void MenuBackdrop::start(const modkit::UiScreenDef& screen) {
  cancel();
  const char* name  = std::getenv("OPENGOTHIC_MENU_SCENE");
  std::lock_guard<std::mutex> guard(sync);
  stop.store(false);
  place     = MenuScenes::choose(screen.backScenes,name!=nullptr ? name : "",std::random_device()());
  world     = screen.backWorld;
  startedAt = Application::tickCount();
  awaited.store(true);
  settling = 0;
  state.store(State::Loading);
  try {
    th = std::thread([this]() noexcept { load(); });
    }
  catch(const std::system_error& e) {
    Log::e("menu world: ",e.what());
    state.store(State::Failed);
    awaited.store(false);
    }
  }

void MenuBackdrop::load() noexcept {
  Workers::setThreadName("Menu world");
  loadStop = &stop;
  try {
    auto next = std::make_unique<GameSession>(world,GameSession::Scenery{
      .time      = MenuHero::time(place),
      .character = place.character,
      .arrange   = [this](GameSession& s) {
        MenuHero::place(*s.world(),place);
        MenuHero::aim(s,place);
        }});
    checkpoint();
    session = std::move(next);
    Log::i("menu world: ",place.id," ready in ",Application::tickCount()-startedAt," ms");
    state.store(State::Ready);
    }
  catch(const Cancelled&) {
    Log::i("menu world: cancelled after ",Application::tickCount()-startedAt," ms");
    state.store(State::Failed);
    }
  catch(const std::exception& e) {
    // the menu goes on with its picture
    Log::e("menu world: ",e.what());
    state.store(State::Failed);
    }
  if(state.load()==State::Failed)
    awaited.store(false);
  loadStop = nullptr;
  }

float MenuBackdrop::darkness() {
  if(awaited.load())
    return 1.f;
  const float t = std::clamp((float(faded.load())-float(FadeDelay))/float(FadeTime),0.f,1.f);
  return 1.f-t*t*(3.f-2.f*t);
  }

bool MenuBackdrop::show() {
  if(state.load()!=State::Ready)
    return false;
  std::unique_lock<std::mutex> guard(sync,std::try_to_lock);
  if(!guard.owns_lock() || state.load()!=State::Ready) // another thread cancels it
    return false;
  if(th.joinable())
    th.join();
  if(auto* w = session->world())
    w->adoptComponentThread();
  state.store(State::Shown);
  shown.store(session.get());
  return true;
  }

std::unique_ptr<GameSession> MenuBackdrop::hide() {
  std::lock_guard<std::mutex> guard(sync);
  if(shown.exchange(nullptr)==nullptr)
    return nullptr;
  state.store(State::Idle);
  endFade();
  return std::move(session);
  }

void MenuBackdrop::cancel() {
  stop.store(true); // before the lock: its owner may be waiting for this load
  std::lock_guard<std::mutex> guard(sync);
  stop.store(true); // a start in between has cleared it
  if(th.joinable())
    th.join();
  shown.store(nullptr);
  if(session!=nullptr) {
    if(auto* w = session->world())
      w->adoptComponentThread();
    session.reset();
    }
  state.store(State::Idle);
  endFade();
  }

bool MenuBackdrop::tick(uint64_t dt) {
  auto* game = shown.load();
  if(game==nullptr)
    return false;
  BodyController::pumpWatchdogs();
  const auto previous = BodyObservations::currentStep();
  BodyObservations::beginStep(previous+1);
  Settings::inst().refreshPhysicsFlags();
  const auto* hero = game->player();
  const auto  was  = hero!=nullptr ? hero->position() : Vec3();
  if(game->tickScenery(dt)) { // the hero is stepped here, once, like every NPC
    const bool posed = MenuHero::pose(*game,place,was);
    if(!awaited.load()) {
      faded.fetch_add(dt);
      }
    else if((settling+=dt)>=SettleLimit || posed) {
      faded.store(0);
      awaited.store(false);
      }
    return true;
    }
  BodyObservations::beginStep(previous);
  return false;
  }

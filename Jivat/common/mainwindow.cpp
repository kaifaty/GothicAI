#include "loadprobe.h"
#include "resources.h"
#include "appcadence.h"
#include "mainwindow.h"
#include "graphics/worldview.h"
#include "gamemusic.h"
#include "ui/standalonemenu.h"

#include <Tempest/Except>
#include <Tempest/Painter>

#include <Tempest/Brush>
#include <Tempest/Pen>
#include <Tempest/Layout>
#include <Tempest/Application>
#include <Tempest/Log>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "ui/dialogmenu.h"
#include "ui/menuroot.h"
#include "ui/stacklayout.h"
#include "ui/videowidget.h"

#include "utils/mouseutil.h"
#include "utils/string_frm.h"
#include "world/triggers/abstracttrigger.h"
#include "world/objects/npc.h"
#include "game/serialize.h"
#include "game/slotpublication.h"
#include "game/worldstatestorage.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/definitions/basescripts.h"
#include "game/simulationstep.h"
#include "game/globaleffects.h"
#include "utils/gthfont.h"
#include "utils/dbgpainter.h"

#include "commandline.h"
#include "gothic.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "frameprofile.h"
#include "marvin.h"
#include "world/chunkresidency.h"
#include "worldbase.h"

using namespace Tempest;

// Seconds of play before the first pipeline-cache write (the device writes it again on clean shutdown).
static constexpr uint64_t PipelineCacheSaveDelay = 20000;

// JIVAT_HAND_MOTION*, and --no-hand-motion on top
static HandMotionReceiver::Config handMotionConfig() {
  auto cfg = HandMotionReceiver::Config::fromEnvironment();
  cfg.enabled = cfg.enabled && CommandLine::inst().doHandMotion();
  return cfg;
  }

MainWindow::MainWindow(Device& device)
  : Window(Bench::isActive() ?
      (std::getenv("JIVAT_BENCH_VISIBLE")!=nullptr && std::strcmp(std::getenv("JIVAT_BENCH_VISIBLE"),"1")==0 ? Normal : Minimized) : Maximized),
    device(device),swapchain(SystemApi::isOffscreen() ? Swapchain() : Swapchain(device,hwnd())),
    atlas(device),rootMenu(keycodec),inventory(keycodec),
    crafting(keycodec),
    modPanel(keycodec),
    dialogs(inventory),document(keycodec),
    console(*this),
#if defined(__MOBILE_PLATFORM__)
    mobileUi(player),
#endif
    player(dialogs,inventory),
    handMotion(handMotionConfig()) {
  Resources::setRecordWait([this]{ waitRecord(); });
  Settings::inst().onSettingsChanged.bind(this,&MainWindow::onSettings);
  onSettings();

  if(SystemApi::isOffscreen()) {
    offscreen = device.attachment(TextureFormat::RGBA8,uint32_t(w()),uint32_t(h()));
    // 200 by default: a window on Ryzen's 199.92 Hz screen with FIFO, one frame per game step
    uint64_t fps = 200;
    if(const char* v = std::getenv("TEMPEST_OFFSCREEN_FPS")) {
      char* end = nullptr;
      const auto n = std::strtoull(v,&end,10);
      if(end!=v && *end=='\0')
        fps = uint64_t(n); else
        Log::e("TEMPEST_OFFSCREEN_FPS is not a number: ",v,", using ",fps);
      }
    offscreenFrameInv = fps>0 ? 1000u/fps : 0;
    Log::i("[offscreen] frame ",w(),"x",h(),", limit ",fps," fps (",offscreenFrameInv," ms)");
    }

  setWindowTitle(Gothic::inst().isStandaloneGame()
                   ? std::string(Gothic::inst().standaloneGameTitle()).c_str()
                   : "Gothic II");

  if(!CommandLine::inst().isWindowMode()) {
    setFullscreen(true);
    }

  //renderer.resetSwapchain();
  setupUi();
  Bench::openMenu = [this](std::string_view menu) {
    rootMenu.setMenu(menu,KeyCodec::Log);
    if(auto pl = Gothic::inst().player())
      rootMenu.setPlayer(*pl);
    clearInput();
    };
  Bench::craftingCommand = [this](std::string_view op, std::string_view arg) -> std::string {
    if(op=="exec")
      return crafting.benchCraftSelected() ? "ok" : "failed";
    if(op=="status")
      return crafting.statusSummary();
    if(op=="close") {
      crafting.close();
      return "ok";
      }
    if(op=="panel-action")
      return modPanel.benchTriggerAction(arg) ? "ok" : "failed";
    if(op=="panel-change") {
      const size_t eq = arg.find('=');
      if(eq == std::string_view::npos)
        return "failed";
      return modPanel.benchSetControl(arg.substr(0, eq), arg.substr(eq + 1)) ? "ok" : "failed";
      }
    if(op=="panel-status")
      return modPanel.statusSummary();
    if(op=="panel-close") {
      modPanel.close();
      return "ok";
      }
    if(op=="hud-status")
      return modHud.statusSummary();
    return "unknown";
    };

  Gothic::inst().onStartGame   .bind(this,&MainWindow::startGame);
  Gothic::inst().onLoadGame    .bind(this,&MainWindow::loadGame);
  Gothic::inst().onSaveGame    .bind(this,&MainWindow::saveGame);

  Gothic::inst().onStartLoading.bind(this,&MainWindow::onStartLoading);
  Gothic::inst().onWorldLoaded .bind(this,&MainWindow::onWorldLoaded);
  Gothic::inst().onSessionExit .bind(this,&MainWindow::onSessionExit);

  Gothic::inst().onVideo       .bind(this,&MainWindow::onVideo);

  if(!Gothic::inst().isStandaloneGame() && CommandLine::inst().doIntro() &&
     !Gothic::inst().isBenchmarkMode() && Settings::getI("GAME","scaleVideos")>=0)
    Resources::startVideoBase();

  Gothic::inst().onBenchmarkFinished.bind(this,&MainWindow::onBenchmarkFinished);

  if(!Gothic::inst().defaultSave().empty()){
    Gothic::inst().load(Gothic::inst().defaultSave());
    rootMenu.popMenu();
    }
  else if(!CommandLine::inst().doStartMenu()) {
    startGame(Gothic::inst().defaultWorld());
    rootMenu.popMenu();
    }
  else if(Gothic::inst().isStandaloneGame()) {
    StandaloneMenu::show(modPanel, false);
    Log::i("Standalone main menu ready: ", Gothic::inst().standaloneGameTitle());
    }
  else {
    Log::i("Main menu ready: ",Gothic::inst().menuMain());
    }

  funcKey[2] = Shortcut(*this,Event::M_NoModifier,Event::K_F2);
  funcKey[2].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F2>);

  funcKey[3] = Shortcut(*this,Event::M_NoModifier,Event::K_F3);
  funcKey[3].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F3>);

  funcKey[4] = Shortcut(*this,Event::M_NoModifier,Event::K_F4);
  funcKey[4].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F4>);

  funcKey[5] = Shortcut(*this,Event::M_NoModifier,Event::K_F5);
  funcKey[5].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F5>);

  funcKey[6] = Shortcut(*this,Event::M_NoModifier,Event::K_F6);
  funcKey[6].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F6>);

  funcKey[7] = Shortcut(*this,Event::M_NoModifier,Event::K_F7);
  funcKey[7].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F7>);

  funcKey[9] = Shortcut(*this,Event::M_NoModifier,Event::K_F9);
  funcKey[9].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F9>);

  funcKey[10] = Shortcut(*this,Event::M_NoModifier,Event::K_F10);
  funcKey[10].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F10>);

  displayPos = Shortcut(*this,Event::M_Alt,Event::K_P);
  displayPos.onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_P>);
  }

MainWindow::~MainWindow() {
  {
  std::lock_guard<std::mutex> g(recMtx);
  recStop = true;
  }
  recCv.notify_all();
  if(recordTh.joinable())
    recordTh.join();
  {
  // a frame handed over and not taken is never recorded: nothing may wait for it below
  std::lock_guard<std::mutex> g(recMtx);
  recDone = true;
  }
  recCv.notify_all();
  // The loader asks for the recording when it drops a world: it ends before the hook goes.
  Gothic::inst().cancelLoading();
  Resources::setRecordWait(nullptr);
  for(auto& e:recEnc)
    delete e;
  Bench::openMenu        = nullptr;
  Bench::craftingCommand = nullptr;
  Gothic::inst().openInventoryFn    = nullptr;
  Gothic::inst().ransackInventoryFn = nullptr;
  Gothic::inst().closeInventoryFn   = nullptr;
  GameMusic::inst().stopMusic();
  device.waitIdle();
  takeWidget(&dialogs);
  takeWidget(&crafting);
  takeWidget(&modHud);
  takeWidget(&modPanel);
  takeWidget(&inventory);
  takeWidget(&chapter);
  takeWidget(&document);
  takeWidget(&video);
  takeWidget(&rootMenu);
#if defined(__MOBILE_PLATFORM__)
  takeWidget(&mobileUi);
#endif
  removeAllWidgets();
  FrameProfile::flush();
#ifdef JIVAT_ENABLE_APP_CADENCE
  AppCadence::flush();
#endif
  // unload
  Gothic::inst().setGame(std::unique_ptr<GameSession>());
  }

float MainWindow::uiScale() const {
  return SystemApi::uiScale(hwnd());
  }

void MainWindow::setupUi() {
  setLayout(new StackLayout());
  addWidget(&modHud);
  addWidget(&document);
  addWidget(&dialogs);
  addWidget(&crafting);
  addWidget(&modPanel);
  addWidget(&inventory);
  addWidget(&chapter);
  addWidget(&video);
  addWidget(&rootMenu);
#if defined(__MOBILE_PLATFORM__)
  addWidget(&mobileUi);
#endif

  if(!Gothic::inst().isStandaloneGame())
    rootMenu.setMainMenu();
  modPanel.setSystemActionHandler([this](std::string_view panelId, std::string_view actionId) {
    return StandaloneMenu::handleAction(panelId, actionId, {
      [this]() { modPanel.close(); },
      [this]() { modPanel.close(); startGame(Gothic::inst().defaultWorld()); },
      [this]() { modPanel.close(); Gothic::inst().quickSave(); },
      [this]() { modPanel.close(); Gothic::inst().quickLoad(); },
      []() {
        if(auto* w = Gothic::inst().world()) {
          if(auto* mh = w->modHost(); mh != nullptr && mh->hasMods()) {
            modkit::RealWorldAdapter adapter(*w);
            mh->openModHub(adapter);
            }
          }
        },
      []() { Tempest::SystemApi::exit(); },
      });
    });
  Gothic::inst().onDialogPipe  .bind(&dialogs,&DialogMenu::openPipe);
  Gothic::inst().isNpcInDialogFn = std::bind(&DialogMenu::isNpcInDialog, &dialogs, std::placeholders::_1);
  Gothic::inst().isDialogActiveFn = [this]() { return dialogs.isActive(); };
  Gothic::inst().dialogEntriesFn = [this]() { return dialogs.entries(); };
  Gothic::inst().dialogPickFn    = [this](size_t i) { return dialogs.pick(i); };

  Gothic::inst().onPrintScreen .bind(&dialogs,&DialogMenu::printScreen);
  Gothic::inst().onPrint       .bind(&dialogs,&DialogMenu::print);

  Gothic::inst().onIntroChapter.bind(&chapter, &ChapterScreen::show);
  Gothic::inst().onShowDocument.bind(&document,&DocumentMenu::show);
  Gothic::inst().onOpenCrafting.bind(&crafting,&CraftingMenu::open);
  Gothic::inst().openInventoryFn = [this](Npc& pl, Interactive& it) {
    inventory.open(pl,it);
    };
  Gothic::inst().ransackInventoryFn = [this](Npc& pl, Npc& other) {
    return inventory.ransack(pl,other);
    };
  Gothic::inst().closeInventoryFn = [this]() {
    inventory.close();
    };
  Gothic::inst().onShowModPanel.bind(&modPanel,&ModPanelMenu::show);
  Gothic::inst().onCloseModPanel.bind(&modPanel,&ModPanelMenu::close);
  Gothic::inst().onModCatalogChanged.bind(&crafting,&CraftingMenu::close);
  Gothic::inst().onSetModHud.bind(&modHud,&ModHudOverlay::setWidget);
  Gothic::inst().onRemoveModHud.bind(&modHud,&ModHudOverlay::removeWidget);
  Gothic::inst().onClearModHud.bind(&modHud,&ModHudOverlay::clearForMod);
  modHud.setSuppressedCheck([this]() {
    return crafting.isActive() || modPanel.isActive() || inventory.isActive() ||
           dialogs.isActive() || document.isActive() || chapter.isActive() ||
           video.isActive() || rootMenu.isActive();
    });
  }

void MainWindow::paintEvent(PaintEvent& event) {
  Painter p(event);
  auto world = Gothic::inst().world();

  systemHud.paint(p, *this, w(), h(), player, dialogs, inventory.isActive(), fps.get());

  if(auto c = Gothic::inst().camera()) {
    DbgPainter dbg(p,c->viewProj(),w(),h());
    c->debugDraw(dbg);
    if(world!=nullptr) {
      world->marchPoints(dbg);
      world->marchInteractives(dbg);
      world->view()->dbgLights(dbg);
      world->marchCsCameras(dbg);
      if(Marvin::chunksVisible())
        drawChunks(p,*world,*c);
      }
    }

  renderer.dbgDraw(p);

  if(!Gothic::inst().isDesktop() && world!=nullptr) {
    auto c = Gothic::inst().camera();
    if(Gothic::inst().doVobBox() && c!=nullptr) {
      DbgPainter dbg(p,c->viewProj(),w(),h());
      world->drawVobBoxNpcNear(dbg);
      }

    if(Gothic::inst().doVobRays() && c!=nullptr) {
      DbgPainter dbg(p,c->viewProj(),w(),h());
      player.drawVobRay(dbg);
      }

    if(Gothic::inst().doMeleeBladeDraw() && c!=nullptr) {
      DbgPainter dbg(p,c->viewProj(),w(),h());
      world->drawMeleeShadow(dbg);
      }
    }

  if(auto wx = Gothic::inst().worldView()) {
    wx->dbgClusters(p, Vec2(float(w()), float(h())));
    }
  }

void MainWindow::drawChunks(Painter& p, const World& world, const Camera& camera) {
  auto& fnt = Resources::font(Gothic::interfaceScale(this));
  const int x = 10, y = 60, line = fnt.pixelSize()+3;
  const auto textures = Resources::textureStats();
  auto drawTextures = [&](int top) {
    char text[256];
    std::snprintf(text,sizeof(text),"Textures %llu: %.2f MiB live  %.2f retired  %.2f peak",
                  static_cast<unsigned long long>(textures.count),double(textures.liveBytes)/1048576.0,
                  double(textures.retiredBytes)/1048576.0,double(textures.peakBytes)/1048576.0);
    fnt.drawText(p,x,top,text);
    std::snprintf(text,sizeof(text),"Landscape %.2f MiB/%llu  Static %.2f MiB/%llu",
                  double(textures.categoryBytes[0])/1048576.0,static_cast<unsigned long long>(textures.categoryCount[0]),
                  double(textures.categoryBytes[1])/1048576.0,static_cast<unsigned long long>(textures.categoryCount[1]));
    fnt.drawText(p,x,top+line,text);
    std::snprintf(text,sizeof(text),"NPC/items %.2f MiB/%llu  Other %.2f MiB/%llu",
                  double(textures.categoryBytes[2])/1048576.0,static_cast<unsigned long long>(textures.categoryCount[2]),
                  double(textures.categoryBytes[3])/1048576.0,static_cast<unsigned long long>(textures.categoryCount[3]));
    fnt.drawText(p,x,top+2*line,text);
    std::snprintf(text,sizeof(text),"Texture session: evicted %llu  reloaded %llu",
                  static_cast<unsigned long long>(textures.evicted),static_cast<unsigned long long>(textures.reloaded));
    fnt.drawText(p,x,top+3*line,text);
    std::snprintf(text,sizeof(text),"Full %.2f MiB  Tail %.2f MiB  promoted %llu  demoted %llu  queue %llu",
                  double(textures.fullBytes)/1048576.0,double(textures.tailBytes)/1048576.0,
                  static_cast<unsigned long long>(textures.promoted),static_cast<unsigned long long>(textures.demoted),
                  static_cast<unsigned long long>(textures.promotionQueue));
    fnt.drawText(p,x,top+4*line,text);
    std::snprintf(text,sizeof(text),"Near (ring 1) on Tail: %llu textures  %.6f texture-seconds",
                  static_cast<unsigned long long>(textures.nearTailCount),textures.nearTailSeconds);
    fnt.drawText(p,x,top+5*line,text);
    const auto& level=textures.levelBytes;
    std::snprintf(text,sizeof(text),"Levels MiB %.1f/%.1f/%.1f/%.1f/%.1f/%.1f  shortfall %llu  %.3f texture-seconds",
                  double(level[0])/1048576.0,double(level[1])/1048576.0,double(level[2])/1048576.0,
                  double(level[3])/1048576.0,double(level[4])/1048576.0,double(level[5])/1048576.0,
                  static_cast<unsigned long long>(textures.shortfallCount),textures.shortfallSeconds);
    fnt.drawText(p,x,top+6*line,text);
    std::snprintf(text,sizeof(text),"Device %.0f/%.0f MiB%s%s  target %.0f MiB (%s)  stage %u (deepest %u)  D0 %.1f  D %.1f MiB",
                  double(textures.device.usage)/1048576.0,double(textures.device.budget)/1048576.0,
                  textures.device.shared ? " shared" : "",textures.device.measured ? "" : " estimated",
                  double(textures.targetBytes)/1048576.0,TextureBudget::name(textures.targetSource),textures.stage,
                  textures.stageDeepest,double(textures.stageBytes0)/1048576.0,double(textures.stageBytes)/1048576.0);
    fnt.drawText(p,x,top+7*line,text);
    // seconds on each stage reached
    int at=std::snprintf(text,sizeof(text),"Seconds on stages:");
    for(uint32_t stage=0;stage<=textures.stageDeepest && stage<textures.stageSeconds.size();++stage)
      if(at>0 && size_t(at)<sizeof(text) && textures.stageSeconds[stage]>0)
        at+=std::snprintf(text+at,sizeof(text)-size_t(at),"  %u: %.0f",stage,textures.stageSeconds[stage]);
    fnt.drawText(p,x,top+8*line,text);
    // step 4 (textureflow.h): the shortfall's texture-seconds by state, the visible part, loads in flight, latency
    const auto& flow=textures.flow;
    std::snprintf(text,sizeof(text),"Short s: wait %.1f read %.1f upload %.1f publish %.1f stale %.1f  visible %.1f  "
                  "loads %llu %.1f MiB  latency p50/p90/max %.0f/%.0f/%.0f ms",
                  flow.seconds[TextureFlow::Waiting],flow.seconds[TextureFlow::Reading],flow.seconds[TextureFlow::Uploading],
                  flow.seconds[TextureFlow::Publishing],flow.seconds[TextureFlow::Stale],flow.visibleSeconds,
                  static_cast<unsigned long long>(textures.loadsInFlight),double(flow.bytesInFlight)/1048576.0,
                  flow.latencyP50,flow.latencyP90,flow.latencyMax);
    fnt.drawText(p,x,top+9*line,text);
    };
  auto drawNpcTiers = [&](int top) {
    const auto& tiers = world.npcSimTierStats();
    char text[192];
    std::snprintf(text,sizeof(text),"NPC tier %s: Full %zu  Simplified %zu  to Full %llu  to Simplified %llu",
                  NpcSimTiers::name(tiers.mode),tiers.full,tiers.simplified,
                  static_cast<unsigned long long>(tiers.toFull),static_cast<unsigned long long>(tiers.toSimplified));
    fnt.drawText(p,x,top,text);
    std::snprintf(text,sizeof(text),"NPC tick: Full %.3f ms  Simplified %.3f ms",tiers.fullTickMs,tiers.simplifiedTickMs);
    fnt.drawText(p,x,top+line,text);
    };
  const auto chunks = world.chunkResidency();
  if(chunks==nullptr) {
    fnt.drawText(p,x,y,"Chunks: streaming manager disabled");
    drawTextures(y+line);
    drawNpcTiers(y+11*line);
    return;
    }
  auto hero = world.player();
  if(hero==nullptr)
    return;

  const auto center = ChunkId::fromPosition(hero->position().x,hero->position().z);
  const auto cam = camera.originLwc();
  const auto cameraId = ChunkId::fromPosition(cam.x,cam.z);
  const int64_t radius = std::max<int64_t>({8,std::abs(int64_t(cameraId.x)-center.x)+1,
                                            std::abs(int64_t(cameraId.z)-center.z)+1});
  const int mapSize = std::min(240,std::min(w(),h())/2);
  const int mapY = y+19*line;
  const float cell = float(mapSize)/float(radius*2+1);
  const char* legend = "Green Near  Blue Far  Gray Outside  H hero  C camera";
  p.setBrush(Color(0.f,0.f,0.f,0.8f));
  p.drawRect(x-5,y-5,std::max({660,fnt.textSize(legend).w+10,2*mapSize+46+fnt.textSize("Z -1400.0 m").w}),
             std::max(mapSize,6*line)+21*line+10);

  const auto& stats = chunks->stats();
  char text[160];
  std::snprintf(text,sizeof(text),"Chunks 64 m: Near %zu  Far %zu  Outside %zu",stats.near,stats.far,stats.outside);
  fnt.drawText(p,x,y,text);
  std::snprintf(text,sizeof(text),"Transitions/s %zu  update %.3f ms  work %.3f ms",
                stats.transitionsLastSecond,stats.updateMs,stats.workMs);
  fnt.drawText(p,x,y+line,text);
  std::snprintf(text,sizeof(text),"Landscape: pending %zu  published %llu  released %llu",stats.pending,
                static_cast<unsigned long long>(stats.published),static_cast<unsigned long long>(stats.released));
  fnt.drawText(p,x,y+2*line,text);
  std::snprintf(text,sizeof(text),"Pages %zu: %.2f MiB used  %.2f free  %.2f retired",stats.landscapePageCount,
                double(stats.landscapePageUsedBytes)/1048576.0,double(stats.landscapePageFreeBytes)/1048576.0,
                double(stats.landscapePageRetiredBytes)/1048576.0);
  fnt.drawText(p,x,y+3*line,text);
  std::snprintf(text,sizeof(text),"Vobs: Near %zu  Far %zu  Outside %zu  pending %zu",
                stats.vobNear,stats.vobFar,stats.vobOutside,stats.vobPending);
  fnt.drawText(p,x,y+4*line,text);
  std::snprintf(text,sizeof(text),"Vobs: created %llu  released %llu  publish %.3f ms",
                static_cast<unsigned long long>(stats.vobCreated),static_cast<unsigned long long>(stats.vobReleased),
                stats.vobPublicationMs);
  fnt.drawText(p,x,y+5*line,text);
  std::snprintf(text,sizeof(text),"Vobs Near missing: %zu  %.6f visual-seconds",stats.vobNearMissing,stats.vobNearMissingSeconds);
  fnt.drawText(p,x,y+6*line,text);
  drawTextures(y+7*line);
  drawNpcTiers(y+17*line);

  const auto& entries = chunks->table().entries;
  for(size_t i=0;i<entries.size();++i) {
    const auto id = entries[i].id;
    const int64_t dx = int64_t(id.x)-center.x, dz = int64_t(id.z)-center.z;
    if(std::abs(dx)>radius || std::abs(dz)>radius)
      continue;
    switch(chunks->desired(i)) {
      case ChunkResidency::State::Near:    p.setBrush(Color(0.2f,0.8f,0.3f)); break;
      case ChunkResidency::State::Far:     p.setBrush(Color(0.2f,0.45f,0.9f)); break;
      case ChunkResidency::State::Outside: p.setBrush(Color(0.3f,0.3f,0.3f)); break;
      }
    const int px = x+int(float(dx+radius)*cell);
    const int py = mapY+int(float(radius-dz)*cell);
    p.drawRect(px,py,std::max(1,int(cell)-1),std::max(1,int(cell)-1));
    }

  auto marker = [&](const Vec3& position,const Color& color,std::string_view label) {
    const float dx = position.x/float(ChunkId::Size)-float(center.x);
    const float dz = position.z/float(ChunkId::Size)-float(center.z);
    const int px = x+int((dx+float(radius))*cell);
    const int py = mapY+int((float(radius)+1.f-dz)*cell);
    p.setBrush(color);
    p.drawRect(px-3,py-3,7,7);
    fnt.drawText(p,px+4,py-4,label);
    };
  marker(cam,Color(1.f,0.8f,0.1f),"C");
  marker(hero->position(),Color(1.f),"H");
  fnt.drawText(p,x,mapY+std::max(mapSize,6*line)+line,legend);

  // The left map describes residency in the active world. The right map
  // shows coverage by both source grids, independent of residency.
  const auto* region = WorldRegions::find(world.name());
  const auto* layout = region ? world.gameSession().worldRegions() : nullptr;
  if(!layout)
    return;
  const auto pos = region->toGlobal(hero->position());
  const auto focus = ChunkId::fromPosition(pos.x,pos.z);
  const int left = x+mapSize+14, info = left+mapSize+12;
  constexpr int extent = 8;
  const float step = float(mapSize)/(2*extent+1);
  const Color colors[] = {Color(0.1f,0.75f,0.85f),Color(1.f,0.55f,0.15f),Color(0.8f,0.4f,1.f)};
  const char* labels[] = {"Khorinis","Valley","Both"};
  const auto* khorinis = WorldRegions::find("NEWWORLD.ZEN");
  for(int dz=-extent;dz<=extent;++dz)
    for(int dx=-extent;dx<=extent;++dx) {
      int mask=0;
      for(auto& src:layout->sources({focus.x+dx,focus.z+dz}))
        mask |= src.region==khorinis ? 1 : 2;
      if(mask==0)
        continue;
      p.setBrush(colors[mask-1]);
      const int side = std::max(1,int(step)-1);
      p.drawRect(left+int(float(dx+extent)*step),mapY+int(float(extent-dz)*step),side,side);
      }
  p.setBrush(Color(1.f));
  p.drawRect(left+int((pos.x/ChunkId::Size-float(focus.x)+extent)*step)-3,
             mapY+int((float(focus.z)-pos.z/ChunkId::Size+extent+1)*step)-3,7,7);
  fnt.drawText(p,info,mapY,"Global 64 m");
  for(int i=0;i<3;++i) {
    p.setBrush(colors[i]);
    p.drawRect(info,mapY+(i+1)*line-line/2-5,10,10);
    fnt.drawText(p,info+15,mapY+(i+1)*line,labels[i]);
    }
  std::snprintf(text,sizeof(text),"X %.1f m",double(pos.x)/100);
  fnt.drawText(p,info,mapY+4*line,text);
  std::snprintf(text,sizeof(text),"Y %.1f m",double(pos.y)/100);
  fnt.drawText(p,info,mapY+5*line,text);
  std::snprintf(text,sizeof(text),"Z %.1f m",double(pos.z)/100);
  fnt.drawText(p,info,mapY+6*line,text);
  }

void MainWindow::resizeEvent(SizeEvent&) {
  // The recording thread may still hold the old render target; join before replacing it.
  waitRecord();
  try {
    joinRecord();
    }
  catch(const Tempest::SwapchainSuboptimal&) {
    // the present of the old size: the swapchain is made anew below
    }
  for(auto& i:fence)
    i.wait();
  if(SystemApi::isOffscreen())
    offscreen = device.attachment(TextureFormat::RGBA8,uint32_t(w()),uint32_t(h())); else
    swapchain.reset();
  if(Bench::isActive())
    Log::i("[bench] drawable ",frameW(),"x",frameH());
  if(auto camera = Gothic::inst().camera())
    camera->setViewport(frameW(),frameH());

  if(SystemApi::isFullscreen(hwnd())) {
    setCursorPosition(Point(w()/2,h()/2));
    }

  dMouse = Point();
  }

void MainWindow::mouseDownEvent(MouseEvent &event) {
  if(event.button<sizeof(mouseP))
    mouseP[event.button]=true;
  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyPressed(act,KeyEvent::K_NoKey,mapping);
  }

void MainWindow::mouseUpEvent(MouseEvent &event) {
  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyReleased(act,mapping);
  if(event.button<sizeof(mouseP))
    mouseP[event.button]=false;
  }

void MainWindow::mouseDragEvent(MouseEvent &event) {
  const bool fs = SystemApi::isFullscreen(hwnd());
  if(aimCatchesMouse()) {
    processMouse(event,true);
    return;
    }
  if(!mouseP[Event::ButtonLeft] && !fs)
    return;
  if(player.focus().npc && !fs)
    return;
  processMouse(event,true);
  }

void MainWindow::mouseMoveEvent(MouseEvent &event) {
  processMouse(event,SystemApi::isFullscreen(hwnd()) || aimCatchesMouse());
  }

bool MainWindow::aimCatchesMouse() {
  // aiming by hand: the mouse aims, in a window too - but not a window in the background (the test bench
  // runs one: the mouse is someone else's)
  return player.isManualAim() && hasFocus() && !Bench::isActive();
  }

void MainWindow::processMouse(MouseEvent& event, bool enable) {
  auto center = Point(w()/2,h()/2);
  if(enable && event.pos()!=center && hasFocus()) {
    dMouse += (event.pos()-center);
    setCursorPosition(center);
    }
  }

void MainWindow::tickMouse(uint64_t dt) {
  auto camera = Gothic::inst().camera();
  if(dialogs.hasContent() || Gothic::inst().isPause() || camera==nullptr || camera->isCutscene()) {
    dMouse = Point();
    return;
    }

  const bool enableMouse = Settings::getI("GAME","enableMouse");
  if(enableMouse==0) {
    dMouse = Point();
    return;
    }

  if(dMouse==Point())
    return;

  const bool  camLookaroundInverse = Settings::getI("GAME","camLookaroundInverse");
  const float mouseSensitivity     = Settings::getF("GAME","mouseSensitivity")/MouseUtil::mouseSysSpeed();
  PointF dpScaled = PointF(float(dMouse.x)*mouseSensitivity,float(dMouse.y)*mouseSensitivity);
  dpScaled.x/=float(w());
  dpScaled.y/=float(h());
  if(camLookaroundInverse)
    dpScaled.y *= -1.f;

  static float mul = 270.f;
  dpScaled *= mul;

  static float psMax = 720.f;
  const float  dtF   = float(dt)/1000.f;
  dpScaled.x = std::clamp(dpScaled.x, -(psMax*dtF), psMax*dtF);
  dpScaled.y = std::clamp(dpScaled.y, -(psMax*dtF), psMax*dtF);

  // Log::d("mouse dMouse   = ", dMouse.x,   ", ", dMouse.y);
  // Log::d("mouse dpScaled = ", dpScaled.x, ", ", dpScaled.y);

  camera->onRotateMouse(PointF(dpScaled.y,-dpScaled.x));
  if(!inventory.isActive()) {
    player.onRotateMouse(-dpScaled.x, -dpScaled.y);
    }

  dMouse = Point();
  }

void MainWindow::onSettings() {
  // Renderer reconfiguration replaces attachments and paths the recording thread may still bind.
  waitRecord();
  auto zMaxFps = Settings::options().fpsLimit;
  if(zMaxFps<=0)
    zMaxFps = Settings::getI("ENGINE", "zMaxFps");
  if(zMaxFps>0)
    maxFpsInv = 1000u/uint64_t(zMaxFps); else
    maxFpsInv = 0;
  }

void MainWindow::mouseWheelEvent(MouseEvent &event) {
  if(modPanel.isActive()) {
    modPanel.mouseWheelEvent(event);
    return;
    }
  if(crafting.isActive()) {
    crafting.mouseWheelEvent(event);
    return;
    }
  if(player.onMouseWheel(event.delta))
    return;
  if(auto camera = Gothic::inst().camera())
    camera->changeZoom(event.delta);
  }

void MainWindow::textInputEvent(TextInputEvent& event) {
  if(modPanel.isActive())
    modPanel.textInputEvent(event);
  else
    event.ignore();
  }

void MainWindow::keyDownEvent(KeyEvent &event) {
  if(video.isActive()){
    event.accept();
    video.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&video;
      return;
      }
    }

  if(modPanel.isActive() && modPanel.isEditingText()) {
    modPanel.keyDownEvent(event);
    uiKeyUp = &modPanel;
    return;
    }

  const bool isModHubKey = (event.key == Event::K_F11) ||
                           (event.key == Event::K_M && (event.modifier & Event::M_Alt) == Event::M_Alt);
  if(isModHubKey && !chapter.isActive() && !document.isActive() && !dialogs.isActive() &&
     !crafting.isActive() && !inventory.isActive()) {
    if(auto* world = Gothic::inst().world()) {
      if(auto* mh = world->modHost(); mh != nullptr && mh->hasMods()) {
        event.accept();
        if(rootMenu.isActive())
          rootMenu.closeAll();
        if(modPanel.isActive() && modPanel.activePanelId() == "gothic:mod_hub") {
          modPanel.close();
          } else {
          modkit::RealWorldAdapter adapter(*world);
          mh->openModHub(adapter);
          }
        uiKeyUp = &modPanel;
        return;
        }
      }
    }

  if(!rootMenu.isActive() && !chapter.isActive() && !document.isActive() && !dialogs.isActive() &&
     !crafting.isActive() && !inventory.isActive()) {
    std::string_view modHotkey;
    const bool altOnly = (event.modifier & Event::M_Alt) == Event::M_Alt &&
                         (event.modifier & (Event::M_Ctrl | Event::M_Command)) == 0;
    if(event.modifier == Event::M_NoModifier) {
      switch(event.key) {
        case Event::K_F6:  modHotkey = "F6";  break;
        case Event::K_F7:  modHotkey = "F7";  break;
        case Event::K_F8:  modHotkey = "F8";  break;
        case Event::K_F9:  modHotkey = "F9";  break;
        case Event::K_F10: modHotkey = "F10"; break;
        default: break;
        }
      } else if(altOnly) {
      switch(event.key) {
        case Event::K_1: modHotkey = "Alt+1"; break;
        case Event::K_2: modHotkey = "Alt+2"; break;
        case Event::K_3: modHotkey = "Alt+3"; break;
        case Event::K_4: modHotkey = "Alt+4"; break;
        case Event::K_5: modHotkey = "Alt+5"; break;
        case Event::K_6: modHotkey = "Alt+6"; break;
        case Event::K_7: modHotkey = "Alt+7"; break;
        case Event::K_8: modHotkey = "Alt+8"; break;
        case Event::K_9: modHotkey = "Alt+9"; break;
        case Event::K_G: modHotkey = "Alt+G"; break;
        case Event::K_H: modHotkey = "Alt+H"; break;
        case Event::K_J: modHotkey = "Alt+J"; break;
        case Event::K_K: modHotkey = "Alt+K"; break;
        case Event::K_L: modHotkey = "Alt+L"; break;
        case Event::K_N: modHotkey = "Alt+N"; break;
        case Event::K_P: modHotkey = "Alt+P"; break;
        case Event::K_R: modHotkey = "Alt+R"; break;
        case Event::K_U: modHotkey = "Alt+U"; break;
        case Event::K_Y: modHotkey = "Alt+Y"; break;
        default: break;
        }
      }
    if(!modHotkey.empty()) {
      if(auto* world = Gothic::inst().world()) {
        if(auto* mh = world->modHost(); mh != nullptr && mh->hasMods()) {
          modkit::RealWorldAdapter adapter(*world);
          const std::string_view curPanel = modPanel.isActive() ? std::string_view(modPanel.activePanelId()) : std::string_view{};
          if(mh->dispatchHotkey(adapter, modHotkey, curPanel)) {
            event.accept();
            uiKeyUp = &modPanel;
            return;
            }
          }
        }
      }
    }

  if(rootMenu.isActive()) {
    event.accept();
    rootMenu.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&rootMenu;
      return;
      }
    }

  if(chapter.isActive()){
    event.accept();
    chapter.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&chapter;
      return;
      }
    }

  if(document.isActive()){
    event.accept();
    document.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&document;
      return;
      }
    }

  if(dialogs.isActive()){
    event.accept();
    dialogs.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&dialogs;
      return;
      }
    }

  if(modPanel.isActive()){
    event.accept();
    modPanel.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&modPanel;
      return;
      }
    }

  if(crafting.isActive()){
    event.accept();
    crafting.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&crafting;
      return;
      }
    }

  if(inventory.isActive()){
    event.accept();
    inventory.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&inventory;
      return;
      }
    }
  uiKeyUp=nullptr;

  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyPressed(act,event.key,mapping);

  if(event.key==Event::K_F11) {
    auto tex = renderer.screenshoot(cmdId);
    auto pm  = device.readPixels(textureCast<const Texture2d&>(tex));
    pm.save("dbg.png");
    }
  event.accept();
  }

void MainWindow::keyRepeatEvent(KeyEvent& event) {
  if(uiKeyUp==&video){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&rootMenu){
    rootMenu.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&chapter){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&document){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&dialogs){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&modPanel){
    modPanel.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&crafting){
    crafting.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&inventory){
    inventory.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  }

void MainWindow::keyUpEvent(KeyEvent &event) {
  if(uiKeyUp==&video){
    video.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&rootMenu){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&chapter){
    chapter.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&document){
    document.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&dialogs){
    dialogs.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&modPanel){
    modPanel.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&crafting){
    crafting.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&inventory){
    inventory.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }


  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);

  if(act==KeyCodec::Escape && Gothic::inst().isStandaloneGame()) {
    StandaloneMenu::show(modPanel, Gothic::inst().isInGame());
    clearInput();
    uiKeyUp = &modPanel;
    return;
    }

  std::string_view menuEv;
  if(act==KeyCodec::Escape)
    menuEv = Gothic::inst().menuMain();
  else if(act==KeyCodec::Log)
    menuEv = "MENU_LOG";
  else if(act==KeyCodec::Status)
    menuEv = "MENU_STATUS";

  if(!menuEv.empty()) {
    rootMenu.setMenu(menuEv,act);
    rootMenu.showVersion(act==KeyCodec::Escape);
    if(auto pl = Gothic::inst().player())
      rootMenu.setPlayer(*pl);
    clearInput();
    }
  else if(act==KeyCodec::Inventory && !dialogs.isActive()) {
    if(inventory.isActive()) {
      inventory.close();
      } else {
      auto pl = Gothic::inst().player();
      if(pl!=nullptr)
        inventory.open(*pl);
      }
    clearInput();
    }
  player.onKeyReleased(act, mapping);
  }

void MainWindow::focusEvent(FocusEvent &event) {
  if(!event.in)
    return;
  dMouse = Point();

  if(SystemApi::isFullscreen(hwnd()))
    setCursorPosition(Point(w()/2,h()/2));
  }

void MainWindow::isDialogClosed(bool& ret) {
  ret = !(dialogs.isActive() || document.isActive());
  }

template<Tempest::KeyEvent::KeyType k>
void MainWindow::onMarvinKey() {
  switch(k) {
    case Event::K_F2:
      if(Gothic::inst().isMarvinEnabled()) {
        console.resize(w(),h());
        console.setFocus(true);
        console.exec();
        }
      break;
    case Event::K_F3:
      setFullscreen(!SystemApi::isFullscreen(hwnd()));
      break;
    case Event::K_F4:
      if(Gothic::inst().isMarvinEnabled()) {
        auto camera = Gothic::inst().camera();
        auto pl = Gothic::inst().player();
        if(camera!=nullptr && pl!=nullptr) {
          camera->setMarvinMode(Camera::M_Normal);
          camera->reset(pl);
          }
        }
      break;
    case Event::K_F5: {
      const bool useQuickSaveKeys = Settings::getI("GAME", "useQuickSaveKeys")!=0;
#ifdef NDEBUG
      const bool debug = false;
#else
      const bool debug = true;
#endif
      if(!debug && Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        if(auto camera = Gothic::inst().camera()) {
          camera->setMarvinMode(Camera::M_Freeze);
          }
        }
      else if(Gothic::inst().isInGameAndAlive() && !Gothic::inst().isPause() && useQuickSaveKeys) {
        Gothic::inst().quickSave();
        }
      break;
      }

    case Event::K_F6:
      if(Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        auto camera = Gothic::inst().camera();
        auto pl     = Gothic::inst().player();
        auto inter  = pl!=nullptr ? pl->interactive() : nullptr;
        if(camera!=nullptr && inter==nullptr)
          camera->setMarvinMode(Camera::M_Free);
        }
      break;
    case Event::K_F7:
      if(Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        if(auto camera = Gothic::inst().camera()) {
          camera->setMarvinMode(Camera::M_Pinned);
          }
        }
      break;
    case Event::K_F8:
      //player.marvinF8();
      break;

    case Event::K_F9: {
      const bool useQuickSaveKeys = Settings::getI("GAME", "useQuickSaveKeys")!=0;
      if(Gothic::inst().isMarvinEnabled()) {
        if(runtimeMode==R_Normal)
          runtimeMode = R_Suspended; else
          runtimeMode = R_Normal;
        }
      else if(!Gothic::inst().isPause() && useQuickSaveKeys) {
        Gothic::inst().quickLoad();
        }
      break;
      }
    case Event::K_F10:
      if(runtimeMode==R_Suspended)
        runtimeMode = R_Step;
      break;
    case Event::K_P:
      if(Gothic::inst().isMarvinEnabled()) {
        if(auto p = Gothic::inst().player()) {
          auto pos = p->position();
          string_frm buf("Position: ", pos.x,'/',pos.y,'/',pos.z);
          Gothic::inst().onPrint(buf);
          }
        }
      break;
    }
  }

std::optional<uint64_t> MainWindow::tick() {
  // before every early return: the socket is read in menus, loading, video and pause too
  handMotion.tick();
  auto time = Application::tickCount();
  auto dt   = time-lastTick;
  // NOTE: limit to ~200 FPS in game logic to avoid math issues; a deterministic bench steps every frame
  // (its step is fixed, Bench::frameDt), so how fast frames come does not change their count
  if(dt<5 && !Bench::deterministic()) {
    auto& game = Gothic::inst();
    if(runtimeMode!=R_Normal || game.checkLoading()!=Gothic::LoadState::Idle || !game.isInGame() ||
       game.isPause() || video.isActive() || Bench::simulationFrozen())
      return 0;
    // Avoid submitting a duplicate scene that can block the next simulation frame on its GPU slot.
    FrameProfile::Scope timing(FrameProfile::Zone::Limiter);
    std::this_thread::sleep_for(std::chrono::milliseconds(5-dt));
    time = Application::tickCount();
    dt = time-lastTick;
    if(dt<5)
      return 0;
    }
  lastTick  = time;

  auto st = Gothic::inst().checkLoading();
  if(st==Gothic::LoadState::Finalize || st==Gothic::LoadState::FailedLoad || st==Gothic::LoadState::FailedSave) {
    Gothic::inst().finishLoading();
    if(st==Gothic::LoadState::FailedLoad) {
      if(Gothic::inst().isStandaloneGame())
        StandaloneMenu::show(modPanel, false); else
        rootMenu.setMainMenu();
      }
    if(st==Gothic::LoadState::FailedSave)
      Gothic::inst().onPrint("unable to write savegame file");
    return 0;
    }
  else if(st!=Gothic::LoadState::Idle) {
    if(st==Gothic::LoadState::Loading) {
      if(!Gothic::inst().portalTransit())
        GameMusic::inst().setMusic(GameMusic::SysLoading);
      }
    else
      rootMenu.processMusicTheme();
    return 0;
    }

  video.tick();
  if(video.isActive())
    return 0;

  if(Gothic::inst().isPause()) {
    return 0;
    }
  if(Bench::simulationFrozen()) {
    update();
    return 0;
    }

  if(dt>50)
    dt=50;
  dt = Bench::frameDt(dt);

  if(runtimeMode==R_Step) {
    runtimeMode = R_Suspended;
    dt = 1000/60; //60 fps
    }
  else if(runtimeMode==R_Suspended) {
    auto camera = Gothic::inst().camera();
    if(camera!=nullptr && camera->isFree()) {
      tickMouse(dt);
      }
    update();
    return 0;
    }

  dialogs.tick(dt);
  inventory.tick(dt);
  crafting.tick(dt);
  modPanel.tick(dt);
  if(!SimulationStep::worldPlayerStep(dt,player,[&] {
    if(document.isActive() || crafting.isActive() || modPanel.isActive())
      clearInput();
    tickMouse(dt);
    })) {
    update();
    return std::nullopt;
    }

  // aiming by hand in a window: the mouse is caught as in full screen
  const bool catchMouse = aimCatchesMouse() && !SystemApi::isFullscreen(hwnd());
  if(catchMouse!=mouseCaught) {
    mouseCaught = catchMouse;
    setCursorShape(catchMouse ? CursorShape::Hidden : CursorShape::Arrow);
    if(catchMouse)
      setCursorPosition(Point(w()/2,h()/2));
    }
  update();
  return dt;
  }

void MainWindow::tickCamera(uint64_t dt) {
  auto pcamera = Gothic::inst().camera();
  auto pl      = Gothic::inst().player();
  if(pcamera==nullptr || (pl && pl->inTransit()))
    return;

  auto&      camera       = *pcamera;
  const auto ws           = pl!=nullptr ? pl->weaponState() : WeaponState::NoWeapon;
  const bool meleeFocus   = (ws==WeaponState::Fist ||
                             ws==WeaponState::W1H  ||
                             ws==WeaponState::W2H);
  auto       pos          = pl!=nullptr ? pl->cameraBone(camera.isFirstPerson()) : Vec3();

  if(!camera.isCutscene() && !camera.isFree()) {
    const bool fs = SystemApi::isFullscreen(hwnd());
    if(pl!=nullptr)
      camera.setAimAnchor(pl->position());
    if(!fs && mouseP[Event::ButtonLeft] && !player.isManualAim()) {
      camera.setSpin(camera.spin());
      camera.setTarget(pos);
      }
    else if(dialogs.isActive() && !dialogs.isMobsiDialog()) {
      dialogs.dialogCamera(camera);
      }
    else if(inventory.isActive()) {
      camera.setTarget(pos);
      }
    else if(player.focus().npc!=nullptr && meleeFocus && pl!=nullptr) {
      auto spin = camera.spin();
      spin.y = pl->rotation();
      camera.setSpin(spin);
      camera.setTarget(pos);
      }
    else if(pl!=nullptr && !camera.isFree()) {
      auto spin = camera.spin();
      if(pl->interactive()==nullptr && !pl->isDown() && !pl->isLiveRagdollFall())
        spin.y = pl->rotation();
      if(pl->isDive() && !camera.isMarvin())
        spin.x = -pl->rotationY();
      camera.setSpin(spin);
      camera.setTarget(pos);
      }
    }

  if(dt==0)
    return;
  if(camera.isToggleEnabled() && !camera.isCutscene())
    camera.setMode(solveCameraMode());
  camera.tick(dt);
  }

Camera::Mode MainWindow::solveCameraMode() const {
  const auto camera = Gothic::inst().camera();
  if(camera!=nullptr && camera->isFree())
    return Camera::Normal;

  if(dialogs.isActive())
    return Camera::Dialog;

  if(camera!=nullptr && camera->isFirstPerson())
    return Camera::FirstPerson;

  if(crafting.isActive())
    return Camera::Mobsi;

  if(inventory.isOpen()==InventoryMenu::State::Equip ||
     inventory.isOpen()==InventoryMenu::State::Ransack)
    return Camera::Inventory;

  if(auto pl=Gothic::inst().player()) {
    if(pl->interactive()!=nullptr)
      return Camera::Mobsi;
    }

  if(auto pl = Gothic::inst().player()) {
    if(pl->isDead())
      return Camera::Death;
    if(pl->isLiveRagdollFall())
      return Camera::Normal;
    if(pl->isDive())
      return Camera::Dive;
    if(pl->isSwim())
      return Camera::Swim;
    if(pl->isFallingDeep())
      return Camera::Fall;
    switch(pl->weaponState()){
      case WeaponState::Fist:
      case WeaponState::W1H:
      case WeaponState::W2H:
        return Camera::Melee;
      case WeaponState::Bow:
      case WeaponState::CBow:
        return Camera::Ranged;
      case WeaponState::Mage:
        return Camera::Ranged;
      case WeaponState::NoWeapon:
        return Camera::Normal;
      }
    }

  return Camera::Normal;
  }

void MainWindow::startGame(std::string_view slot) {
  // gothic.emitGlobalSound(gothic.loadSoundFx("NEWGAME"));

  if(Gothic::inst().checkLoading()==Gothic::LoadState::Idle){
    setGameImpl(nullptr);
    }
  if(Gothic::inst().consumePendingFullModReload()) {
    Gothic::inst().refreshModStackDirs(/*includeContentLayers=*/true);
    Gothic::inst().reloadGlobalDataDefinitions();
    }

  Gothic::inst().startLoad("LOADING.TGA",[slot=std::string(slot)](std::unique_ptr<GameSession>&& game){
    game = nullptr; // clear world-memory now
    return Gothic::inst().createRpgSession(slot);
    });

  systemHud.clearBackground();
  update();
  }

void MainWindow::loadGame(std::string_view slot) {
  if(Gothic::inst().checkLoading()!=Gothic::LoadState::Idle)
    return;

  const auto started=std::chrono::steady_clock::now();
  try {
    Tempest::RFile file(slot);
    Serialize      archive(file,slot);
    const auto header=SaveGameHeader::load(archive,Gothic::inst().isStandaloneGame() ? nullptr : &baseStockProfile());
    header.requireCompatible();
    RegionalSave::checkBlocks(archive,true);
    GameSession::checkPackages(archive);
    }
  catch(const std::exception& e) {
    Log::e("loading error: ",e.what());
    std::istringstream lines(e.what());
    for(std::string line;std::getline(lines,line);)
      Gothic::inst().onPrint(line);
    return;
    }

  if(Bench::isActive()) {
    slotStart=started;
    slotOperation="restore";
    }
  setGameImpl(nullptr);
  Gothic::inst().setBenchmarkMode(Benchmark::None);
  Gothic::inst().startLoad("LOADING.TGA",[slot=std::string(slot)](std::unique_ptr<GameSession>&& game){
    game = nullptr; // clear world-memory now
    Tempest::RFile file(slot);
    Serialize      s(file,slot);
    return Gothic::inst().createRpgSession(s);
    });

  systemHud.clearBackground();
  update();
  }

Attachment MainWindow::screenshotWithUi(Attachment&& reuse) {
  // the frame of the swapchain's size, drawn as render() draws it, into an image of our own
  Resources::waitIdle();
  dispatchPaintEvent(uiLayer,atlas);
  uiMesh[cmdId].update(device,uiLayer);
  auto img = std::move(reuse);
  if(img.isEmpty() || uint32_t(img.w())!=frameW() || uint32_t(img.h())!=frameH())
    img = device.attachment(TextureFormat::RGBA8,frameW(),frameH());
  CommandBuffer cmd;
  {
  auto enc = cmd.startEncoding(device);
  drawGameFrame(renderer,img,enc,cmdId,uiMesh[cmdId],numMesh[cmdId],inventory,crafting,modPanel,video);
  }
  auto sync = device.submit(cmd);
  sync.wait();
  return img;
  }

void MainWindow::saveGame(std::string_view slot, std::string_view name) {
  if(dialogs.isActive())
    return;
  if(auto w = Gothic::inst().world(); w!=nullptr && w->currentCs()!=nullptr)
    return;

  const auto* profile=Gothic::inst().isStandaloneGame() ? nullptr : &baseStockProfile();
  const auto started=std::chrono::steady_clock::now();
  try {
    if(auto* session = Gothic::inst().gameSession())
      session->requireSaveAllowed();
    SaveGameHeader::requireWritable(slot,profile);
    }
  catch(const std::exception& e) {
    Log::e("saving error: ",e.what());
    Gothic::inst().onPrint(e.what());
    return;
    }

  auto tex  = renderer.screenshoot(cmdId);
  auto lres = Attachment();

  static int32_t kThumbW = 800;
  const  int32_t kThumbH = tex.w()>0 ? int32_t((tex.h() * kThumbW) / tex.w()) : 0;
  if(kThumbW>0 && kThumbH>0 && kThumbW<tex.w() && kThumbH<tex.h()) {
    lres = device.attachment(Tempest::TextureFormat::RGBA8, uint32_t(kThumbW), uint32_t(kThumbH));
    }

  if(!lres.isEmpty()) {
    // reduce size of the save entry preview screenshot for faster save & load
    CommandBuffer cmd;
    {
    auto enc = cmd.startEncoding(device);
    enc.setDebugMarker("Downscale screenhoot");
    enc.setFramebuffer({{lres, Vec4(), Tempest::Preserve}});
    enc.setPushData(IVec2(lres.w(), lres.h()));
    enc.setBinding(0, tex, Sampler::nearest());
    enc.setPipeline(Shaders::inst().downscale);
    enc.draw(nullptr, 0, 3);
    }
    auto sync = device.submit(cmd);
    sync.wait();
    }

  auto& thumb = lres.isEmpty() ? tex : lres;
  auto  pm    = device.readPixels(textureCast<const Texture2d&>(thumb));

  if(Bench::isActive()) {
    slotStart=started;
    slotOperation="save";
    }
  Gothic::inst().startSave(std::move(textureCast<Texture2d&>(tex)),[slot=std::string(slot),name=std::string(name),pm,profile](std::unique_ptr<GameSession>&& game){
    if(!game)
      return std::move(game);

    SlotPublication publication(std::u8string(slot.begin(),slot.end()));
    {
    Tempest::WFile f(publication.temporary().u16string());
    Serialize s(f,&publication);
    game->save(s,name,pm);
    }
    SaveGameHeader::requireWritable(slot,profile);
    publication.commit();

    // no print yet, because threading
    // gothic.print("Game saved");
    return std::move(game);
    });

  update();
  }

void MainWindow::onVideo(std::string_view fname, bool explicitRequest) {
  // -nointro (autotests): no videos, Xardas's first dialog plays the addon's intro for over a minute
  if(!explicitRequest && (Gothic::inst().isBenchmarkMode() || !CommandLine::inst().doIntro() ||
                         Settings::getI("GAME","scaleVideos")<0))
    return;
  video.pushVideo(fname);
  }

void MainWindow::onStartLoading() {
  player   .clearInput();
  inventory.onWorldChanged();
  crafting .onWorldChanged();
  modPanel .onWorldChanged();
  modHud   .onWorldChanged();
  dialogs  .onWorldChanged();
  }

void MainWindow::onWorldLoaded() {
  if(slotOperation) {
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-slotStart);
    Log::i("[bench] slot ",slotOperation," ms=",elapsed.count());
    slotOperation=nullptr;
    }
  crafting.onWorldChanged();
  modPanel.onWorldChanged();
  modHud  .onWorldChanged();
  dMouse = Point();
  if(Bench::isActive())
    Log::i("[bench] drawable ",frameW(),"x",frameH());
  if(Bench::isActive())
    if(auto* world = Gothic::inst().world())
      Log::i("[bench] world ready: ",world->name());

  if(Gothic::inst().isBenchmarkMode()) {
    if(auto world = Gothic::inst().world()) {
      const TriggerEvent evt("TIMEDEMO","",world->tickCount(),TriggerEvent::T_Trigger);
      world->execTriggerEvent(evt);
      }
    benchmark.clear();
    }

  player   .clearInput();
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();

  Resources::waitIdle();
  for(auto& c:commands)
    c = device.commandBuffer();

  if(auto c = Gothic::inst().camera())
    c->setViewport(uint32_t(w()),uint32_t(h()));

  renderer.onWorldChanged();

  if(auto pl = Gothic::inst().player())
    rootMenu.setPlayer(*pl);

  if(auto pl = Gothic::inst().player())
    pl->multSpeed(1.f);
  lastTick = Application::tickCount();
  player.clearFocus();

  if(const auto warn = Gothic::inst().takeModLoadWarning(); !warn.empty()) {
    const float scale = Gothic::interfaceScale(this);
    Gothic::inst().onPrintScreen(warn, -1, 14, 7, Resources::font(Resources::FontType::Red, scale));
    }
  }

void MainWindow::onSessionExit() {
  crafting.close();
  modPanel.close();
  modHud  .onWorldChanged();
  if(Gothic::inst().isStandaloneGame()) {
    StandaloneMenu::show(modPanel, false);
    } else {
    rootMenu.setMainMenu();
    rootMenu.processMusicTheme();
    }
  }

void MainWindow::onBenchmarkFinished() {
  if(benchmark.numFrames==0)
    return;

  double fps  = benchmark.fpsSum/double(benchmark.numFrames);
  double low1 = 0;
  size_t num1 = 0;
  for(size_t i=0; i<benchmark.low1procent.size(); ++i) {
    auto v = benchmark.low1procent[i];
    if(v<=0)
      continue;
    low1 += 1000.0/double(v);
    num1 += 1;
    }
  low1 = num1>0 ? low1/double(num1) : 0.0;
  benchmark.clear();

  string_frm str("Benchmark: low 1% = ", low1, " fps = ", fps);
  Log::i(str.c_str());
  console.printLine(str);

  if(Gothic::inst().isBenchmarkModeCi()) {
    Log::i("Exiting benchmark");
    Tempest::SystemApi::exit();
    return;
    }

  console.setFocus(true);
  console.exec();
  }

void MainWindow::setGameImpl(std::unique_ptr<GameSession> &&w) {
  // The recording thread may still read the old world's view/camera; join before teardown.
  waitRecord();
  // clear pointers to outdated game-state
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();
  Gothic::inst().setGame(std::move(w));
  }

void MainWindow::clearInput() {
  player.clearInput();
  std::memset(mouseP,0,sizeof(mouseP));
  }

Attachment& MainWindow::frameImage() {
  if(SystemApi::isOffscreen())
    return offscreen;
  return swapchain[swapchain.currentImage()];
  }

uint32_t MainWindow::frameW() const {
  return SystemApi::isOffscreen() ? uint32_t(offscreen.w()) : swapchain.w();
  }

uint32_t MainWindow::frameH() const {
  return SystemApi::isOffscreen() ? uint32_t(offscreen.h()) : swapchain.h();
  }

void MainWindow::setFullscreen(bool fs) {
  SystemApi::setAsFullscreen(hwnd(),fs);
  setCursorShape(fs ? CursorShape::Hidden : CursorShape::Arrow);
  }

void MainWindow::waitRecord() {
  std::unique_lock<std::mutex> lk(recMtx);
  recCv.wait(lk,[this]{ return recDone; });
  }

void MainWindow::joinRecord() {
  std::unique_lock<std::mutex> lk(recMtx);
  recCv.wait(lk,[this]{ return recDone; });
  auto e = recErr;
  recErr = nullptr;
  lk.unlock();
  if(e)
    std::rethrow_exception(e);
  }

void MainWindow::recordLoop() {
  for(;;) {
    std::unique_lock<std::mutex> lk(recMtx);
    recCv.wait(lk,[this]{ return recTask || recStop; });
    // A queued encoder still owns the frame and must submit before teardown.
    if(recStop && !recTask)
      return;
    recTask = false;
    const uint8_t fId       = recFId;
    Tempest::Attachment* result = recResult;
    WorldView* wview        = recWview;
    void* prof              = recProfile;
    lk.unlock();
    FrameProfile::adoptContext(prof);
    try {
      Resources::setRecycleFrame(fId);
      std::unique_ptr<Tempest::Encoder<Tempest::CommandBuffer>> enc(recEnc[fId]);
      recEnc[fId] = nullptr;
      renderer.recordFrame(*result, *enc, fId, *wview);
      enc->setFramebuffer({{*result, Tempest::Preserve, Tempest::Preserve}});
      {
      FrameProfile::Scope uiTiming(FrameProfile::Zone::EncodeUi);
      enc->setDebugMarker("UI");
      uiMesh[fId].draw(*enc);
      }
      enc.reset();
      { FrameProfile::Scope timing(FrameProfile::Zone::PipeSubmit); fence[fId] = device.submit(commands[fId]); }
      if(!SystemApi::isOffscreen()) {
        FrameProfile::Scope timing(FrameProfile::Zone::PipePresent);
        device.present(swapchain);
        }
      Resources::setRecycleFrame(-1);
      }
    catch(...) {
      Resources::setRecycleFrame(-1);
      recErr = std::current_exception();
      }
    FrameProfile::dropContext();
    std::lock_guard<std::mutex> g(recMtx);
    recDone = true;
    recCv.notify_all();
    }
  }

void MainWindow::render(){
#ifdef JIVAT_ENABLE_APP_CADENCE
  AppCadence::beginAttempt();
#endif
  FrameProfile::Attempt profile(cmdId);
  try {
    static uint64_t time=Application::tickCount();

    static bool once=true;
    if(once) {
      if(Settings::getI("SOUND","musicEnabled")!=0) {
        auto path = Resources::resolveMusicAsset("GAMESTART.opus");
        if(path.empty())
          path = Resources::resolveMusicAsset("GAMESTART.WAV");
        if(path.empty())
          Gothic::inst().emitGlobalSoundWav("GAMESTART.WAV");
        else
          GameMusic::inst().playStartup(path);
        }
      // Queue the menu only after the startup stream owns the first block.
      rootMenu.processMusicTheme();
      once=false;
      }

    if(T_UNLIKELY(Gothic::inst().isBenchmarkModeCi())) {
      const auto st = Gothic::inst().checkLoading();
      if(st==Gothic::LoadState::Loading) {
        // skip loading frames in benchmark-ci mode, for sake of easier tooling
        return;
        }
      }

    // Reuse only this frame slot; do not advance the simulation while its GPU work is pending.
    auto& sync = fence[cmdId];
    { FrameProfile::Scope timing(FrameProfile::Zone::FencePoll); sync.wait(); }

    /*
      Note: game update goes first
      once player position is updated, animation bones(cameraBone in particular) can be updated
      lastly - camera position
      */
    const auto step = [&] { FrameProfile::Scope timing(FrameProfile::Zone::Tick); return tick(); }();
    const uint64_t dt = step.value_or(0);
    profile.simulation(dt);
    const bool capture=step && [&] {
      FrameProfile::Scope timing(FrameProfile::Zone::FinishStep);
      return SimulationStep::finishStep(dt,player,[&] { FrameProfile::Scope cameraTiming(FrameProfile::Zone::Camera); tickCamera(dt); });
      }();
    // Join before streaming: chunk teardown destroys meshes/buffers the recording thread may still bind.
    { FrameProfile::Scope timing(FrameProfile::Zone::RecordJoin); joinRecord(); }
    if(Bench::takeRenderReset())
      renderer.resetTemporal();
    if(auto world = Gothic::inst().world()) {
      auto hero = Gothic::inst().player();
      auto camera = Gothic::inst().camera();
      if(camera!=nullptr && (hero!=nullptr || camera->isFree())) {
        { FrameProfile::Scope timing(FrameProfile::Zone::LandscapeUpdate); world->updateLandscape(*camera); }
        Bench::sampleStreaming(*world);
        }
      else if(Gothic::inst().checkLoading()==Gothic::LoadState::Idle) {
        Resources::updateTextures(nullptr);
        }
      }
    else if(Gothic::inst().checkLoading()==Gothic::LoadState::Idle) {
      Resources::updateTextures(nullptr);
      }
    if(capture) {
      profile.flag(FrameProfile::Flag::CaptureRequested);
      Pixmap pm;
      const bool landscapeMask = Renderer::benchClusterLodMask;
      if(pipeUsedLast && SystemApi::isOffscreen()) {
        // Read back the frame the recording thread presented; a serial redraw would not validate it.
        // Windowed swapchain images are not Texture2d-castable, so windowed captures stay serial.
        fence[(cmdId+1u)%Resources::MaxFramesInFlight].wait();
        pm = device.readPixels(frameImage());
        profile.flag(FrameProfile::Flag::CaptureReadCompleted);
        Bench::capture(pm,Gothic::interfaceScale(this));
        }
      else {
      // filming draws every frame of the video into one image: a new one each step costs an allocation
      auto tex = Bench::withUi() && !landscapeMask ? screenshotWithUi(std::move(captureImage))
            : renderer.screenshoot(cmdId,std::move(captureImage),!Bench::filming(),landscapeMask ? &pm : nullptr);
      if(!tex.isEmpty()) {
        if(!landscapeMask)
          pm = device.readPixels(textureCast<const Texture2d&>(tex));
        profile.flag(FrameProfile::Flag::CaptureReadCompleted);
        }
      Bench::capture(pm,Gothic::interfaceScale(this));
      if(!tex.isEmpty()) {
        // The capture draw already rendered this tick and advanced temporal history (camera, TAA/TAAU
        // previous depth/motion, and wview.postFrameupdate). Falling through to draw the same tick a
        // second time produces a zero-motion frame that wipes previous motion vectors and double-blends
        // moving silhouettes as static into temporal history.
        Resources::resetRecycled(cmdId);
        cmdId = (cmdId+1u)%Resources::MaxFramesInFlight;
        profile.outcome(FrameProfile::Outcome::Capture);
        captureImage = std::move(tex);
        return;
        }
      }
      }

    { FrameProfile::Scope timing(FrameProfile::Zone::Recycle); Resources::resetRecycled(cmdId); }

    {
    FrameProfile::Scope timing(FrameProfile::Zone::Ui);
    if(video.isActive()) {
      video.paint(device,cmdId);
      uiLayer.clear();
      PaintEvent p(uiLayer,atlas,this->w(),this->h());
      video.paintEvent(p);
      }
    else if(Gothic::inst().portalTransit()) {
      uiLayer.clear();
      numOverlay.clear();
      PaintEvent event(uiLayer,atlas,w(),h());
      Painter p(event);
      systemHud.paintPortal(p,Rect(0,0,w(),h()),true);
      update(); // Repaint the HUD on the first frame after transit.
      }
    else if(needToUpdate() || Gothic::inst().checkLoading()!=Gothic::LoadState::Idle) {
      dispatchPaintEvent(uiLayer,atlas);

      numOverlay.clear();
      PaintEvent p(numOverlay,atlas,this->w(),this->h());
      inventory.paintNumOverlay(p);
      }
    uiMesh [cmdId].update(device,uiLayer);
    numMesh[cmdId].update(device,numOverlay);
    }

    CommandBuffer& cmd = commands[cmdId];
    auto* wview  = GameServices::inst().worldView();
    auto* camera = GameServices::inst().camera();
    const bool pipeFrame = CommandLine::renderPipelineEnabled() && !capture && wview!=nullptr && camera!=nullptr &&
                           Gothic::inst().checkLoading()==Gothic::LoadState::Idle &&
                           !video.isActive() && !Bench::filming() &&
                           inventory.isOpen()==InventoryMenu::State::Closed && !crafting.isActive() &&
                           !(modPanel.isActive() && modPanel.hasPreview());
    if(pipeFrame && !recordTh.joinable())
      recordTh = std::thread(&MainWindow::recordLoop,this);
    if(pipeFrame) {
      recEnc[cmdId] = new Tempest::Encoder<Tempest::CommandBuffer>(cmd.startEncoding(device));
      FrameProfile::add(FrameProfile::Amount::PipeFrame,1);
      { FrameProfile::Scope timing(FrameProfile::Zone::PipePrepare);
        renderer.prepareScene(frameImage(), *recEnc[cmdId], cmdId, true); }
      {
      std::lock_guard<std::mutex> g(recMtx);
      recFId    = cmdId;
      recResult = &frameImage();
      recWview  = wview;
      recDone   = false;
      recTask   = true;
      recProfile = FrameProfile::captureContext();
      }
      recCv.notify_one();
      pipeUsedLast = true;
      profile.flag(FrameProfile::Flag::SubmitCompleted);
      profile.flag(FrameProfile::Flag::PresentCompleted);
      }
    else {
      pipeUsedLast = false;
      {
      FrameProfile::Scope timing(FrameProfile::Zone::Encode);
      auto enc = cmd.startEncoding(device);
      drawGameFrame(renderer,frameImage(),enc,cmdId,uiMesh[cmdId],numMesh[cmdId],inventory,crafting,modPanel,video);
      }
      { FrameProfile::Scope timing(FrameProfile::Zone::Submit); sync = device.submit(cmd); }
      profile.flag(FrameProfile::Flag::SubmitCompleted);
      if(!SystemApi::isOffscreen()) {
        { FrameProfile::Scope timing(FrameProfile::Zone::Present); device.present(swapchain); }
        profile.flag(FrameProfile::Flag::PresentCompleted);
        }
      }
    if(LoadProbe::enabled() && Gothic::inst().isInGame() && Gothic::inst().checkLoading()==Gothic::LoadState::Idle)
      LoadProbe::presented();
    if(!pipelineCacheSaved && Gothic::inst().isInGame() && Gothic::inst().checkLoading()==Gothic::LoadState::Idle) {
      const uint64_t now = Application::tickCount();
      if(pipelineCacheSaveAt==0) {
        pipelineCacheSaveAt = now+PipelineCacheSaveDelay;
        }
      else if(now>=pipelineCacheSaveAt) {
        pipelineCacheSaved = true;
        device.savePipelineCache();
        }
      }
    profile.outcome(FrameProfile::Outcome::Submitted);
    cmdId = (cmdId+1u)%Resources::MaxFramesInFlight;

    auto t = Application::tickCount();
    auto frameTime = maxFpsInv;
    if(SystemApi::isOffscreen())
      frameTime = std::max(frameTime,offscreenFrameInv); // no present waits for the screen: keep a window's pace
    if(!Gothic::inst().isInGame() && !video.isActive())
      frameTime = std::max<uint64_t>(frameTime,16);
    if(t-time<frameTime) {
      uint32_t delay = uint32_t(frameTime-(t-time));
      { FrameProfile::Scope timing(FrameProfile::Zone::Limiter); Application::sleep(delay); }
      t += delay;
      }
    fps.push(t-time);
#ifdef JIVAT_ENABLE_APP_CADENCE
    AppCadence::appFrame();
#endif
    if(Gothic::inst().isBenchmarkMode() && Gothic::inst().world()!=nullptr && Gothic::inst().world()->currentCs()!=nullptr)
      benchmark.push(t-time);
    time = t;
    }
  catch(const Tempest::SwapchainSuboptimal&) {
    profile.flag(FrameProfile::Flag::Error);
    profile.outcome(FrameProfile::Outcome::Error);
    Log::e("swapchain is outdated - reset renderer");
    Resources::waitIdle();
    if(!SystemApi::isOffscreen())
      swapchain.reset();
    }
  }

double MainWindow::Fps::get() const {
  uint64_t sum=0,num=0;
  for(auto& i:dt)
    if(i>0) {
      sum+=i;
      num++;
      }
  if(num==0 || sum==0)
    return 60;
  uint64_t fps = (1000*100*num)/sum;
  return double(fps)/100.0;
  }

void MainWindow::Fps::push(uint64_t t) {
  for(size_t i=9;i>0;--i)
    dt[i]=dt[i-1];
  dt[0]=t;
  }

void MainWindow::BenchmarkData::push(uint64_t t) {
  fpsSum += t>0 ? (1000.0/double((t))) : 60.0;
  numFrames++;
  auto at = std::lower_bound(low1procent.begin(), low1procent.end(), t, std::greater<uint64_t>());
  low1procent.insert(at, t);
  low1procent.resize(std::min(low1procent.size(), (numFrames+99)/100));
  }

void MainWindow::BenchmarkData::clear() {
  low1procent.reserve(128);
  low1procent.clear();
  numFrames = 0;
  fpsSum = 0;
  }

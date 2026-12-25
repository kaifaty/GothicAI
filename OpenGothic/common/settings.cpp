#include "settings.h"

#include <algorithm>
#include <cassert>

#include "gamebasecontent.h"
#include "graphics/meshlevels.h"
#include "resources.h"
#include "utils/inifile.h"

Settings* Settings::instance = nullptr;

Settings::Settings() {
  instance = this;
  }

Settings::~Settings() {
  instance = nullptr;
  }

Settings& Settings::inst() {
  assert(instance!=nullptr);
  return *instance;
  }

void Settings::loadSystemPackOptions(IniFile& systemPack) {
  opts.hideFocus = systemPack.getI("PARAMETERS","HideFocus");
  opts.cameraFov = systemPack.getF("PARAMETERS","VerticalFOV");
  opts.fpsLimit  = std::max(0, systemPack.getI("PARAMETERS", "FPS_Limit", 0));
  if(opts.cameraFov<1.f) {
    opts.cameraFov = 67.5;
    }
  opts.interfaceScale = systemPack.getF("INTERFACE","Scale",1);
  if(opts.interfaceScale<=0) {
    opts.interfaceScale = 1;
    }
  opts.inventoryCellSize = systemPack.getI("INTERFACE","InventoryCellSize",opts.inventoryCellSize);
  opts.inventoryCellSize = std::max(opts.inventoryCellSize, 10);

  opts.newChapterSize.w    = systemPack.getI("INTERFACE","NewChapterSizeX",opts.newChapterSize.w);
  opts.newChapterSize.h    = systemPack.getI("INTERFACE","NewChapterSizeY",opts.newChapterSize.h);

  opts.saveGameImageSize.w = systemPack.getI("INTERFACE","SaveGameImageSizeX",opts.saveGameImageSize.w);
  opts.saveGameImageSize.h = systemPack.getI("INTERFACE","SaveGameImageSizeY",opts.saveGameImageSize.h);

  opts.showHealthBar     = !(systemPack.getI("INTERFACE","HideHealthBar",0)!=0);
  opts.showManaBar       = uint8_t(std::clamp(systemPack.getI("INTERFACE","ShowManaBar",1), 0, 2));
  opts.showSwimBar       = uint8_t(std::clamp(systemPack.getI("INTERFACE","ShowSwimBar",1), 0, 2));
  physicsFlagsDirty      = true;
  }

void Settings::setupOptions() {
  if(Resources::hasGraphicsDevice() && Resources::device().properties().raytracing.rayQuery) {
    opts.doGi = CommandLine::inst().isRtGi();
    // GI probes by default on a discrete GPU: ≈0.7 ms on an RTX 3080, an M1 is at 99 % with them
    // (reports/render-features/2026-10-18); the renderer drops them without -rt
    if(!CommandLine::inst().hasRtGiArg() && Resources::device().properties().type==Tempest::DeviceType::Discrete)
      opts.doGi = GiMethod::Probes;
    }

  opts.aaPreset = CommandLine::inst().aaPreset();
  opts.taa      = CommandLine::inst().doTaa();
  opts.motionVectors = CommandLine::inst().motionVectors();
  physicsFlagsDirty = true;
  }

void Settings::load(std::u16string_view systemIni, std::u16string_view userIni) {
  physicsFlagsDirty = true;
  baseIniFile.reset(new IniFile(systemIni));
  iniFile    .reset(new IniFile(userIni));
  // 75 % where MetalFX upscales it (as sharp as full resolution, +15-20 FPS on an M1 Pro), full resolution elsewhere
  const int vidResDefault = (Resources::hasGraphicsDevice() && Resources::device().properties().spatialUpscale) ? 1 : 0;
  if(!iniFile->has("INTERNAL", "vidResIndex")) {
    iniFile->set("INTERNAL", "vidResIndex", vidResDefault);
    }
  {
  defaults.reset(new IniFile());
  defaults->set("GAME", "enableMouse",         1);
  defaults->set("GAME", "mouseSensitivity",    0.5f);
  defaults->set("GAME", "invCatOrder",         "COMBAT,POTION,FOOD,ARMOR,MAGIC,RUNE,DOCS,OTHER,NONE");
  defaults->set("GAME", "invMaxColumns",       5);
  defaults->set("GAME", "animatedWindows",     1);
  defaults->set("GAME", "useGothic1Controls",  1);
  defaults->set("GAME", "highlightMeleeFocus", 0);
  defaults->set("GAME", "useQuickSaveKeys",    1);
  defaults->set("GAME", "bowDrawByStrength",   1); // strength sets a bow's draw speed and limit
  defaults->set("GAME", "npcManualAim",        1); // npc archers aim by hand too (game/archerai)
  defaults->set("GAME", "ragdoll",             1); // physical death/KO bodies; GAME/ragdoll=0 keeps animation-only behavior
  defaults->set("GAME", "ragdoll_quest_guard", 1);
  defaults->set("GAME", "living_bodies",       1);
  defaults->set("GAME", "arrow_physics",       1);
  defaults->set("GAME", "arrow_sticking",      1);
  defaults->set("GAME", "spell_physics",       1);
  defaults->set("GAME", "body_impact_damage",  1);
  defaults->set("GAME", "body_traces",         1); // dead people as physical traces; bodies leave after 3 game days unseen
  defaults->set("GAME", "blood",               1); // blood stains in the world, aging on game time; evidence as `blood` traces
  defaults->set("GAME", "movable_vobs",        1);
  defaults->set("GAME", "item_hulls",          1);
  defaults->set("GAME", "item_deepest_contact",1);
  defaults->set("GAME", "ragdoll_birth_guard",1);
  defaults->set("GAME", "ragdoll_brace",       1); // a knocked-down human braces the fall (S_BRACE_* poses on the motors)
  defaults->set("GAME", "bump_reactions",      1);
  defaults->set("GAME", "wall_reach",          1); // hands to the wall ahead and the stand of a body pressed into it
  defaults->set("GAME", "wall_stop",           1); // the hero held nearly head on by a flat wall stands, he does not creep along it
  defaults->set("GAME", "high_fall_ragdoll",   1); // humans falling > falldown_height enter procedural RagdollFall with vanilla damageFall
  defaults->set("GAME", "traversal",           1); // hero running vault/mantle/climb with Motion Warping and Reach v2 ledge hands
  defaults->set("GAME", "parkour_skillpacks",  0); // opt-in modular Active Ragdoll skill-pack router (~/.local/share/gothic-ai/parkour/)
  defaults->set("GAME", "motion_matching",     0); // opt-in Layer 2A X-SOMA Motion Matching locomotion (locomatch.parkourclips)
  defaults->set("GAME", "furniture_parts",     1);
  defaults->set("GAME", "physics_noise",       1);
  defaults->set("GAME", "destruction",         1);
  defaults->set("GAME", "buoyancy",            1);
  defaults->set("GAME", "cloth",               1);
  defaults->set("GAME", "item_wake",           1);
  defaults->set("GAME", "placed_items",        1);
  defaults->set("GAME", "static_collision_split",1);
  defaults->set("GAME", "character_virtual",   1);
  defaults->set("GAME", "npc_character_virtual",1);
  defaults->set("GAME", "monster_character_virtual",1);
  defaults->set("GAME", "melee_blade_shadow",    1);
  defaults->set("GAME", "melee_physics_hits",    1);
  defaults->set("GAME", "melee_reactions",       1);
  defaults->set("GAME", "melee_posture",         1);
  defaults->set("GAME", "melee_stagger",         1);
  defaults->set("GAME", "melee_beast_poise",     1);
  defaults->set("GAME", "melee_backstab",        1);
  defaults->set("GAME", "melee_down_tactics",    1);
  defaults->set("GAME", "melee_hitstop",         1);
  defaults->set("GAME", "melee_stamina",         1);
  defaults->set("GAME", "melee_parry",           1);
  defaults->set("GAME", "melee_parry_ai",        1);
  defaults->set("GAME", "melee_dodge",           1);
  defaults->set("GAME", "melee_charge",          1);
  defaults->set("GAME", "melee_heal_interrupt",  1);
  defaults->set("GAME", "melee_use_in_hand",     1);
  defaults->set("GAME", "food_over_time",        1);
  defaults->set("GAME", "melee_ai_dodge",        1);
  defaults->set("GAME", "melee_ai_charge",       1);
  defaults->set("GAME", "itemEffects",           1); // C_ITEM.effect of items in the world, as Gothic (graphics/itemview)

  defaults->set("GAME", "animatedWindows",     1);
  defaults->set("GAME", "subTitles",           1);
  defaults->set("GAME", "subTitlesPlayer",     1);

  // switch related language options
  defaults->set("GAME", "language", -1);
  defaults->set("GAME", "voice",    -1);
  defaults->set("GAME", "scaleVideos", 1);

  defaults->set("SKY_OUTDOOR", "zSunName",   "unsun5.tga");
  defaults->set("SKY_OUTDOOR", "zSunSize",   200);
  defaults->set("SKY_OUTDOOR", "zSunAlpha",  230);
  defaults->set("SKY_OUTDOOR", "zMoonName",  "moon.tga");
  defaults->set("SKY_OUTDOOR", "zMoonSize",  400);
  defaults->set("SKY_OUTDOOR", "zMoonAlpha", 255);

  defaults->set("RENDERER_D3D", "zFogRadial", 1); // sunshafts
  defaults->set("ENGINE",       "zEnvMappingEnabled", 1); // reflections
  defaults->set("ENGINE",       "zCloudShadowScale", Resources::hasGraphicsDevice() &&
                Resources::device().properties().type==Tempest::DeviceType::Discrete); // ssao
  defaults->set("INTERNAL",     "vidResIndex", vidResDefault);
  defaults->set("INTERNAL",     "halfResAoFog", 1); // SSAO and fog shadows at half resolution
  defaults->set("INTERNAL",     "spatialUpscale", 1); // MetalFX for reduced resolution, where supported
  // our own temporal upscale in place of the TAA resolve and of the spatial upscale, wherever the scene is drawn
  // smaller than the frame (graphics plan 1g), on by default where the game draws so by default, since the user
  // accepted the clips (2026-11-15): [INTERNAL] temporalUpscale=0 or OPENGOTHIC_UPSCALE=off bring TAA and the
  // spatial upscale back (Renderer::setupSettings). vidResIndex 1 is 2/3 of the frame with it, 3/4 without
  defaults->set("INTERNAL",     "temporalUpscale", vidResDefault);
  // NVIDIA DLSS in place of our own temporal upscale, at the same shares of the frame: a build with TEMPEST_BUILD_DLSS
  // on an RTX card, elsewhere ours stays. Off until the user accepts the clips
  defaults->set("INTERNAL",     "dlss", 0);
  // the share of the frame picked by the GPU time of the last frames, over vidResIndex and with our own upscale or DLSS
  // (graphics/dynamicscale.h, Vulkan): off until the user accepts the clips. The target leaves a margin in 8.33 ms
  defaults->set("INTERNAL",     "dynamicScale",    0);
  defaults->set("INTERNAL",     "dynamicScaleMs",  7.5f);
  defaults->set("INTERNAL",     "dynamicScaleMin", 0.5f);
  defaults->set("INTERNAL",     "dynamicScaleMax", 0.8334f);
  // temporal AA by the camera (Renderer::setupSettings: also -taa 0 and OPENGOTHIC_TAA) and its sharpening, 0..1
  defaults->set("INTERNAL",     "taa", 1);
  // motion vectors of objects into the G-buffer (graphics plan 1b), on since the user accepted the clips
  // (2026-11-10): -mv 0, [INTERNAL] motionVectors=0 or OPENGOTHIC_MOTION_VECTORS=0 turn them off
  // (Renderer::setupSettings)
  defaults->set("INTERNAL",     "motionVectors", 1);
  // the TAA reactive mask of particles and animated translucent (graphics plan 1v), on by default since the user
  // accepted the clips (2026-11-10): [INTERNAL] taaReactive=0 or OPENGOTHIC_TAA_REACTIVE=0 turn it off
  // (Renderer::setupSettings)
  defaults->set("INTERNAL",     "taaReactive", 1);
  // living foliage: leaves in the wind and the sun through them (graphics/foliagewind.h); 0 or OPENGOTHIC_FOLIAGE=0
  // draw such materials as any other of our own
  defaults->set("INTERNAL",     "foliage", 1);
  // water & waterfall v2 (reports/engine/2026-12-waterfall-st-flip): 0 or OPENGOTHIC_WATER_V2=0 restores legacy path
  defaults->set("INTERNAL",     "waterV2", 1);
  // the grass round the camera (graphics/grass/grassparams.h): 0 off, 1 a smaller and thinner ring, 2 the whole;
  // OPENGOTHIC_GRASS overrides it
  defaults->set("INTERNAL",     "grass", 2);
  defaults->set("INTERNAL",     "grassAuto", 1); // graphics/grass/grassauto.h: world-wide biome grass
  defaults->set("INTERNAL",     "grassBend", 1); // graphics/grass/grassbend.h: multi-actor elastic grass bending
  defaults->set("INTERNAL",     "grassFlora", 1); // graphics/grass/grassflora.h: meadow wildflowers, forest ferns & swamp cattails
  defaults->set("INTERNAL",     "aquaticFlora", 1); // graphics/aquaticflora.h: modern pond duckweed, lily pads, blossoms & reeds
  defaults->set("INTERNAL",     "gpuParticles", 1); // graphics/pfx/gpuparticles.h: GPU compute particle & micro-debris pool
  defaults->set("INTERNAL",     "clothGpu", 1);     // graphics/clothgpu.h: GPU XPBD compute cloth solver & renderer
  defaults->set("INTERNAL",     "elementalField", 1); // physics/elementalfield.h: Stage 3 fire/ice/water ElementalField + EnvField clipmap
  defaults->set("INTERNAL",     "fireHaze", 1);     // graphics/pfx/firehaze.h: automatic refractive heat shimmer above active open fires
  defaults->set("INTERNAL",     "foliageAuto", 1);  // graphics/foliageauto.h: world-wide living wind & backlit SSS for Gothic trees/bushes
  defaults->set("INTERNAL",     "windowAuto", 1);   // graphics/windowauto.h: world-wide automatic glowing night windows
  defaults->set("INTERNAL",     "hearthFire", 1);   // graphics/hearthfire.h: modern procedural HDR fire & breathing hearth embers
  defaults->set("INTERNAL",     "taaSharpness", 0.75f);
  defaults->set("INTERNAL",     "taauAntiFlicker", 1.f); // contrast-aware phase-scaled history weight boost (0: off)
  defaults->set("INTERNAL",     "specularAa", 1); // graphics/specularaa.h: normal-variance specular AA (0: off)
  defaults->set("INTERNAL",     "tonemap", "agx"); // graphics/tonemapping.h: agx|aces|agx-base|neutral
  defaults->set("INTERNAL",     "reflections", "auto"); // graphics/reflections.h: auto|rt|hybrid|ssr|sky
  defaults->set("INTERNAL",     "reflectionsHalfRes", 1); // graphics/reflections.h: 2x2 rotating phase half-res reflection trace
  defaults->set("INTERNAL",     "reflectionsHzb", 1); // graphics/reflections.h: 5-mip min-depth HZB hierarchical SSR traversal
  defaults->set("INTERNAL",     "vsmEmptySkip", 1); // graphics/vsmcache.h: GPU-skip empty VSM-static-dirty dispatches
  defaults->set("INTERNAL",     "globalsBatch", 1); // graphics/globalsopt.h: batched 5-view UBO copy + GPU visClear + shared staging
  defaults->set("INTERNAL",     "globalsProfileMarkers", 0); // graphics/globalsopt.h: split Update globals sub-markers
  defaults->set("INTERNAL",     "encodeBatch", 1); // graphics/encodebatch.h: pre-baked sorted DrawCommands/PFX tables & bind-state dedup
  defaults->set("INTERNAL",     "encodeProfileMarkers", 0); // graphics/encodebatch.h: split encode_record CPU sub-markers
  defaults->set("INTERNAL",     "volumetricClouds", 1); // graphics/volumetricclouds.h: 3D clouds, ground shadows & storm sky
  // [INTERNAL] rayTracing=0|1 has no default on purpose: without the key the device rule decides
  // (graphics/raytracingrule.h, Shaders::setupOptions); -rt and OPENGOTHIC_RT are stronger
  // VSM lamp shadows: 0 hard (one gather), 1 soft PCSS, 2 stochastic MegaLights (2-4 gathers under TAA).
  // Stochastic on Metal (soft penumbrae without the ~11 ms PCSS cost on M1 Pro), PCSS elsewhere.
#if defined(__APPLE__)
  defaults->set("INTERNAL",     "vsmLampSoft", 2);
  defaults->set("INTERNAL",     "lampContact", 0); // graphics/lampcontact.h
  defaults->set("INTERNAL",     "grassContact", 0); // graphics/grasscontact.h
#else
  defaults->set("INTERNAL",     "vsmLampSoft", 1);
  defaults->set("INTERNAL",     "lampContact", 1);
  defaults->set("INTERNAL",     "grassContact", 1);
#endif

  defaults->set("INTERNAL",     "giContactAo", 1); // graphics/contactao.h
  defaults->set("INTERNAL",     "giAmbientHalfRes", 1); // graphics/giambienthalfres.h: half-res GI probe gather + bilateral upsample
  defaults->set("INTERNAL",     "giAllocStride", 2);    // graphics/giopt.h: 2x2 jittered GI-Alloc (1=full-res, 2=2x2)
  defaults->set("INTERNAL",     "giActiveDispatch", 1); // graphics/giopt.h: indirect active-probe GI-Lighting dispatch
  defaults->set("INTERNAL",     "giStableRelit", 1);    // graphics/giopt.h: stabilized relitPeriod floor (>=8)
  defaults->set("INTERNAL",     "crownLight", 1); // graphics/crownlight.h
  defaults->set("INTERNAL",     "hizSkipCrowns", 1); // graphics/hizoccluders.h
  defaults->set("INTERNAL",     "hizPrecise", 1);
  defaults->set("INTERNAL",     "hizHistory", 1);
  defaults->set("INTERNAL",     "hizHistoryMinWins", 16);
  defaults->set("INTERNAL",     "treeWindFade", 1); // graphics/treewindfade.h
  defaults->set("INTERNAL",     "meshLevels", 1); // graphics/meshlevels.h
  defaults->set("INTERNAL",     "treeBoughLod", 0); // graphics/treeboughasset.h
  defaults->set("INTERNAL",     "treeBoughLodCpu", 0);
  defaults->set("INTERNAL",     "coverageLod", 1);
  defaults->set("INTERNAL",     "impostors", 1); // graphics/meshlevels.h
  defaults->set("INTERNAL",     "shadowLevels", 1); // graphics/meshlevels.h
  defaults->set("INTERNAL",     "shadowLevelNearPx", MeshLevels::ShadowNearDefaultPx);

  defaults->set("VIDEO", "zVidBrightness", 0.5f);
  defaults->set("VIDEO", "zVidContrast",   0.5f);
  defaults->set("VIDEO", "zVidGamma",      0.5f);

  defaults->set("SOUND", "musicEnabled",  1);
  defaults->set("SOUND", "musicVolume",   0.5f);
  defaults->set("SOUND", "soundEnabled",  1);
  defaults->set("SOUND", "soundVolume",   0.5f);
  // the world's own sound objects (zCVobSound: a place's loops and stingers); 0 for the shorts, which lay a bed
  defaults->set("SOUND", "worldSounds",   1);

  //defaults->set("ENGINE", "zEnvMappingEnabled", 0);
  //defaults->set("ENGINE", "zCloudShadowScale",  0);
  defaults->set("ENGINE", "zWindEnabled",       1);
  defaults->set("ENGINE", "zWindCycleTime",     4);
  defaults->set("ENGINE", "zWindCycleTimeVar",  6);

  defaults->set("KEYS", "keyEnd",         "0100");
  defaults->set("KEYS", "keyHeal",        "2300");
  defaults->set("KEYS", "keyPotion",      "1900");
  defaults->set("KEYS", "keyLockTarget",  "4f00");
  defaults->set("KEYS", "keyParade",      "cf000d02");
  defaults->set("KEYS", "keyActionRight", "d100");
  defaults->set("KEYS", "keyActionLeft",  "d300");
  defaults->set("KEYS", "keyUp",          "c8001100");
  defaults->set("KEYS", "keyDown",        "d0001f00");
  defaults->set("KEYS", "keyLeft",        "cb001000");
  defaults->set("KEYS", "keyRight",       "cd001200");
  defaults->set("KEYS", "keyStrafeLeft",  "d3001e00");
  defaults->set("KEYS", "keyStrafeRight", "d1002000");
  defaults->set("KEYS", "keyAction",      "1d000c02");
  defaults->set("KEYS", "keySlow",        "2a003600");
  defaults->set("KEYS", "keySMove",       "38009d00");
  defaults->set("KEYS", "keyWeapon",      "39000e02");
  defaults->set("KEYS", "keySneak",       "2d00");
  defaults->set("KEYS", "keyLook",        "13005200");
  defaults->set("KEYS", "keyLookFP",      "21005300");
  defaults->set("KEYS", "keyInventory",   "0f000e00");
  defaults->set("KEYS", "keyShowStatus",  "30002e00");
  defaults->set("KEYS", "keyShowLog",     "31002600");
  defaults->set("KEYS", "keyShowMap",     "3200");
  }

  }

bool Settings::has(std::string_view sec) {
  std::shared_lock<std::shared_mutex> guard(instance->sync);
  if(instance->iniFile->has(sec))
    return true;
  if(instance->baseIniFile->has(sec))
    return true;
  // no defaults
  return false;
  }

bool Settings::has(std::string_view sec, std::string_view name) {
  if(instance==nullptr)
    return false;
  std::shared_lock<std::shared_mutex> guard(instance->sync);
  return (instance->iniFile!=nullptr     && instance->iniFile->has(sec,name)) ||
         (instance->baseIniFile!=nullptr && instance->baseIniFile->has(sec,name));
  }

int Settings::getI(std::string_view sec, std::string_view name) {
  if(name.empty())
    return 0;
  if(sec=="GAME" && name=="language") {
    const auto* game=GameBaseContent::inst();
    return game!=nullptr ? game->language() : -1;
    }
  std::shared_lock<std::shared_mutex> guard(instance->sync);
  if(instance->iniFile->has(sec,name))
    return instance->iniFile->getI(sec,name);
  if(instance->baseIniFile->has(sec,name))
    return instance->baseIniFile->getI(sec,name);
  if(instance->defaults->has(sec,name))
    return instance->defaults->getI(sec,name);
  return 0;
  }

// A world may be loading behind the open menu: the values are read there, the listeners run without the lock.
template<class T>
void Settings::setValue(std::string_view sec, std::string_view name, T val) {
  {
  std::lock_guard<std::shared_mutex> guard(instance->sync);
  instance->iniFile->set(sec,name,val);
  }
  ++instance->changes;
  instance->physicsFlagsDirty = true;
  instance->onSettingsChanged();
  }

void Settings::setI(std::string_view sec, std::string_view name, int val) {
  setValue(sec,name,val);
  }

std::string Settings::getS(std::string_view sec, std::string_view name) {
  if(name.empty())
    return "";
  std::shared_lock<std::shared_mutex> guard(instance->sync);
  if(instance->iniFile->has(sec,name))
    return std::string(instance->iniFile->getS(sec,name));
  if(instance->baseIniFile->has(sec,name))
    return std::string(instance->baseIniFile->getS(sec,name));
  if(instance->defaults->has(sec,name))
    return std::string(instance->defaults->getS(sec,name));
  return "";
  }

void Settings::setS(std::string_view sec, std::string_view name, std::string_view val) {
  setValue(sec,name,val);
  }

float Settings::getF(std::string_view sec, std::string_view name) {
  if(name.empty())
    return 0;
  std::shared_lock<std::shared_mutex> guard(instance->sync);
  if(instance->iniFile->has(sec,name))
    return instance->iniFile->getF(sec,name);
  if(instance->baseIniFile->has(sec,name))
    return instance->baseIniFile->getF(sec,name);
  if(instance->defaults->has(sec,name))
    return instance->defaults->getF(sec,name);
  return 0;
  }

void Settings::setF(std::string_view sec, std::string_view name, float val) {
  setValue(sec,name,val);
  }

float Settings::soundVolume() {
  const bool  soundEnabled = getI("SOUND","soundEnabled")!=0;
  const float soundVolume  = getF("SOUND","soundVolume");

  return soundEnabled ? soundVolume : 0.f;
  }

void Settings::flush() {
  instance->iniFile->flush();
  }

void Settings::refreshPhysicsFlags() {
  if(!physicsFlagsDirty)
    return;
  physicsFlagsDirty = false;
  const PhysicsFlags next = {
    getI("GAME","ragdoll")!=0,
    getI("GAME","ragdoll_quest_guard")!=0,
    getI("GAME","living_bodies")!=0,
    getI("GAME","arrow_physics")!=0,
    getI("GAME","arrow_sticking")!=0,
    getI("GAME","spell_physics")!=0,
    getI("GAME","movable_vobs")!=0,
    getI("GAME","physics_noise")!=0,
    getI("GAME","destruction")!=0,
    getI("GAME","buoyancy")!=0,
    getI("GAME","cloth")!=0,
    getI("GAME","item_wake")!=0,
    getI("GAME","character_virtual")!=0,
    getI("GAME","npc_character_virtual")!=0,
    getI("GAME","monster_character_virtual")!=0,
    getI("GAME","melee_blade_shadow")!=0,
    getI("GAME","melee_physics_hits")!=0,
    getI("GAME","melee_reactions")!=0,
    getI("GAME","melee_posture")!=0,
    getI("GAME","melee_posture")!=0 && getI("GAME","melee_stagger")!=0,
    getI("GAME","melee_posture")!=0 && getI("GAME","melee_stagger")!=0 && getI("GAME","melee_beast_poise")!=0,
    getI("GAME","melee_backstab")!=0,
    getI("GAME","melee_down_tactics")!=0,
    getI("GAME","item_hulls")!=0,
    getI("GAME","item_deepest_contact")!=0,
    getI("GAME","ragdoll_birth_guard")!=0,
    getI("GAME","melee_hitstop")!=0,
    getI("GAME","melee_stamina")!=0,
    getI("GAME","melee_parry")!=0,
    getI("GAME","melee_parry_ai")!=0,
    getI("GAME","furniture_parts")!=0,
    getI("GAME","placed_items")!=0,
    getI("GAME","body_impact_damage")!=0,
    getI("GAME","melee_dodge")!=0,
    getI("GAME","melee_charge")!=0,
    getI("GAME","melee_heal_interrupt")!=0,
    getI("GAME","melee_use_in_hand")!=0,
    getI("GAME","food_over_time")!=0,
    getI("GAME","melee_ai_dodge")!=0,
    getI("GAME","melee_ai_charge")!=0,
    getI("GAME","body_traces")!=0,
    getI("GAME","blood")!=0,
    getI("GAME","ragdoll_brace")!=0,
    getI("GAME","bump_reactions")!=0,
    getI("GAME","wall_reach")!=0,
    getI("GAME","wall_stop")!=0,
    getI("GAME","high_fall_ragdoll")!=0,
    getI("GAME","traversal")!=0,
    getI("GAME","parkour_skillpacks")!=0,
    getI("GAME","motion_matching")!=0
    };
  if(next!=physicsFlagsSets.back()) // most settings are not physics
    physicsFlagsNow.store(&physicsFlagsSets.emplace_back(next),std::memory_order_release);
  }

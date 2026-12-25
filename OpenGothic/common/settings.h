#pragma once

#include <Tempest/Signal>
#include <Tempest/Size>
#include <atomic>
#include <deque>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>

#include "commandline.h"

class IniFile;

class Settings final {
  public:
    Settings();
    ~Settings();

    static Settings& inst();
    // a Settings is alive: its getters may be read (a tool that loads meshes without the game has none)
    static bool      exists() { return instance!=nullptr; }

    struct PhysicsFlags {
      bool ragdoll       = false;
      bool questGuard    = false;
      bool livingBodies  = false;
      bool arrowPhysics  = false;
      bool arrowSticking = false;
      bool spellPhysics  = false;
      bool movableVobs   = false;
      bool physicsNoise  = false;
      bool destruction   = false;
      bool buoyancy      = true;
      bool cloth         = true;
      bool itemWake      = true;
      bool characterVirtual = false;
      bool npcCharacterVirtual = false;
      bool monsterCharacterVirtual = false;
      bool meleeBladeShadow = true;
      bool meleePhysicsHits = true;
      bool meleeReactions = true;
      bool meleePosture = true;
      bool meleeStagger = true;
      bool meleeBeastPoise = true;
      bool meleeBackstab = true;
      bool meleeDownTactics = true;
      bool itemHulls = true;
      bool itemDeepestContact = true;
      bool ragdollBirthGuard = true;
      bool meleeHitStop = true;
      bool meleeStamina = true;
      bool meleeParry = true;
      bool meleeParryAi = true;
      bool furnitureParts = true;
      bool placedItems = true;
      bool bodyImpactDamage = true;
      bool meleeDodge = true;
      bool meleeCharge = true;
      bool meleeHealInterrupt = true;
      bool meleeUseInHand = true;
      bool foodOverTime = true;
      bool meleeAiDodge = true;
      bool meleeAiCharge = true;
      bool bodyTraces = true;
      bool blood = true;
      bool ragdollBrace = true;
      bool bumpReactions = true;
      bool wallReach = true;
      bool wallStop = true;
      bool highFallRagdoll = true;
      bool traversal = true;
      bool parkourSkillpacks = false;
      bool motionMatching = false;

      bool allowsMonsterCharacterVirtual(bool down, bool flying) const {
        return monsterCharacterVirtual && !down && !flying;
        }
      bool operator==(const PhysicsFlags&) const = default;
      };

    struct Options {
      GiMethod doGi              = GiMethod::None;
      uint32_t aaPreset          = 0;
      bool     taa               = true;
      int      motionVectors     = -1;   // -mv 0|1; -1: [INTERNAL] motionVectors decides

      bool     hideFocus         = false;
      float    cameraFov         = 67.5f;
      int      fpsLimit          = 0;
      float    interfaceScale    = 1;
      int      inventoryCellSize = 70;

      Tempest::Size newChapterSize = {800, 600};

      Tempest::Size saveGameImageSize = {0, 0};

      bool     showHealthBar     = true;
      uint8_t  showManaBar       = 2;
      uint8_t  showSwimBar       = 1;
      };

    void loadSystemPackOptions(IniFile& systemPack);
    void setupOptions();
    void load(std::u16string_view systemIni, std::u16string_view userIni);
    void refreshPhysicsFlags();

    static const Options& options() { return inst().opts; }
    // Refreshed by the game on settings changes and before each world tick. A set never changes once it is published and
    // lives as long as the settings: a loading thread may keep the reference while the player moves a slider.
    static const PhysicsFlags& physicsFlags() { return *inst().physicsFlagsNow.load(std::memory_order_acquire); }
    static bool has(std::string_view sec);
    // a key in the user's or the system Gothic.ini, not in the defaults; false before load
    static bool has(std::string_view sec, std::string_view name);
    static int getI(std::string_view sec, std::string_view name);
    static void setI(std::string_view sec, std::string_view name, int val);
    static float getF(std::string_view sec, std::string_view name);
    static void setF(std::string_view sec, std::string_view name, float val);
    // a copy: another thread may set the value while the caller uses it
    static std::string getS(std::string_view sec, std::string_view name);
    static void setS(std::string_view sec, std::string_view name, std::string_view val);
    static float soundVolume();
    static void flush();

    // main thread only; an object made on a loading thread compares revision() instead
    Tempest::Signal<void()> onSettingsChanged;
    static uint32_t revision() { return instance!=nullptr ? instance->changes.load() : 0; }

  private:
    Options opts;
    std::deque<PhysicsFlags>         physicsFlagsSets{1}; // every published set; written by the main thread
    std::atomic<const PhysicsFlags*> physicsFlagsNow{&physicsFlagsSets.front()};
    bool physicsFlagsDirty = true;
    std::shared_mutex     sync;
    std::atomic<uint32_t> changes{1};
    template<class T>
    static void setValue(std::string_view sec, std::string_view name, T val);
    std::unique_ptr<IniFile> defaults;
    std::unique_ptr<IniFile> baseIniFile;
    std::unique_ptr<IniFile> iniFile;

    static Settings* instance;
  };

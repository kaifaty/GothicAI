#include "parkourruntime.h"

#include "settings.h"
#include "utils/userhome.h"

#include <Tempest/Log>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdlib>
#include <vector>

namespace {

struct PackBundle final {
  std::filesystem::path dir;
  std::vector<std::shared_ptr<const SmallNet::ParkourNet>> packs;
  std::shared_ptr<const SmallNet::ParkourClipBank>         locoClips;
  std::shared_ptr<const SmallNet::ParkourClipBank>         parkourClips;
  std::string                                              error;

  PackBundle() {
    try {
      dir = ParkourRuntime::defaultDirectory();
      if(dir.empty() || !std::filesystem::exists(dir)) {
        error = "parkour skill-pack directory not found";
        return;
        }
      for(const char* name : {"loco.parkournet", "acrobatics.parkournet", "climb.parkournet"}) {
        const auto p = dir / name;
        if(std::filesystem::exists(p))
          packs.push_back(std::make_shared<SmallNet::ParkourNet>(p));
        }
      if(const auto p = dir / "loco.parkourclips"; std::filesystem::exists(p))
        locoClips = std::make_shared<SmallNet::ParkourClipBank>(p);
      if(const auto p = dir / "parkour.parkourclips"; std::filesystem::exists(p))
        parkourClips = std::make_shared<SmallNet::ParkourClipBank>(p);
      if(packs.empty())
        error = "no .parkournet skill packs loaded from " + dir.string();
      } catch(const std::exception& e) {
      error = e.what();
      packs.clear();
      locoClips.reset();
      parkourClips.reset();
      Tempest::Log::e("[parkour] skill packs unavailable: ", error);
      }
    }
  };

const PackBundle& bundle() {
  static PackBundle instance;
  return instance;
  }

} // namespace

std::filesystem::path ParkourRuntime::defaultDirectory() {
#ifdef _WIN32
  if(const auto* configured = _wgetenv(L"OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != L'\0')
    return configured;
#else
  if(const auto* configured = std::getenv("OPENGOTHIC_PARKOUR_DIR"); configured != nullptr && configured[0] != '\0')
    return configured;
#endif
  const auto home = userHome();
  if(home.empty())
    return {};
  return home / ".local/share/gothic-ai/parkour";
  }

void ParkourRuntime::initialize() {
  (void)bundle();
  }

bool ParkourRuntime::isEnabled() {
  if(const auto* env = std::getenv("OPENGOTHIC_PARKOUR_SKILLPACKS"); env != nullptr && env[0] != '\0')
    return env[0] != '0';
  return Settings::exists() && Settings::physicsFlags().parkourSkillpacks;
  }

bool ParkourRuntime::isAvailable() {
  const auto& b = bundle();
  return !b.packs.empty() && b.locoClips != nullptr;
  }

std::unique_ptr<Parkour::SkillRouter> ParkourRuntime::createRouter(uint64_t enabledSkills) {
  if(!isAvailable())
    return nullptr;
  const auto& b = bundle();
  auto router = std::make_unique<Parkour::SkillRouter>();
  for(const auto& p : b.packs)
    router->registerPack(p);
  router->setLocoClips(b.locoClips);
  if(b.parkourClips)
    router->setParkourClips(b.parkourClips);
  router->setEnabledSkills(enabledSkills);
  return router;
  }

std::string ParkourRuntime::statusJson() {
  const auto& b = bundle();
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  doc.AddMember("enabled", isEnabled(), a);
  doc.AddMember("available", isAvailable(), a);
  doc.AddMember("dir", rapidjson::Value(b.dir.string().c_str(), a), a);

  rapidjson::Value arr(rapidjson::kArrayType);
  for(const auto& p : b.packs) {
    rapidjson::Value item(rapidjson::kObjectType);
    item.AddMember("domain", rapidjson::Value(p->domain().c_str(), a), a);
    item.AddMember("skill_bit", uint32_t(p->skillBit()), a);
    item.AddMember("action_scale", p->actionScale(), a);
    item.AddMember("checkpoint_sha256", rapidjson::Value(p->checkpointSha256().c_str(), a), a);
    arr.PushBack(item, a);
    }
  doc.AddMember("packs", arr, a);
  doc.AddMember("loco_clips", b.locoClips ? uint64_t(b.locoClips->clipCount()) : uint64_t(0), a);
  doc.AddMember("parkour_clips", b.parkourClips ? uint64_t(b.parkourClips->clipCount()) : uint64_t(0), a);
  doc.AddMember("error", b.error.empty() ? rapidjson::Value() : rapidjson::Value(b.error.c_str(), a), a);

  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buf);
  doc.Accept(writer);
  return {buf.GetString(), buf.GetSize()};
  }

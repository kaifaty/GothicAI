#include "import/basegothic_ai.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;

namespace BaseGothicAi {
namespace {

constexpr std::array<std::string_view, 16> kAiPackFiles = {
  "places.json",
  "characters.json",
  "lore.json",
  "communities.json",
  "gates.json",
  "bandit_bounty.json",
  "stash.json",
  "quest_rewards.json",
  "far_fight.json",
  "svm_events.json",
  "voices.json",
  "prompts.json",
  "world.json",
  "wraths.json",
  "story_policy.json",
  "people.json",
};

fs::path& overrideGamedataDir() {
  static fs::path dir;
  return dir;
  }

bool hasAuthoredJson(const fs::path& dir) {
  std::error_code ec;
  if(dir.empty() || !fs::is_directory(dir, ec) || ec)
    return false;
  for(const auto name : kAiPackFiles) {
    ec.clear();
    if(fs::is_regular_file(dir / name, ec) && !ec)
      return true;
    }
  return false;
  }

void copyAtomic(const fs::path& src, const fs::path& dst) {
  std::ifstream in(src, std::ios::binary);
  if(!in)
    throw std::runtime_error("base_gothic ai export: cannot open " + src.string());
  const std::string data{std::istreambuf_iterator<char>(in), {}};
  if(!in && !in.eof())
    throw std::runtime_error("base_gothic ai export: cannot read " + src.string());

  const fs::path tmp = dst.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(data.data(), std::streamsize(data.size()));
    if(!out)
      throw std::runtime_error("base_gothic ai export: failed to write " + tmp.string());
  }
  fs::rename(tmp, dst);
  }

} // namespace

void setGamedataDir(const fs::path& dir) {
  overrideGamedataDir() = dir;
  }

fs::path resolveGamedataDir() {
  std::error_code ec;
  const fs::path& explicitDir = overrideGamedataDir();
  if(!explicitDir.empty()) {
    if(!fs::is_directory(explicitDir, ec) || ec)
      throw std::runtime_error(
          "base_gothic ai export: --ai-gamedata directory does not exist: " + explicitDir.string());
    return explicitDir;
    }

  if(const char* env = std::getenv("GOTHIC_AI_GAMEDATA"); env != nullptr && *env != '\0') {
    fs::path envDir(env);
    ec.clear();
    if(fs::is_directory(envDir, ec) && !ec)
      return envDir;
    }

  ec.clear();
  fs::path probe = fs::current_path(ec);
  if(ec)
    return {};
  for(int depth = 0; depth < 7 && !probe.empty(); ++depth) {
    const fs::path candidate = probe / "server" / "src" / "gothic_ai" / "gamedata";
    if(hasAuthoredJson(candidate))
      return candidate;
    const fs::path parent = probe.parent_path();
    if(parent == probe)
      break;
    probe = parent;
    }
  return {};
  }

void exportAi(const fs::path& out) {
  exportAi(out, resolveGamedataDir());
  }

void exportAi(const fs::path& out, const fs::path& sourceDir) {
  if(!hasAuthoredJson(sourceDir))
    return;

  const fs::path aiDir = out / "ai";
  bool createdDir = false;
  std::error_code ec;
  for(const auto name : kAiPackFiles) {
    const fs::path src = sourceDir / name;
    ec.clear();
    if(!fs::is_regular_file(src, ec) || ec)
      continue;
    if(!createdDir) {
      fs::create_directories(aiDir);
      createdDir = true;
      }
    copyAtomic(src, aiDir / name);
    }
  }

} // namespace BaseGothicAi

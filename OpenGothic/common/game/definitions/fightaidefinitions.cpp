#include "fightaidefinitions.h"

#include "basescripts.h"
#include "basestore.h"
#include "fightdefinitiondata.h"
#include "resources.h"
#include "utils/ascii.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr size_t MaxModFightTacticId = 4096;

std::string normalizeSlotKey(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    if(c != '_')
      out.push_back(GothicText::asciiUpper(c));
    }
  if(out.size() > 2 && out[0] == 'F' && out[1] == 'A')
    out.erase(0, 2);
  return out;
  }

std::string normalizeMoveKey(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    if(c != '_' && c != ' ')
      out.push_back(GothicText::asciiUpper(c));
    }
  if(out.size() > 4 && out.compare(0, 4, "MOVE") == 0)
    out.erase(0, 4);
  return out;
  }

bool readFileBytes(const fs::path& path, std::string& out) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if(!input)
    return false;
  const auto sz = input.tellg();
  if(sz < 0)
    return false;
  out.resize(size_t(sz));
  input.seekg(0, std::ios::beg);
  if(sz > 0 && !input.read(out.data(), sz))
    return false;
  return true;
  }

std::optional<Def::FightMove> parseFightMove(const rapidjson::Value& val) {
  if(val.IsUint()) {
    const uint32_t v = val.GetUint();
    if(v <= uint32_t(Def::FightMove::WAIT_EXT))
      return Def::FightMove(v);
    return std::nullopt;
    }
  if(!val.IsString())
    return std::nullopt;

  const std::string key = normalizeMoveKey(std::string_view(val.GetString(), val.GetStringLength()));
  if(key == "NOP" || key == "NONE")        return Def::FightMove::NOP;
  if(key == "RUN")                         return Def::FightMove::RUN;
  if(key == "RUNBACK")                     return Def::FightMove::RUN_BACK;
  if(key == "JUMPBACK")                    return Def::FightMove::JUMP_BACK;
  if(key == "TURN")                        return Def::FightMove::TURN;
  if(key == "STRAFE")                      return Def::FightMove::STRAFE;
  if(key == "ATTACK")                      return Def::FightMove::ATTACK;
  if(key == "ATTACKSIDE")                  return Def::FightMove::ATTACK_SIDE;
  if(key == "ATTACKFRONT")                 return Def::FightMove::ATTACK_FRONT;
  if(key == "ATTACKTRIPLE")                return Def::FightMove::ATTACK_TRIPLE;
  if(key == "ATTACKWHIRL")                 return Def::FightMove::ATTACK_WHIRL;
  if(key == "ATTACKMASTER")                return Def::FightMove::ATTACK_MASTER;
  if(key == "TURNTOHIT")                   return Def::FightMove::TURN_TO_HIT;
  if(key == "PARRY")                       return Def::FightMove::PARRY;
  if(key == "STANDUP")                     return Def::FightMove::STAND_UP;
  if(key == "WAIT")                        return Def::FightMove::WAIT;
  if(key == "WAITLONGER")                  return Def::FightMove::WAIT_LONGER;
  if(key == "WAITEXT")                     return Def::FightMove::WAIT_EXT;
  return std::nullopt;
  }

bool parseMoveList(const rapidjson::Value& val, Def::FightAi& dst) {
  for(uint32_t i = 0; i < Def::FightAi::move_count; ++i)
    dst.move[i] = Def::FightMove::NOP;

  if(val.IsArray()) {
    const size_t count = std::min<size_t>(val.Size(), Def::FightAi::move_count);
    for(size_t i = 0; i < count; ++i) {
      const auto mv = parseFightMove(val[rapidjson::SizeType(i)]);
      if(!mv)
        return false;
      dst.move[i] = *mv;
      }
    return true;
    }

  const auto mv = parseFightMove(val);
  if(!mv)
    return false;
  dst.move[0] = *mv;
  return true;
  }

Def::FightAi FightTactic::* findSlotMember(std::string_view rawKey) {
  const std::string norm = normalizeSlotKey(rawKey);
  for(const auto& slot : FightDefinitions::slots) {
    if(norm == normalizeSlotKey(slot.first))
      return slot.second;
    }
  return nullptr;
  }

void applyTacticEntry(size_t id,
                      const rapidjson::Value& entry,
                      std::vector<FightTactic>& fAi,
                      const fs::path& sourcePath) {
  if(id >= MaxModFightTacticId) {
    Tempest::Log::e("fight_ai: tactic id ", id, " exceeds limit in ", FileUtil::pathToUtf8(sourcePath));
    return;
    }

  if(id >= fAi.size())
    fAi.resize(id + 1);
  FightTactic tactic = fAi[id];

  if(entry.IsArray()) {
    if(entry.Size() != std::size(FightDefinitions::slots)) {
      Tempest::Log::e("fight_ai: expected ", std::size(FightDefinitions::slots), " slot rows for tactic ",
                      id, " in ", FileUtil::pathToUtf8(sourcePath));
      return;
      }
    for(rapidjson::SizeType slot = 0; slot < std::size(FightDefinitions::slots); ++slot) {
      if(!parseMoveList(entry[slot], tactic.*FightDefinitions::slots[slot].second)) {
        Tempest::Log::e("fight_ai: invalid moves in tactic ", id, " in ", FileUtil::pathToUtf8(sourcePath));
        return;
        }
      }
    fAi[id] = tactic;
    return;
    }

  if(!entry.IsObject()) {
    Tempest::Log::e("fight_ai: expected object or array for tactic ", id, " in ", FileUtil::pathToUtf8(sourcePath));
    return;
    }

  auto applySlotMap = [&](const rapidjson::Value& obj) -> bool {
    if(!obj.IsObject())
      return false;
    for(auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
      const std::string_view key(it->name.GetString(), it->name.GetStringLength());
      const std::string norm = normalizeSlotKey(key);
      if(norm == "ID" || norm == "NAME" || norm == "SLOTS" || norm == "MOVES")
        continue;
      auto memberPtr = findSlotMember(key);
      if(memberPtr == nullptr) {
        Tempest::Log::e("fight_ai: unknown slot '", std::string(key), "' in tactic ", id, " (",
                        FileUtil::pathToUtf8(sourcePath), ")");
        continue;
        }
      if(!parseMoveList(it->value, tactic.*memberPtr)) {
        Tempest::Log::e("fight_ai: invalid move list for slot '", std::string(key), "' in tactic ", id,
                        " (", FileUtil::pathToUtf8(sourcePath), ")");
        return false;
        }
      }
    return true;
    };

  if(entry.HasMember("slots") && !applySlotMap(entry["slots"]))
    return;
  if(entry.HasMember("moves") && !applySlotMap(entry["moves"]))
    return;
  if(!applySlotMap(entry))
    return;

  fAi[id] = tactic;
  }

bool parseTacticId(std::string_view text, size_t& outId) {
  if(text.empty())
    return false;
  size_t val = 0;
  for(char c : text) {
    if(c < '0' || c > '9')
      return false;
    val = val * 10 + size_t(c - '0');
    if(val >= MaxModFightTacticId)
      return false;
    }
  outId = val;
  return true;
  }

void loadFightAiJsonFile(const fs::path& file, std::vector<FightTactic>& fAi) {
  std::error_code ec;
  if(!fs::is_regular_file(file, ec) || ec)
    return;

  std::string bytes;
  if(!readFileBytes(file, bytes)) {
    Tempest::Log::e("fight_ai: cannot read ", FileUtil::pathToUtf8(file));
    return;
    }

  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(bytes.data(), bytes.size());
  if(doc.HasParseError()) {
    Tempest::Log::e("fight_ai: JSON parse error in ", FileUtil::pathToUtf8(file), ": ",
                    rapidjson::GetParseError_En(doc.GetParseError()));
    return;
    }

  auto processArray = [&](const rapidjson::Value& arr) {
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& entry = arr[i];
      size_t id = size_t(i);
      if(entry.IsObject() && entry.HasMember("id")) {
        if(!entry["id"].IsUint()) {
          Tempest::Log::e("fight_ai: non-uint tactic id in ", FileUtil::pathToUtf8(file));
          continue;
          }
        id = size_t(entry["id"].GetUint());
        }
      applyTacticEntry(id, entry, fAi, file);
      }
    };

  auto processMap = [&](const rapidjson::Value& obj) {
    for(auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
      const std::string_view key(it->name.GetString(), it->name.GetStringLength());
      if((key == "format" || key == "version") && !it->value.IsObject())
        continue;
      size_t id = 0;
      if(!parseTacticId(key, id)) {
        Tempest::Log::e("fight_ai: invalid tactic id key '", std::string(key), "' in ",
                        FileUtil::pathToUtf8(file));
        continue;
        }
      applyTacticEntry(id, it->value, fAi, file);
      }
    };

  if(doc.IsArray()) {
    processArray(doc);
    return;
    }

  if(!doc.IsObject()) {
    Tempest::Log::e("fight_ai: expected JSON object or array in ", FileUtil::pathToUtf8(file));
    return;
    }

  if(doc.HasMember("tactics")) {
    const auto& tactics = doc["tactics"];
    if(tactics.IsArray())
      processArray(tactics);
    else if(tactics.IsObject())
      processMap(tactics);
    else
      Tempest::Log::e("fight_ai: 'tactics' must be array or object in ", FileUtil::pathToUtf8(file));
    return;
    }

  processMap(doc);
  }

bool sameNormalizedPath(const fs::path& a, const fs::path& b) {
  if(a.empty() || b.empty())
    return false;
  return a.lexically_normal() == b.lexically_normal();
  }

void loadFightAiOverlays(std::vector<FightTactic>& fAi) {
  const auto baseContentDir = Resources::contentDir();
  const auto contentDirs    = Resources::contentDirs();
  const auto& dataDirs      = Resources::modDataDirs();
  const auto& packageDirs   = Resources::packageDirs();

  if(!packageDirs.empty()) {
    std::vector<bool> usedContent(contentDirs.size(), false);
    std::vector<bool> usedData(dataDirs.size(), false);

    auto markContent = [&](const fs::path& dir) {
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], dir))
          usedContent[i] = true;
        }
      };
    auto markData = [&](const fs::path& dir) {
      for(size_t i = 0; i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], dir))
          usedData[i] = true;
        }
      };

    if(!baseContentDir.empty()) {
      bool covered = false;
      for(const auto& pkg : packageDirs) {
        if(sameNormalizedPath(pkg, baseContentDir) || sameNormalizedPath(pkg / "content", baseContentDir)) {
          covered = true;
          break;
          }
        }
      if(!covered) {
        loadFightAiJsonFile(baseContentDir / "fight_ai.json", fAi);
        markContent(baseContentDir);
        }
      }

    std::error_code ec;
    for(const auto& pkgRoot : packageDirs) {
      if(pkgRoot.empty())
        continue;
      const fs::path pkgData = pkgRoot / "data";
      bool hasData = fs::is_directory(pkgData, ec) && !ec;
      for(size_t i = 0; !hasData && i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], pkgData))
          hasData = true;
        }
      if(hasData) {
        loadFightAiJsonFile(pkgData / "fight_ai.json", fAi);
        markData(pkgData);
        }

      bool directContent = false;
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgRoot)) {
          directContent = true;
          break;
          }
        }
      if(directContent) {
        loadFightAiJsonFile(pkgRoot / "fight_ai.json", fAi);
        markContent(pkgRoot);
        }

      const fs::path pkgContent = pkgRoot / "content";
      bool hasContent = fs::is_directory(pkgContent, ec) && !ec;
      for(size_t i = 0; !hasContent && i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgContent))
          hasContent = true;
        }
      if(hasContent) {
        loadFightAiJsonFile(pkgContent / "fight_ai.json", fAi);
        markContent(pkgContent);
        }
      }

    for(size_t i = 0; i < contentDirs.size(); ++i) {
      if(!usedContent[i] && !contentDirs[i].empty())
        loadFightAiJsonFile(contentDirs[i] / "fight_ai.json", fAi);
      }
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && !dataDirs[i].empty())
        loadFightAiJsonFile(dataDirs[i] / "fight_ai.json", fAi);
      }
    return;
    }

  std::vector<bool> usedData(dataDirs.size(), false);

  for(const auto& contentRoot : contentDirs) {
    if(contentRoot.empty())
      continue;
    const fs::path pkgRoot = (contentRoot.filename() == "content") ? contentRoot.parent_path() : contentRoot;
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && dataDirs[i].filename() == "data" && dataDirs[i].parent_path() == pkgRoot) {
        loadFightAiJsonFile(dataDirs[i] / "fight_ai.json", fAi);
        usedData[i] = true;
        }
      }
    loadFightAiJsonFile(contentRoot / "fight_ai.json", fAi);
    }

  for(size_t i = 0; i < dataDirs.size(); ++i) {
    if(!usedData[i] && !dataDirs[i].empty())
      loadFightAiJsonFile(dataDirs[i] / "fight_ai.json", fAi);
    }
  }

} // namespace

FightAi::FightAi() {
  if(!Resources::isStandaloneMode()) {
    const auto catalog = baseFightCatalog();
    if(catalog.empty())
      throw BaseStore::Error("fight tactics require a prepared catalog");

    const auto base = Resources::baseDir();
    const auto section = FightDefinitions::section(base,catalog);
    try {
      fAi = FightDefinitions::read(base,catalog);
      }
    catch(const std::runtime_error& error) {
      throw BaseStore::Error(section.string()+": "+error.what());
      }
    }

  loadFightAiOverlays(fAi);
  }

const FightAi::FA& FightAi::operator[](size_t i) const {
  if(i<fAi.size())
    return fAi[i];
  static FA tmp;
  return tmp;
  }

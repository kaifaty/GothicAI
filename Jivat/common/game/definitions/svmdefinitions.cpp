#include "svmdefinitions.h"

#include "gameplaydefinitions.h"
#include "modkit/contentregistry.h"
#include "utils/string_frm.h"

#include <algorithm>
#include <cctype>

SvmDefinitions::SvmDefinitions(std::shared_ptr<const GameplayDefinitions> records) : records(std::move(records)) {
  }

SvmDefinitions::~SvmDefinitions() {
  }

void SvmDefinitions::setContentRegistry(const modkit::ContentRegistry* registry, std::string_view locale) noexcept {
  overrideRegistry = registry;
  overrideLocale   = locale.empty() ? std::string("default") : std::string(locale);
  hasSvmOverrides  = false;
  removedStringIds.clear();
  if(overrideRegistry == nullptr)
    return;
  for(const auto& rec : overrideRegistry->patchHistory()) {
    if(rec.domain == "strings") {
      hasSvmOverrides = true;
      if(rec.op == "remove")
        removedStringIds.push_back(rec.targetId);
      }
    }
  for(const auto& [id, entry] : overrideRegistry->strings()) {
    (void)id;
    if(entry.category == "svm" && entry.ownerMod != "base_gothic" && entry.ownerMod != "gothic") {
      hasSvmOverrides = true;
      break;
      }
    }
  }

std::string_view SvmDefinitions::find(std::string_view speech, int intId) {
  if(speech.empty() || speech[0]!='$' || intId<0)
    return "";

  if(overrideRegistry != nullptr && hasSvmOverrides) {
    const std::string_view rawKey = speech.substr(1);
    std::string lowerKey;
    lowerKey.reserve(rawKey.size());
    for(char ch : rawKey)
      lowerKey.push_back(char(std::tolower(static_cast<unsigned char>(ch))));

    const auto isRemoved = [&](std::string_view candidateId) {
      if(removedStringIds.empty())
        return false;
      const std::string alias = modkit::ContentRegistry::canonicalAliasId(candidateId);
      for(const auto& r : removedStringIds) {
        if(r == candidateId || (!alias.empty() && r == alias))
          return true;
        }
      return false;
      };

    const auto lookupSvm = [&](std::string_view candidateId) -> std::optional<std::string_view> {
      if(isRemoved(candidateId))
        return std::string_view{};
      const auto* entry = overrideRegistry->findString(candidateId);
      if(entry == nullptr)
        return std::nullopt;
      if(entry->disabled)
        return std::string_view{};
      const std::string_view txt = overrideRegistry->findStringText(candidateId, overrideLocale);
      if(!txt.empty())
        return txt;
      if(auto it = entry->text.find("en"); it != entry->text.end() && !it->second.empty())
        return std::string_view(it->second);
      if(!entry->text.empty())
        return std::string_view(entry->text.begin()->second);
      return std::string_view{};
      };

    const std::string voiceId = "base_gothic:svm." + std::to_string(intId) + "." + lowerKey;
    if(auto hit = lookupSvm(voiceId))
      return *hit;
    const std::string flatId = "base_gothic:" + lowerKey;
    if(auto hit = lookupSvm(flatId))
      return *hit;
    }

  string_frm member("C_SVM.",speech.substr(1));
  for(auto& ch : member)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  return records->speech(intId,member);
  }

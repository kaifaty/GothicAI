#include "hotkey.h"

#include "manifest.h"
#include "modkit_text.h"

namespace modkit {

std::string normalizeModHotkey(std::string_view raw) {
  for(const auto key : AllowedModHotkeys) {
    if(detail::eqIgnoreCase(key, raw))
      return std::string(key);
    }
  return {};
  }

bool qualifyModKey(std::string_view modId, std::string_view rawId,
                   std::string& fullId, std::string& shortId) {
  if(rawId.empty())
    return false;
  const size_t colon = rawId.find(':');
  if(colon == std::string_view::npos) {
    shortId = std::string(rawId);
    fullId  = std::string(modId) + ":" + shortId;
    } else {
    fullId  = std::string(rawId);
    shortId = std::string(rawId.substr(colon + 1));
    }
  const std::string prefix = std::string(modId) + ":";
  if(shortId.empty() || !isValidCanonicalId(fullId) || fullId.rfind(prefix, 0) != 0)
    return false;
  return true;
  }

} // namespace modkit

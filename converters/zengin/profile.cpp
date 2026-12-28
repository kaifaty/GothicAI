#include "profile.h"

#include <zenkit/Vfs.hh>
#include <stdexcept>

namespace {
bool matches(std::u8string name, std::u8string_view expected) {
  for(auto& c : name)
    if(c>=u8'A' && c<=u8'Z')
      c = char8_t(c-u8'A'+u8'a');
  return name==expected;
  }
}

zenkit::GameVersion ZenGin::detect(const std::filesystem::path& gothic) {
  bool first=false, second=false;
  for(const auto& dir : std::filesystem::directory_iterator(gothic)) {
    if(!matches(dir.path().filename().u8string(),u8"system") || !dir.is_directory())
      continue;
    for(const auto& file : std::filesystem::directory_iterator(dir.path())) {
      const auto name=file.path().filename().u8string();
      if(matches(name,u8"gothic.exe") && file.is_regular_file()) first=true;
      if(matches(name,u8"gothic2.exe") && file.is_regular_file()) second=true;
      }
    }
  if(first && second)
    throw std::runtime_error("ambiguous ZenGin installation: both Gothic.exe and Gothic2.exe found");
  // Data-only installations have no System directory. Inspect the base archive
  // directory, without opening world payloads or relying on translated strings.
  if(!first && !second) {
    for(const auto& dir : std::filesystem::directory_iterator(gothic)) {
      if(!matches(dir.path().filename().u8string(),u8"data") || !dir.is_directory())
        continue;
      for(const auto& file : std::filesystem::directory_iterator(dir.path())) {
        if(!matches(file.path().filename().u8string(),u8"worlds.vdf") || !file.is_regular_file())
          continue;
        zenkit::Vfs worlds;
        worlds.mount_disk(file.path());
        first = first || worlds.find("WORLD.ZEN")!=nullptr;
        second = second || worlds.find("NEWWORLD.ZEN")!=nullptr;
        }
      }
    if(first && second)
      throw std::runtime_error("ambiguous ZenGin world archive: both WORLD.ZEN and NEWWORLD.ZEN found");
    }
  // Legacy partial exports without any markers use the Gothic II layout.
  return first ? zenkit::GameVersion::GOTHIC_1 : zenkit::GameVersion::GOTHIC_2;
  }

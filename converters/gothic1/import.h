#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <zenkit/Vfs.hh>

namespace Gothic1 {
using Writer = rapidjson::Writer<rapidjson::StringBuffer>;
struct Resident {
  std::vector<std::string> waypoints;
  std::string visual;
  std::string itemVisual;
  std::string spawn;
  };

void require(bool ok, const std::string& reason);
std::string upper(std::string value);
std::filesystem::path pick(std::filesystem::path root, const std::filesystem::path& relative);
Resident story(const std::filesystem::path& game, Writer& out);
std::array<float,3> geometry(zenkit::Vfs& vfs, const Resident& resident, Writer& out);
void animation(zenkit::Vfs& vfs, const Resident& resident, Writer& out);
}

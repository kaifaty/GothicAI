#pragma once

#include "import.h"
#include <fstream>
#include <map>

namespace Gothic1 {
namespace fs = std::filesystem;

// Record one source result after writing and independently reopening its payload.
// Keys and links are package-local, ASCII uppercase after the lower-case kind prefix.
struct Catalog {
  fs::path game, root;
  zenkit::Vfs& files;
  std::ofstream stream;
  std::map<std::string,std::vector<std::string>> waypointKeys;

  std::string defaultTexture, defaultSegment;

  // path is relative to root, possibly shared between rows. Rows can also
  // carry inline JSON fields under data (one object per row, UTF-8).
  void add(std::string kind, std::string key, std::string source, fs::path path,
           std::vector<std::string> links={}, std::string data="{}");
  void loss(std::string kind, std::string source, std::string reason);
  std::string textureLink(const std::string& source, std::string texture);
  };

void soundUsage(const fs::path& base);
void scan(const fs::path& game, const fs::path& root);
void worlds(Catalog& catalog);
void scripts(Catalog& catalog);
void models(Catalog& catalog);
void media(Catalog& catalog);
}

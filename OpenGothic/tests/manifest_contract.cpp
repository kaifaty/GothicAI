#include "modkit/manifest.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace modkit;

int main() {
  std::string error;
  auto checkGame = [&](const char* path, std::string_view id, std::string_view player) {
    std::ifstream in(std::filesystem::path(MODKIT_REPO_ROOT) / path, std::ios::binary);
    const std::string json{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ModManifest game;
    return parseManifestJson(json, game, error) && game.id == id && game.kind == ModKind::Game &&
           game.game && game.game->playerArchetype == player;
    };
  if(!checkGame("mods/fixtures/solar_clock/mod.json", "solar_clock", "@none") ||
     !checkGame("mods/examples/empty_game/mod.json", "empty_game", "PC_HERO")) {
    std::cerr << "Unexpected game manifest: " << error << '\n';
    return 1;
    }

  ModManifest addon, dependency;
  std::vector<ModManifest> order;
  if(!parseManifestJson(R"({"id":"addon","version":"1","sdk_api":"^4.0","dependencies":["library"]})", addon, error) ||
     !parseManifestJson(R"({"id":"library","version":"1","sdk_api":"4.0"})", dependency, error) ||
     !resolveLoadOrder({addon, dependency}, order, error) || order.size()!=2 || order[0].id!="library") {
    std::cerr << "Unexpected dependency order: " << error << '\n';
    return 1;
    }
  dependency.loadAfter = {"addon"};
  if(resolveLoadOrder({addon, dependency}, order, error) || !order.empty()) {
    std::cerr << "Accepted cyclic order\n";
    return 1;
    }
  if(parseManifestJson(R"({"id":"future","version":"1","sdk_api":"^5.0"})", addon, error)) {
    std::cerr << "Accepted incompatible SDK\n";
    return 1;
    }
  return 0;
  }

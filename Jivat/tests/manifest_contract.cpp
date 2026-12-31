#include "modkit/manifest.h"
#include "modkit/modversion.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>

using namespace modkit;

namespace {

// The launcher repeats these rules in Python. launcher/core/tests/test_mods.py reads the same file.
int checkSharedRules() {
  std::ifstream in(std::filesystem::path(MODKIT_REPO_ROOT) / "Jivat/tests/mod_rules.json", std::ios::binary);
  const std::string json{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  rapidjson::Document rules;
  rules.Parse(json.data(), json.size());
  if(rules.HasParseError() || !rules.IsObject()) {
    std::cerr << "Cannot read mod_rules.json\n";
    return 1;
    }

  int failures = 0;
  auto fail = [&](const std::string& what) {
    std::cerr << "mod_rules.json: " << what << '\n';
    ++failures;
    };
  for(const auto& r : rules["ranges"].GetArray()) {
    const std::string version = r[0].GetString(), range = r[1].GetString();
    if(!isVersionRange(range) || versionSatisfies(version, range) != r[2].GetBool())
      fail("'" + version + "' for '" + range + "'");
    }
  for(const auto& r : rules["invalid_ranges"].GetArray())
    if(isVersionRange(r.GetString()))
      fail(std::string("accepted range '") + r.GetString() + "'");

  for(const auto& set : rules["sets"].GetArray()) {
    const std::string name = set["name"].GetString();
    std::set<std::string> disabled;
    if(set.HasMember("disabled"))
      for(const auto& id : set["disabled"].GetArray())
        disabled.insert(id.GetString());
    std::string error;
    std::vector<ModManifest> mods, ordered;
    for(const auto& source : set["mods"].GetArray()) {
      rapidjson::StringBuffer text;
      rapidjson::Writer<rapidjson::StringBuffer> writer(text);
      source.Accept(writer);
      ModManifest m;
      if(!parseManifestJson({text.GetString(), text.GetSize()}, m, error))
        fail(name + ": " + error);
      else if(disabled.count(m.id) == 0)
        mods.push_back(std::move(m));
      }
    const bool ok = resolveLoadOrder(mods, ordered, error, "base_gothic");
    if(set.HasMember("engine")) {
      if(ok || error != set["engine"].GetString())
        fail(name + ": " + (ok ? "accepted" : error));
      continue;
      }
    std::vector<std::string> order, expected;
    for(const auto& m : ordered)
      order.push_back(m.id);
    for(const auto& id : set["order"].GetArray())
      expected.emplace_back(id.GetString());
    if(!ok || order != expected)
      fail(name + ": " + (ok ? "another order" : error));
    }
  return failures;
  }

} // namespace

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
  return checkSharedRules() == 0 ? 0 : 1;
  }

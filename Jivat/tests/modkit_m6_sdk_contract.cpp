#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/sdkschema.h"
#include "modkit/worldadapter.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message.c_str());
  std::exit(EXIT_FAILURE);
  }

std::filesystem::path repoRoot() {
#ifdef MODKIT_REPO_ROOT
  return std::filesystem::path(MODKIT_REPO_ROOT);
#else
  return std::filesystem::current_path();
#endif
  }

std::string readFile(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  require(bool(in), "failed to open file for reading: " + p.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
  }

void writeFile(const std::filesystem::path& p, std::string_view text) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  require(bool(out), "failed to open file for writing: " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

struct TempDirGuard final {
  std::filesystem::path path;
  explicit TempDirGuard(std::string_view suffix) {
    path = std::filesystem::temp_directory_path() / ("gothic_modkit_m6a_" + std::string(suffix));
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path, ec);
    }
  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    }
  };

std::set<std::string> parseDeclaredBlockMembers(std::string_view defs, std::string_view header) {
  const size_t pos = defs.find(header);
  require(pos != std::string_view::npos, "missing block header in SdkSchema: " + std::string(header));
  const size_t start = pos + header.size();
  std::set<std::string> keys;
  size_t lineStart = start;
  while(lineStart < defs.size()) {
    const size_t nl = defs.find('\n', lineStart);
    const size_t lineEnd = (nl == std::string_view::npos) ? defs.size() : nl;
    const std::string_view line = defs.substr(lineStart, lineEnd - lineStart);
    if(line == "}")
      break;
    if(line.size() >= 3 && line[0] == ' ' && line[1] == ' ' && line[2] != ' ') {
      const size_t colon = line.find(':', 2);
      if(colon != std::string_view::npos) {
        std::string key(line.substr(2, colon - 2));
        while(!key.empty() && key.back() == ' ')
          key.pop_back();
        if(!key.empty())
          keys.insert(std::move(key));
        }
      }
    if(nl == std::string_view::npos)
      break;
    lineStart = nl + 1;
    }
  require(!keys.empty(), "parsed empty member list for " + std::string(header));
  return keys;
  }

std::set<std::string> splitCsv(std::string_view csv) {
  std::set<std::string> out;
  size_t pos = 0;
  while(pos < csv.size()) {
    const size_t comma = csv.find(',', pos);
    const size_t end = (comma == std::string_view::npos) ? csv.size() : comma;
    if(end > pos)
      out.emplace(csv.substr(pos, end - pos));
    if(comma == std::string_view::npos)
      break;
    pos = comma + 1;
    }
  return out;
  }

std::string formatSetDiff(const std::set<std::string>& a, const std::set<std::string>& b) {
  std::string out;
  for(const auto& k : a) {
    if(b.find(k) == b.end()) {
      if(!out.empty())
        out += ", ";
      out += k;
      }
    }
  return out;
  }

void testSdkV3SingleSourceOfTruth() {
  require(modkit::SdkSchema::ApiVersion == "4.0.0", "SdkSchema::ApiVersion must be 4.0.0");

  const auto sdkDir   = repoRoot() / "sdk" / "v4";
  const auto luauPath = sdkDir / "gothic_sdk.d.luau";
  const auto mdPath   = sdkDir / "api.md";
  require(std::filesystem::is_regular_file(luauPath), "sdk/v4/gothic_sdk.d.luau must exist");
  require(std::filesystem::is_regular_file(mdPath),   "sdk/v4/api.md must exist");

  const std::string expectedLuau = modkit::SdkSchema::generateLuauDefinitions();
  const std::string expectedMd   = modkit::SdkSchema::generateMarkdownReference();
  require(readFile(luauPath) == expectedLuau,
          "sdk/v4/gothic_sdk.d.luau must match SdkSchema::generateLuauDefinitions() byte-for-byte");
  require(readFile(mdPath) == expectedMd,
          "sdk/v4/api.md must match SdkSchema::generateMarkdownReference() byte-for-byte");

  require(expectedLuau.find("GothicAI Modkit SDK v4.0.0") != std::string::npos,
          "gothic_sdk.d.luau must declare SDK v4.0.0 header");
  require(expectedMd.find("# GothicAI Modkit SDK v4.0.0") != std::string::npos,
          "api.md must declare SDK v4.0.0 heading");

  // Verify every M5c/M5d type and hook plus runtime status/timers/events appear in SDK v4.
  const std::vector<std::string_view> requiredLuauTokens = {
    "StatusTagName", "StatusSpec", "StatusApplyOptions", "StatusModSummary",
    "RoutineLifecycleCtx", "RoutineLifecycleResult",
    "DialogCanShowCtx", "DialogChoicesCtx", "DialogSubChoiceItem",
    "DialogExecCtx", "DialogExecResult",
    "ChapterEnterCtx", "ChapterEnterResult",
    "TriggerFireCtx", "TriggerFireResult",
    "\"trade.quote\"", "\"item.use\"", "\"item.use_effect\"", "\"item.equip\"",
    "\"item.unequip\"", "\"item.tooltip\"", "\"recipe.can_craft\"", "\"recipe.compute_props\"",
    "\"loot.roll\"", "\"dialog.can_show\"", "\"dialog.choices\"", "\"dialog.exec\"",
    "\"chapter.enter\"", "\"trigger.fire\"", "\"damage.calculate\"", "\"spell.mana\"",
    "\"spell.cast\"", "\"spell.execute\"", "\"combat.formula\"", "\"level.up\"",
    "\"routine.enter\"", "\"routine.exit\"",
    "declare status: {", "declare timers: {",
  };
  for(const auto tok : requiredLuauTokens) {
    require(expectedLuau.find(tok) != std::string::npos,
            "sdk/v4/gothic_sdk.d.luau missing token: " + std::string(tok));
    }

  const std::vector<std::string_view> requiredMdTokens = {
    "tx:apply_status", "tx:dispel_status", "tx:set_flag", "tx:add_flag",
    "tx:set_chapter", "tx:mark_dialog_known", "tx:fire_trigger", "tx:play_dialog_line",
    "status.register", "status.apply", "status.remove", "status.dispel",
    "status.has", "status.has_tag", "status.stacks", "status.modifiers",
    "timers.after", "timers.every", "timers.cancel",
    "query.chapter", "query.flag", "query.knows_dialog", "query.string",
    "status.changed", "sim.damage", "sim.npc_lifecycle", "quest.changed",
    "modkit:npc_spawned", "modkit:chapter_changed", "modkit:setting_changed", "modkit:hotkey",
    "\"routine.enter\"", "\"routine.exit\"", "\"dialog.choices\"", "\"dialog.exec\"",
    "\"chapter.enter\"", "\"trigger.fire\"",
  };
  for(const auto tok : requiredMdTokens) {
    require(expectedMd.find(tok) != std::string::npos,
            "sdk/v4/api.md missing token: " + std::string(tok));
    }

  std::puts("PASS: SDK v4.0 single-source-of-truth parity and symbol coverage");
  }

void testSdkApiCompatibilityMatrix() {
  const std::vector<std::string_view> validVersions = {
    "4.0", "^4.0", "4.0.0", "^4.0.0",
  };
  for(const auto v : validVersions) {
    require(modkit::ContentRegistry::isCompatibleSdkApi(v),
            "isCompatibleSdkApi must accept: " + std::string(v));
    modkit::ModManifest m;
    std::string err;
    const std::string json =
      std::string(R"({"id":"ver_ok","version":"1.0.0","sdk_api":")") + std::string(v) + R"("})";
    require(modkit::ContentRegistry::parseManifestJson(json, m, err),
            "parseManifestJson must accept sdk_api=" + std::string(v) + " (err=" + err + ")");
    require(m.sdkApi == v, "parsed sdkApi mismatch for " + std::string(v));
    }

  {
    modkit::ModManifest m;
    std::string err;
    require(!modkit::ContentRegistry::parseManifestJson(
              R"({"id":"ver_default","version":"1.0.0"})", m, err) && err.find("ver_default")!=std::string::npos,
            "missing sdk_api must identify the package");
  }

  const std::vector<std::string_view> invalidVersions = {
    "", "^", "0.9", "0.9.0", "^0.9",
    "1.0", "^2.0", "^3.0", "4.1", "4.0.1", "9.0.0", "10.0.0",
    "3", "^3", "3.", "3.0.", "3.0.0.1", "v3.0", "^3.0-rc1", "^3.0 ", " ^3.0",
    "^^3.0", "3.a", "3.0.b",
  };
  for(const auto v : invalidVersions) {
    require(!modkit::ContentRegistry::isCompatibleSdkApi(v),
            "isCompatibleSdkApi must reject: " + std::string(v));
    modkit::ModManifest m;
    std::string err;
    const std::string json =
      std::string(R"({"id":"ver_bad","version":"1.0.0","sdk_api":")") + std::string(v) + R"("})";
    require(!modkit::ContentRegistry::parseManifestJson(json, m, err),
            "parseManifestJson must reject sdk_api=" + std::string(v));
    require(!err.empty(), "rejected sdk_api must report diagnostic error");
    }

  // Non-string sdk_api must also be rejected.
  for(const std::string_view rawJson : {
        std::string_view(R"({"id":"ver_num","version":"1.0.0","sdk_api":3})"),
        std::string_view(R"({"id":"ver_bool","version":"1.0.0","sdk_api":true})"),
        std::string_view(R"({"id":"ver_null","version":"1.0.0","sdk_api":null})"),
      }) {
    modkit::ModManifest m;
    std::string err;
    require(!modkit::ContentRegistry::parseManifestJson(rawJson, m, err),
            "parseManifestJson must reject non-string sdk_api: " + std::string(rawJson));
    }

  std::puts("PASS: ContentRegistry sdk_api 4.0 compatibility and rejection");
  }

void testLiveRuntimeBidirectionalSdkParity() {
  TempDirGuard tmp("runtime_parity");
  const auto modDir = tmp.path / "sdk_probe";

  writeFile(modDir / "mod.json", R"({
  "id": "sdk_probe",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "state_schema": 1
})");

  writeFile(modDir / "scripts" / "main.luau", R"(--!strict
local function collect_keys(tbl: { [string]: any }): string
  local keys: { string } = {}
  for k, v in pairs(tbl) do
    if type(k) == "string" and type(v) == "function" then
      table.insert(keys, k)
    end
  end
  table.sort(keys)
  return table.concat(keys, ",")
end

state.set("keys:events", collect_keys(events))
state.set("keys:hooks", collect_keys(hooks))
state.set("keys:timers", collect_keys(timers))
state.set("keys:status", collect_keys(status))
state.set("keys:world", collect_keys(world))
state.set("keys:state", collect_keys(state))
state.set("keys:query", collect_keys(query))
state.set("keys:bridge", collect_keys(bridge))
state.set("keys:log", collect_keys(log))
state.set("keys:ui", collect_keys(ui))

local okReg = status.register({
  id = "sdk_probe:chill",
  tags = { "debuff", "frost" },
  duration_ms = 5000,
  modifiers = { move_speed_scale = 0.85, armor_flat = -5 },
})
state.set("status_reg_ok", okReg)

local tickCount = 0
local timerId = timers.every(100, function()
  tickCount += 1
  state.set("timer_ticks", tickCount)
end)
state.set("timer_id", timerId)

events.on("sdk_probe:inspect_tx", function(_payload)
  local hero = query.hero_id()
  local okTx = world.transaction(function(tx)
    tx:set_state("keys:tx", collect_keys(tx))
    tx:apply_status(hero, "sdk_probe:chill", { duration_ms = 4000 })
    tx:set_flag("probe_flag", 7)
  end)
  state.set("tx_inspect_ok", okTx)
  state.set("has_chill_after_apply", status.has(hero, "sdk_probe:chill"))
  state.set("has_frost_tag", status.has_tag(hero, "frost"))
  state.set("probe_flag_val", query.flag("probe_flag"))

  local okDispel = world.transaction(function(tx)
    tx:dispel_status(hero, "frost")
  end)
  state.set("tx_dispel_ok", okDispel)
  state.set("has_chill_after_dispel", status.has(hero, "sdk_probe:chill"))
  state.set("timer_cancelled", timers.cancel(timerId))
end)

hooks.register("routine.enter", "sdk_probe:watch", function(_ctx) return nil end)
hooks.register("routine.exit", "sdk_probe:watch", function(_ctx) return nil end)
hooks.register("dialog.can_show", "sdk_probe:dlg", function(_ctx) return true end)
hooks.register("dialog.choices", "sdk_probe:dlg", function(_ctx) return {} end)
hooks.register("dialog.exec", "sdk_probe:dlg", function(_ctx) return { handled = false } end)
hooks.register("chapter.enter", "1", function(_ctx) return { handled = false } end)
hooks.register("trigger.fire", "sdk_probe:trig", function(_ctx) return { handled = false } end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmp.path, reg, warnings, err),
          "loadFromDirectory failed for sdk_probe: " + err);
  require(host.manifests().size() == 1 && host.manifests()[0].sdkApi == "^4.0",
          "sdk_probe manifest with sdk_api ^4.0 must load cleanly");

  modkit::HeadlessWorldAdapter world(reg);
  world.addActor("hero", true);
  host.syncStatusDefs(world);

  // Advance timers once before cancelling inside inspect_tx.
  host.tick(world, 100);

  modkit::ModEvent ev;
  ev.name = "sdk_probe:inspect_tx";
  host.emitEvent(world, ev, 0);

  // Advance again after timers.cancel; tickCount must stay 1.
  host.tick(world, 300);

  for(const auto& st : host.statuses()) {
    require(st.faultCount == 0,
            "sdk_probe must have 0 faults, got " + std::to_string(st.faultCount) + ": " + st.lastError);
    }

  auto getString = [&](std::string_view key) -> std::string {
    const auto v = host.stateStore().get("sdk_probe", key);
    require(v.has_value() && std::holds_alternative<std::string>(*v),
            "expected string state key: " + std::string(key));
    return std::get<std::string>(*v);
    };
  auto getBool = [&](std::string_view key) -> bool {
    const auto v = host.stateStore().get("sdk_probe", key);
    require(v.has_value() && std::holds_alternative<bool>(*v),
            "expected bool state key: " + std::string(key));
    return std::get<bool>(*v);
    };
  auto getInt = [&](std::string_view key) -> int64_t {
    const auto v = host.stateStore().get("sdk_probe", key);
    require(v.has_value() && std::holds_alternative<int64_t>(*v),
            "expected int state key: " + std::string(key));
    return std::get<int64_t>(*v);
    };

  require(getBool("status_reg_ok"), "status.register must succeed");
  require(getBool("tx_inspect_ok"), "world.transaction probe must commit");
  require(getBool("has_chill_after_apply"), "tx:apply_status must apply registered status");
  require(getBool("has_frost_tag"), "status.has_tag must detect frost tag");
  require(getInt("probe_flag_val") == 7, "tx:set_flag / query.flag must round-trip");
  require(getBool("tx_dispel_ok"), "tx:dispel_status must commit");
  require(!getBool("has_chill_after_dispel"), "tx:dispel_status must remove frost-tagged status");
  require(getBool("timer_cancelled"), "timers.cancel must succeed");
  require(getInt("timer_ticks") == 1, "timers.every must fire once and stop after timers.cancel");

  const std::string defs = modkit::SdkSchema::generateLuauDefinitions();
  struct TableCheck {
    const char* stateKey;
    const char* schemaHeader;
    };
  const std::vector<TableCheck> checks = {
    {"keys:events", "declare events: {"},
    {"keys:hooks",  "declare hooks: {"},
    {"keys:timers", "declare timers: {"},
    {"keys:status", "declare status: {"},
    {"keys:world",  "declare world: {"},
    {"keys:state",  "declare state: {"},
    {"keys:query",  "declare query: {"},
    {"keys:bridge", "declare bridge: {"},
    {"keys:log",    "declare log: {"},
    {"keys:ui",     "declare ui: {"},
    {"keys:tx",     "export type TxContext = {"},
  };

  for(const auto& chk : checks) {
    const auto runtimeKeys  = splitCsv(getString(chk.stateKey));
    const auto declaredKeys = parseDeclaredBlockMembers(defs, chk.schemaHeader);
    const auto missingFromSchema = formatSetDiff(runtimeKeys, declaredKeys);
    const auto missingFromRuntime = formatSetDiff(declaredKeys, runtimeKeys);
    require(missingFromSchema.empty(),
            std::string("runtime bindings missing from ") + chk.schemaHeader + ": " + missingFromSchema);
    require(missingFromRuntime.empty(),
            std::string("declared bindings missing from live runtime ") + chk.stateKey + ": " + missingFromRuntime);
    }

  std::puts("PASS: bidirectional live-runtime <-> SdkSchema v4.0 parity (all globals & TxContext)");
  }

} // namespace

int main() {
  testSdkV3SingleSourceOfTruth();
  testSdkApiCompatibilityMatrix();
  testLiveRuntimeBidirectionalSdkParity();
  std::puts("ALL MODKIT M6a SDK CONTRACT CHECKS PASSED");
  return 0;
  }

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ResourceCook {
using Bytes = std::vector<uint8_t>;

struct Input {
  // IDs select logical resources. Include any name baked into the output in options.
  std::string id, type, tool, schema, options;
  std::filesystem::path source;
  // Only dependencies affect conversion. References are late-bound package links.
  std::vector<std::string> dependencies, references;
  int priority = 0;
  };

struct Record {
  std::string id, type, tool, schema, options, sourceHash, key, digest;
  uint64_t size = 0;
  std::vector<std::string> dependencies, references;
  };

struct Snapshot {
  std::filesystem::path root;
  std::string profile;
  std::map<std::string,Record> records;
  Bytes read(const std::string& id) const;
  };

struct Report {
  Snapshot snapshot;
  std::map<std::string,std::string> reasons;
  };

// Converters may read only their declared dependencies from the partial snapshot.
using Convert = std::function<Bytes(const Input&,std::span<const uint8_t>,const Snapshot&)>;
using Verify = std::function<void(const Snapshot&)>;
// Some logical links only exist after packing. Derive them from the checked
// block on both a miss and a cache hit, without making pixels a build input.
using References = std::function<std::vector<std::string>(std::string_view,std::span<const uint8_t>)>;

Snapshot open(const std::filesystem::path& root);
void selfTest(const std::filesystem::path& dir);
Report build(const std::filesystem::path& root,const std::string& profile,
             const std::vector<Input>& inputs,const Convert& convert,const Verify& verify = {},
             const References& references = {});
}

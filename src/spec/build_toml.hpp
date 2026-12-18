// Reading the `build`, `sources` and `commands` settings from TOML, shared by the manifest and
// the index parsers so that both accept exactly the same tables. Rules: docs/contracts/backends.md.
#pragma once
#include <optional>
#include <string>

#include "spec/spec.hpp"
#include "tomlplusplus/toml.hpp"

namespace mud {

struct TomlProblem {
  std::string message; // names the key, e.g. "`sources.files` must be an array of strings"
  std::string help;
  toml::source_region where;
};

// Reads the three keys of one dependency table into `settings`, checking shapes and unknown
// keys only. The caller applies check_build_settings once the settings are complete.
std::optional<TomlProblem> read_build_settings(const toml::table& table, Settings& settings);

} // namespace mud

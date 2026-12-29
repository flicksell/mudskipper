// Reading the `build`, `sources` and `commands` settings from TOML, shared by the manifest and
// the index parsers so that both accept exactly the same tables. Rules: docs/contracts/backends.md.
#pragma once
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "spec/spec.hpp"
#include "tomlplusplus/toml.hpp"

namespace mud {

struct TomlProblem {
  std::string message; // names the key, e.g. "`sources.files` must be an array of strings"
  std::string help;
  toml::source_region where;
};

// Reads the three keys of one dependency table into `settings`, checking shapes and unknown
// keys only. The caller applies check_build_settings once the settings are complete. With
// `system` ("windows"), `table` is that system table of the entry: messages name its keys
// `windows.sources.files`, and a recipe there has no parts for systems of its own.
// An unknown key of theirs is a problem, or, with `ignored`, goes there.
std::optional<TomlProblem> read_build_settings(const toml::table& table, Settings& settings,
                                               std::string_view system = {},
                                               std::set<const toml::node*>* ignored = nullptr);

// Why `key` may not be written in a `[linux]`, `[macos]` or `[windows]` table of an entry: the
// help for the error. Empty when it may, or when it is no key of an entry at all.
std::string system_table_refusal(std::string_view key);

} // namespace mud

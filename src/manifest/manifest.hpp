// mud.toml parsed and validated. Schema and rules: docs/contracts/manifest.md.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "util/result.hpp"

namespace mud {

// A CMake cache value from `options = { ... }`.
using OptionValue = std::variant<std::string, bool, std::int64_t>;

struct GitSource {
  std::string url;
  std::string tag;    // at most one of tag, rev, branch is non-empty
  std::string rev;
  std::string branch;
};
struct UrlSource {
  std::string url;
  std::string sha256;
};
struct PathSource {
  std::string path;
};

struct Dependency {
  std::string name;
  std::variant<GitSource, UrlSource, PathSource> source;
  std::map<std::string, OptionValue> options;
  std::vector<std::string> targets; // empty = use the default-target rule
  std::optional<int> cpp;
};

enum class LibType { static_lib, shared_lib, header_only };
enum class Warnings { none, standard, all }; // "none" | "default" | "all"

// [lib]. An unset optional means "use the convention".
struct LibSpec {
  std::optional<LibType> type;
  std::optional<std::vector<std::string>> sources; // globs
  std::optional<std::vector<std::string>> include;
  std::vector<std::string> defines; // public
};

// [[bin]] and [[test]].
struct ExeSpec {
  std::string name;
  std::string main;
  std::vector<std::string> sources; // globs
};

struct Manifest {
  // [package]
  std::string name;
  std::string version;
  int cpp = 20;
  std::optional<int> c;

  // [build]
  std::vector<std::string> defines;
  Warnings warnings = Warnings::standard;
  bool warnings_as_errors = false;

  std::optional<LibSpec> lib;
  std::vector<ExeSpec> bins;  // in manifest order
  std::vector<ExeSpec> tests; // in manifest order

  std::vector<Dependency> dependencies;     // sorted by name
  std::vector<Dependency> dev_dependencies; // sorted by name

  // [cmake]
  std::map<std::string, OptionValue> cmake_options;
  std::optional<std::string> script; // set only when [cmake].script is given
};

// `file_name` is used in error messages only. Errors carry exit_usage.
Result<Manifest> parse_manifest(std::string_view toml_text, std::string_view file_name);
Result<Manifest> load_manifest(const std::filesystem::path& path);

} // namespace mud

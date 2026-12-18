// The manifest plus the layout conventions, resolved into a concrete list of targets.
// Rules: docs/contracts/manifest.md, "Layout conventions" and "Target model".
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "manifest/manifest.hpp"
#include "util/result.hpp"

namespace mud {

enum class TargetKind { library, executable, test };

struct Target {
  TargetKind kind = TargetKind::executable;
  std::string name;       // plain name: "game", "parse"
  std::string cmake_name; // "game", "bin_game", "test_parse"
  LibType lib_type = LibType::static_lib; // libraries only

  // All paths are relative to the project root, use '/', and are sorted.
  std::vector<std::string> sources;
  std::vector<std::string> public_includes;
  std::vector<std::string> private_includes;
  std::vector<std::string> public_defines;
};

struct Package {
  Manifest manifest;
  std::optional<Target> library;
  std::vector<Target> executables; // sorted by name
  std::vector<Target> tests;       // sorted by name
  std::optional<std::string> script; // the escape-hatch script, when the file exists
};

// Pure: `files` is every file in the project as returned by list_files(project_root).
// Nothing is read from disk, so this is testable with plain lists.
Result<Package> resolve_package(const Manifest& manifest, const std::vector<std::string>& files);

// Reads the manifest at the project root, lists its files, and resolves.
Result<Package> load_package(const std::filesystem::path& project_root);

} // namespace mud

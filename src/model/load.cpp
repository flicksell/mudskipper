// The disk-reading wrapper, kept apart from resolve_package so that links without util.
#include "model/package.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

// The folders of a package that hold what its targets are made of: those of the layout conventions
// and those its manifest names. Links to folders are followed there only: others a project has
// beside them (`bazel-out`, `node_modules`) may lead to any amount of files.
std::set<std::string> target_folders(const Manifest& manifest) {
  std::set<std::string> folders;
  const auto add = [&](const std::string& path) {
    const std::string first = path.substr(0, path.find('/'));
    if (first != "." && first.find_first_of("*?") == std::string::npos) folders.insert(first);
  };
  if (!manifest.root || manifest.conventions) folders = {"include", "src", "tests"};
  const auto add_system_sources = [&](const std::vector<SystemSources>& all) {
    for (const SystemSources& each : all) std::ranges::for_each(each.sources, add);
  };
  if (manifest.lib) {
    add_system_sources(manifest.lib->system_sources);
    std::ranges::for_each(manifest.lib->sources.value_or(std::vector<std::string>{}), add);
    std::ranges::for_each(manifest.lib->include.value_or(std::vector<std::string>{}), add);
  }
  for (const std::vector<ExeSpec>* specs : {&manifest.bins, &manifest.tests}) {
    for (const ExeSpec& spec : *specs) {
      add(spec.main);
      std::ranges::for_each(spec.sources, add);
      add_system_sources(spec.system_sources);
    }
  }
  return folders;
}

// The package in `folder`, of the files there less those in `others`, folders below it. `pure`: see
// load_pure_package.
Result<Package> package_in(const std::filesystem::path& folder, Manifest manifest,
                           const std::vector<std::string>& others = {}, bool pure = false) {
  std::vector<std::string> files = list_files(folder, target_folders(manifest));
  if (pure) {
    std::erase_if(files, [](const std::string& file) {
      return file == "CMakeLists.txt" || file == names::default_script;
    });
    if (!manifest.script && std::ranges::find(files, names::pure_script) != files.end()) {
      manifest.script = names::pure_script;
    }
  }
  std::erase_if(files, [&](const std::string& file) {
    return std::ranges::any_of(
        others, [&](const std::string& other) { return file.starts_with(other + "/"); });
  });
  auto package = resolve_package(manifest, files);
  if (!package) return package;
#ifndef __linux__
  if (auto apart = check_source_case(*package); !apart) return std::unexpected(apart.error());
#endif
  if (!package->library) return package;
  for (const std::string& include : package->library->public_includes) {
    std::error_code error;
    if (std::filesystem::is_directory(folder / include, error)) continue;
    return fail("`include` of library `" + manifest.name + "` names a folder that does not exist: `" +
                    include + "`",
                "check the [lib] table in " + std::string(names::manifest), exit_usage);
  }
  return package;
}

} // namespace

Result<Package> load_package(const std::filesystem::path& project_root) {
  std::error_code error;
  if (!std::filesystem::exists(project_root / names::manifest, error) &&
      std::filesystem::is_regular_file(project_root / "CMakeLists.txt", error)) {
    Package package;
    package.manifest.name = project_root.filename().string();
    package.manifest.root = "CMakeLists.txt";
    package.manifest.from_machine = {"*"};
    return package;
  }
  auto manifest = load_manifest(project_root / names::manifest);
  if (!manifest) return std::unexpected(manifest.error());
  return package_in(project_root, *manifest);
}

Result<Package> load_pure_package(const std::filesystem::path& project_root) {
  const std::filesystem::path file = project_root / names::pure_manifest;
  std::error_code error;
  if (!std::filesystem::is_regular_file(file, error)) {
    return fail("there is no " + std::string(names::pure_manifest) + " in `" + project_root.string() + "`",
                "`mud init --pure` writes one from the project's CMake files", exit_usage);
  }
  auto manifest = load_manifest(file);
  if (!manifest) return std::unexpected(manifest.error());
  if (manifest->root || manifest->workspace) {
    return fail(std::string(names::pure_manifest) + " has " +
                    (manifest->root ? "`cmake.root`" : "[workspace]"),
                manifest->root ? "take it out: this file is for building without CMake files"
                               : "a workspace cannot be built with `--pure`",
                exit_usage);
  }
  return package_in(project_root, *manifest, {}, true);
}

Result<Package> load_used_package(const std::filesystem::path& folder, const Manifest& manifest) {
  return package_in(folder, manifest, members_below(folder));
}

Result<std::vector<Package>> load_members(const Workspace& workspace) {
  std::vector<Package> packages;
  for (const Member& member : workspace.members) {
    std::vector<std::string> below;
    for (const Member& other : workspace.members) {
      const std::string inside = member.dir == "." ? "" : member.dir + "/";
      if (&other == &member || other.dir == "." || !other.dir.starts_with(inside)) continue;
      below.push_back(other.dir.substr(inside.size()));
    }
    auto package = package_in(member_folder(workspace.root, member.dir), member.manifest, below);
    if (!package) {
      Error error = package.error();
      error.message = "member `" + member.manifest.name + "`: " + error.message;
      return std::unexpected(std::move(error));
    }
    packages.push_back(std::move(*package));
  }
  if (auto checked = check_members(workspace, packages); !checked) {
    return std::unexpected(checked.error());
  }
  return packages;
}

} // namespace mud

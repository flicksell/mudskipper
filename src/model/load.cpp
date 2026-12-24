// The disk-reading wrapper, kept apart from resolve_package so that links without util.
#include "model/package.hpp"

#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

// The files in `folder`, less those in `others`, folders below it.
std::vector<std::string> files_without(const std::filesystem::path& folder,
                                       const std::vector<std::string>& others) {
  std::vector<std::string> files = list_files(folder);
  std::erase_if(files, [&](const std::string& file) {
    return std::ranges::any_of(
        others, [&](const std::string& other) { return file.starts_with(other + "/"); });
  });
  return files;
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
  return resolve_package(*manifest, list_files(project_root));
}

Result<Package> load_used_package(const std::filesystem::path& folder, const Manifest& manifest) {
  return resolve_package(manifest, files_without(folder, members_below(folder)));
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
    auto package = resolve_package(
        member.manifest, files_without(member_folder(workspace.root, member.dir), below));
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

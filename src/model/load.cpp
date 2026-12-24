// The disk-reading wrapper, kept apart from resolve_package so that links without util.
#include "model/package.hpp"

#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {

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

Result<std::vector<Package>> load_members(const Workspace& workspace) {
  std::vector<Package> packages;
  for (const Member& member : workspace.members) {
    std::vector<std::string> files = list_files(member_folder(workspace.root, member.dir));
    for (const Member& other : workspace.members) {
      const std::string inside = member.dir == "." ? "" : member.dir + "/";
      if (&other == &member || other.dir == "." || !other.dir.starts_with(inside)) continue;
      const std::string folder = other.dir.substr(inside.size()) + "/";
      std::erase_if(files, [&](const std::string& file) { return file.starts_with(folder); });
    }
    auto package = resolve_package(member.manifest, files);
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

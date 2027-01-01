// The install rules of a native package: `.mud/gen/<profile>/mud-install.cmake`, which only
// `mud install` switches on. Rules: docs/contracts/install.md.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "model/package.hpp"

namespace mud {

// A library that the package's own library links, as its users are to find it.
struct InstallDependency {
  std::string label;                 // "fmt 12.2.1", for a comment
  std::vector<std::string> targets;  // those the project links
  std::string config;                // the lines of <name>Config.cmake that find it
  std::vector<std::string> modules;  // its pkg-config modules
  std::vector<std::string> libraries; // without any: the names for `-l`
  // Of one that mud does not build (UnbuiltLink), how mud-machine.cmake found it: `package`, the
  // first of `finds` that is there, else its modules; `modules`; `libraries`; or `prebuilt`, which
  // nobody else can find. `config` is then empty: what was found is known at the configure.
  std::string kind = {};
  std::vector<std::string> finds = {};
  std::vector<std::string> components = {};
};

// A file of the project, and the folder below the prefix that it goes to.
struct InstallFile {
  std::string file; // relative to the package's folder
  std::string folder;
  bool filled = false; // mud fills it in (gen/fill.hpp)
};

// A file that goes beside a program, which `folder` says: "bin", "bin/assets/sounds".
struct InstallBeside {
  InstallFile file;
  std::string program; // its CMake target
};

struct InstallData {
  std::vector<InstallFile> headers;
  std::vector<InstallFile> licences;
  std::vector<InstallDependency> dependencies; // the direct ones
  // What the library links in mud's build besides: what those need in turn.
  std::vector<std::string> other_targets;
  // The shared libraries of the store, and prebuilt ones, that go along, with the links beside them.
  std::vector<std::filesystem::path> shared;
  // Whether a shared library of the project, or of a member it uses, goes into `lib`.
  bool own_shared = false;
  // And their CMake targets, which a bundle has inside.
  std::vector<std::string> own_shared_targets = {};
  std::vector<InstallBeside> beside = {};
};

// The name of the file in .mud/gen/<profile>; of a member in a workspace when `member` is not empty.
std::string install_file(std::string_view member = {});

// The headers and licence files among `files`, every file of the package's folder (list_files).
std::vector<InstallFile> installed_headers(const Package& package,
                                           const std::vector<std::string>& files);
std::vector<InstallFile> installed_licences(const Package& package,
                                            const std::vector<std::string>& files);

// The lines of <name>Config.cmake for a library whose users may have no CMake package of it: `find`,
// the package to try first, or empty; then its pkg-config modules, else a header and the libraries
// by their names.
std::string find_by_hand(std::string_view find, const std::string& label,
                         const std::vector<std::string>& targets,
                         const std::vector<std::string>& modules, const std::string& header,
                         const std::vector<std::string>& libraries);

std::string install_text(const Package& package, const InstallData& data);

} // namespace mud

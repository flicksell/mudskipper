// The system .pc folder of Linux (interception.md, "What the hook cannot see"): links to the
// machine's .pc files of the system allowlist, and of what those require, and nothing else.
// Internal to the intercept module; separate so that it can be tested on any machine.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/result.hpp"

namespace mud {

// One package of the Linux system allowlist, as the machine holds it. A name that ends in '*'
// stands for every name that begins with what comes before it.
struct SystemPackage {
  std::string_view name; // the CMake package name on the allowlist
  // Its .pc names. The libraries the package may supply are those these files link (`-l` in
  // Libs and Libs.private), so this column is also the list of the platform's libraries.
  std::vector<std::string_view> pc;
  // The first component of each of its header paths below an include folder: a folder ("X11")
  // or a file ("libudev.h").
  std::vector<std::string_view> headers;
};

// The Linux system allowlist's packages: the one table the system .pc folder, and the libraries
// and headers the leak checks count as the platform's, are taken from.
const std::vector<SystemPackage>& system_packages();

// The package of the allowlist that `library`, as find_library looks for it ("xcb-cursor", "X11",
// "pulse"), is of by the table's .pc names; empty when it is of none.
std::string_view system_package_of(std::string_view library);

// The folders to take system .pc files from, in pkg-config's order: those of `pc_path` (the
// output of `pkg-config --variable pc_path pkg-config`) when there is one, else the standard
// ones. Only folders under /usr, /lib or /lib64, and not under /usr/local, which is not part of
// the platform; the standard ones also when `pc_path` names none of those.
std::vector<std::filesystem::path> system_pc_folders(const std::optional<std::string>& pc_path);

// The .pc files the system folder links to, by .pc name: of the files in `folders` (the first
// file of a name wins, as in pkg-config), those system_pc_names() lists and those they name in
// Requires and Requires.private, transitively. A required name that no folder has is left out.
std::map<std::string, std::filesystem::path>
system_pc_files(const std::vector<std::filesystem::path>& folders);

// Every .pc file in `folders` by name; the first file of a name wins, as in pkg-config.
std::map<std::string, std::filesystem::path>
pc_files_in(const std::vector<std::filesystem::path>& folders);

// Of `available`, the files `names` name (a name that ends in '*' stands for every name that
// begins with what comes before it) and those they name in Requires and Requires.private,
// transitively. A name that is not available is left out.
std::map<std::string, std::filesystem::path>
pc_closure(const std::map<std::string, std::filesystem::path>& available,
           const std::vector<std::string>& names);

// What a .pc file links: the `-l` names of Libs and Libs.private, and the first folder below
// an include folder of each `-I` of Cflags, with its variables expanded.
struct PcLinks {
  std::vector<std::string> libraries;
  std::vector<std::string> headers;
};
PcLinks pc_links(std::string_view text);

// Makes `folder` hold exactly one link <name>.pc to each of `files`, created if missing. Safe
// when another process does the same at the same time.
Result<void> link_pc_files(const std::filesystem::path& folder,
                           const std::map<std::string, std::filesystem::path>& files);

// Makes `link` a symbolic link to `target`; a link that is already there and leads to `target`
// is kept.
Result<void> link_pc_file(const std::filesystem::path& link, const std::filesystem::path& target);

} // namespace mud

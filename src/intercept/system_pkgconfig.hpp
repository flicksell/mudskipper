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

// The .pc names of each package on the Linux system allowlist. A name that ends in '*' stands
// for every .pc name that begins with what comes before it.
const std::vector<std::pair<std::string_view, std::vector<std::string_view>>>& system_pc_names();

// The folders to take system .pc files from, in pkg-config's order: those of `pc_path` (the
// output of `pkg-config --variable pc_path pkg-config`) when there is one, else the standard
// ones. Only folders under /usr, /lib or /lib64, and not under /usr/local, which is not part of
// the platform.
std::vector<std::filesystem::path> system_pc_folders(const std::optional<std::string>& pc_path);

// The .pc files the system folder links to, by .pc name: of the files in `folders` (the first
// file of a name wins, as in pkg-config), those system_pc_names() lists and those they name in
// Requires and Requires.private, transitively. A required name that no folder has is left out.
std::map<std::string, std::filesystem::path>
system_pc_files(const std::vector<std::filesystem::path>& folders);

// Makes `folder` hold exactly one link <name>.pc to each of `files`, created if missing.
Result<void> link_pc_files(const std::filesystem::path& folder,
                           const std::map<std::string, std::filesystem::path>& files);

} // namespace mud

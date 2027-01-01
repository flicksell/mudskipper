// The text that fills in the package's templates, and where the targets find what comes of them.
// Rules: docs/contracts/generated-cmake.md, "Files that are filled in".
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "model/package.hpp"

namespace mud {

// Beside the generated CMakeLists.txt: what the build runs for the files that have the commit.
inline constexpr std::string_view commit_file = "mud-commit.cmake";

// A file of the package, as a quoted list item: in its folder, or in the build folder when mud
// fills it in.
std::string package_file(const Package& package, std::string_view file);

// A folder of the package as it is in the build folder, for what mud fills in, as a quoted list item.
std::string filled_path(std::string_view folder);

// Those of `folders` with files that mud fills in.
std::vector<std::string> filled_folders(const Package& package,
                                        const std::vector<std::string>& folders);
// The folders of the sources of `target` that have a template beside them.
std::vector<std::string> filled_beside(const Package& package, const Target& target);

bool has_commit(const Package& package);

// Before the targets. `gen_dir`: the folder of commit_file, as CMake text; empty for a package built
// as a dependency, which has no commit of its own.
std::string fill_text(const Package& package, std::string_view gen_dir);
// After them, which the variable MUD_TARGETS lists: none is compiled before the commit is filled in.
std::string fill_order_text(const Package& package, std::string_view gen_dir);

} // namespace mud

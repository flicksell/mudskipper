// What `links` in mud.toml and in a `sources` recipe names (docs/contracts/manifest.md, "System
// libraries"), and how CMake and a .pc file are told.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace mud {

// Those of the platform's libraries that have another name on each system, or none, and that CMake
// has a package for.
bool is_platform_package(std::string_view link);

// What is wrong with an entry of `links`, or nothing. It is the name of a library (`ws2_32`), a
// framework (`-framework Cocoa`) or a platform package (`OpenGL`).
std::string_view link_problem(std::string_view link);
// The help for that.
inline constexpr std::string_view link_help =
    "write the name of a system library (`ws2_32`), a framework (`-framework Cocoa`), or one of "
    "`Threads`, `OpenGL`, `OpenMP` and `X11`. Libraries of [dependencies] are linked by themselves";

// The items of target_link_libraries() for `links`, each after a space, for a target with sources
// in these languages.
std::string link_items(const std::vector<std::string>& links, bool cxx, bool c);
// The lookups of the platform packages in `links`, each once and a line each: `command` is
// "find_package" or, in a config file, "find_dependency".
std::string link_lookups(const std::vector<std::string>& links, std::string_view command);
// The words of a .pc file's Libs.private for `links`, each after a space.
std::string link_pc_words(const std::vector<std::string>& links);

} // namespace mud

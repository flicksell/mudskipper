// The one place where the tool's name and everything derived from it is spelled.
// `cx` is a placeholder name; renaming the tool means editing this file, docs and tests.
#pragma once
#include <string_view>

namespace cx::names {

inline constexpr std::string_view tool = "cx";             // binary name and message prefix
inline constexpr std::string_view manifest = "cx.toml";    // project manifest
inline constexpr std::string_view lockfile = "cx.lock";    // lockfile
inline constexpr std::string_view project_dir = ".cx";     // generated files, inside the project
inline constexpr std::string_view home_dir = ".cx";        // per-user folder under $HOME
inline constexpr std::string_view home_dir_windows = "cx"; // per-user folder under %LOCALAPPDATA%
inline constexpr std::string_view default_script = "build.cmake";

// Environment variables.
inline constexpr std::string_view env_home = "CX_HOME";
inline constexpr std::string_view env_cmake = "CX_CMAKE";
inline constexpr std::string_view env_ninja = "CX_NINJA";

} // namespace cx::names

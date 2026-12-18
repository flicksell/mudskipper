// The one place where the tool's name and everything derived from it is spelled.
// The project is mudskipper; its command is `mud`. Renaming means editing this file, docs and tests.
#pragma once
#include <string_view>

namespace mud::names {

inline constexpr std::string_view tool = "mud";             // binary name and message prefix
inline constexpr std::string_view manifest = "mud.toml";    // project manifest
inline constexpr std::string_view lockfile = "mud.lock";    // lockfile
inline constexpr std::string_view project_dir = ".mud";     // generated files, inside the project
inline constexpr std::string_view home_dir = ".mud";        // per-user folder under $HOME
inline constexpr std::string_view home_dir_windows = "mud"; // per-user folder under %LOCALAPPDATA%
inline constexpr std::string_view default_script = "build.cmake";

// Environment variables.
inline constexpr std::string_view env_home = "MUD_HOME";
inline constexpr std::string_view env_cmake = "MUD_CMAKE";
inline constexpr std::string_view env_ninja = "MUD_NINJA";

} // namespace mud::names

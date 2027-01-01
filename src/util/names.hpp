// The one place where the tool's name and everything derived from it is spelled.
// The project is mudskipper; its command is `mud`. Renaming means editing this file, docs and tests.
#pragma once
#include <string_view>

namespace mud::names {

inline constexpr std::string_view tool = "mud";             // binary name and message prefix
inline constexpr std::string_view manifest = "mud.toml";    // project manifest
inline constexpr std::string_view lockfile = "mud.lock";    // lockfile
// A library's own settings, at the root of its source (index.md, "The library's own file").
inline constexpr std::string_view package_file = "mud-package.toml";
inline constexpr std::string_view project_dir = ".mud";     // generated files, inside the project
inline constexpr std::string_view targets_dir = "targets";  // in it: a folder for each --toolchain
inline constexpr std::string_view host_dir = "host"; // in it: programs for this machine that a build for another system runs
inline constexpr std::string_view last_target = "last-target"; // in it: the one built last
inline constexpr std::string_view home_dir = ".mud";        // per-user folder under $HOME
inline constexpr std::string_view home_dir_windows = "mud"; // per-user folder under %LOCALAPPDATA%
inline constexpr std::string_view default_script = "build.cmake";
// The same two of a CMake project that is being described without its CMake files, and the folder in
// .mud that a build from them works in (pure.md).
inline constexpr std::string_view pure_manifest = "mud.pure.toml";
inline constexpr std::string_view pure_script = "build.pure.cmake";
inline constexpr std::string_view pure_dir = "pure";

// The profiles there are (toolchain.md, "User-facing profiles"): to_string of each ProfileName.
inline constexpr std::string_view profiles[] = {"dev", "release"};

// Environment variables.
inline constexpr std::string_view env_home = "MUD_HOME";
inline constexpr std::string_view env_cmake = "MUD_CMAKE";
inline constexpr std::string_view env_ninja = "MUD_NINJA";
inline constexpr std::string_view env_registry = "MUD_REGISTRY";
inline constexpr std::string_view env_index = "MUD_INDEX";
// Windows: the folders a project's find_program searches, read by the toolchain file.
inline constexpr std::string_view env_program_path = "MUD_PROGRAM_PATH";
// A dependency's build: the folders inside which mud's pkg-config reads .pc files.
inline constexpr std::string_view env_pkg_config_roots = "MUD_PKG_CONFIG_ROOTS";

// Where the index is fetched from unless MUD_INDEX names another place (index.md): a git
// repository, then `#<branch>:<folder>`. `builtin` instead means the index inside the binary.
inline constexpr std::string_view default_index =
    "https://github.com/flicksell/mudskipper-index#main";
inline constexpr std::string_view builtin_index = "builtin";
// Where a newer mud is.
inline constexpr std::string_view releases = "https://github.com/flicksell/mudskipper/releases";
// Set: a `commands` recipe from a library's own file is refused (index.md, "Trust").
inline constexpr std::string_view env_no_package_commands = "MUD_NO_PACKAGE_COMMANDS";
inline constexpr std::string_view env_no_agents = "MUD_NO_AGENTS";
// `off`: an archive may unpack to any size (util/unpack_limits.hpp).
inline constexpr std::string_view env_unpack_limits = "MUD_UNPACK_LIMITS";

// Dependencies.
inline constexpr std::string_view deps_file = "mud-deps.cmake";       // in .mud/gen
inline constexpr std::string_view project_lock = "lock";              // in .mud
// In .mud: what each `mud add` took off from-machine and its kin, for `mud remove` to put back.
inline constexpr std::string_view moved_file = "moved.json";
inline constexpr std::string_view entry_meta = ".mud-meta.json";      // in a store entry
inline constexpr std::string_view hook_file_stem = "mud-hook";        // <home>/hook/mud-hook-<id>.cmake
inline constexpr std::string_view hook_dir_variable = "MUD_HOOK_DIR"; // -D on every configure
// The project's hook folder, inside its build folder .mud/build/<profile>: outside the source
// folder, so that a project with CMAKE_DISABLE_SOURCE_CHANGES ON lets the hook write there.
inline constexpr std::string_view project_hook_dir = ".mud-hook";

} // namespace mud::names

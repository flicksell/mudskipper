// Compiler detection, the build profile, the toolchain file, and managed CMake and Ninja.
// Rules: docs/contracts/toolchain.md.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/process.hpp"
#include "util/result.hpp"

namespace mud {

enum class Os { macos, linux_os, windows };
enum class Arch { arm64, x86_64 };
enum class ProfileName { dev, release };

std::string_view to_string(Os os);
std::string_view to_string(Arch arch);
std::string_view to_string(ProfileName name); // "dev" | "release"

struct Compiler {
  std::filesystem::path cc;      // absolute
  std::filesystem::path cxx;     // absolute
  std::string id;                // "AppleClang" | "Clang" | "GNU" | "MSVC"
  std::string version;           // "21.0.0"
  std::string frontend;          // "gnu" | "msvc"
  std::string stdlib;            // "libc++" | "libstdc++" | "msvc"
  std::filesystem::path sysroot; // macOS: the SDK, symbolic links resolved; empty elsewhere
  std::string sdk_version;       // macOS: e.g. "27.3"; Windows: e.g. "10.0.26100.0"
  std::string c_id;              // C compiler: "AppleClang" | "Clang" | "GNU" | "MSVC"
  std::string c_version;         // C compiler version, e.g. "21.0.0"
  std::string c_frontend;        // C compiler frontend: "gnu" | "msvc"
  // Windows: the whole environment the compiler runs in, as vcvarsall.bat sets it up. Empty
  // elsewhere.
  std::map<std::string, std::string> environment;
};

struct Tools {
  std::filesystem::path cmake;
  std::filesystem::path ninja;
  std::string cmake_version;    // as reported by the executable
  std::filesystem::path python; // the chosen python3, or empty
};

struct Profile {
  Os os = Os::linux_os;
  Arch arch = Arch::x86_64;
  Compiler compiler;
  int cpp = 20;
  std::string build_type; // "Debug" | "Release" | "RelWithDebInfo"
  std::string link = "static";
  std::vector<std::string> sanitizers; // sorted
  bool libstdcxx_debug = false;
  std::optional<std::string> msvc_runtime;            // Windows only
  std::optional<std::string> macos_deployment_target; // macOS only
  std::optional<std::string> macos_sdk;               // macOS only
  std::optional<std::string> windows_sdk;             // Windows only
  std::string cmake_version;
};

// Returns CMake and Ninja, downloading the pinned versions on first use unless
// MUD_CMAKE / MUD_NINJA point at existing executables.
Result<Tools> ensure_tools();

// Errors carry the platform's install command as `help`.
Result<Compiler> detect_compiler();

// `for_dependency` selects the dependency column of the build-type table.
Profile make_profile(const Compiler& compiler, const Tools& tools, ProfileName name, int cpp,
                     bool for_dependency);

// Canonical JSON (sorted keys, no whitespace) and its SHA-256.
std::string profile_json(const Profile& profile);
std::string profile_key(const Profile& profile);

// The text of the toolchain file. Pure. Without `cxx_standard` it sets no CMAKE_CXX_STANDARD
// default: a wrapped project whose manifest names no `cpp` keeps the standard its CMake chooses.
std::string toolchain_file(const Profile& profile, bool cxx_standard = true);

// The whole environment of a CMake process mud starts (toolchain.md, "Build environment").
// Used as Command::base_env. On Windows: the environment vcvarsall.bat is run in.
std::map<std::string, std::string> build_environment();

// The same for a CMake process that builds with `compiler`: on Windows the environment
// captured from vcvarsall.bat, which cl.exe needs; elsewhere build_environment().
std::map<std::string, std::string> build_environment(const Compiler& compiler);

// toolchain.md, "Roots".
std::vector<std::filesystem::path> compiler_roots(const Compiler& compiler);
std::vector<std::filesystem::path> platform_roots(const Compiler& compiler);

// Whether seed_configure() makes the seed it does not find. Making one costs about three
// configures, so only a configure that more configures with the same key follow makes one.
enum class SeedMaking { make, existing_only };

// toolchain.md, "Compiler seeds". Called before the first configure of `build_dir`, which holds
// no CMakeCache.txt yet: fills it with the compiler detection of an earlier configure made with
// the same CMake, compilers, toolchain file and environment (making one first, in `home`, when
// there is none and `making` says so) and adds to `configure` the argument that makes CMake keep
// it. Returns whether it did. Never fails: whatever goes wrong costs the seed and nothing else.
bool seed_configure(Command& configure, const std::filesystem::path& build_dir,
                    const std::filesystem::path& home, const Tools& tools,
                    const Compiler& compiler, const std::filesystem::path& toolchain_file,
                    SeedMaking making);

// Called after a configure that seed_configure() seeded, whatever its outcome. Returns true when
// the seed did not apply to it: `configure` then has the argument taken out and the build folder
// is back to what it was before, so the caller runs `configure` again.
bool seed_refused(Command& configure, const std::filesystem::path& build_dir);

} // namespace mud

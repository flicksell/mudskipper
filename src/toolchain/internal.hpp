// Parts of the toolchain module that its own source files share and its unit tests reach
// directly. No other module includes this.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "toolchain/toolchain.hpp"

namespace mud::internal {

// The platform this binary was built for.
Os host_os();
Arch host_arch();

// The fixed PATH of build_environment() on POSIX (toolchain.md, "Build environment").
inline constexpr std::string_view build_path = "/usr/bin:/bin:/usr/sbin:/sbin";

// One downloadable tool.
struct ToolArchive {
  std::string tool;       // "cmake"
  std::string version;    // "4.5.1"
  std::string url;        // ends in the archive's file name
  std::string sha256;     // lower-case hexadecimal
  std::string executable; // inside the unpacked archive, with '/' separators
};

// The pinned archives for a platform.
ToolArchive cmake_archive(Os os, Arch arch);
ToolArchive ninja_archive(Os os, Arch arch);

// ensure_tools() with the archives passed in. ensure_tools() itself passes the pinned ones for
// the host; tests pass file:// archives they built.
Result<Tools> ensure_tools_from(const ToolArchive& cmake, const ToolArchive& ninja);

// First executable `python3` in `path_list` (`:`-separated folders), or empty.
std::filesystem::path find_python(std::string_view path_list);

struct CCompilerInfo {
  std::string id;
  std::string version;
  std::string frontend;
};

// Reads `id`, `version`, `frontend` and `stdlib` out of what
// `<compiler> -x c++ -dM -E -include cstddef -` prints. The paths and C fields are left empty.
Result<Compiler> parse_compiler_macros(std::string_view macros);

// Reads `id`, `version` and `frontend` out of what `<compiler> -x c -dM -E -` prints.
Result<CCompilerInfo> parse_c_compiler_macros(std::string_view macros);

// Windows. The environment vcvarsall.bat is run in, and build_environment() there: the
// system's folders and the user's own, and nothing that could steer a build.
std::map<std::string, std::string> windows_base_environment();

// Windows. The Visual Studio install that vswhere reports first in its JSON output.
struct VisualStudio {
  std::filesystem::path path; // installationPath
  std::string version;        // installationVersion
};
Result<VisualStudio> parse_vswhere(std::string_view json);

// The variables in what `set` prints: one NAME=VALUE a line.
std::map<std::string, std::string> parse_set_output(std::string_view text);

// UTF-16LE bytes, as `cmd /u` writes them, as UTF-8.
std::string utf16le_to_utf8(std::string_view bytes);

// The identity of an MSVC-style compiler from what it printed preprocessing msvc_probe.
inline constexpr std::string_view msvc_probe = "#if defined(__clang__)\n"
                                               "mud_clang __clang_major__ __clang_minor__ "
                                               "__clang_patchlevel__\n"
                                               "#elif defined(_MSC_FULL_VER)\n"
                                               "mud_msvc _MSC_FULL_VER _MSC_BUILD\n"
                                               "#endif\n";
Result<CCompilerInfo> parse_msvc_probe(std::string_view preprocessed);

// The command that installs a compiler. `os_release` is the text of /etc/os-release and is
// looked at only for Linux.
std::string install_help(Os os, std::string_view os_release);

// Roots for a given platform. compiler_roots() and platform_roots() pass host_os().
std::vector<std::filesystem::path> compiler_roots_for(Os os, const Compiler& compiler);
std::vector<std::filesystem::path> platform_roots_for(Os os, const Compiler& compiler);

// `text` as a CMake quoted argument.
std::string cmake_quoted(std::string_view text);

// Compiler seeds (toolchain.md, "Compiler seeds").

// The JSON a seed's key is the SHA-256 of: everything compiler detection depends on, with each
// executable given by its resolved path, size and modification time.
std::string seed_key_json(const Tools& tools, const Compiler& compiler, std::string_view toolchain,
                          const std::map<std::string, std::string>& environment);

// One entry of a CMakeCache.txt.
struct CacheEntry {
  std::string name;
  std::string type;
  std::string value;
  std::string help;
};
std::vector<CacheEntry> parse_cmake_cache(std::string_view text);

// The CMake code that creates, for `language`, the cache entries that detection made in
// `detected` (a configure that detected the compilers of `languages`) and that are missing from
// `seeded` (the same configure, seeded): those named CMAKE_<language>_..., and those named after
// none of `languages`.
std::string seed_cache_code(const std::vector<CacheEntry>& detected,
                            const std::vector<CacheEntry>& seeded, std::string_view language,
                            const std::vector<std::string>& languages);

} // namespace mud::internal

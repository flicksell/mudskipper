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

// The interpreter in the folders of `path_list`, a PATH value, or empty. On Linux and macOS the
// first executable `python3`. On Windows the first `python.exe` or `python3.exe` outside the
// WindowsApps folders, whose files of those names may be the Microsoft Store's stubs; failing
// that, the interpreter that the first Python launcher (`py.exe`) there starts.
std::filesystem::path find_python(std::string_view path_list);

struct CCompilerInfo {
  std::string id;
  std::string version;
  std::string frontend;
  std::string macros = {}; // macros_hash() of what it printed
};

// The SHA-256 of what a compiler printed to be identified: its lines, sorted, without empty
// ones. The same compiler prints the same lines on every machine, given the same SDK and
// deployment target, which identification passes on macOS.
std::string macros_hash(std::string_view printed);

// The SHA-256 of the compiler file `path` resolves to, from the cache `cache_file` when the
// file's size and time are those recorded there; computed and recorded otherwise. Empty when
// the file cannot be read.
std::string compiler_file_hash(const std::filesystem::path& path,
                               const std::filesystem::path& cache_file);

// What identification passes as MACOSX_DEPLOYMENT_TARGET: the profile's deployment target.
// Nothing elsewhere.
std::optional<std::string> deployment_target();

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

} // namespace mud::internal

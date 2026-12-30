// Parts of the toolchain module that its own source files share and its unit tests reach
// directly. No other module includes this.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"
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
// Without `downloads_run` the tools come from the user's PATH, unless the variables name them.
Result<Tools> ensure_tools_from(const ToolArchive& cmake, const ToolArchive& ninja,
                                bool downloads_run = true);

// Whether the pinned archives' programs can start on a machine whose files are below `root`. Those
// for Linux are linked with glibc, and name its loader by its path: a system without that file
// (Alpine, NixOS) cannot run them.
bool downloads_run(Os os, Arch arch, const std::filesystem::path& root = "/");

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
  std::vector<std::filesystem::path> include_dirs = {};
};

// What a GCC-style compiler prints to standard error when run with -v: the folder of the real
// compiler (Clang's "InstalledDir", which a wrapper script does not change) and the folders it
// searches for `#include <...>`, in its order, as written.
struct VerboseInfo {
  std::filesystem::path installed_dir;
  std::vector<std::filesystem::path> include_dirs;
};
VerboseInfo parse_verbose(std::string_view printed);

// The archiver tool `name` ("ar", "ranlib") `compiler` would use on `os`, by CMake's names for
// it (CMakeFindBinUtils.cmake): LLVM's for Clang (not its ar on macOS, whose linker does not
// take that symbol table), the plain tool otherwise. It is looked for in `installed_dir` (the
// real compiler's folder), then beside the compiler file links lead to, then beside the one
// named, then in the PATH of `environment`: CMake itself looks only beside the compiler named,
// and finds nothing beside a wrapper script or a compiler whose binary tools are elsewhere.
// Empty when none is found.
std::filesystem::path archiver_tool(std::string_view name, Os os, const Compiler& compiler,
                                    const std::filesystem::path& installed_dir,
                                    const std::map<std::string, std::string>& environment);

// The SHA-256 of what a compiler printed to be identified: its lines, sorted, without empty
// ones. The same compiler prints the same lines on every machine, given the same SDK and
// deployment target, which identification passes on macOS.
std::string macros_hash(std::string_view printed);

// The SHA-256 of the compiler file `path` resolves to, from the cache `cache_file` when the
// file's size and time are those recorded there; computed and recorded otherwise. Empty when
// the file cannot be read.
std::string compiler_file_hash(const std::filesystem::path& path,
                               const std::filesystem::path& cache_file);

// Fills the hashes of the two compilers' files.
void hash_compiler_files(Compiler& compiler);

// The names in `text`, the text of toolchain files, of the environment variables it reads or
// tests (`ENV{NAME}`), without those that every build has or that say where packages are.
std::set<std::string> environment_names(std::string_view text);

// Whether `name` stands in `text` as a word of its own.
bool mentions(std::string_view text, std::string_view name);

// The target in what the small project of target_compiler wrote: `name=value` lines. `host_os`
// and `host_arch` are this machine's.
ToolchainTarget parse_target(std::string_view report, std::string_view macros, Os os, Arch arch);

// `triple`, what a compiler says it compiles for, as configure scripts know it, for `processor`, in
// mud's words.
std::string canonical_triple(std::string triple, std::string_view processor);

// The lines that include the toolchain file `file` in one of mud's.
std::string include_toolchain(const std::filesystem::path& file);

// On a Mac, after a toolchain file: what it set of these as ordinary variables, as cache entries.
// CMake makes entries of these names itself, and in a project that asks for a CMake older than
// 3.21 that takes the variables away: a library would be compiled for another processor than the
// project.
inline constexpr std::string_view apple_cache_entries =
    "foreach(_mud_name ARCHITECTURES SYSROOT DEPLOYMENT_TARGET)\n"
    "  if(CMAKE_OSX_${_mud_name})\n"
    "    set(CMAKE_OSX_${_mud_name} \"${CMAKE_OSX_${_mud_name}}\" CACHE STRING \"\" FORCE)\n"
    "  endif()\n"
    "endforeach()\n";

// The profile's object for a target, for the key.
nlohmann::json target_json(const ToolchainTarget& target);

// What identification passes as MACOSX_DEPLOYMENT_TARGET: the profile's deployment target.
// Nothing elsewhere.
std::optional<std::string> deployment_target();

// macos_target_used() where the default is `deployment_target` and `architecture`.
MacosTarget macos_target_used(std::string_view json, std::string_view deployment_target,
                              std::string_view architecture);

// Reads `id`, `version`, `frontend` and `stdlib` out of what
// `<compiler> -x c++ -dM -E -include cstddef -` prints. The paths and C fields are left empty.
Result<Compiler> parse_compiler_macros(std::string_view macros);

// Reads `id`, `version` and `frontend` out of what `<compiler> -x c -dM -E -` prints.
Result<CCompilerInfo> parse_c_compiler_macros(std::string_view macros);

// Windows. The environment vcvarsall.bat is run in, and build_environment() there: the
// system's folders and the user's own, and nothing that could steer a build.
std::map<std::string, std::string> windows_base_environment();

// Windows. `environment`, which an earlier run of vcvarsall.bat left, with every variable of
// windows_base_environment() but PATH as it is now: the user, and where temporary files go.
std::map<std::string, std::string> for_this_user(std::map<std::string, std::string> environment);

// Windows. The Visual Studio install that vswhere reports first in its JSON output.
struct VisualStudio {
  std::filesystem::path path; // installationPath
  std::string version;        // installationVersion
};
Result<VisualStudio> parse_vswhere(std::string_view json);
// Every install in vswhere's JSON output, in its order.
std::vector<VisualStudio> parse_vswhere_all(std::string_view json);

// Windows. The install and MSVC toolset of a cl.exe inside Visual Studio:
// <studio>\VC\Tools\MSVC\<version>\bin\Host<arch>\<arch>\cl.exe. Nothing for any other path.
struct MsvcToolset {
  std::filesystem::path studio;
  std::string version; // "14.29.30133", as vcvarsall's -vcvars_ver takes it
};
std::optional<MsvcToolset> msvc_toolset_of(const std::filesystem::path& compiler);

// Whether two paths name the same folder as written: trailing separators and, on Windows, case
// do not count. Symbolic links are not followed.
bool same_folder(const std::filesystem::path& a, const std::filesystem::path& b);

// The C driver that goes with a GCC-style C++ driver: gcc beside g++, clang beside clang++, cc
// beside c++ (version suffixes and target prefixes kept). Nothing for another name. Whether it
// exists is not checked.
std::optional<std::filesystem::path> c_driver_beside(const std::filesystem::path& cxx);

// The variables in what `set` prints: one NAME=VALUE a line.
std::map<std::string, std::string> parse_set_output(std::string_view text);

// Whether the compiler and the Windows SDK that `environment` (what vcvarsall.bat left behind)
// names are still there. The Visual Studio Installer can replace either.
bool msvc_environment_stands(const std::map<std::string, std::string>& environment);

// The versions of the Windows SDK installed under `kits` (`C:\Program Files (x86)\Windows
// Kits\10`), sorted: those with their headers, of which vcvarsall.bat sets up the newest.
std::vector<std::string> windows_sdks(const std::filesystem::path& kits);

// Windows: the folder of the Windows SDKs, as their installer records it; where it is by default
// when nothing does.
std::filesystem::path windows_kits();

// Names the environment vcvarsall.bat leaves behind for `studio`, its `toolset` (empty: its
// default) and the Windows SDKs `sdks`. An update of Visual Studio changes it, and so does an SDK
// that is installed or removed: a build folder configured before keeps the environment it has.
// `target` is what it builds for (msvc_target); empty for this machine.
std::string msvc_environment_id(const VisualStudio& studio, const std::string& toolset,
                                const std::vector<std::string>& sdks,
                                const std::string& target = {});

// What Visual Studio calls `processor`, a CMAKE_SYSTEM_PROCESSOR: "x64", "x86" or "arm64". Empty
// for any other.
std::string msvc_target(std::string_view processor);

// What a toolchain file names, as it wrote it: CMAKE_SYSTEM_NAME, CMAKE_SYSTEM_PROCESSOR and the
// compilers. Empty where it sets none.
struct NamedTarget {
  std::string system;
  std::string processor;
  std::string cc;
  std::string cxx;
};

// Windows. The environment the compilers of `named` run in: Visual Studio's, set up for the
// processor, for `cl`, `clang-cl`, another compiler that uses its libraries, and Windows itself
// with no compiler named; target_environment for any other. With Visual Studio's, `cc` and `cxx`
// are its cl.exe, for a file that names none: those of `host`, mud's own, for this processor.
Result<Compiler> windows_target_compiler(const NamedTarget& named, const Compiler* host);

// Windows. macros_hash of what an MSVC-style compiler says it is, as its identification has it.
Result<std::string> msvc_macros(const std::filesystem::path& compiler, bool cxx,
                                const std::map<std::string, std::string>& environment);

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

// What `mud -v` says about the compiler it detected.
std::string describe(const Compiler& compiler);

// How to install a compiler, for a help line. `os_release` is the text of /etc/os-release and is
// looked at only for Linux.
std::string install_help(Os os, std::string_view os_release);

// Roots for a given platform. compiler_roots() and platform_roots() pass host_os().
std::vector<std::filesystem::path> compiler_roots_for(Os os, const Compiler& compiler);
std::vector<std::filesystem::path> platform_roots_for(Os os, const Compiler& compiler);

} // namespace mud::internal

// Compiler detection, the build profile, the toolchain file, and managed CMake and Ninja.
// Rules: docs/contracts/toolchain.md.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

enum class Os { macos, linux_os, windows };
enum class Arch { arm64, x86_64 };
enum class ProfileName { dev, release };

std::string_view to_string(Os os);
std::string_view to_string(Arch arch);
std::string_view to_string(ProfileName name); // "dev" | "release"

// What a build system other than CMake has to be told of a target, as CMake resolved it
// (backends.md, "For another system").
struct TargetCommands {
  // What CMake gives each compiler for every source file, whatever the build type: the target, the
  // sysroot, the processor, and the flags of the toolchain file.
  std::vector<std::string> cc;
  std::vector<std::string> cxx;
  std::vector<std::string> link_program; // the linker's flags, for a program
  std::vector<std::string> link_shared;  // and for a shared library
  std::map<std::string, std::vector<std::string>> build_types; // "C_DEBUG" -> its flags
  std::map<std::string, std::string> tools; // "AR", "RANLIB", "STRIP", ... -> the program
  std::string triple;    // as the C compiler says it: "aarch64-linux-gnu"
  std::string processor; // in mud's words: "arm64", "x86_64", "x86"; else CMAKE_SYSTEM_PROCESSOR
  bool big_endian = false;
  // The target's programs are not this machine's: another system or processor, or a sysroot.
  bool crosses = false;
  std::size_t processors = 1; // of CMAKE_OSX_ARCHITECTURES: more in a universal binary
  // mud's own compiler, for the programs that a build runs on this machine, with what it is given.
  // Empty when this machine has none.
  std::vector<std::string> own_cc;
  std::vector<std::string> own_cxx;
  std::string own_triple;
  std::string own_id; // the hashes of the two files
};

// What a toolchain file that names a target says of it (toolchain.md, "A toolchain file that
// names a target"): a system, a processor or a compiler other than those of this machine.
struct ToolchainTarget {
  std::filesystem::path file; // the toolchain file, absolute
  std::string system;         // CMAKE_SYSTEM_NAME: "Linux", "Darwin", "Emscripten"
  std::string name;           // for messages: "Linux arm64"
  // Not this machine's system and processor, or with a sysroot: the machine's own libraries are
  // of no use to it, and the platform is what lies under `platform`.
  bool foreign = false;
  std::vector<std::filesystem::path> platform;
  bool shared_libraries = true; // whether the system has any, as CMake says
  // The file names no compiler and no other system than this one: mud's compiler builds for it.
  bool own_compiler = false;
  // The file names the compiler without its folder: the toolchain file gives the one found.
  bool resolve_cc = false;
  bool resolve_cxx = false;
  // CMAKE_CROSSCOMPILING_EMULATOR, its program by its path, which the toolchain file gives: a
  // build's fixed PATH may not have it.
  std::vector<std::string> emulator;
  std::string suffix; // of a program's file: ".js" for Emscripten
  // Windows: the compilers are none of Visual Studio's. Such a one may be a script that starts an
  // interpreter (`emcc.bat`), so its builds have the user's PATH after their own.
  bool user_path = false;
  // The variables of the user's environment, and the names of [cmake] options, that the file or
  // one it includes mentions, with their values.
  std::map<std::string, std::string> environment;
  std::map<std::string, std::string> options;
  std::map<std::string, std::string> files; // it and what it includes -> SHA-256
  std::map<std::string, std::string> facts; // what CMake reported, for the build key
  TargetCommands commands; // not in the profile's key: a recipe that uses it has it in its own
};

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
  // What tells two compilers of one id and version apart (toolchain.md, "Build profile"): the
  // SHA-256 of what each printed when it was identified (its predefined macros), and of each
  // compiler's file. Empty when not known.
  std::string macros = {};
  std::string c_macros = {};
  std::string file_hash = {};
  std::string c_file_hash = {};
  // Not on Windows: the folders both compilers search for headers by themselves, as they list
  // them, and the archiver and ranlib the toolchain file names (toolchain.md, "Toolchain
  // file"). Empty when not known.
  std::vector<std::filesystem::path> include_dirs = {};
  std::filesystem::path ar = {};
  std::filesystem::path ranlib = {};
  // Windows: names mud's copy of `environment` when that is just Visual Studio's
  // (compiler_in_environment). Empty otherwise.
  std::string environment_id = {};
  // macOS: the SDK as xcrun names it, which may be a link to `sysroot` that an update moves.
  std::filesystem::path sdk_path = {};
  // Set when the project's toolchain file names a target: the fields above are then those of the
  // target's compilers.
  std::optional<ToolchainTarget> target = {};
};

struct Tools {
  std::filesystem::path cmake;
  std::filesystem::path ninja;
  std::string cmake_version;    // as reported by the executable
  std::filesystem::path python; // the chosen Python interpreter, or empty
};

struct Profile {
  Os os = Os::linux_os;
  Arch arch = Arch::x86_64;
  Compiler compiler;
  int cpp = 20;
  std::string build_type; // "Debug" | "Release" | "RelWithDebInfo"
  // A dependency's: whether it is compiled to be debugged, with debug information and without
  // optimisation (`[build] debug-dependencies`). Not set for the project.
  std::optional<bool> debug_info = {};
  std::string link = "static";
  std::vector<std::string> sanitizers; // sorted
  bool libstdcxx_debug = false;
  std::optional<std::string> msvc_runtime;            // Windows only
  std::optional<std::string> macos_deployment_target; // macOS only
  std::optional<std::string> macos_sdk;               // macOS only
  // macOS only: what a dependency is compiled for when that is not this machine's architecture
  // alone, sorted ("arm64", "x86_64").
  std::vector<std::string> macos_architectures = {};
  std::optional<std::string> windows_sdk;             // Windows only
  std::string cmake_version;
};

// Which MSVC runtime library a build links (toolchain.md, "MSVC runtime library"). Read only
// with the MSVC runtime; nothing else has a choice.
struct MsvcRuntime {
  bool static_library = false; // /MT, not the DLL runtime /MD (CMake's default)
  std::optional<bool> debug = {}; // its debug variant (/MDd, /MTd); unset: in a Debug build
  bool operator==(const MsvcRuntime&) const = default;
};

// "MD" | "MDd" | "MT" | "MTd" for `runtime` in a build of `build_type`.
std::string msvc_runtime_flag(const MsvcRuntime& runtime, std::string_view build_type);

// The runtime "MD", "MDd", "MT" or "MTd" names; nothing for any other text.
std::optional<MsvcRuntime> parse_msvc_runtime(std::string_view flag);

// How many compile commands of compile_commands.json's text `json` use each runtime ("MD",
// "MDd", "MT", "MTd"): the last /MD, -MD, /MT ... flag of each command, as cl.exe takes the
// last. Commands that name none are not counted; text that does not parse counts nothing.
std::map<std::string, std::size_t> msvc_runtimes_used(std::string_view json);

// What the project is built for on macOS where that differs from mud's default, which is this
// machine's macOS release and architecture (toolchain.md, "macOS target").
struct MacosTarget {
  std::string deployment_target = {};          // "13.0"; empty: the default
  std::vector<std::string> architectures = {}; // sorted; empty: the default
  bool operator==(const MacosTarget&) const = default;
};

// The target that serves every compile command of compile_commands.json's text `json`: the lowest
// -mmacosx-version-min below the default, and all the -arch they name together.
MacosTarget macos_target_used(std::string_view json);

// Whether what the project's own CMake asks for decides what a Mac's libraries are built for.
// Not when its toolchain file is for another system, or names a deployment target or other
// architectures itself: the libraries are built with that file.
bool follows_macos_target(const Compiler& compiler);

// Returns CMake and Ninja, downloading the pinned versions on first use unless
// MUD_CMAKE / MUD_NINJA point at existing executables. On a system where the downloads cannot run
// (toolchain.md, "Managed tools") they are the system's.
Result<Tools> ensure_tools();

// The Python that builds are given (toolchain.md, "Build environment"), or empty.
std::filesystem::path chosen_python();

// Where ensure_tools() would take one tool from, found without downloading or running anything.
struct ToolChoice {
  std::string tool;            // "cmake" | "ninja"
  std::string variable;        // "MUD_CMAKE" | "MUD_NINJA"
  std::string managed_version; // the version mud pins and downloads
  bool overridden = false;     // the variable is set (not empty)
  bool from_system = false;    // the downloads cannot run here: the system's own, if any
  Error missing = {};          // of from_system: why there is none to use
  std::string value;           // the variable's value, when overridden
  std::filesystem::path path;  // the executable: the variable's, or where the managed one goes
  bool present = false;        // `path` is an executable file
};

// CMake, then Ninja. Fails only when the per-user folder cannot be found.
Result<std::vector<ToolChoice>> tool_choices();

// Errors carry the platform's install command as `help`. With `arguments`, for an open build,
// CC and CXX may hold a command as CMake takes them (`gcc -m32`, `ccache cc`): the compiler is
// its program, and the arguments reach only the project, whose CMake reads the variables itself.
Result<Compiler> detect_compiler(bool arguments = false);

// macOS: what to do when the developer tools do not answer, where `why` is what xcrun or a program
// of /usr/bin that stands for one of theirs said. They may be installed, and another folder be
// selected (`xcode-select`, DEVELOPER_DIR), as after Xcode was deleted.
std::string developer_tools_help(std::string_view why);

// What `compiler` was taken from, each file with what tells it from another there: an update of
// the compiler or the SDK, and another choice with xcode-select, change one (toolchain.md, "An
// updated compiler or SDK"), and what the compilers' names lead to on PATH. Nothing on Windows, where `environment_id` stands for Visual Studio.
std::map<std::string, std::string> toolchain_files(const Compiler& compiler);
// Whether all of `recorded`, an answer of toolchain_files, is as it was. A few stats.
bool toolchain_unchanged(const std::map<std::string, std::string>& recorded);
// What the toolchain file `file` of a project names, as CMake reports it after its compiler
// checks: the target's compilers, with `target` set. Nothing when it names no target and is the
// project's alone, as a package manager's is. `host` is mud's own compiler, or null when this
// machine has none; `options` are the project's [cmake] options.
Result<std::optional<Compiler>> target_compiler(const std::filesystem::path& file,
                                                const std::map<std::string, std::string>& options,
                                                const Compiler* host, const Tools& tools);

// The system a target is, as the index names systems: "linux", "macos", "windows", or the lower
// case of CMake's name for another.
std::string system_of(const ToolchainTarget& target);

// For a build folder that is configured, and so has its compiler: what runs it, without asking
// Visual Studio or a compiler anything. Only `environment`, `stdlib`, `cc` and `cxx` (Visual
// Studio's cl.exe) are set. Nothing when mud has no such copy, or its toolset is gone.
std::optional<Compiler> compiler_in_environment(const std::string& environment_id);

// Windows: what `compilers` of a target that are none of Visual Studio's run in: the environment
// vcvarsall.bat is run in, with their folders last on PATH.
std::map<std::string, std::string>
target_environment(const std::vector<std::filesystem::path>& compilers);

// `for_dependency` selects the dependency column of the build-type table. `runtime` is the
// MSVC runtime library, read only when the compiler uses that runtime. `debug_dependencies` is
// `[build] debug-dependencies`, and `macos` what the project is built for: both read only for a
// dependency.
Profile make_profile(const Compiler& compiler, const Tools& tools, ProfileName name, int cpp,
                     bool for_dependency, const MsvcRuntime& runtime = {},
                     bool debug_dependencies = false, const MacosTarget& macos = {});

// The flag with which `compiler` compiles C++ as the standard `cpp`, as the CMake of `tools` has it
// for that compiler and version (backends.md, "The flag of a C++ standard"): `-std=c++2a` for 20
// with GCC 9. The newest standard it has a flag for when that is an older one. Empty when it needs
// none.
Result<std::string> cxx_standard_flag(const Compiler& compiler, int cpp, const Tools& tools);

// The compiler flags of a dependency's build type: optimisation, debug information and NDEBUG
// (toolchain.md, "User-facing profiles").
std::vector<std::string> build_type_flags(const Profile& profile);

// Canonical JSON (sorted keys, no whitespace) and its SHA-256.
std::string profile_json(const Profile& profile);
std::string profile_key(const Profile& profile);

// The text of the toolchain file. Pure. Without `cxx_standard` it sets no CMAKE_CXX_STANDARD
// default: a wrapped project whose manifest names no `cpp` keeps the standard its CMake chooses.
// `chained`, when not empty, is the project's own toolchain file ([cmake] toolchain), included
// after mud's settings and before the search restrictions: what it sets wins, except the
// compilers, which must stay mud's (the configure stops, writing `error_file` when it is given),
// and the search restrictions, which are set after it.
//
// For a profile whose compiler has a target, its toolchain file takes the place of `chained`, for
// the project and for every dependency, and chooses the compilers.
std::string toolchain_file(const Profile& profile, bool cxx_standard = true,
                           const std::filesystem::path& chained = {},
                           std::string_view error_file = {});

// The whole environment of a CMake process mud starts (toolchain.md, "Build environment").
// Used as Command::base_env. On Windows: the environment vcvarsall.bat is run in.
std::map<std::string, std::string> build_environment();

// The same for a CMake process that builds with `compiler`: on Windows the environment
// captured from vcvarsall.bat, which cl.exe needs, or that of a target's own compilers; elsewhere
// build_environment().
std::map<std::string, std::string> build_environment(const Compiler& compiler);

// Windows: the folders of the PATH of `env`, a build environment, then those of the user's, as
// program_folders gives them. Empty elsewhere.
std::string user_program_folders(const std::map<std::string, std::string>& env);

// Windows: lets find_program find the user's git as well, the first on their PATH that is no
// program of MSYS2 or Cygwin, by adding its folder: a library runs git to print a version or to
// apply a patch, and mud itself needs it. For a dependency's build (toolchain.md, "Search
// restrictions"). Nothing elsewhere, where git is in /usr/bin.
void add_git(std::map<std::string, std::string>& env);

// Windows: lets find_program search the user's PATH too, in the project's own configure and
// build. A dependency's does not get it: its entry is shared, and its key does not hold what is
// on PATH (toolchain.md, "Search restrictions"). Nothing elsewhere.
void add_user_programs(std::map<std::string, std::string>& env);

// The environment of an open build (wrapped.md, "Open and isolated builds"): the user's own,
// whole. On Windows with what vcvarsall.bat adds, its folders first on PATH, and CC and CXX
// naming the compiler when the user names none, as a Visual Studio prompt with CC=cl. Everywhere
// with the folders of `tools`' Ninja and CMake last on PATH, for a nested CMake that looks for
// them, and CMAKE_POLICY_VERSION_MINIMUM for one that is given an old project.
std::map<std::string, std::string> open_environment(const Compiler& compiler, const Tools& tools);

// What a CMake process that a build starts by itself (ExternalProject, a nested `cmake`) reads
// to configure as the one mud started does (toolchain.md, "Build environment"): the generator,
// the toolchain file, and Ninja, which the toolchain file names from here. Added to the build
// environment of every configure, build and install that uses `toolchain_file`.
std::map<std::string, std::string> nested_cmake_environment(
    const std::filesystem::path& toolchain_file, const std::filesystem::path& ninja);

// toolchain.md, "Roots".
std::vector<std::filesystem::path> compiler_roots(const Compiler& compiler);
std::vector<std::filesystem::path> platform_roots(const Compiler& compiler);

// Windows: Visual Studio's DIA SDK, one of the platform roots. Empty elsewhere and without Visual
// Studio.
std::filesystem::path dia_sdk(const Compiler& compiler);

} // namespace mud

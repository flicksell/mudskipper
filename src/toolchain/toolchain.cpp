// The build profile, its key, the toolchain file, build environment, and roots.
// See docs/contracts/toolchain.md.
#include "toolchain/toolchain.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

#include "nlohmann/json.hpp"
#include "toolchain/internal.hpp"
#include "util/cmake_text.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/git.hpp"
#include "util/hash.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// "27.0" on macOS 27.2: the major version of the system doing the build, so that what is built
// here runs on every update of this macOS release. Nothing on other systems.
std::optional<std::string> default_macos_deployment_target() {
#ifdef __APPLE__
  char version[32] = {};
  std::size_t size = sizeof version - 1;
  if (sysctlbyname("kern.osproductversion", version, &size, nullptr, 0) == 0) {
    // Every macOS our compilers run on is version 11 or later, where the first number alone
    // names the release.
    const std::string_view text(version);
    const std::string_view major = text.substr(0, text.find('.'));
    if (!major.empty()) {
      return std::string(major) + ".0";
    }
  }
#endif
  return std::nullopt;
}

std::vector<std::string> sorted(std::vector<std::string> values) {
  std::sort(values.begin(), values.end());
  return values;
}

// One compiler's identity in the profile: what it is, and what tells it apart from another
// compiler that says the same (toolchain.md, "Build profile").
nlohmann::json compiler_json(const std::string& id, const std::string& version,
                             const std::string& frontend, const std::string& macros,
                             const std::string& file_hash) {
  nlohmann::json json = {{"id", id}, {"version", version}, {"frontend", frontend}};
  if (!macros.empty()) {
    json["macros"] = macros;
  }
  if (!file_hash.empty()) {
    json["file"] = file_hash;
  }
  return json;
}

// "MD" | "MDd" | "MT" | "MTd" as a value of CMAKE_MSVC_RUNTIME_LIBRARY.
std::string msvc_runtime_library(std::string_view runtime) {
  std::string name = "MultiThreaded";
  if (runtime.ends_with('d')) {
    name += "Debug";
  }
  if (runtime.starts_with("MD")) {
    name += "DLL";
  }
  return name;
}

// Resolves symbolic links on `path` when possible, normalizing trailing slashes away.
fs::path resolve_path(const fs::path& path) {
  std::error_code error;
  fs::path resolved = fs::canonical(path, error);
  if (error) {
    error.clear();
    resolved = fs::weakly_canonical(path, error);
    if (error) {
      resolved = path.lexically_normal();
    }
  }
  if (!resolved.has_filename() && resolved.has_relative_path()) {
    resolved = resolved.parent_path(); // "/a/b/" -> "/a/b"
  }
  return resolved;
}

// Platform base folders and ignored prefixes (toolchain.md, "Roots" and "Search restrictions").
// Never returned as compiler roots on any platform: on macOS /usr/bin/clang++ is a real binary
// whose grandparent is /usr, and on Linux CXX=/usr/local/bin/g++ would otherwise allow /usr/local.
// With package_manager_folders.
constexpr std::array<std::string_view, 4> kDisallowedCompilerRoots = {"/usr", "/lib", "/lib32",
                                                                      "/lib64"};

bool is_disallowed_compiler_root(const fs::path& candidate,
                                 const std::vector<fs::path>& platform) {
  // Each as written and with its links resolved, once: it is asked for every folder the compilers
  // search, and on macOS a look into /home alone takes milliseconds.
  static const std::vector<fs::path> disallowed = [] {
    std::vector<fs::path> folders;
    for (const std::span<const std::string_view> list :
         {std::span<const std::string_view>(kDisallowedCompilerRoots),
          std::span<const std::string_view>(package_manager_folders)}) {
      for (const std::string_view raw : list) {
        folders.emplace_back(raw);
        folders.push_back(resolve_path(folders.back()));
      }
    }
    return folders;
  }();
  if (std::ranges::find(disallowed, candidate) != disallowed.end()) {
    return true;
  }
  for (const fs::path& root : platform) {
    if (candidate == root || candidate == resolve_path(root)) {
      return true;
    }
  }
  return false;
}

} // namespace

Os internal::host_os() {
#if defined(__APPLE__)
  return Os::macos;
#elif defined(__linux__)
  return Os::linux_os;
#elif defined(_WIN32)
  return Os::windows;
#else
#error "mud supports macOS, Linux and Windows"
#endif
}

Arch internal::host_arch() {
#if defined(__aarch64__) || defined(_M_ARM64)
  return Arch::arm64;
#elif defined(__x86_64__) || defined(_M_X64)
  return Arch::x86_64;
#else
#error "mud supports arm64 and x86-64"
#endif
}

std::string_view to_string(Os os) {
  switch (os) {
  case Os::macos:
    return "macos";
  case Os::linux_os:
    return "linux";
  case Os::windows:
    break;
  }
  return "windows";
}

std::string_view to_string(Arch arch) { return arch == Arch::arm64 ? "arm64" : "x86_64"; }

std::string_view to_string(ProfileName name) {
  return names::profiles[static_cast<std::size_t>(name)];
}

std::string msvc_runtime_flag(const MsvcRuntime& runtime, std::string_view build_type) {
  std::string flag = runtime.static_library ? "MT" : "MD";
  if (runtime.debug.value_or(build_type == "Debug")) {
    flag += 'd';
  }
  return flag;
}

std::optional<MsvcRuntime> parse_msvc_runtime(std::string_view flag) {
  if (flag != "MD" && flag != "MDd" && flag != "MT" && flag != "MTd") {
    return std::nullopt;
  }
  return MsvcRuntime{flag.starts_with("MT"), flag.ends_with('d')};
}

namespace {

// Calls `command` with the words of each compile command of compile_commands.json's text `json`,
// without the quotes around them. Text that does not parse has none.
void each_compile_command(std::string_view json,
                          const std::function<void(const std::vector<std::string>&)>& command) {
  const nlohmann::json commands = nlohmann::json::parse(json, nullptr, false);
  if (!commands.is_array()) {
    return;
  }
  const auto unquoted = [](std::string_view word) {
    while (!word.empty() && (word.front() == '"' || word.front() == '\'')) {
      word.remove_prefix(1);
    }
    while (!word.empty() && (word.back() == '"' || word.back() == '\'')) {
      word.remove_suffix(1);
    }
    return std::string(word);
  };
  for (const nlohmann::json& entry : commands) {
    if (!entry.is_object()) {
      continue;
    }
    std::vector<std::string> words;
    if (const auto arguments = entry.find("arguments");
        arguments != entry.end() && arguments->is_array()) {
      for (const nlohmann::json& argument : *arguments) {
        if (argument.is_string()) {
          words.push_back(unquoted(argument.get_ref<const std::string&>()));
        }
      }
    } else if (const auto line = entry.find("command");
               line != entry.end() && line->is_string()) {
      const std::string_view text = line->get_ref<const std::string&>();
      std::size_t begin = 0;
      while (begin < text.size()) {
        const std::size_t end = std::min(text.find_first_of(" \t", begin), text.size());
        if (end > begin) {
          words.push_back(unquoted(text.substr(begin, end - begin)));
        }
        begin = end + 1;
      }
    }
    command(words);
  }
}

// The major and the minor number of a macOS version, or nothing.
std::optional<std::pair<int, int>> macos_version(std::string_view text) {
  std::pair<int, int> version{0, 0};
  const char* const end = text.data() + text.size();
  const auto major = std::from_chars(text.data(), end, version.first);
  if (major.ec != std::errc()) {
    return std::nullopt;
  }
  if (major.ptr != end && *major.ptr == '.') {
    (void)std::from_chars(major.ptr + 1, end, version.second);
  }
  return version;
}

} // namespace

std::map<std::string, std::size_t> msvc_runtimes_used(std::string_view json) {
  std::map<std::string, std::size_t> counts;
  each_compile_command(json, [&](const std::vector<std::string>& words) {
    std::string last;
    for (const std::string& word : words) {
      if (word.size() > 2 && (word.front() == '/' || word.front() == '-') &&
          parse_msvc_runtime(std::string_view(word).substr(1))) {
        last = word.substr(1);
      }
    }
    if (!last.empty()) {
      ++counts[last];
    }
  });
  return counts;
}

MacosTarget internal::macos_target_used(std::string_view json, std::string_view deployment_target,
                                        std::string_view architecture) {
  MacosTarget target;
  auto lowest = macos_version(deployment_target);
  std::set<std::string> architectures;
  each_compile_command(json, [&](const std::vector<std::string>& words) {
    std::string_view version; // the last one counts, as for the compiler
    for (std::size_t i = 0; i < words.size(); ++i) {
      const std::string_view word = words[i];
      for (const std::string_view flag : {"-mmacosx-version-min=", "-mmacos-version-min="}) {
        if (word.starts_with(flag)) {
          version = word.substr(flag.size());
        }
      }
      if (word == "-arch" && i + 1 < words.size()) {
        architectures.insert(words[i + 1]);
      }
    }
    if (const auto parsed = macos_version(version); parsed && lowest && *parsed < *lowest) {
      lowest = parsed;
      target.deployment_target = version;
    }
  });
  if (architectures != std::set<std::string>{std::string(architecture)}) {
    target.architectures.assign(architectures.begin(), architectures.end());
  }
  return target;
}

bool follows_macos_target(const Compiler& compiler) {
  if (internal::host_os() != Os::macos || !compiler.target) {
    return internal::host_os() == Os::macos;
  }
  const ToolchainTarget& target = *compiler.target;
  // What CMake reported is the default where the file says nothing (target.cpp).
  const auto own = [&](const char* fact, std::string_view value) {
    const auto reported = target.facts.find(fact);
    return reported == target.facts.end() || reported->second == value;
  };
  return target.system == "Darwin" && !target.foreign &&
         own("architectures", to_string(internal::host_arch())) &&
         own("osx-deployment-target", default_macos_deployment_target().value_or(""));
}

MacosTarget macos_target_used(std::string_view json) {
  return internal::macos_target_used(json, default_macos_deployment_target().value_or(""),
                                     to_string(internal::host_arch()));
}

Profile make_profile(const Compiler& compiler, const Tools& tools, ProfileName name, int cpp,
                     bool for_dependency, const MsvcRuntime& runtime, bool debug_dependencies,
                     const MacosTarget& macos) {
  Profile profile;
  profile.os = internal::host_os();
  profile.arch = internal::host_arch();
  profile.compiler = compiler;
  profile.cpp = cpp;
  if (name == ProfileName::release) {
    profile.build_type = "Release";
  } else if (for_dependency && !debug_dependencies && compiler.stdlib != "msvc") {
    // What a library adds to its own Debug build (KTX: -O0) would undo the optimisation. With
    // the MSVC runtime it is Debug all the same, which the runtime's debug variant goes with.
    profile.build_type = "RelWithDebInfo";
  } else {
    profile.build_type = "Debug";
  }
  if (for_dependency) {
    profile.debug_info = debug_dependencies && name == ProfileName::dev;
  }
  if (profile.os == Os::macos && (!compiler.target || compiler.target->system == "Darwin")) {
    profile.macos_deployment_target = default_macos_deployment_target();
    if (for_dependency) {
      if (!macos.deployment_target.empty()) {
        profile.macos_deployment_target = macos.deployment_target;
      }
      profile.macos_architectures = macos.architectures;
    }
    if (!compiler.sdk_version.empty()) {
      profile.macos_sdk = compiler.sdk_version;
    }
  }
  if (compiler.stdlib == "msvc") {
    // The DLL runtime by default, as CMake chooses; its debug variant in a debug build.
    profile.msvc_runtime = msvc_runtime_flag(runtime, profile.build_type);
    if (!compiler.sdk_version.empty()) {
      profile.windows_sdk = compiler.sdk_version;
    }
  }
  profile.cmake_version = tools.cmake_version;
  return profile;
}

Result<std::string> cxx_standard_flag(const Compiler& compiler, int cpp, const Tools& tools) {
  // CMake's own modules say it, by the compiler's id and version. They compare the compiler's
  // default standard, which is of no matter here, and ask for the version of cl.exe that clang-cl
  // stands in for only to tell those before Visual Studio 2015.
  constexpr std::string_view script = R"cmake(cmake_minimum_required(VERSION 3.20)
set(CMAKE_CXX_STANDARD_COMPUTED_DEFAULT 14)
set(CMAKE_CXX_EXTENSIONS_COMPUTED_DEFAULT ON)
set(CMAKE_CXX_SIMULATE_VERSION 19.30)
include("Compiler/${CMAKE_CXX_COMPILER_ID}-CXX" OPTIONAL)
foreach(standard 26 23 20 17 14 11)
  if(NOT standard GREATER MUD_CPP AND DEFINED CMAKE_CXX${standard}_STANDARD_COMPILE_OPTION)
    message(STATUS "mud-standard=${CMAKE_CXX${standard}_STANDARD_COMPILE_OPTION}")
    return()
  endif()
endforeach()
message(STATUS "mud-standard=")
)cmake";
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  const fs::path file = *home / "toolchain" / "cxx-standard.cmake";
  if (auto written = write_file_if_changed(file, script); !written) {
    return std::unexpected(written.error());
  }
  Command command;
  command.program = tools.cmake;
  command.base_env = build_environment();
  command.args = {"-DCMAKE_CXX_COMPILER_ID=" + compiler.id,
                  "-DCMAKE_CXX_COMPILER_VERSION=" + compiler.version,
                  std::string("-DCMAKE_CXX_COMPILER_FRONTEND_VARIANT=") +
                      (compiler.frontend == "msvc" ? "MSVC" : "GNU"),
                  std::string("-DCMAKE_CXX_SIMULATE_ID=") +
                      (compiler.stdlib == "msvc" && compiler.id != "MSVC" ? "MSVC" : ""),
                  "-DMUD_CPP=" + std::to_string(cpp),
                  "-P",
                  file.generic_string()};
  const auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  constexpr std::string_view mark = "-- mud-standard=";
  for (const std::string_view line : lines_of(printed->out)) {
    if (printed->exit_code == 0 && line.starts_with(mark)) {
      return std::string(line.substr(mark.size(), line.find('\r') - mark.size()));
    }
  }
  return fail(tools.cmake.string() + " does not say how " + compiler.id + " " + compiler.version +
              " is told to compile C++" + std::to_string(cpp) + ": " + printed->err);
}

std::vector<std::string> build_type_flags(const Profile& profile) {
  const bool msvc = profile.compiler.frontend == "msvc";
  if (profile.build_type == "Release") {
    return msvc ? std::vector<std::string>{"/O2", "/Ob2", "/DNDEBUG"}
                : std::vector<std::string>{"-O3", "-DNDEBUG"};
  }
  if (profile.debug_info == false) {
    // No NDEBUG: the project's own code is compiled without it, and a header that both compile
    // may give a class other members by it.
    return msvc ? std::vector<std::string>{"/O2", "/Ob2"} : std::vector<std::string>{"-O2"};
  }
  // /Z7 for CMake's /Zi: the debug information is in each object and so in the library, and
  // compiles that run at the same time share no PDB file.
  return msvc ? std::vector<std::string>{"/Z7", "/Ob0", "/Od", "/RTC1"}
              : std::vector<std::string>{"-g"};
}

std::string profile_json(const Profile& profile) {
  // nlohmann keeps object keys sorted, and dump() without an indent writes no whitespace.
  nlohmann::json json = {
      {"os", to_string(profile.os)},
      {"arch", to_string(profile.arch)},
      {"compiler", compiler_json(profile.compiler.id, profile.compiler.version,
                                 profile.compiler.frontend, profile.compiler.macros,
                                 profile.compiler.file_hash)},
      {"c_compiler", compiler_json(profile.compiler.c_id, profile.compiler.c_version,
                                   profile.compiler.c_frontend, profile.compiler.c_macros,
                                   profile.compiler.c_file_hash)},
      {"stdlib", profile.compiler.stdlib},
      {"cpp", profile.cpp},
      {"build_type", profile.build_type},
      {"link", profile.link},
      {"sanitizers", sorted(profile.sanitizers)},
      {"libstdcxx_debug", profile.libstdcxx_debug},
      {"cmake", profile.cmake_version},
  };
  if (profile.debug_info) {
    json["debug_info"] = *profile.debug_info;
  }
  if (profile.msvc_runtime) {
    json["msvc_runtime"] = *profile.msvc_runtime;
  }
  if (profile.macos_deployment_target) {
    json["macos_deployment_target"] = *profile.macos_deployment_target;
  }
  if (profile.macos_sdk) {
    json["macos_sdk"] = *profile.macos_sdk;
  }
  if (!profile.macos_architectures.empty()) {
    json["macos_architectures"] = profile.macos_architectures;
  }
  if (profile.windows_sdk) {
    json["windows_sdk"] = *profile.windows_sdk;
  }
  if (profile.compiler.target) {
    json["target"] = internal::target_json(*profile.compiler.target);
  }
  // `replace` so that bytes that are not UTF-8 cannot make dump() throw.
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string profile_key(const Profile& profile) { return sha256_hex(profile_json(profile)); }

std::optional<std::string> internal::deployment_target() {
  return default_macos_deployment_target();
}

std::string internal::macros_hash(std::string_view printed) {
  std::vector<std::string> lines;
  std::size_t begin = 0;
  while (begin < printed.size()) {
    std::size_t end = printed.find('\n', begin);
    if (end == std::string_view::npos) {
      end = printed.size();
    }
    std::string_view line = printed.substr(begin, end - begin);
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      lines.emplace_back(line);
    }
    begin = end + 1;
  }
  std::sort(lines.begin(), lines.end());
  std::string joined;
  for (const std::string& line : lines) {
    joined += line;
    joined += '\n';
  }
  return sha256_hex(joined);
}

std::string internal::compiler_file_hash(const fs::path& path, const fs::path& cache_file) {
  std::error_code error;
  const fs::path file = fs::canonical(path, error);
  if (error) {
    return {};
  }
  const auto size = fs::file_size(file, error);
  const auto time = fs::last_write_time(file, error);
  if (error) {
    return {};
  }
  const std::string key = file.generic_string();
  const auto stamp = static_cast<long long>(time.time_since_epoch().count());
  // Hashing a compiler takes as long as reading it (Apple's clang is 120 MB), so it is done
  // once per file, size and time.
  nlohmann::json cache = nlohmann::json::parse(read_file(cache_file).value_or(""), nullptr, false);
  if (!cache.is_object()) {
    cache = nlohmann::json::object();
  }
  if (const auto it = cache.find(key); it != cache.end() && it->is_object() &&
                                       it->value("size", std::uintmax_t{0}) == size &&
                                       it->value("time", 0LL) == stamp &&
                                       it->value("sha256", std::string()).size() == 64) {
    return it->value("sha256", std::string());
  }
  auto hash = sha256_file(file);
  if (!hash) {
    return {};
  }
  cache[key] = {{"size", size}, {"time", stamp}, {"sha256", *hash}};
  (void)write_file(cache_file, cache.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) +
                                   "\n");
  return *hash;
}

std::string internal::include_toolchain(const std::filesystem::path& file) {
  std::string text;
  // What nested_cmake_environment() sets is for the project's own nested builds. A package
  // manager that installs from its toolchain file (vcpkg) starts builds with toolchain files of
  // their own, and CMake 4.5 checks their compiler with the environment's instead.
  constexpr std::string_view nested[] = {"CMAKE_TOOLCHAIN_FILE", "CMAKE_GENERATOR"};
  for (const std::string_view name : nested) {
    const std::string variable(name);
    text += "set(_mud_env_" + variable + " \"$ENV{" + variable + "}\")\n";
    text += "unset(ENV{" + variable + "})\n";
  }
  text += "include(" + cmake_quoted(file.generic_string()) + ")\n";
  for (const std::string_view name : nested) {
    const std::string variable(name);
    text += "if(NOT \"${_mud_env_" + variable + "}\" STREQUAL \"\")\n";
    text += "  set(ENV{" + variable + "} \"${_mud_env_" + variable + "}\")\n";
    text += "endif()\n";
  }
  return text;
}

namespace {

// The target's own toolchain file, and what mud must have the last word on after it
// (toolchain.md, "A toolchain file that names a target").
std::string target_text(const Profile& profile, const ToolchainTarget& target) {
  std::string text;
  for (const auto& [name, value] : target.options) {
    // As -D gives it to the project.
    text += "set(" + name + " " + cmake_quoted(value) + " CACHE STRING \"\")\n";
  }
  text += internal::include_toolchain(target.file);
  const std::string cc = cmake_quoted(profile.compiler.cc.generic_string());
  const std::string cxx = cmake_quoted(profile.compiler.cxx.generic_string());
  if (target.own_compiler || target.resolve_cc) {
    text += "set(CMAKE_C_COMPILER " + cc + ")\n";
  }
  if (target.own_compiler || target.resolve_cxx) {
    text += "set(CMAKE_CXX_COMPILER " + cxx + ")\n";
  }
  if (!target.emulator.empty()) {
    std::string emulator;
    for (const std::string& word : target.emulator) {
      emulator += (emulator.empty() ? "" : ";") + word;
    }
    text += "set(CMAKE_CROSSCOMPILING_EMULATOR " + cmake_quoted(emulator) + ")\n";
  }
  if (profile.os == Os::macos) {
    text += internal::apple_cache_entries;
  }
  if (profile.os == Os::macos && target.system == "Darwin") {
    if (target.own_compiler) {
      text += "set(CMAKE_OBJC_COMPILER " + cc + ")\n";
      text += "set(CMAKE_OBJCXX_COMPILER " + cxx + ")\n";
    }
    // As for a build for this Mac, unless the file says otherwise.
    if (profile.macos_deployment_target) {
      text += "if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)\n";
      text += "  set(CMAKE_OSX_DEPLOYMENT_TARGET " +
              cmake_quoted(*profile.macos_deployment_target) + " CACHE STRING \"\" FORCE)\n";
      text += "endif()\n";
    }
    if (!profile.compiler.sysroot.empty()) {
      text += "if(NOT CMAKE_OSX_SYSROOT)\n";
      text += "  set(CMAKE_OSX_SYSROOT " +
              cmake_quoted(profile.compiler.sysroot.generic_string()) +
              " CACHE PATH \"\" FORCE)\n";
      text += "endif()\n";
    }
  }
  if (profile.debug_info) {
    // A dependency's. Where the project's packages are and where it installs is not for it, nor
    // what its build type and its kind of library are, which the command line gives.
    for (const char* name :
         {"CMAKE_PREFIX_PATH", "CMAKE_INCLUDE_PATH", "CMAKE_LIBRARY_PATH", "CMAKE_FRAMEWORK_PATH",
          "CMAKE_APPBUNDLE_PATH", "CMAKE_INSTALL_PREFIX", "CMAKE_BUILD_TYPE",
          "BUILD_SHARED_LIBS"}) {
      text += "unset(" + std::string(name) + ")\n";
    }
    text += "unset(CMAKE_STAGING_PREFIX)\n";
    text += "unset(CMAKE_STAGING_PREFIX CACHE)\n";
  }
  // With a root for the target, what lies outside it is the machine's, and only programs are the
  // machine's to give. The hook adds the store's folders to the roots.
  text += "if(CMAKE_FIND_ROOT_PATH OR CMAKE_SYSROOT)\n";
  text += "  foreach(_mud_kind INCLUDE LIBRARY PACKAGE)\n";
  text += "    if(NOT DEFINED CMAKE_FIND_ROOT_PATH_MODE_${_mud_kind})\n";
  text += "      set(CMAKE_FIND_ROOT_PATH_MODE_${_mud_kind} ONLY)\n";
  text += "    endif()\n";
  text += "  endforeach()\n";
  text += "  if(NOT DEFINED CMAKE_FIND_ROOT_PATH_MODE_PROGRAM)\n";
  text += "    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)\n";
  text += "  endif()\n";
  text += "endif()\n";
  return text;
}

} // namespace

std::string toolchain_file(const Profile& profile, bool cxx_standard,
                           const std::filesystem::path& chained, std::string_view error_file) {
  // CMake reads this file again for every compiler check, so each line must give the same
  // result however often it runs: plain assignments only, nothing appended.
  std::string text = "# Generated by " + std::string(names::tool) +
                     ". Do not edit: changes are overwritten.\n";
  const std::string cc = cmake_quoted(profile.compiler.cc.generic_string());
  const std::string cxx = cmake_quoted(profile.compiler.cxx.generic_string());
  const ToolchainTarget* target = profile.compiler.target ? &*profile.compiler.target : nullptr;
  if (target != nullptr) {
    // An edit of the target's toolchain file is another toolchain file, although the lines below
    // only include it: a build folder made with the old one is started afresh.
    text += "# For " + target->name + ", " +
            sha256_hex(internal::target_json(*target).dump(
                -1, ' ', false, nlohmann::json::error_handler_t::replace)) +
            "\n";
  } else {
    text += "set(CMAKE_C_COMPILER " + cc + ")\n";
    text += "set(CMAKE_CXX_COMPILER " + cxx + ")\n";
  }
  if (target == nullptr && profile.os == Os::macos) {
    // With PATH out of the search CMake cannot find an Objective-C compiler by itself; Apple's
    // C and C++ compilers are also its Objective-C and Objective-C++ compilers.
    text += "set(CMAKE_OBJC_COMPILER " + cc + ")\n";
    text += "set(CMAKE_OBJCXX_COMPILER " + cxx + ")\n";
  }
  if (cxx_standard) {
    // A default: a library that asks for its own standard keeps it.
    text += "if(NOT DEFINED CMAKE_CXX_STANDARD)\n";
    text += "  set(CMAKE_CXX_STANDARD " + std::to_string(profile.cpp) + ")\n";
    text += "endif()\n";
  }
  // Scanning C++20 sources for modules needs clang-scan-deps, which a plain Clang install
  // lacks. Without this every compiler check a library makes fails with such a Clang. MSVC
  // scans with cl itself, and a library that uses modules there (openal-soft) needs it.
  if (profile.compiler.id != "MSVC") {
    text += "if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)\n";
    text += "  set(CMAKE_CXX_SCAN_FOR_MODULES OFF)\n";
    text += "endif()\n";
  }
  if (target == nullptr || target->shared_libraries) {
    text += "set(CMAKE_POSITION_INDEPENDENT_CODE ON)\n";
  }
  // A CMake process the build starts (ExternalProject) gets this file through the environment
  // and finds Ninja here: with PATH out of the search it could not find it by itself.
  const std::string ninja_env = "$ENV{" + std::string(names::env_ninja) + "}";
  text += "if(CMAKE_GENERATOR MATCHES \"Ninja\" AND NOT CMAKE_MAKE_PROGRAM AND NOT \"" +
          ninja_env + "\" STREQUAL \"\")\n";
  text += "  set(CMAKE_MAKE_PROGRAM \"" + ninja_env + "\" CACHE FILEPATH \"\")\n";
  text += "endif()\n";
  if (profile.msvc_runtime) {
    text += "set(CMAKE_MSVC_RUNTIME_LIBRARY " +
            cmake_quoted(msvc_runtime_library(*profile.msvc_runtime)) + ")\n";
    // A library that asks for a CMake older than 3.15 would otherwise ignore the line above.
    text += "set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)\n";
  }
  if (profile.debug_info && profile.build_type == "Debug" && profile.compiler.stdlib == "msvc") {
    // In each object when it is wanted: a .pdb file would stay in the build folder, which goes.
    text += std::string("set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT \"") +
            (*profile.debug_info ? "Embedded" : "") + "\")\n";
    text += "set(CMAKE_POLICY_DEFAULT_CMP0141 NEW)\n";
    if (!*profile.debug_info) {
      // CMake's /RTC1 for a library that asks for CMake 4 (CMP0184), apart from the build type's
      // flags: the compiler refuses it beside /O2. This is for the projects of try_compile, which
      // the hook does not see; it does the same for the library.
      text += "set(CMAKE_MSVC_RUNTIME_CHECKS \"\")\n";
    }
    if (!*profile.debug_info) {
      // CMake's for this build type are /debug, which writes a .pdb file for each program, and the
      // incremental linking that goes with it.
      const std::string flag =
          profile.compiler.frontend == "msvc" ? "/INCREMENTAL:NO" : "-Xlinker /INCREMENTAL:NO";
      for (const char* kind : {"EXE", "SHARED", "MODULE"}) {
        text += "set(CMAKE_" + std::string(kind) + "_LINKER_FLAGS_DEBUG " + cmake_quoted(flag) +
                " CACHE STRING \"\")\n";
      }
    }
  }
  if (profile.debug_info == false && profile.build_type != "Release") {
    // In place of CMake's flags for the build type. A cache entry that is there before CMake makes
    // its own is kept.
    std::string flags;
    for (const std::string& flag : build_type_flags(profile)) {
      flags += (flags.empty() ? "" : " ") + flag;
    }
    std::vector<std::string_view> languages = {"C", "CXX"};
    if (profile.compiler.stdlib != "msvc") {
      languages.insert(languages.end(), {"OBJC", "OBJCXX", "ASM"});
    }
    const std::string_view ending = profile.build_type == "Debug" ? "DEBUG" : "RELWITHDEBINFO";
    for (const std::string_view language : languages) {
      text += "set(CMAKE_" + std::string(language) + "_FLAGS_" + std::string(ending) + " " +
              cmake_quoted(flags) + " CACHE STRING \"\")\n";
    }
  }
  if (profile.os == Os::windows) {
    // The resource compiler and the manifest tool are in the Windows SDK, which no search
    // reaches with PATH out of it. A target's compilers that are not Visual Studio's have none.
    const auto& environment = profile.compiler.environment;
    if (const auto bin = environment.find("WindowsSdkVerBinPath"); bin != environment.end()) {
      // With '/' as CMake wants it, whichever system this function runs on.
      std::string folder = bin->second;
      std::replace(folder.begin(), folder.end(), '\\', '/');
      if (!folder.ends_with('/')) {
        folder += '/';
      }
      folder += profile.arch == Arch::arm64 ? "arm64/" : "x64/";
      text += "set(CMAKE_RC_COMPILER " + cmake_quoted(folder + "rc.exe") + ")\n";
      text += "set(CMAKE_MT " + cmake_quoted(folder + "mt.exe") + ")\n";
    }
  }
  if (target == nullptr && profile.macos_deployment_target) {
    // A cache entry, as CMake's documentation asks: an ordinary variable can be dropped when
    // CMake creates its own cache entry of this name.
    const std::string set = "set(CMAKE_OSX_DEPLOYMENT_TARGET " +
                            cmake_quoted(*profile.macos_deployment_target) + " CACHE STRING \"\"";
    if (profile.debug_info) {
      text += set + " FORCE)\n"; // a dependency: what the project is built for
    } else {
      // A project may name an older macOS for its programs, in its CMake or in [cmake] options.
      text += "if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)\n  " + set + ")\nendif()\n";
    }
  }
  if (!profile.macos_architectures.empty()) {
    std::string list;
    for (const std::string& architecture : profile.macos_architectures) {
      list += (list.empty() ? "" : ";") + architecture;
    }
    text += "set(CMAKE_OSX_ARCHITECTURES " + cmake_quoted(list) + " CACHE STRING \"\" FORCE)\n";
  }
  if (target == nullptr && profile.os == Os::macos && !profile.compiler.sysroot.empty()) {
    // CMake 4 leaves CMAKE_OSX_SYSROOT empty; without it, Apple's compilers search /usr/local
    // and /Library/Frameworks on their own.
    text += "set(CMAKE_OSX_SYSROOT " + cmake_quoted(profile.compiler.sysroot.generic_string()) +
            " CACHE PATH \"\" FORCE)\n";
  }
  if (!profile.sanitizers.empty()) {
    const bool msvc = profile.compiler.frontend == "msvc";
    std::string flag = msvc ? "/fsanitize=" : "-fsanitize=";
    for (const std::string& sanitizer : sorted(profile.sanitizers)) {
      flag += (flag.ends_with('=') ? "" : ",") + sanitizer;
    }
    std::vector<std::string_view> variables = {"CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT"};
    if (!msvc) {
      // The compiler is also the link driver and needs the flag to add the runtime.
      variables.insert(variables.end(),
                       {"CMAKE_EXE_LINKER_FLAGS_INIT", "CMAKE_SHARED_LINKER_FLAGS_INIT",
                        "CMAKE_MODULE_LINKER_FLAGS_INIT"});
    }
    for (const std::string_view variable : variables) {
      text += "set(" + std::string(variable) + " " + cmake_quoted(flag) + ")\n";
    }
  }
  if (target != nullptr) {
    text += target_text(profile, *target);
  } else if (!chained.empty()) {
    // The project's own toolchain file (vcpkg's, Conan's, its own): everything it sets wins but
    // the compilers, which stores entries were built with, and the search restrictions below.
    text += internal::include_toolchain(chained);
    // A file that names mud's compiler by its bare name (Conan's names `cl`) means the same one.
    for (const auto& [language, path] : {std::pair{std::string_view("C"), &profile.compiler.cc},
                                         std::pair{std::string_view("CXX"), &profile.compiler.cxx}}) {
      std::string stem = path->stem().string();
      for (char& c : stem) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      const std::string variable = "CMAKE_" + std::string(language) + "_COMPILER";
      text += "if(NOT IS_ABSOLUTE \"${" + variable + "}\")\n";
      text += "  get_filename_component(_mud_compiler \"${" + variable + "}\" NAME_WE)\n";
      text += "  string(TOLOWER \"${_mud_compiler}\" _mud_compiler)\n";
      text += "  if(_mud_compiler STREQUAL " + cmake_quoted(stem) + ")\n";
      text += "    set(" + variable + " " + cmake_quoted(path->generic_string()) + ")\n";
      text += "  endif()\n";
      text += "endif()\n";
    }
    text += "if(NOT CMAKE_C_COMPILER STREQUAL " + cc + " OR NOT CMAKE_CXX_COMPILER STREQUAL " +
            cxx + ")\n";
    // "the toolchain file `<file>` sets the compiler to `<what it set>`, ...", the middle part
    // expanded by CMake.
    const std::string before =
        cmake_quoted("the toolchain file `" + chained.generic_string() + "` sets the compiler to `");
    const std::string after = cmake_quoted("`, and mud builds with `" +
                                           profile.compiler.cxx.generic_string() + "`");
    const std::string message = before + " \"${CMAKE_CXX_COMPILER}\" " + after;
    const std::string help = cmake_quoted(
        "\nremove the line that sets the compiler from that file, or choose mud's compiler "
        "with the CC and CXX environment variables\n");
    if (!error_file.empty()) {
      text += "  if(NOT CMAKE_IN_TRY_COMPILE)\n";
      text += "    file(WRITE \"${CMAKE_BINARY_DIR}/" + std::string(error_file) + "\" " + message +
              " " + help + ")\n";
      text += "  endif()\n";
    }
    text += "  message(FATAL_ERROR \"mud: \" " + message + ")\n";
    text += "endif()\n";
  }
  // Search restrictions (toolchain.md, "Search restrictions").
  text += "set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)\n";
  text += "set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)\n";
  text += "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)\n";
  text += "set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)\n";
  text += "set(CMAKE_IGNORE_PREFIX_PATH \"";
  for (const std::string_view folder : package_manager_folders) {
    text += (folder == package_manager_folders.front() ? "" : ";") + std::string(folder);
  }
  text += "\")\n";
  if (profile.os != Os::windows) {
    // CMake looks for the archiver and the other binary tools beside the compiler only, and a
    // compiler whose folder has none (a wrapper script, Homebrew's LLVM and GCC, GCC in
    // /usr/local) gets none. The archiver and ranlib are the ones the real compiler would use,
    // as detection found them; the other tools come from the build environment's PATH.
    if (!profile.compiler.ar.empty()) {
      text += "set(CMAKE_AR " + cmake_quoted(profile.compiler.ar.generic_string()) + ")\n";
    }
    if (!profile.compiler.ranlib.empty()) {
      text +=
          "set(CMAKE_RANLIB " + cmake_quoted(profile.compiler.ranlib.generic_string()) + ")\n";
    }
    text += "set(CMAKE_SYSTEM_PROGRAM_PATH \"/usr/bin;/bin\")\n";
  } else {
    // find_program searches the folders of Visual Studio's environment and, in the project's own
    // configure, of the user's PATH: a program run by the build brings no library into it. Read
    // from the environment, so that this file is the same whatever is on PATH.
    const std::string variable(names::env_program_path);
    text += "file(TO_CMAKE_PATH \"$ENV{" + variable + "}\" CMAKE_SYSTEM_PROGRAM_PATH)\n";
  }
  if (profile.os == Os::macos && (target == nullptr || target->system == "Darwin")) {
    text += "set(CMAKE_IGNORE_PATH "
            "\"/Library/Frameworks;$ENV{HOME}/Library/Frameworks;/opt/homebrew/Frameworks\")\n";
  }
  return text;
}

namespace {

// Windows, what every process mud starts gets besides `env` (toolchain.md, "Build
// environment"). Python before 3.15 reads and writes text in the ANSI code page unless told
// otherwise, where Linux and macOS read UTF-8: a generator script that reads a UTF-8 file failed
// on Windows only (glad's gl.xml, which starts with a byte-order mark). UTF-8 mode is what Python
// 3.15 does by default. And the folders the toolchain file gives find_program: those of `env`'s
// PATH (Visual Studio's, which has the Windows SDK's tools).
std::map<std::string, std::string> windows_additions(std::map<std::string, std::string> env) {
  env["PYTHONUTF8"] = "1";
  env[std::string(names::env_program_path)] = program_folders({env["PATH"]});
  return env;
}

} // namespace

std::map<std::string, std::string> build_environment() {
  if (internal::host_os() == Os::windows) {
    return windows_additions(internal::windows_base_environment());
  }
  std::map<std::string, std::string> environment;
  environment["PATH"] = std::string(internal::build_path);
  for (const std::string_view name :
       {"HOME", "USER", "LOGNAME", "TMPDIR", "TERM", "LANG", "LC_ALL", "LC_CTYPE"}) {
    if (auto value = get_env(name); value && !value->empty()) {
      environment.emplace(std::string(name), std::move(*value));
    }
  }
  return environment;
}

std::string user_program_folders([[maybe_unused]] const std::map<std::string, std::string>& env) {
#ifdef _WIN32
  const auto path = env.find("PATH");
  const std::string user = get_env("PATH").value_or("");
  return program_folders({path == env.end() ? std::string_view() : path->second, user});
#else
  return {};
#endif
}

void add_user_programs(std::map<std::string, std::string>& env) {
  if (std::string folders = user_program_folders(env); !folders.empty()) {
    env[std::string(names::env_program_path)] = std::move(folders);
  }
}

void add_git([[maybe_unused]] std::map<std::string, std::string>& env) {
#ifdef _WIN32
  if (const std::filesystem::path git = git_folder(); !git.empty()) {
    std::string& folders = env[std::string(names::env_program_path)];
    folders = program_folders({folders, git.string()});
  }
#endif
}

std::map<std::string, std::string> open_environment(const Compiler& compiler, const Tools& tools) {
  std::map<std::string, std::string> env = inherited_environment();
  const bool windows = internal::host_os() == Os::windows;
  // Windows names variables without regard to case ("Path").
  const auto key_of = [&](std::string_view name) {
    const auto same = [&](std::string_view key) {
      return std::ranges::equal(key, name, [&](char a, char b) {
        return windows ? std::tolower(static_cast<unsigned char>(a)) ==
                             std::tolower(static_cast<unsigned char>(b))
                       : a == b;
      });
    };
    for (const auto& [key, value] : env) {
      if (same(key)) return key;
    }
    return std::string(name);
  };
  const auto set_unless = [&](std::string_view name, const std::string& value) {
    if (std::string& now = env[key_of(name)]; now.empty()) now = value;
  };
  const std::string separator = windows ? ";" : ":";
  const std::string path = key_of("PATH");
  // A target's compilers that are none of Visual Studio's need nothing of it.
  if (windows && !compiler.environment.empty() &&
      !(compiler.target && compiler.target->user_path)) {
    for (const auto& [name, value] : compiler.environment) {
      const std::string key = key_of(name);
      if (key == path) {
        env[path] = value + (env[path].empty() ? "" : separator + env[path]);
      } else if (key == "INCLUDE" || key == "LIB" || key == "LIBPATH") {
        env[key] = value;
      } else {
        set_unless(name, value);
      }
    }
    if (!compiler.target) { // whose toolchain file names them
      set_unless("CC", compiler.cc.string());
      set_unless("CXX", compiler.cxx.string());
    }
  }
  for (const fs::path& tool : {tools.ninja, tools.cmake}) {
    const std::string folder = tool.parent_path().string();
    if (!folder.empty()) env[path] += (env[path].empty() ? "" : separator) + folder;
  }
  set_unless("CMAKE_POLICY_VERSION_MINIMUM", "3.5");
  return env;
}

std::map<std::string, std::string> nested_cmake_environment(const fs::path& toolchain_file,
                                                            const fs::path& ninja) {
  return {{"CMAKE_GENERATOR", "Ninja"},
          {"CMAKE_TOOLCHAIN_FILE", toolchain_file.generic_string()},
          {std::string(names::env_ninja), ninja.generic_string()}};
}

std::map<std::string, std::string> build_environment(const Compiler& compiler) {
  if (internal::host_os() == Os::windows && !compiler.environment.empty()) {
    auto environment = windows_additions(compiler.environment);
    if (compiler.target && compiler.target->user_path) {
      // For the programs its compilers start by name. What find_program searches stays as it is.
      environment["PATH"] += ";" + get_env("PATH").value_or("");
    }
    return environment;
  }
  return build_environment();
}

namespace {

// Windows: a variable of the compiler's environment, or empty.
std::string environment_value(const Compiler& compiler, std::string_view name) {
  const auto it = compiler.environment.find(std::string(name));
  return it == compiler.environment.end() ? std::string() : it->second;
}

// Adds `path`, links resolved, to `roots` unless it is empty, a drive's root, or there already.
void add_root(std::vector<fs::path>& roots, const fs::path& path) {
  if (path.empty()) {
    return;
  }
  const fs::path resolved = resolve_path(path);
  if (resolved.empty() || resolved == resolved.root_path() ||
      std::find(roots.begin(), roots.end(), resolved) != roots.end()) {
    return;
  }
  roots.push_back(resolved);
}

bool under_any(const fs::path& path, const std::vector<fs::path>& roots) {
  return std::any_of(roots.begin(), roots.end(),
                     [&](const fs::path& root) { return is_inside(path, root); });
}

} // namespace

std::vector<fs::path> internal::platform_roots_for(Os os, const Compiler& compiler) {
  if (os == Os::windows) {
    // The Windows SDK, the system folder, Visual Studio's DIA SDK, and every folder the compiler's
    // environment makes it search (INCLUDE, LIB, LIBPATH) that is not the compiler's own.
    const std::vector<fs::path> own = compiler_roots_for(os, compiler);
    std::vector<fs::path> roots;
    add_root(roots, environment_value(compiler, "WindowsSdkDir"));
    add_root(roots, environment_value(compiler, "SystemRoot"));
    add_root(roots, dia_sdk(compiler));
    for (const std::string_view variable : {"INCLUDE", "LIB", "LIBPATH"}) {
      const std::string list = environment_value(compiler, variable);
      std::size_t begin = 0;
      while (begin < list.size()) {
        const std::size_t end = std::min(list.find(';', begin), list.size());
        const fs::path folder = list.substr(begin, end - begin);
        if (!folder.empty() && !under_any(resolve_path(folder), own) &&
            !under_any(resolve_path(folder), roots)) {
          add_root(roots, folder);
        }
        begin = end + 1;
      }
    }
    return roots;
  }
  if (os == Os::macos) {
    if (compiler.sysroot.empty()) {
      return {};
    }
    return {resolve_path(compiler.sysroot)};
  }
  if (os == Os::linux_os) {
    return {"/usr", "/lib", "/lib32", "/lib64"};
  }
  return {};
}

std::vector<fs::path> internal::compiler_roots_for(Os os, const Compiler& compiler) {
  if (os == Os::windows) {
    // MSVC's toolset folder and the runtime it redistributes (InstallRequiredSystemLibraries
    // caches it as MSVC_REDIST_DIR), and for another compiler (clang-cl) the folder above its
    // bin.
    std::vector<fs::path> roots;
    add_root(roots, environment_value(compiler, "VCToolsInstallDir"));
    add_root(roots, environment_value(compiler, "VCToolsRedistDir"));
    for (const fs::path* path : {&compiler.cc, &compiler.cxx}) {
      if (!path->empty() && !under_any(resolve_path(*path), roots)) {
        add_root(roots, resolve_path(*path).parent_path().parent_path());
      }
    }
    return roots;
  }
  const std::vector<fs::path> platform = platform_roots_for(os, compiler);
  std::vector<fs::path> roots;
  for (const fs::path* path : {&compiler.cc, &compiler.cxx}) {
    if (path->empty()) {
      continue;
    }
    const fs::path resolved = resolve_path(*path);
    const fs::path root = resolved.parent_path().parent_path();
    if (root.empty() || root == root.root_path()) {
      continue;
    }
    if (is_disallowed_compiler_root(root, platform)) {
      continue;
    }
    if (std::find(roots.begin(), roots.end(), root) == roots.end()) {
      roots.push_back(root);
    }
  }
  // The folders the compilers search by themselves, but not a prefix's include folder (as
  // /usr/local/include, which Apple's Clang lists), its multiarch folder, nor the SDK's: what is
  // there is not the compiler's. GCC in /usr/local has its own headers below
  // /usr/local/lib/gcc and /usr/local/include/c++, an ignored prefix.
  const auto general = [&](const fs::path& include) {
    return include.filename() == "include" &&
           is_disallowed_compiler_root(include.parent_path(), platform);
  };
  for (const fs::path& listed : compiler.include_dirs) {
    const fs::path folder = resolve_path(listed);
    if (folder.empty() || folder == folder.root_path() || general(folder) ||
        (general(folder.parent_path()) &&
         folder.filename().string().find("-linux-") != std::string::npos) ||
        (!compiler.sysroot.empty() && under_any(folder, {resolve_path(compiler.sysroot)})) ||
        under_any(folder, roots)) {
      continue;
    }
    roots.push_back(folder);
    // Nix keeps the kernel's headers in a package of their own, to which the folders of glibc's
    // (include/linux, include/asm) are links.
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      std::error_code ignored;
      if (it->is_symlink(ignored) && it->is_directory(ignored)) {
        const fs::path linked = resolve_path(it->path());
        if (!under_any(linked, roots) && !under_any(linked, platform)) {
          roots.push_back(linked);
        }
      }
    }
  }
  return roots;
}

fs::path dia_sdk(const Compiler& compiler) {
  // vcvarsall.bat names the install, and puts the SDK's folders in no variable.
  const std::string studio = environment_value(compiler, "VSINSTALLDIR");
  return studio.empty() ? fs::path() : fs::path(studio) / "DIA SDK";
}

std::vector<fs::path> compiler_roots(const Compiler& compiler) {
  return internal::compiler_roots_for(internal::host_os(), compiler);
}

std::vector<fs::path> platform_roots(const Compiler& compiler) {
  if (compiler.target && compiler.target->foreign) {
    return compiler.target->platform;
  }
  return internal::platform_roots_for(internal::host_os(), compiler);
}

} // namespace mud

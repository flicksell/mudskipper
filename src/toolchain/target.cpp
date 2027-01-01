// What a project's toolchain file says it builds for, asked of CMake itself (toolchain.md, "A
// toolchain file that names a target").
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "nlohmann/json.hpp"
#include "toolchain/internal.hpp"
#include "util/cmake_text.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/signs.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// Read by project(NONE), before any compiler is looked for: a package manager's toolchain file
// goes no further. `@...@` are filled in by probe_files.
constexpr std::string_view probe_toolchain = R"cmake(
if(NOT DEFINED MUD_READ)
  # CMake reads this file again with the system it settled on, which the file did not say.
  set(MUD_READ TRUE)
  set(MUD_SYSTEM "${CMAKE_SYSTEM_NAME}")
  set(MUD_VERSION "${CMAKE_SYSTEM_VERSION}")
  set(MUD_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
  set(MUD_CC "${CMAKE_C_COMPILER}")
  set(MUD_CXX "${CMAKE_CXX_COMPILER}")
  set(MUD_ARCHITECTURES "${CMAKE_OSX_ARCHITECTURES}")
endif()
if(MUD_SYSTEM MATCHES "@OWN_SYSTEM@")
  if("${MUD_CC}${MUD_CXX}" STREQUAL "")
@OWN_COMPILERS@  endif()
@OWN_SDK@endif()
)cmake";

constexpr std::string_view probe_project = R"cmake(cmake_minimum_required(VERSION 3.20)
project(mud_target NONE)
set(report "${CMAKE_BINARY_DIR}/target.txt")
file(WRITE "${report}" "")
function(say name value) # a macro would read a value's backslashes again
  string(REPLACE "\n" " " text "${value}")
  file(APPEND "${report}" "${name}=${text}\n")
endfunction()
set(target FALSE)
if(NOT MUD_SYSTEM STREQUAL "")
  set(target TRUE)
endif()
if(NOT MUD_ARCHITECTURES STREQUAL "" AND NOT MUD_ARCHITECTURES STREQUAL "@HOST_ARCH@")
  set(target TRUE)
endif()
foreach(pair "MUD_CC|@CC@" "MUD_CXX|@CXX@")
  string(REPLACE "|" ";" pair "${pair}")
  list(GET pair 0 variable)
  list(GET pair 1 own)
  set(named "${${variable}}")
  if(CMAKE_HOST_WIN32) # where a path is the same in any case and with either slash
    string(REPLACE "\\" "/" named "${named}")
    string(TOLOWER "${named}" named)
    string(TOLOWER "${own}" own)
  endif()
  if(named STREQUAL "" OR named STREQUAL own)
    continue()
  endif()
  # A bare name that is the one of mud's compiler means that one.
  get_filename_component(own "${own}" NAME_WE)
  get_filename_component(stem "${named}" NAME_WE)
  string(TOLOWER "${own}" own)
  string(TOLOWER "${stem}" stem)
  if(IS_ABSOLUTE "${named}" OR NOT stem STREQUAL own)
    set(target TRUE)
  endif()
endforeach()
say(named-system "${MUD_SYSTEM}")
say(named-processor "${MUD_PROCESSOR}")
say(named-cc "${MUD_CC}")
say(named-cxx "${MUD_CXX}")
say(processor "${CMAKE_SYSTEM_PROCESSOR}")
say(target ${target})
if(NOT target OR NOT "@NAMES_ONLY@" STREQUAL "")
  return()
endif()

enable_language(C)
enable_language(CXX)
say(system "${CMAKE_SYSTEM_NAME}")
say(version "${MUD_VERSION}")
say(pointer "${CMAKE_SIZEOF_VOID_P}")
say(architectures "${CMAKE_OSX_ARCHITECTURES}")
say(sysroot "${CMAKE_SYSROOT}")
say(osx-sysroot "${CMAKE_OSX_SYSROOT}")
say(osx-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}")
say(emulator "${CMAKE_CROSSCOMPILING_EMULATOR}")
if(DEFINED CMAKE_EXECUTABLE_SUFFIX_CXX) # which wins in a program linked as C++
  say(suffix "${CMAKE_EXECUTABLE_SUFFIX_CXX}")
else()
  say(suffix "${CMAKE_EXECUTABLE_SUFFIX}")
endif()
say(link-flags "${CMAKE_EXE_LINKER_FLAGS}")
say(architecture "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
foreach(property COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES LINK_OPTIONS)
  get_directory_property(value ${property})
  say(${property} "${value}")
endforeach()
get_property(shared GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS)
say(shared "${shared}")
set(roots "${CMAKE_SYSROOT}" ${CMAKE_FIND_ROOT_PATH})
if(IS_ABSOLUTE "${CMAKE_OSX_SYSROOT}")
  list(APPEND roots "${CMAKE_OSX_SYSROOT}")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/macros.C" "")
file(WRITE "${CMAKE_BINARY_DIR}/macros.CXX"
  "#if __has_include(<cstddef>)\n#include <cstddef>\n#endif\n")
foreach(language C CXX)
  foreach(fact COMPILER COMPILER_ID COMPILER_VERSION COMPILER_FRONTEND_VARIANT COMPILER_TARGET
      SIMULATE_ID LIBRARY_ARCHITECTURE FLAGS IMPLICIT_INCLUDE_DIRECTORIES)
    say(${language}-${fact} "${CMAKE_${language}_${fact}}")
  endforeach()
  list(APPEND roots ${CMAKE_${language}_IMPLICIT_INCLUDE_DIRECTORIES}
    ${CMAKE_${language}_IMPLICIT_LINK_DIRECTORIES})
  execute_process(COMMAND "${CMAKE_${language}_COMPILER}" --version
    OUTPUT_FILE "${CMAKE_BINARY_DIR}/version-${language}.txt" ERROR_QUIET)
  if(CMAKE_${language}_COMPILER_ID STREQUAL "MSVC" OR
      CMAKE_${language}_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    continue() # mud asks these itself
  endif()
  # The macros it predefines with the target's flags.
  separate_arguments(flags NATIVE_COMMAND "${CMAKE_${language}_FLAGS}")
  if(CMAKE_${language}_COMPILER_TARGET AND CMAKE_${language}_COMPILE_OPTIONS_TARGET)
    list(APPEND flags
      "${CMAKE_${language}_COMPILE_OPTIONS_TARGET}${CMAKE_${language}_COMPILER_TARGET}")
  endif()
  if(CMAKE_SYSROOT AND CMAKE_${language}_COMPILE_OPTIONS_SYSROOT)
    list(APPEND flags "${CMAKE_${language}_COMPILE_OPTIONS_SYSROOT}${CMAKE_SYSROOT}")
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    foreach(architecture IN LISTS CMAKE_OSX_ARCHITECTURES)
      list(APPEND flags -arch "${architecture}")
    endforeach()
    if(IS_ABSOLUTE "${CMAKE_OSX_SYSROOT}")
      list(APPEND flags -isysroot "${CMAKE_OSX_SYSROOT}")
    endif()
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      list(APPEND flags "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    endif()
  endif()
  set(kind c)
  if(language STREQUAL "CXX")
    set(kind c++)
  endif()
  execute_process(COMMAND "${CMAKE_${language}_COMPILER}" ${CMAKE_${language}_COMPILER_ARG1}
    ${flags} -x ${kind} -dM -E "${CMAKE_BINARY_DIR}/macros.${language}"
    OUTPUT_FILE "${CMAKE_BINARY_DIR}/macros-${language}.txt" ERROR_QUIET)
  if(language STREQUAL "C")
    execute_process(COMMAND "${CMAKE_C_COMPILER}" ${CMAKE_C_COMPILER_ARG1} ${flags} -dumpmachine
      OUTPUT_VARIABLE triple OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    say(triple "${triple}")
  endif()
endforeach()
say(roots "${roots}")
# For a build system other than CMake: the tools beside the compiler, and the flags of a build,
# which are read from the commands CMake writes for these three.
foreach(tool AR RANLIB NM STRIP OBJCOPY OBJDUMP READELF LINKER)
  say(tool-${tool} "${CMAKE_${tool}}")
endforeach()
foreach(type DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  say(C_${type} "${CMAKE_C_FLAGS_${type}}")
  say(CXX_${type} "${CMAKE_CXX_FLAGS_${type}}")
endforeach()
say(byte-order "${CMAKE_C_BYTE_ORDER}")
set(CMAKE_BUILD_TYPE "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_LINK_DEPENDS_USE_LINKER FALSE) # which names a file of this build
file(WRITE "${CMAKE_BINARY_DIR}/flags.c" "")
file(WRITE "${CMAKE_BINARY_DIR}/flags.cxx" "")
add_library(mud_flags OBJECT "${CMAKE_BINARY_DIR}/flags.c" "${CMAKE_BINARY_DIR}/flags.cxx")
add_executable(mud_program "${CMAKE_BINARY_DIR}/flags.c")
if(shared)
  add_library(mud_library SHARED "${CMAKE_BINARY_DIR}/flags.c")
endif()
say(done TRUE)
)cmake";

std::string filled(std::string_view text, const std::map<std::string, std::string>& values) {
  std::string out(text);
  for (const auto& [name, value] : values) {
    const std::string mark = "@" + name + "@";
    for (std::size_t at = out.find(mark); at != std::string::npos;
         at = out.find(mark, at + value.size())) {
      out.replace(at, mark.size(), value);
    }
  }
  return out;
}

std::map<std::string, std::string> report_lines(std::string_view report) {
  std::map<std::string, std::string> out;
  while (!report.empty()) {
    const std::size_t end = std::min(report.find('\n'), report.size());
    std::string_view line = report.substr(0, end);
    report.remove_prefix(std::min(end + 1, report.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (const std::size_t equals = line.find('='); equals != std::string_view::npos) {
      out[std::string(line.substr(0, equals))] = line.substr(equals + 1);
    }
  }
  return out;
}

std::vector<std::string> list_items(std::string_view list) {
  std::vector<std::string> out;
  while (!list.empty()) {
    const std::size_t end = std::min(list.find(';'), list.size());
    if (end > 0) {
      out.emplace_back(list.substr(0, end));
    }
    list.remove_prefix(std::min(end + 1, list.size()));
  }
  return out;
}

// The words of a command line or of a list of flags, as the shell of `windows` or another reads it.
std::vector<std::string> shell_words(std::string_view text, bool windows) {
  std::vector<std::string> out;
  std::string word;
  bool open = false; // a word has begun, perhaps an empty one
  char quote = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    if (c == '\\' && quote != '\'' && next != '\0' &&
        (windows ? next == '"' : quote == 0 || next == '"' || next == '\\' || next == '$')) {
      word += next;
      open = true;
      ++i;
    } else if (quote != 0 ? c == quote : c == '"' || (c == '\'' && !windows)) {
      quote = quote == 0 ? c : '\0';
      open = true;
    } else if (quote == 0 && std::isspace(static_cast<unsigned char>(c)) != 0) {
      if (open) {
        out.push_back(std::move(word));
      }
      word.clear();
      open = false;
    } else {
      word += c;
      open = true;
    }
  }
  if (open) {
    out.push_back(std::move(word));
  }
  return out;
}

// Of `commands`, a compile_commands.json, what the compile of `source` gives its compiler besides the
// files: all that follows `compiler`.
std::vector<std::string> compile_flags(const std::string& commands, std::string_view source,
                                       const fs::path& compiler, bool windows) {
  const nlohmann::json json = nlohmann::json::parse(commands, nullptr, false);
  if (!json.is_array()) {
    return {};
  }
  for (const nlohmann::json& entry : json) {
    if (!entry.is_object() ||
        fs::path(entry.value("file", std::string())).filename().string() != source) {
      continue;
    }
    const std::vector<std::string> words =
        shell_words(entry.value("command", std::string()), windows);
    // Before it stands a launcher, if the file sets one.
    const auto begin = std::ranges::find_if(words, [&](const std::string& word) {
      return fs::path(word).lexically_normal() == compiler.lexically_normal();
    });
    std::vector<std::string> flags;
    for (auto word = begin == words.end() ? begin : begin + 1; word != words.end(); ++word) {
      if (*word == "-o" || *word == "-c" || *word == "/c") {
        ++word; // and the file it names
        if (word == words.end()) break;
      } else if (*word != "--" && !word->starts_with("/Fo") && !word->starts_with("/Fd") &&
                 *word != "/FS" && *word != "-FS") {
        flags.push_back(*word);
      }
    }
    return flags;
  }
  return {};
}

// The linker's flags of `target` in `ninja`, a build.ninja.
std::vector<std::string> ninja_link_flags(std::string_view ninja, std::string_view target,
                                          bool windows) {
  constexpr std::string_view variable = "\n  LINK_FLAGS = ";
  // The target's own edge, whose rule names it: `build libmud_library.so: C_SHARED_LIBRARY_LINKER__...`.
  const std::size_t rule = ninja.find("_LINKER__" + std::string(target) + "_");
  const std::size_t end = ninja.find("\n\n", rule);
  const std::size_t at = ninja.find(variable, rule);
  if (rule == std::string_view::npos || at == std::string_view::npos || at > end) {
    return {};
  }
  const std::size_t begin = at + variable.size();
  std::string text;
  for (std::size_t i = begin; i < ninja.size() && ninja[i] != '\n'; ++i) {
    if (ninja[i] == '$' && i + 1 < ninja.size()) {
      ++i; // Ninja's own quoting: `$$`, `$ `, `$:`
    }
    text += ninja[i];
  }
  std::vector<std::string> flags = shell_words(text, windows);
  std::erase_if(flags, [](const std::string& flag) { // what is linked, which others say themselves
    return flag == "-shared" || flag == "-dynamiclib" || flag == "-bundle" ||
           flag.starts_with("-Wl,--dependency-file");
  });
  return flags;
}

std::string_view cmake_name(Os os) {
  return os == Os::macos ? "Darwin" : os == Os::windows ? "Windows" : "Linux";
}

// `processor`, as Visual Studio or Windows names it, in mud's words: "arm64", "x86_64", "x86".
std::string processor_named(const std::string& processor) {
  const std::string target = internal::msvc_target(processor);
  return target.empty() ? processor : target == "x64" ? "x86_64" : target;
}

// The processor a compiler that predefines `macros` compiles for, in mud's words, or empty.
std::string processor_in(std::string_view macros) {
  for (const auto& [macro, name] :
       {std::pair{"__aarch64__", "arm64"}, std::pair{"_M_ARM64", "arm64"},
        std::pair{"__x86_64__", "x86_64"}, std::pair{"_M_X64", "x86_64"},
        std::pair{"__wasm64__", "wasm64"}, std::pair{"__wasm32__", "wasm32"},
        std::pair{"__arm__", "arm"}, std::pair{"__i386__", "x86"}}) {
    if (macros.find("#define " + std::string(macro) + " ") != std::string_view::npos) {
      return name;
    }
  }
  return {};
}

// A folder that is no part of a target's platform on any machine: the machine's own.
bool machine_folder(const fs::path& path) {
  if (path == path.root_path()) { // of a drive too
    return true;
  }
  static const std::set<std::string> folders = {
      "/",          "/usr",           "/lib",           "/lib32",        "/lib64",
      "/usr/lib",   "/usr/lib32",     "/usr/lib64",     "/usr/include",
      "/usr/local/lib", "/usr/local/include"};
  std::string text = path.lexically_normal().generic_string();
  while (text.size() > 1 && text.ends_with('/')) {
    text.pop_back();
  }
  return folders.contains(text) ||
         std::ranges::find(package_manager_folders, text) != package_manager_folders.end();
}

// The files CMake's File API lists as read, without its own and those in `scratch`.
std::vector<fs::path> files_read(const fs::path& build, const fs::path& scratch) {
  std::vector<fs::path> out;
  std::error_code error;
  for (fs::directory_iterator it(build / ".cmake" / "api" / "v1" / "reply", error), end;
       !error && it != end; it.increment(error)) {
    if (!it->path().filename().string().starts_with("cmakeFiles-v1")) {
      continue;
    }
    const nlohmann::json json =
        nlohmann::json::parse(read_file(it->path()).value_or(""), nullptr, false);
    if (!json.is_object() || !json.contains("inputs") || !json["inputs"].is_array()) {
      continue;
    }
    for (const nlohmann::json& input : json["inputs"]) {
      if (!input.is_object() || input.value("isCMake", false) || input.value("isGenerated", false)) {
        continue;
      }
      const fs::path path = fs::path(input.value("path", std::string())).lexically_normal();
      if (path.is_absolute() && !is_inside(path, scratch) &&
          std::ranges::find(out, path) == out.end()) {
        out.push_back(path);
      }
    }
  }
  return out;
}

// CMake's first error, on one line: what follows its place in the file.
std::string first_error(const std::string& output) {
  const std::size_t at = output.find(signs::cmake_error);
  if (at == std::string::npos) {
    return {};
  }
  std::string text;
  std::size_t line = output.find('\n', at);
  while (line != std::string::npos && text.size() < 300) {
    const std::size_t next = output.find('\n', line + 1);
    std::string one = output.substr(line + 1, next == std::string::npos ? next : next - line - 1);
    const std::size_t begin = one.find_first_not_of(" \t\r");
    one = begin == std::string::npos ? std::string() : one.substr(begin);
    while (!one.empty() && std::isspace(static_cast<unsigned char>(one.back()))) one.pop_back();
    if (one.empty() && !text.empty()) {
      break;
    }
    text += (text.empty() || one.empty() ? "" : " ") + one;
    line = next;
  }
  return text;
}

} // namespace

std::set<std::string> internal::environment_names(std::string_view text) {
  static const std::set<std::string> given = {"PATH", "HOME", "USER", "LOGNAME", "TMPDIR",
                                              "TERM", "LANG", "LC_ALL", "LC_CTYPE", "DESTDIR"};
  std::set<std::string> names;
  constexpr std::string_view mark = "ENV{";
  for (std::size_t at = text.find(mark); at != std::string_view::npos;
       at = text.find(mark, at + 1)) {
    const std::size_t begin = at + mark.size();
    std::size_t end = begin;
    while (end < text.size() &&
           (std::isalnum(static_cast<unsigned char>(text[end])) != 0 || text[end] == '_')) {
      ++end;
    }
    if (end == begin || end >= text.size() || text[end] != '}') {
      continue;
    }
    std::string name(text.substr(begin, end - begin));
    const bool searching = name.starts_with("CMAKE_") || name.starts_with("MUD_") ||
                           name.starts_with("PKG_CONFIG") || name.starts_with("LD_") ||
                           name.starts_with("DYLD_");
    if (!searching && !given.contains(name)) {
      names.insert(std::move(name));
    }
  }
  return names;
}

bool internal::mentions(std::string_view text, std::string_view name) {
  const auto word = [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
  };
  for (std::size_t at = text.find(name); !name.empty() && at != std::string_view::npos;
       at = text.find(name, at + 1)) {
    const std::size_t end = at + name.size();
    if ((at == 0 || !word(text[at - 1])) && (end == text.size() || !word(text[end]))) {
      return true;
    }
  }
  return false;
}

ToolchainTarget internal::parse_target(std::string_view report, std::string_view macros, Os os,
                              Arch arch) {
  std::map<std::string, std::string> said = report_lines(report);
  ToolchainTarget target;
  target.system = said["system"];
  const std::string by_macros = processor_in(macros);
  const std::string processor = !by_macros.empty()            ? by_macros
                                : said["architecture"].empty() ? said["processor"]
                                                               : processor_named(said["architecture"]);
  target.name = target.system == "Darwin" ? "macOS" : target.system;
  if (!processor.empty()) {
    target.name += " " + processor;
  }
  // A Mac's SDK is for both processors, and Linux on x86-64 runs and compiles for x86 out of the
  // same /usr.
  const bool same_system = target.system == cmake_name(os);
  const bool same_processor =
      processor == to_string(arch) || (arch == Arch::x86_64 && processor == "x86");
  target.foreign = !same_system ||
                   (os != Os::macos && (!same_processor || !said["sysroot"].empty()));
  if (target.foreign) {
    for (const std::string& root : list_items(said["roots"])) {
      const fs::path path = fs::path(root).lexically_normal();
      if (path.has_root_directory() && !machine_folder(path) &&
          std::ranges::find(target.platform, path) == target.platform.end()) {
        target.platform.push_back(path);
      }
    }
  }
  target.shared_libraries = said["shared"] == "TRUE";
  TargetCommands& commands = target.commands;
  commands.crosses = target.foreign || !same_system || processor != to_string(arch);
  commands.processor = processor;
  commands.processors = std::max<std::size_t>(1, list_items(said["architectures"]).size());
  commands.big_endian = said["byte-order"] == "BIG_ENDIAN";
  commands.triple = internal::canonical_triple(said["triple"], processor);
  for (const char* tool :
       {"AR", "RANLIB", "NM", "STRIP", "OBJCOPY", "OBJDUMP", "READELF", "LINKER"}) {
    // CMake writes `<variable>-NOTFOUND` for one that is not there.
    if (const std::string& path = said["tool-" + std::string(tool)];
        !path.empty() && !path.ends_with("-NOTFOUND")) {
      commands.tools[tool] = path;
    }
  }
  for (const char* type : {"DEBUG", "RELEASE", "RELWITHDEBINFO", "MINSIZEREL"}) {
    for (const char* language : {"C_", "CXX_"}) {
      const std::string name = std::string(language) + type;
      commands.build_types[name] = shell_words(said[name], os == Os::windows);
    }
  }
  const bool names_compiler = !said["named-cc"].empty() || !said["named-cxx"].empty();
  target.own_compiler = !names_compiler && (said["named-system"].empty() ||
                                            (os == Os::macos && target.system == "Darwin") ||
                                            (os == Os::windows && target.system == "Windows"));
  const auto bare = [](const std::string& compiler) {
    return !compiler.empty() && compiler.find_first_of("/\\;") == std::string::npos;
  };
  target.resolve_cc = bare(said["named-cc"]);
  target.resolve_cxx = bare(said["named-cxx"]);
  target.emulator = list_items(said["emulator"]);
  target.suffix = said["suffix"];
  // What the rest of the key does not hold. The folders found from these are not in it: they
  // say where.
  for (const char* fact :
       {"system", "processor", "version", "pointer", "architectures", "sysroot", "osx-sysroot",
        "osx-deployment-target", "link-flags", "COMPILE_OPTIONS", "COMPILE_DEFINITIONS",
        "INCLUDE_DIRECTORIES", "LINK_OPTIONS", "C-FLAGS", "CXX-FLAGS", "C-COMPILER_TARGET",
        "CXX-COMPILER_TARGET", "C-LIBRARY_ARCHITECTURE", "CXX-LIBRARY_ARCHITECTURE"}) {
    if (std::string& value = said[fact]; !value.empty()) {
      target.facts[fact] = std::move(value);
    }
  }
  return target;
}

std::string internal::canonical_triple(std::string triple, std::string_view processor) {
  // Many a config.sub knows no `arm64`, which Apple's compiler says.
  if (triple.starts_with("arm64-apple-")) {
    triple.replace(0, 5, "aarch64");
  }
  // `gcc -m32` still says what it was built for.
  if (processor == "x86" && triple.starts_with("x86_64-")) {
    triple.replace(0, 6, "i686");
  }
  return triple;
}

nlohmann::json internal::target_json(const ToolchainTarget& target) {
  // The files by what is in them: a copy of the project elsewhere has the same target.
  std::vector<std::string> files;
  for (const auto& [path, hash] : target.files) {
    files.push_back(hash);
  }
  std::sort(files.begin(), files.end());
  return {{"facts", target.facts},
          {"files", files},
          {"environment", target.environment},
          {"options", target.options}};
}

std::string system_of(const ToolchainTarget& target) {
  if (target.system == "Darwin") {
    return "macos";
  }
  std::string name = target.system;
  for (char& c : name) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return name;
}

Result<std::optional<Compiler>> target_compiler(const fs::path& file,
                                                const std::map<std::string, std::string>& options,
                                                const Compiler* host, const Tools& tools) {
  const Os os = internal::host_os();
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
#ifdef _WIN32
  const int pid = _getpid();
#else
  const int pid = getpid();
#endif
  struct Scratch {
    fs::path dir;
    ~Scratch() { (void)remove_tree(dir); }
  } scratch{*home / "build" / ("target-" + std::to_string(pid))};
  (void)remove_tree(scratch.dir);
  const fs::path build = scratch.dir / "build";

  std::map<std::string, std::string> values = {
      {"HOST_ARCH", std::string(to_string(internal::host_arch()))},
      {"CC", host == nullptr ? "" : host->cc.generic_string()},
      {"CXX", host == nullptr ? "" : host->cxx.generic_string()},
      {"NAMES_ONLY", ""},
      {"OWN_SYSTEM", os == Os::macos ? "^(Darwin)?$" : "^$"},
      {"OWN_COMPILERS", ""},
      {"OWN_SDK", ""},
  };
  if (host != nullptr) {
    values["OWN_COMPILERS"] =
        "    set(CMAKE_C_COMPILER " + cmake_quoted(host->cc.generic_string()) + ")\n" +
        "    set(CMAKE_CXX_COMPILER " + cmake_quoted(host->cxx.generic_string()) + ")\n";
    if (os == Os::macos) {
      values["OWN_SDK"] = "  if(NOT CMAKE_OSX_SYSROOT)\n    set(CMAKE_OSX_SYSROOT " +
                          cmake_quoted(host->sysroot.generic_string()) +
                          " CACHE PATH \"\" FORCE)\n  endif()\n";
      if (const auto version = internal::deployment_target()) {
        values["OWN_SDK"] += "  if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)\n"
                             "    set(CMAKE_OSX_DEPLOYMENT_TARGET " +
                             cmake_quoted(*version) + " CACHE STRING \"\" FORCE)\n  endif()\n";
      }
    }
  }
  // Which variables and options the file mentions is known of itself at once, and of what it
  // includes once CMake has read it: then it is read again with those as well.
  std::string text = read_file(file).value_or("");
  std::vector<fs::path> files = {file};
  std::map<std::string, std::string> environment;
  std::map<std::string, std::string> given;
  std::string output;
  int exit_code = 0;
  // With `names_only`, no further than what the file names, which needs no compiler.
  const auto ask = [&](bool names_only,
                       const std::map<std::string, std::string>& base) -> Result<void> {
    values["NAMES_ONLY"] = names_only ? "TRUE" : "";
    if (auto written = write_file(scratch.dir / "CMakeLists.txt", filled(probe_project, values));
        !written) {
      return std::unexpected(written.error());
    }
    for (bool again = true; again;) {
      environment.clear();
      given.clear();
      for (const std::string& name : internal::environment_names(text)) {
        if (const auto value = get_env(name); value && !value->empty()) {
          environment[name] = *value;
        }
      }
      std::string wrapper;
      for (const auto& [name, value] : options) {
        if (internal::mentions(text, name)) {
          given[name] = value;
          wrapper += "set(" + name + " " + cmake_quoted(value) + " CACHE STRING \"\")\n";
        }
      }
      wrapper += "include(" + cmake_quoted(file.generic_string()) + ")\n";
      wrapper += filled(probe_toolchain, values);
      if (os == Os::macos) {
        wrapper += internal::apple_cache_entries;
      }
      (void)remove_tree(build);
      for (const auto& [path, content] :
           {std::pair{scratch.dir / "toolchain.cmake", wrapper},
            std::pair{build / ".cmake" / "api" / "v1" / "query" / "cmakeFiles-v1", std::string()}}) {
        if (auto written = write_file(path, content); !written) {
          return std::unexpected(written.error());
        }
      }
      Command configure;
      configure.program = tools.cmake;
      configure.base_env = base;
      for (const auto& [name, value] : environment) {
        configure.base_env->insert_or_assign(name, value);
      }
      // A compiler the file names without its folder is where the user's shell finds it.
      (*configure.base_env)["PATH"] +=
          (os == Os::windows ? ";" : ":") + get_env("PATH").value_or("");
      configure.args = {"-S", scratch.dir.generic_string(), "-B", build.generic_string(),
                        "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + tools.ninja.generic_string(),
                        "-DCMAKE_TOOLCHAIN_FILE=" +
                            (scratch.dir / "toolchain.cmake").generic_string()};
      detail(display(configure));
      auto ran = capture(configure);
      if (!ran) {
        return std::unexpected(ran.error());
      }
      exit_code = ran->exit_code;
      output = ran->out + ran->err;
      again = false;
      for (const fs::path& read : files_read(build, scratch.dir)) {
        if (std::ranges::find(files, read) == files.end()) {
          files.push_back(read);
          text += '\n' + read_file(read).value_or("");
          again = true;
        }
      }
      if (again) { // only when it changes what CMake is given
        const std::set<std::string> names = internal::environment_names(text);
        again = std::ranges::any_of(names, [&](const std::string& name) {
                  return !environment.contains(name) && !get_env(name).value_or("").empty();
                }) ||
                std::ranges::any_of(options, [&](const auto& option) {
                  return !given.contains(option.first) && internal::mentions(text, option.first);
                });
      }
    }
    return {};
  };
  if (auto asked = ask(os == Os::windows, os == Os::windows || host == nullptr
                                              ? build_environment()
                                              : build_environment(*host));
      !asked) {
    return std::unexpected(asked.error());
  }

  std::string report = read_file(build / "target.txt").value_or("");
  std::map<std::string, std::string> said = report_lines(report);
  const std::string shown = "the toolchain file `" + file.generic_string() + "`";
  // One that cannot be read for an empty project may be a package manager's that needs the
  // project. When its text sets the system, it is a target's, whose SDK is not found.
  static const std::regex sets_system("\\bset\\s*\\(\\s*CMAKE_SYSTEM_NAME\\b", std::regex::icase);
  const bool unread = exit_code != 0 && !said.contains("target") &&
                      file.filename() != "vcpkg.cmake" && std::regex_search(text, sets_system);
  if (said["target"] != "TRUE" && !unread) {
    return std::nullopt;
  }
  // On Windows each processor, and each kind of compiler, has an environment of its own.
  Compiler runs_in;
  if (os == Os::windows && !unread) {
    if (file.filename() == "vcpkg.cmake" && said["named-system"] == "Windows" &&
        said["named-cc"].empty() && said["named-cxx"].empty() &&
        (said["named-processor"].empty() ||
         processor_named(said["named-processor"]) == to_string(internal::host_arch()))) {
      return std::nullopt; // vcpkg's own file for this machine, which it loads, sets the system
    }
    auto found = internal::windows_target_compiler({said["named-system"], said["named-processor"],
                                                    said["named-cc"], said["named-cxx"]},
                                                   host);
    if (!found) {
      return fail(shown + " does not work: " + found.error().message, found.error().help,
                  found.error().exit_code);
    }
    runs_in = std::move(*found);
    values["OWN_SYSTEM"] = "^(Windows)?$";
    if (!runs_in.cxx.empty()) {
      values["OWN_COMPILERS"] =
          "    set(CMAKE_C_COMPILER " + cmake_quoted(runs_in.cc.generic_string()) + ")\n" +
          "    set(CMAKE_CXX_COMPILER " + cmake_quoted(runs_in.cxx.generic_string()) + ")\n";
    }
    if (auto asked = ask(false, build_environment(runs_in)); !asked) {
      return std::unexpected(asked.error());
    }
    report = read_file(build / "target.txt").value_or("");
    said = report_lines(report);
  }
  if (exit_code != 0 || said["done"] != "TRUE") {
    const std::string why = first_error(output);
    return fail(shown + " does not work" + (why.empty() ? "" : ": " + why),
                "try it on a CMake project of one file: `cmake --toolchain " +
                    file.generic_string() + "`; `-v` shows the command " +
                    std::string(names::tool) + " ran");
  }
  if (file.filename() == "vcpkg.cmake") {
    return fail(shown + " is vcpkg's and also names a target, and what it gives the project "
                        "cannot be kept from the libraries " +
                    std::string(names::tool) + " builds",
                "name the target's own toolchain file in `cmake.toolchain`, or take every library "
                "from vcpkg",
                exit_usage);
  }

  const std::string macros = read_file(build / "macros-CXX.txt").value_or("");
  const std::string c_macros = read_file(build / "macros-C.txt").value_or("");
  Compiler compiler;
  ToolchainTarget target = internal::parse_target(report, macros.empty() ? c_macros : macros, os,
                                         internal::host_arch());
  target.file = file;
  if (!target.emulator.empty()) {
    if (const auto program = find_program(target.emulator.front())) {
      target.emulator.front() = program->generic_string();
    }
  }
  target.environment = std::move(environment);
  target.options = std::move(given);
  const std::string written = read_file(build / "compile_commands.json").value_or("");
  const std::string ninja = read_file(build / "build.ninja").value_or("");
  const bool windows = os == Os::windows;
  target.commands.cc = compile_flags(written, "flags.c", said["C-COMPILER"], windows);
  target.commands.cxx = compile_flags(written, "flags.cxx", said["CXX-COMPILER"], windows);
  target.commands.link_program = ninja_link_flags(ninja, "mud_program", windows);
  target.commands.link_shared = ninja_link_flags(ninja, "mud_library", windows);
  if (host != nullptr) {
    TargetCommands& commands = target.commands;
    commands.own_cc = {host->cc.generic_string()};
    commands.own_cxx = {host->cxx.generic_string()};
    commands.own_id = host->c_file_hash + " " + host->file_hash;
    if (!host->sysroot.empty()) {
      for (auto* words : {&commands.own_cc, &commands.own_cxx}) {
        words->insert(words->end(), {"-isysroot", host->sysroot.generic_string()});
      }
    }
    if (host->c_frontend != "msvc") {
      Command say_triple;
      say_triple.program = host->cc;
      say_triple.args = {"-dumpmachine"};
      if (const auto printed = capture(say_triple); printed && printed->exit_code == 0) {
        commands.own_triple = internal::canonical_triple(
            printed->out.substr(0, printed->out.find_first_of("\r\n")), {});
      }
    }
  }
  for (const fs::path& read : files) {
    target.files[read.generic_string()] = sha256_hex(read_file(read).value_or(""));
  }
  for (const char* language : {"C", "CXX"}) {
    // `emcc` is a script, and its Clang can be of one version in two Emscriptens.
    const std::string printed =
        read_file(build / ("version-" + std::string(language) + ".txt")).value_or("");
    if (!printed.empty()) {
      target.facts[std::string(language) + "-says"] = sha256_hex(printed);
    }
  }
  const auto frontend = [&](const std::string& language) -> std::string {
    return said[language + "-COMPILER_FRONTEND_VARIANT"] == "MSVC" ||
                   said[language + "-COMPILER_ID"] == "MSVC"
               ? "msvc"
               : "gnu";
  };
  compiler.cc = said["C-COMPILER"];
  compiler.cxx = said["CXX-COMPILER"];
  compiler.id = said["CXX-COMPILER_ID"];
  compiler.version = said["CXX-COMPILER_VERSION"];
  compiler.frontend = frontend("CXX");
  compiler.c_id = said["C-COMPILER_ID"];
  compiler.c_version = said["C-COMPILER_VERSION"];
  compiler.c_frontend = frontend("C");
  compiler.stdlib = said["CXX-SIMULATE_ID"] == "MSVC" || compiler.id == "MSVC" ? "msvc"
                    : macros.find("#define _LIBCPP_VERSION ") != std::string::npos ? "libc++"
                                                                                   : "libstdc++";
  compiler.macros = macros.empty() ? "" : internal::macros_hash(macros);
  compiler.c_macros = c_macros.empty() ? "" : internal::macros_hash(c_macros);
  if (os == Os::windows) {
    compiler.environment = std::move(runs_in.environment);
    compiler.environment_id = std::move(runs_in.environment_id);
    target.user_path = compiler.stdlib != "msvc";
    for (const auto& [kind, path, hash, cxx] :
         {std::tuple{&compiler.frontend, &compiler.cxx, &compiler.macros, true},
          std::tuple{&compiler.c_frontend, &compiler.cc, &compiler.c_macros, false}}) {
      if (*kind == "msvc") {
        auto printed = internal::msvc_macros(*path, cxx, compiler.environment);
        if (!printed) {
          return std::unexpected(printed.error());
        }
        *hash = std::move(*printed);
      }
    }
    if (compiler.stdlib == "msvc") {
      compiler.sdk_version = std::move(runs_in.sdk_version);
      for (const fs::path& root : internal::platform_roots_for(os, compiler)) {
        if (target.foreign && std::ranges::find(target.platform, root) == target.platform.end()) {
          target.platform.push_back(root); // the SDK and the folders of its INCLUDE and LIB
        }
      }
    }
  }
  if (target.system == "Darwin" && os == Os::macos && host != nullptr) {
    const fs::path sdk = said["osx-sysroot"];
    std::error_code error;
    compiler.sysroot = sdk.is_absolute() ? fs::weakly_canonical(sdk, error) : host->sysroot;
    if (compiler.sysroot == host->sysroot) {
      compiler.sdk_version = host->sdk_version;
      compiler.sdk_path = host->sdk_path;
      target.facts.erase("osx-sysroot"); // the SDK's version says it
    }
  }
  if (target.own_compiler && host != nullptr) {
    compiler.ar = host->ar;
    compiler.ranlib = host->ranlib;
  }
  for (const char* language : {"C", "CXX"}) {
    for (std::string& folder :
         list_items(said[std::string(language) + "-IMPLICIT_INCLUDE_DIRECTORIES"])) {
      compiler.include_dirs.emplace_back(std::move(folder));
    }
  }
  internal::hash_compiler_files(compiler);
  compiler.target = std::move(target);
  detail("target: " + compiler.target->name + " by " + file.generic_string() + "; " +
         internal::describe(compiler));
  return compiler;
}

} // namespace mud

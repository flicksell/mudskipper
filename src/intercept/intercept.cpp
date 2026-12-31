#include "intercept/intercept.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "intercept/system_pkgconfig.hpp"
#include "nlohmann/json.hpp"
#include "util/cmake_text.hpp"
#include "util/credentials.hpp"
#include "util/embedded.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/process.hpp"

namespace mud {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view hook_resource = "src/intercept/mud-hook.cmake";
#ifdef _WIN32
constexpr const char* program_suffix = ".exe";
#else
constexpr const char* program_suffix = "";
#endif
constexpr std::string_view state_file = "state.cmake"; // read by the hook
constexpr std::string_view log_file = "requests.jsonl"; // written by the hook
constexpr std::string_view machine_variables_file = "machine-variables.txt"; // the same
constexpr std::string_view missing_file = "missing.txt";                     // the same
constexpr std::string_view found_file = "found.txt";                         // the same
constexpr std::string_view output_file = "configure-output.txt"; // CMake's output, kept by mud

std::string path_text(const fs::path& path) { return path.generic_string(); }

std::string joined(const std::vector<std::string>& items, std::string_view separator) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) {
      out += separator;
    }
    out += items[i];
  }
  return out;
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// A list element must not contain the separator CMake splits lists on.
Result<void> check_list_item(std::string_view item, std::string_view what) {
  if (item.find(';') != std::string_view::npos) {
    return fail("cannot pass " + std::string(what) + " '" + std::string(item) +
                "' to the dependency hook: it contains ';'");
  }
  return {};
}

class StateWriter {
public:
  void set(const std::string& variable, std::string_view value) {
    text_ += "set(" + variable + " " + cmake_quoted(value) + ")\n";
  }
  Result<void> set_list(const std::string& variable, const std::vector<std::string>& items,
                        std::string_view what) {
    for (const std::string& item : items) {
      if (auto checked = check_list_item(item, what); !checked) {
        return checked;
      }
    }
    set(variable, joined(items, ";"));
    return {};
  }
  const std::string& text() const { return text_; }

private:
  std::string text_ = "# Written by mud for the dependency hook of one configure.\n";
};

std::vector<std::string> indexes(std::size_t count) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < count; ++i) {
    out.push_back(std::to_string(i));
  }
  return out;
}

Result<std::string> state_text(const HookState& state) {
  StateWriter out;
  std::vector<std::string> packages;
  std::vector<std::string> names_lower;
  std::vector<std::string> name_packages;
  std::vector<std::string> url_keys;
  std::vector<std::string> url_packages;
  std::size_t name_count = 0;

  // Which package answers each CMake package name, compared without regard to case.
  std::map<std::string, std::size_t> package_of;
  for (std::size_t p = 0; p < state.known.size(); ++p) {
    for (const KnownName& name : state.known[p].names) {
      package_of.emplace(lower(name.find), p);
    }
  }

  for (std::size_t p = 0; p < state.known.size(); ++p) {
    const KnownPackage& package = state.known[p];
    const std::string prefix = "MUD_PKG_" + std::to_string(p) + "_";
    packages.push_back(lower(package.name));
    out.set(prefix + "NAME", package.name);
    out.set(prefix + "PREFIX", path_text(package.prefix));
    out.set(prefix + "HOST_PREFIX",
            package.host_prefix.empty() ? "" : path_text(package.host_prefix));
    out.set(prefix + "SOURCE", path_text(package.source_dir));

    std::vector<std::string> spelled;
    for (const KnownName& name : package.names) {
      if (std::ranges::find(names_lower, lower(name.find)) != names_lower.end()) {
        return fail("cannot pass CMake package name '" + name.find +
                    "' to the dependency hook twice (package " + package.name + ")");
      }
      const std::string name_prefix = "MUD_NAME_" + std::to_string(name_count) + "_";
      out.set(name_prefix + "FIND", name.find);
      out.set(name_prefix + "DIR", name.config_dir.empty() ? "" : path_text(name.config_dir));
      out.set(name_prefix + "MODULE_ONLY", name.module_only ? "TRUE" : "FALSE");
      if (auto ok = out.set_list(name_prefix + "COMPONENTS", name.components, "component");
          !ok) {
        return std::unexpected(ok.error());
      }
      spelled.push_back(name.find);
      names_lower.push_back(lower(name.find));
      name_packages.push_back(std::to_string(p));
      ++name_count;
    }
    if (auto ok = out.set_list(prefix + "NAMES", spelled, "CMake package name"); !ok) {
      return std::unexpected(ok.error());
    }
    if (auto ok = out.set_list(prefix + "BUILT_AGAINST", package.built_against,
                               "CMake package name");
        !ok) {
      return std::unexpected(ok.error());
    }
    std::vector<std::string> own_lookups;
    for (const std::string& own : package.own_lookups) {
      own_lookups.push_back(lower(own));
    }
    if (auto ok = out.set_list(prefix + "OWN_LOOKUPS", own_lookups, "CMake package name"); !ok) {
      return std::unexpected(ok.error());
    }
    // The only folders a lookup answered from this entry may search: its prefix and those of
    // what it was built against.
    std::vector<std::string> roots = {path_text(package.prefix)};
    for (const std::string& dependency : package.built_against) {
      const auto it = package_of.find(lower(dependency));
      if (it == package_of.end()) {
        continue;
      }
      const std::string root = path_text(state.known[it->second].prefix);
      if (std::ranges::find(roots, root) == roots.end()) {
        roots.push_back(root);
      }
    }
    if (auto ok = out.set_list(prefix + "ROOTS", roots, "install prefix"); !ok) {
      return std::unexpected(ok.error());
    }
    for (const KnownUrl& url : package.urls) {
      out.set("MUD_URL_" + std::to_string(url_keys.size()) + "_REF", url.ref_prefix);
      url_keys.push_back(url.key);
      url_packages.push_back(std::to_string(p));
    }

    if (auto ok = out.set_list(prefix + "LINK", package.link_targets, "linked target"); !ok) {
      return std::unexpected(ok.error());
    }
    std::size_t i = 0;
    for (const auto& [alias, target] : package.aliases) {
      out.set(prefix + "ALIAS_" + std::to_string(i) + "_NAME", alias);
      out.set(prefix + "ALIAS_" + std::to_string(i) + "_TARGET", target);
      ++i;
    }
    out.set(prefix + "ALIASES", joined(indexes(package.aliases.size()), ";"));
    i = 0;
    for (const auto& [variable, value] : package.find_variables) {
      out.set(prefix + "VARIABLE_" + std::to_string(i) + "_NAME", variable);
      out.set(prefix + "VARIABLE_" + std::to_string(i) + "_VALUE", value);
      ++i;
    }
    out.set(prefix + "VARIABLES", joined(indexes(package.find_variables.size()), ";"));
    out.set(prefix + "DECLARED", package.declared ? "TRUE" : "FALSE");
    out.set(prefix + "IN_TREE", package.in_tree ? "TRUE" : "FALSE");
    if (package.declared) {
      out.set(prefix + "DECLARED_URL", package.declared->url);
      out.set(prefix + "DECLARED_REF", package.declared->ref);
      out.set(prefix + "DECLARED_HASH", package.declared->hash);
    }
  }
  out.set("MUD_PROJECT", state.project ? "TRUE" : "FALSE");
  out.set("MUD_OBSERVE", state.observe ? "TRUE" : "FALSE");
  out.set("MUD_OPEN", state.open ? "TRUE" : "FALSE");
  // Where an open configure's find_library and kin look first.
  std::vector<std::string> store_prefixes;
  for (const KnownPackage& package : state.known) {
    if (state.open && !package.prefix.empty()) {
      store_prefixes.push_back(path_text(package.prefix));
    }
  }
  if (auto ok = out.set_list("MUD_STORE_PREFIXES", store_prefixes, "install prefix"); !ok) {
    return std::unexpected(ok.error());
  }
  out.set("MUD_PROGRAM_FOLDERS", state.program_folders);
  out.set("MUD_MACHINE_PKG_CONFIG", path_text(state.machine_pkg_config));
  for (const std::string& name : state.machine_environment_names) {
    if (const auto it = state.machine_environment.find(name);
        it != state.machine_environment.end()) {
      out.set("MUD_MACHINE_ENV_VALUE_" + name, it->second);
    }
  }

  const std::pair<const char*, const std::vector<std::string>*> lists[] = {
      {"MUD_PACKAGES", &packages},           {"MUD_NAMES_LOWER", &names_lower},
      {"MUD_NAME_PKG", &name_packages},      {"MUD_URL_KEYS", &url_keys},
      {"MUD_URL_PKGS", &url_packages},       {"MUD_SYSTEM_ALLOWLIST", &state.system_allowlist},
      {"MUD_TOOL_ALLOWLIST", &state.tool_allowlist},
      {"MUD_TOOLS_WHEN_REQUIRED", &state.tools_when_required},
      {"MUD_PACKAGE_NAMES_LOWER", &state.package_names},
      {"MUD_LEFT_OUT", &state.left_out},
      {"MUD_PLATFORM_LIBRARIES", &state.platform_libraries},
      {"MUD_PLATFORM_HEADERS", &state.platform_headers},
      {"MUD_NOT_FOUND_BEFORE_PROJECT", &state.not_found_before_project},
      {"MUD_MACHINE", &state.machine},
      {"MUD_MACHINE_ENV", &state.machine_environment_names},
      {"MUD_MACHINE_VARIABLES", &state.machine_variables},
      {"MUD_SYSTEM_MACHINE", &state.system_machine},
  };
  for (const auto& [variable, items] : lists) {
    if (auto ok = out.set_list(variable, *items, "name or URL"); !ok) {
      return std::unexpected(ok.error());
    }
  }
  for (const auto& [variable, folders, what] :
       {std::tuple{"MUD_PLATFORM_ROOTS", &state.platform_roots, "platform root"},
        std::tuple{"MUD_PLATFORM_SDK", &state.platform_sdk, "platform SDK"},
        std::tuple{"MUD_SDKS", &state.sdks, "SDK folder"},
        std::tuple{"MUD_RUN_PATHS", &state.run_paths, "run path"}}) {
    std::vector<std::string> paths;
    for (const fs::path& folder : *folders) {
      paths.push_back(path_text(folder));
    }
    if (auto ok = out.set_list(variable, paths, what); !ok) {
      return std::unexpected(ok.error());
    }
  }
  return out.text();
}

Result<Request::Answer> parse_answer(std::string_view text) {
  using Answer = Request::Answer;
  if (text == "store") {
    return Answer::store;
  }
  if (text == "store-rejected") {
    return Answer::store_rejected;
  }
  if (text == "system") {
    return Answer::system;
  }
  if (text == "tool") {
    return Answer::tool;
  }
  if (text == "not-found") {
    return Answer::not_found;
  }
  if (text == "machine") {
    return Answer::machine;
  }
  return fail("unknown answer '" + std::string(text) + "'");
}

Result<Request> parse_request(const nlohmann::json& json) {
  if (!json.is_object()) {
    return fail("a record is not an object");
  }
  const auto text = [&](const char* key) -> Result<std::string> {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string()) {
      return fail(std::string("field '") + key + "' is missing or not a string");
    }
    return it->get<std::string>();
  };
  const auto flag = [&](const char* key) -> Result<bool> {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_boolean()) {
      return fail(std::string("field '") + key + "' is missing or not a boolean");
    }
    return it->get<bool>();
  };

  Request request;
  auto kind = text("kind");
  auto name = text("name");
  auto required = flag("required");
  auto quiet = flag("quiet");
  auto mode = text("mode");
  auto version = text("version");
  auto url = text("url");
  auto from = text("from");
  auto answer_text = text("answer");
  auto found = flag("found");
  for (const auto* part : {&kind, &name, &mode, &version, &url, &from, &answer_text}) {
    if (!*part) {
      return std::unexpected(part->error());
    }
  }
  for (const auto* part : {&required, &quiet, &found}) {
    if (!*part) {
      return std::unexpected(part->error());
    }
  }
  if (*kind == "find_package") {
    request.kind = Request::Kind::find_package;
  } else if (*kind == "FetchContent") {
    request.kind = Request::Kind::fetch_content;
  } else {
    return fail("unknown kind '" + *kind + "'");
  }
  // A lookup passed to the library's own Find module or config file is, to everything outside the
  // hook, answered by the library when it was found and refused when it was not.
  Result<Request::Answer> answer = Request::Answer::not_found;
  if (*answer_text == "library") {
    answer = *found ? Request::Answer::library : Request::Answer::not_found;
  } else {
    answer = parse_answer(*answer_text);
  }
  if (!answer) {
    return std::unexpected(answer.error());
  }
  const auto targets = json.find("targets");
  if (targets == json.end() || !targets->is_array()) {
    return fail("field 'targets' is missing or not an array");
  }
  for (const nlohmann::json& target : *targets) {
    if (!target.is_string()) {
      return fail("a target is not a string");
    }
    request.targets.push_back(target.get<std::string>());
  }
  request.name = *name;
  request.required = *required;
  request.quiet = *quiet;
  request.mode = *mode;
  request.version = *version;
  // Absent from a record of a lookup that names no components.
  if (const auto components = json.find("components"); components != json.end()) {
    if (!components->is_array()) {
      return fail("field 'components' is not an array");
    }
    for (const nlohmann::json& component : *components) {
      if (!component.is_string()) {
        return fail("a component is not a string");
      }
      request.components.push_back(component.get<std::string>());
    }
  }
  // Only in the record of a find_package with NAMES.
  if (const auto names = json.find("names"); names != json.end()) {
    if (!names->is_array() ||
        !std::ranges::all_of(*names, [](const nlohmann::json& item) { return item.is_string(); })) {
      return fail("field 'names' is not a list of strings");
    }
    request.names = names->get<std::vector<std::string>>();
  }
  // Absent from the record of a find_package, and from a log written by an older hook.
  if (const auto ref = json.find("ref"); ref != json.end()) {
    if (!ref->is_string()) {
      return fail("field 'ref' is not a string");
    }
    request.ref = ref->get<std::string>();
  }
  // Absent from a log written by an older hook.
  if (const auto reason = json.find("reason"); reason != json.end()) {
    if (!reason->is_string()) {
      return fail("field 'reason' is not a string");
    }
    request.reason = reason->get<std::string>();
  }
  if (const auto submodules = json.find("submodules"); submodules != json.end()) {
    if (!submodules->is_array() ||
        !std::all_of(submodules->begin(), submodules->end(),
                     [](const nlohmann::json& path) { return path.is_string(); })) {
      return fail("field 'submodules' is not a list of strings");
    }
    request.submodules = submodules->get<std::vector<std::string>>();
  }
  // FetchContent only, and absent from a log written by an older hook.
  for (const auto& [key, field] : {std::pair<const char*, std::string*>{"ref", &request.ref},
                                   {"hash", &request.hash},
                                   {"package", &request.package},
                                   {"patch", &request.patch},
                                   {"subdir", &request.subdir}}) {
    if (const auto it = json.find(key); it != json.end()) {
      if (!it->is_string()) {
        return fail(std::string("field '") + key + "' is not a string");
      }
      *field = it->get<std::string>();
    }
  }
  if (const auto it = json.find("git"); it != json.end()) {
    if (!it->is_boolean()) {
      return fail("field 'git' is not a boolean");
    }
    request.git = it->get<bool>();
  }
  // Absent from a log written by an older hook.
  if (const auto message = json.find("message"); message != json.end() && message->is_string()) {
    request.message = message->get<std::string>();
  }
  // Absent from a log written by an older hook.
  if (const auto where = json.find("where"); where != json.end() && where->is_string()) {
    request.where = where->get<std::string>();
  }
  if (const auto depth = json.find("depth"); depth != json.end() && depth->is_number_integer()) {
    request.depth = depth->get<int>();
  }
  // Mapped, recorded and shown without a user name or a password the CMake code put in it.
  request.url = without_credentials(*url);
  request.from = *from;
  request.answer = *answer;
  request.found = *found;
  return request;
}

// pkg-config's own search path, when the pkg-config on the build environment's PATH answers: the
// one dependency configures run, not one the user's PATH leads to (Linuxbrew's).
[[maybe_unused]] std::optional<std::string> pkg_config_path() {
  Command command;
  command.program = "pkg-config";
  command.base_env = build_environment();
  command.args = {"--variable", "pc_path", "pkg-config"};
  const auto captured = capture(command);
  if (!captured || captured->exit_code != 0) {
    return std::nullopt;
  }
  return captured->out;
}
} // namespace

std::vector<std::string> system_allowlist(std::optional<Os> os) {
  // Iconv, Intl and Backtrace are answered by CMake's own modules from the C library first
  // (glibc has all three; the macOS SDK has iconv).
  std::vector<std::string> names = {"Threads", "OpenGL", "OpenMP", "Iconv", "Intl", "Backtrace",
                                    "Vulkan"};
  // UUID is in the C library on macOS and is util-linux's libuuid on Linux, which every
  // distribution ships and which has no CMake build for mud to make.
  if (os && os != Os::windows) {
    names.push_back("UUID");
  }
  if (os == Os::linux_os) {
    names.insert(names.end(), {"X11", "Wayland", "ALSA", "PulseAudio", "PipeWire", "EGL", "GLX",
                               "udev", "DBus1", "xkbcommon"});
  }
  if (os == Os::macos) {
    // Libraries of the SDK that the index does not build; BLAS and LAPACK are its Accelerate
    // framework. The SDK also has zlib, libxml2, sqlite3, curl, expat and xz, but those are in
    // the index and come from the store.
    names.insert(names.end(), {"Curses", "Cups", "GLUT", "OpenCL", "BLAS", "LAPACK"});
  }
  return names;
}

std::vector<std::string> system_machine_allowlist() { return {"Vulkan"}; }

void set_machine_environment(HookState& state,
                             const std::map<std::string, std::string>& environment) {
  state.machine_environment_names = machine_environment_names(environment);
  state.machine_environment.clear();
  for (const std::string& name : state.machine_environment_names) {
    if (const auto it = environment.find(name); it != environment.end()) {
      state.machine_environment.emplace(name, it->second);
    }
  }
}

std::vector<std::string> machine_environment_names(
    const std::map<std::string, std::string>& environment) {
  std::vector<std::string> names = {"PATH",
                                    "CMAKE_PREFIX_PATH",
                                    "CMAKE_INCLUDE_PATH",
                                    "CMAKE_LIBRARY_PATH",
                                    "CMAKE_PROGRAM_PATH",
                                    "CMAKE_FRAMEWORK_PATH",
                                    "CMAKE_APPBUNDLE_PATH",
                                    "PKG_CONFIG",
                                    "PKG_CONFIG_PATH",
                                    "PKG_CONFIG_LIBDIR",
                                    "PKG_CONFIG_SYSROOT_DIR",
                                    "VULKAN_SDK",
                                    "CUDA_PATH"}; // CMake's FindCUDAToolkit reads it
  for (const auto& [name, value] : environment) {
    const bool identifier =
        !name.empty() && !std::isdigit(static_cast<unsigned char>(name[0])) &&
        std::ranges::all_of(name, [](unsigned char c) { return std::isalnum(c) || c == '_'; });
    const bool search = name.ends_with("ROOT") || name.ends_with("DIR") || name.ends_with("_HOME");
    if (identifier && search && !name.starts_with("MUD_") &&
        std::ranges::find(names, name) == names.end()) {
      names.push_back(name);
    }
  }
  return names;
}

const std::vector<ToolModule>& cmake_tool_modules() {
  // Read from the modules of CMake 4.5: each calls find_program and none find_library,
  // find_package or pkg-config, except FindFLEX (its libfl, for the few scanners that link it) and
  // FindPkgConfig (for pkg_check_modules); the find_path calls of FindLATEX, FindSWIG and
  // FindSquish look for the programs' own folders. FindCygwin and FindMsys find the folder of
  // such an installation, as a program. tests/unit/intercept/intercept_test.cpp holds the
  // modules that are not tools, and fails on one that is in neither list.
  static const std::vector<ToolModule> modules = {
      {"BISON", "bison", true}, {"CVS", "cvs"}, {"Cygwin", "cygwin"}, {"Doxygen", "doxygen"},
      {"EnvModules", "lmod"}, {"FLEX", "flex", true}, {"GCCXML", "gccxml"}, {"Gettext", "msgfmt"},
      {"Git", "git", true}, {"Gnuplot", "gnuplot"}, {"Hg", "hg"}, {"Icotool", "icotool"},
      {"Java", "java"}, {"LATEX", "latex"}, {"Msys", "msys2"}, {"Patch", "patch"},
      {"Perl", "perl", true}, {"PkgConfig", "pkg-config", true}, {"PythonInterp", "python", true},
      {"SelfPackers", "upx"}, {"SWIG", "swig"}, {"Squish", "squishrunner"}, {"Subversion", "svn"},
      {"Tclsh", "tclsh"}, {"UnixCommands", "bash"}, {"Wget", "wget"}, {"Wish", "wish"},
  };
  return modules;
}

std::vector<std::string> tool_allowlist(bool python_chosen) {
  // Every CMake module that finds programs only: a program the build runs brings no library into
  // it. PythonInterp only with an interpreter (below). A compiler cache, under the names projects
  // give their own Find modules for it, changes no output (OpenRCT2 looks CCache up before
  // project()).
  std::vector<std::string> names;
  for (const ToolModule& module : cmake_tool_modules()) {
    if (module.name != "PythonInterp" || python_chosen) {
      names.emplace_back(module.name);
    }
  }
  names.insert(names.end(), {"CCache", "ccache", "sccache"});
  if (python_chosen) {
    names.insert(names.end(), {"Python3", "Python"});
  }
  return names;
}

std::vector<std::string> tools_when_required() {
  std::vector<std::string> names;
  for (const ToolModule& module : cmake_tool_modules()) {
    if (!module.builds) {
      names.emplace_back(module.name);
    }
  }
  return names;
}

std::string tool_program(std::string_view name, Os os) {
  if (name.starts_with("Python")) {
    return os == Os::windows ? "python" : "python3";
  }
  for (const ToolModule& module : cmake_tool_modules()) {
    if (module.name == name) {
      return std::string(module.program);
    }
  }
  std::string program(name);
  for (char& c : program) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return program;
}

Result<fs::path> install_hook(const fs::path& home) {
  const std::optional<std::string_view> hook = embedded_file(hook_resource);
  if (!hook) {
    return fail("the dependency hook is missing from this build of mud");
  }
  const std::string id = sha256_hex(*hook).substr(0, 16);
  const fs::path path = home / "hook" / ("mud-hook-" + id + ".cmake");
  // Compared, not only looked for: a build with a hook that was cut short would not be told of its
  // dependencies.
  if (auto written = write_file_if_changed(path, *hook); !written) {
    return std::unexpected(written.error());
  }
  return path;
}

Result<void> write_hook_state(const fs::path& hook_dir, const HookState& state, bool forget) {
  auto text = state_text(state);
  if (!text) {
    return std::unexpected(text.error());
  }
  std::error_code error;
  fs::create_directories(hook_dir, error);
  if (error) {
    return fail("cannot create " + hook_dir.string() + ": " + os_message(error));
  }
  for (const std::string_view file :
       {log_file, machine_variables_file, missing_file, output_file, found_file}) {
    if (!forget) {
      break;
    }
    fs::remove(hook_dir / file, error);
    if (error) {
      return fail("cannot remove " + (hook_dir / file).string() + ": " + os_message(error));
    }
  }
  // Unchanged bytes keep their time: the hook includes this file, so CMake would otherwise
  // re-run a configure that has nothing new to learn.
  auto written = write_file_if_changed(hook_dir / state_file, *text);
  if (!written) {
    return std::unexpected(written.error());
  }
  return {};
}

std::vector<std::pair<std::string, std::string>> read_machine_variables(const fs::path& hook_dir) {
  std::vector<std::pair<std::string, std::string>> found;
  const std::string text = read_file(hook_dir / machine_variables_file).value_or("");
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    std::string line = text.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::size_t equals = line.find('=');
    if (equals == std::string::npos || equals == 0) continue;
    std::string name = line.substr(0, equals);
    if (std::ranges::none_of(found, [&](const auto& entry) { return entry.first == name; })) {
      found.emplace_back(std::move(name), line.substr(equals + 1));
    }
  }
  return found;
}

std::vector<MissingFind> read_missing_finds(const fs::path& hook_dir) {
  std::vector<MissingFind> found;
  const std::string text = read_file(hook_dir / missing_file).value_or("");
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    std::string line = text.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::size_t tab = line.find('\t');
    const std::size_t second = tab == std::string::npos ? tab : line.find('\t', tab + 1);
    if (second == std::string::npos) continue;
    MissingFind find{line.substr(0, tab), line.substr(tab + 1, second - tab - 1), {}};
    if (find.variable.empty() ||
        std::ranges::any_of(found, [&](const MissingFind& f) { return f.variable == find.variable; })) {
      continue;
    }
    const std::string names = line.substr(second + 1);
    for (std::size_t at = 0; at <= names.size();) {
      const std::size_t next = std::min(names.find(';', at), names.size());
      if (next > at) find.names.push_back(names.substr(at, next - at));
      at = next + 1;
    }
    found.push_back(std::move(find));
  }
  return found;
}

FoundPackages read_found_packages(const fs::path& hook_dir) {
  FoundPackages found;
  const auto text = read_file(hook_dir / found_file);
  if (!text) return found;
  found.open = true;
  for (std::size_t start = 0; start < text->size();) {
    const std::size_t end = std::min(text->find('\n', start), text->size());
    std::string name = text->substr(start, end - start);
    start = end + 1;
    if (name.ends_with('\r')) name.pop_back();
    if (name == ".") {
      found.complete = true; // written at the end of the top-level directory
    } else if (!name.empty()) {
      found.names.push_back(std::move(name));
    }
  }
  return found;
}

Result<void> write_finds(const fs::path& hook_dir,
                         const std::vector<std::pair<std::string, std::string>>& machine,
                         const std::vector<MissingFind>& missing) {
  std::string text;
  for (const auto& [variable, value] : machine) text += variable + '=' + value + '\n';
  if (auto written = write_file(hook_dir / machine_variables_file, text); !written) return written;
  text.clear();
  for (const MissingFind& find : missing) {
    text += find.kind + '\t' + find.variable + '\t';
    for (std::size_t i = 0; i < find.names.size(); ++i) text += (i == 0 ? "" : ";") + find.names[i];
    text += '\n';
  }
  return write_file(hook_dir / missing_file, text);
}

bool platform_file(const fs::path& file, const HookState& platform) {
  const auto listed = [](const std::vector<std::string>& patterns, std::string_view name) {
    return std::ranges::any_of(patterns, [&](std::string_view pattern) {
      if (!pattern.ends_with('*')) return name == pattern;
      pattern.remove_suffix(1);
      return name.starts_with(pattern);
    });
  };
  const std::string name = file.filename().string();
  if (name.ends_with(".a") || name.ends_with(".so") || name.find(".so.") != std::string::npos) {
    // The name -l takes: libbrotlidec.so.1 gives brotlidec.
    const std::size_t so = name.find(".so");
    std::string library = name.substr(0, so != std::string::npos ? so : name.size() - 2);
    if (library.starts_with("lib") && library.size() > 3) library.erase(0, 3);
    return listed(platform.platform_libraries, library);
  }
  // A header, by the first part of its path below an include folder and a multiarch folder.
  for (const fs::path& root : platform.platform_roots) {
    const fs::path relative = file.lexically_relative(root / "include");
    if (relative.empty() || *relative.begin() == ".." || *relative.begin() == ".") continue;
    auto part = relative.begin();
    if (part->string().find("-linux-") != std::string::npos && std::next(part) != relative.end()) {
      ++part;
    }
    return listed(platform.platform_headers, part->string());
  }
  return true;
}

fs::path configure_output_file(const fs::path& hook_dir) { return hook_dir / output_file; }

fs::path request_log(const fs::path& hook_dir) { return hook_dir / log_file; }

bool has_requests(const fs::path& hook_dir) {
  std::error_code error;
  return fs::is_regular_file(hook_dir / log_file, error);
}

void add_reasons(std::vector<Request>& requests, std::string_view errors) {
  // CMake wraps what it prints: its paragraphs, each on one line.
  std::vector<std::string> paragraphs(1);
  std::istringstream lines{std::string(errors)};
  for (std::string line; std::getline(lines, line);) {
    std::istringstream words(line);
    bool blank = true;
    for (std::string word; words >> word; blank = false) {
      paragraphs.back() += (paragraphs.back().empty() ? "" : " ") + word;
    }
    if (blank && !paragraphs.back().empty()) {
      paragraphs.emplace_back();
    }
  }
  const auto give = [&](const std::string& name, std::string reason) {
    for (std::size_t r = requests.size(); r-- > 0;) {
      Request& request = requests[r];
      if (request.name == name && request.required && !request.found && request.message.empty()) {
        request.message = std::move(reason);
        break;
      }
    }
  };
  for (std::size_t i = 0; i < paragraphs.size(); ++i) {
    const std::string& text = paragraphs[i];
    // What a Find module says through find_package_handle_standard_args.
    constexpr std::string_view module = "Could NOT find ";
    if (const std::size_t at = text.find(module); at != std::string::npos) {
      const std::size_t name = at + module.size();
      const std::size_t end = std::min(text.find(" Call Stack ", at), text.size());
      const std::size_t space = text.find(' ', name);
      if (space < end) {
        give(text.substr(name, space - name), text.substr(at, end - at));
      }
    }
    if (i + 1 == paragraphs.size()) {
      break;
    }
    constexpr std::string_view before = "to FALSE so package \"";
    constexpr std::string_view after = "\" is considered to be NOT FOUND. Reason given by package:";
    const std::size_t start = text.find(before);
    if (start == std::string::npos || !text.ends_with(after)) {
      continue;
    }
    const std::size_t begin = start + before.size();
    const std::string name = text.substr(begin, text.size() - after.size() - begin);
    std::string reason = paragraphs[i + 1];
    if (reason.ends_with('.')) {
      reason.pop_back();
    }
    give(name, std::move(reason));
  }
}

std::string not_found_chain(const std::vector<const Request*>& requests, std::size_t at) {
  std::size_t end = at + 1;
  while (end < requests.size() && requests[end]->depth > requests[at]->depth) {
    ++end;
  }
  std::size_t current = at;
  while (current < end && requests[current]->message.empty()) {
    ++current;
  }
  if (current == end) {
    return {};
  }
  std::string chain = requests[current]->message;
  while (true) {
    const std::string& text = requests[current]->message;
    std::size_t next = at + 1;
    for (; next < end; ++next) {
      const Request& inner = *requests[next];
      if (inner.message.empty() || inner.name == requests[current]->name) {
        continue;
      }
      // Its name in the message, as a word of its own: Qt6Gui is not in "Qt6GuiPrivate".
      const std::size_t found = text.find(inner.name);
      const auto word = [&](std::size_t i) {
        return i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_');
      };
      if (found != std::string::npos && (found == 0 || !word(found - 1)) &&
          !word(found + inner.name.size()) && chain.find(inner.message) == std::string::npos) {
        break;
      }
    }
    if (next == end) {
      return chain;
    }
    current = next;
    chain += "; " + requests[current]->message;
  }
}

Result<std::vector<Request>> read_requests(const fs::path& hook_dir) {
  const fs::path path = hook_dir / log_file;
  std::error_code error;
  if (!fs::exists(path, error)) {
    return std::vector<Request>{};
  }
  auto text = read_file(path);
  if (!text) {
    return std::unexpected(text.error());
  }
  // A line for each change of a record: the last one of an index is how the lookup ended.
  std::vector<Request> requests;
  std::istringstream lines(*text);
  for (std::string line; std::getline(lines, line);) {
    if (line.empty() || line == "\r") {
      continue;
    }
    const nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    const std::size_t index = record.is_object() && record.contains("index") &&
                                      record["index"].is_number_unsigned()
                                  ? record["index"].get<std::size_t>()
                                  : requests.size() + 1;
    if (index > requests.size()) {
      return fail("the dependency hook's request log " + path.string() + " does not parse");
    }
    auto request = parse_request(record);
    if (!request) {
      return fail("the dependency hook's request log " + path.string() +
                  " does not parse: " + request.error().message);
    }
    if (index == requests.size()) {
      requests.push_back(std::move(*request));
    } else {
      requests[index] = std::move(*request);
    }
  }
  return requests;
}

std::vector<std::string> hook_arguments(const fs::path& hook_file, const fs::path& hook_dir,
                                        const std::vector<fs::path>& prefixes) {
  std::vector<std::string> args = {
      "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=" + path_text(hook_file),
      "-DMUD_HOOK_DIR=" + path_text(hook_dir),
  };
  if (!prefixes.empty()) {
    std::vector<std::string> texts;
    for (const fs::path& prefix : prefixes) {
      texts.push_back(path_text(prefix));
    }
    args.push_back("-DCMAKE_PREFIX_PATH=" + joined(texts, ";"));
  }
  return args;
}

Result<fs::path> own_pkg_config(const fs::path& home) {
  auto program = current_executable();
  if (!program) {
    return std::unexpected(program.error());
  }
  const fs::path folder = home / "pkgconfig" / "bin";
  const fs::path link = folder / (std::string(pkg_config_program_name) + program_suffix);
  std::error_code error;
#ifdef _WIN32
  // A symbolic link needs a right there that most users do not have: the same file under a second
  // name, or a copy when the home is on another drive.
  const auto current = [&](const fs::path& file) {
    std::error_code ignored;
    return fs::equivalent(file, *program, ignored) ||
           (fs::is_regular_file(file, ignored) &&
            fs::file_size(file, ignored) == fs::file_size(*program, ignored) &&
            fs::last_write_time(file, ignored) == fs::last_write_time(*program, ignored));
  };
#else
  const auto current = [&](const fs::path& file) {
    std::error_code ignored;
    return fs::is_symlink(file, ignored) && fs::read_symlink(file, ignored) == *program;
  };
#endif
  if (current(link)) {
    return link;
  }
  fs::create_directories(folder, error);
  if (error) {
    return fail("cannot create " + folder.string() + ": " + os_message(error));
  }
  // Replaced in one step, so that a configure running at the same time never finds it missing.
  const fs::path temporary = folder / (std::string(pkg_config_program_name) + "." +
                                       std::to_string(std::random_device{}()) + ".tmp");
#ifdef _WIN32
  fs::create_hard_link(*program, temporary, error);
  if (error) {
    error.clear();
    fs::copy_file(*program, temporary, error);
  }
#else
  fs::create_symlink(*program, temporary, error);
#endif
  if (!error) {
    fs::rename(temporary, link, error);
  }
  if (error) {
    std::error_code ignored;
    fs::remove(temporary, ignored);
#ifdef _WIN32
    // Another configure is running the one of the mud before this, which does the same.
    if (fs::is_regular_file(link, ignored)) {
      return link;
    }
#endif
    return fail("cannot make " + link.string() + " from " + program->string() + ": " +
                os_message(error));
  }
  return link;
}

std::string pkg_config_value(const fs::path& program) {
  const std::string path = program.string();
  return path.find(' ') == std::string::npos ? path : '"' + path + '"';
}

Result<std::map<std::string, std::string>>
hook_environment(const fs::path& home, const std::vector<fs::path>& pkgconfig_dirs,
                 [[maybe_unused]] bool of_this_machine) {
#ifdef _WIN32
  constexpr std::string_view separator = ";";
#else
  constexpr std::string_view separator = ":";
#endif
  std::vector<std::string> dirs;
  for (const fs::path& dir : pkgconfig_dirs) {
    dirs.push_back(dir.string());
  }
#ifdef __linux__
  // The machine's .pc files of the system allowlist, and nothing else of the machine's.
  if (of_this_machine) {
    const fs::path system = system_pc_dir(home);
    if (auto linked = link_pc_files(system, system_pc_files(system_pc_folders(pkg_config_path())));
        !linked) {
      return std::unexpected(linked.error());
    }
    dirs.push_back(system.string());
  }
#endif
  if (dirs.empty()) {
    const fs::path empty = home / "pkgconfig" / "empty";
    std::error_code error;
    fs::create_directories(empty, error);
    if (error) {
      return fail("cannot create " + empty.string() + ": " + os_message(error));
    }
    dirs.push_back(empty.string());
  }
  std::map<std::string, std::string> env{{"PKG_CONFIG_LIBDIR", joined(dirs, separator)}};
#ifdef __APPLE__
  auto program = own_pkg_config(home);
  if (!program) {
    return std::unexpected(program.error());
  }
  env["PKG_CONFIG"] = pkg_config_value(*program);
#endif
  return env;
}

std::string link_flags([[maybe_unused]] const std::vector<fs::path>& prefixes) {
  std::string flags;
#ifndef _WIN32
  for (const fs::path& prefix : prefixes) {
    for (const char* name : {"lib", "lib64"}) {
      const std::string folder = (prefix / name).string();
      std::error_code error;
      if (!fs::is_directory(folder, error)) {
        continue;
      }
      const std::string quote = folder.find_first_of(" '()&;") == std::string::npos ? "" : "\"";
      flags += (flags.empty() ? "-L" : " -L") + quote + folder + quote;
    }
  }
#endif
  return flags;
}

void add_dll_folders([[maybe_unused]] std::map<std::string, std::string>& env,
                     [[maybe_unused]] const std::vector<fs::path>& libraries) {
#ifdef _WIN32
  std::vector<std::string> folders;
  for (const fs::path& library : libraries) {
    if (std::string folder = library.parent_path().string();
        std::ranges::find(folders, folder) == folders.end()) {
      folders.push_back(std::move(folder));
    }
  }
  if (folders.empty()) {
    return;
  }
  // The user's environment may call it `Path`.
  const auto named = std::ranges::find_if(env, [](const auto& variable) {
    return lower(variable.first) == "path";
  });
  std::string& path = named == env.end() ? env["PATH"] : named->second;
  path = joined(folders, ";") + (path.empty() ? "" : ";" + path);
#endif
}

fs::path system_pc_dir(const fs::path& home) { return home / "pkgconfig" / "system"; }

std::string system_package_identity(std::string_view name, const fs::path& pc_dir) {
  for (const SystemPackage& package : system_packages()) {
    if (lower(package.name) != lower(name)) {
      continue;
    }
    std::string all;
    for (const auto& [pc, file] :
         pc_closure(pc_files_in({pc_dir}), {package.pc.begin(), package.pc.end()})) {
      all += pc + "\n" + sha256_hex(read_file(file).value_or("")) + "\n";
    }
    return all.empty() ? std::string() : "sha256:" + sha256_hex(all).substr(0, 16);
  }
  return {};
}

fs::path machine_pkg_config_program(const std::map<std::string, std::string>& environment) {
  // Windows names variables without regard to case, and has this one as "Path".
  const auto path = std::ranges::find_if(environment, [](const auto& variable) {
#ifdef _WIN32
    return std::ranges::equal(variable.first, std::string_view("PATH"), [](char a, char b) {
      return std::toupper(static_cast<unsigned char>(a)) == b;
    });
#else
    return variable.first == "PATH";
#endif
  });
  if (path == environment.end()) {
    return {};
  }
#ifdef _WIN32
  constexpr char separator = ';';
  const std::vector<std::string> names = {"pkg-config.exe", "pkgconf.exe"};
#else
  constexpr char separator = ':';
  const std::vector<std::string> names = {"pkg-config", "pkgconf"};
#endif
  for (const std::string& name : names) {
    std::size_t start = 0;
    const std::string& value = path->second;
    while (start <= value.size()) {
      const std::size_t end = std::min(value.find(separator, start), value.size());
      const fs::path candidate = fs::path(value.substr(start, end - start)) / name;
      std::error_code error;
      if (end > start && candidate.is_absolute() && fs::is_regular_file(candidate, error)) {
        return candidate;
      }
      start = end + 1;
    }
  }
  return {};
}

Result<MachinePkgConfig> machine_pkg_config(const fs::path& folder,
                                            const std::vector<std::string>& patterns,
                                            const std::map<std::string, std::string>& environment) {
#ifdef _WIN32
  constexpr char separator = ';';
#else
  constexpr char separator = ':';
#endif
  const auto split = [](const std::string& value, char by) {
    std::vector<fs::path> out;
    std::size_t start = 0;
    while (start <= value.size()) {
      const std::size_t end = std::min(value.find(by, start), value.size());
      if (end > start) {
        out.emplace_back(value.substr(start, end - start));
      }
      start = end + 1;
    }
    return out;
  };
  const auto variable = [&](const char* name) {
    const auto it = environment.find(name);
    return it == environment.end() ? std::string() : it->second;
  };
  std::vector<fs::path> folders = split(variable("PKG_CONFIG_PATH"), separator);
  if (const std::string libdir = variable("PKG_CONFIG_LIBDIR"); !libdir.empty()) {
    for (fs::path& dir : split(libdir, separator)) {
      folders.push_back(std::move(dir));
    }
  } else if (const fs::path program = machine_pkg_config_program(environment); !program.empty()) {
    Command command;
    command.program = program;
    command.base_env = environment;
    command.args = {"--variable", "pc_path", "pkg-config"};
    if (const auto captured = capture(command); captured && captured->exit_code == 0) {
      std::string out = captured->out;
      std::erase(out, '\n');
      std::erase(out, '\r');
      for (fs::path& dir : split(out, separator)) {
        folders.push_back(std::move(dir));
      }
    }
  }

  MachinePkgConfig result;
  result.folder = folder;
  std::map<std::string, std::string> copies;
  for (const auto& [name, file] : pc_closure(pc_files_in(folders), patterns)) {
    auto text = read_file(file);
    if (!text) {
      return std::unexpected(text.error());
    }
    // A copy elsewhere would move ${pcfiledir}, which relocatable .pc files (vcpkg's, Conan's)
    // build their paths from.
    std::string copy;
    const std::string original = file.parent_path().generic_string();
    for (std::size_t pos = 0;;) {
      const std::size_t at = text->find("${pcfiledir}", pos);
      copy += text->substr(pos, at == std::string::npos ? std::string::npos : at - pos);
      if (at == std::string::npos) {
        break;
      }
      copy += original;
      pos = at + 12;
    }
    const PcLinks links = pc_links(copy);
    result.libraries.insert(result.libraries.end(), links.libraries.begin(),
                            links.libraries.end());
    result.headers.insert(result.headers.end(), links.headers.begin(), links.headers.end());
    result.modules.push_back(name);
    copies.emplace(name + ".pc", std::move(copy));
  }
  std::error_code error;
  fs::create_directories(folder, error);
  if (error) {
    return fail("cannot create " + folder.string() + ": " + os_message(error));
  }
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (!copies.contains(it->path().filename().string())) {
      std::error_code ignored;
      fs::remove_all(it->path(), ignored);
    }
  }
  for (const auto& [name, text] : copies) {
    if (auto written = write_file_if_changed(folder / name, text); !written) {
      return std::unexpected(written.error());
    }
  }
  for (auto* list : {&result.libraries, &result.headers}) {
    std::ranges::sort(*list);
    list->erase(std::unique(list->begin(), list->end()), list->end());
  }
  return result;
}

std::vector<std::string> system_header_names() {
  std::vector<std::string> names;
  for (const SystemPackage& package : system_packages()) {
    for (const std::string_view header : package.headers) {
      if (std::ranges::find(names, header) == names.end()) {
        names.emplace_back(header);
      }
    }
  }
  return names;
}

std::map<std::string, std::string> dependency_default_options(const fs::path& python) {
  std::map<std::string, std::string> options = {
      {"BUILD_SHARED_LIBS", "OFF"},
      {"BUILD_TESTING", "OFF"},
      {"CMAKE_INSTALL_INCLUDEDIR", "include"},
      {"CMAKE_INSTALL_LIBDIR", "lib"},
      {"CMAKE_POLICY_VERSION_MINIMUM", "3.5"},
      // export(PACKAGE) would write into the user's package registry, ~/.cmake/packages.
      {"CMAKE_EXPORT_NO_PACKAGE_REGISTRY", "ON"},
      {"CMAKE_EXPORT_PACKAGE_REGISTRY", "OFF"},
      {"CPM_USE_LOCAL_PACKAGES", "ON"},
      {"FETCHCONTENT_FULLY_DISCONNECTED", "ON"},
  };
  if (!python.empty()) {
    for (const std::string_view name : python_variables) {
      options[std::string(name)] = path_text(python);
    }
  }
  return options;
}

std::map<std::string, std::string> offline_environment(const fs::path& home) {
  // A proxy whose port does not exist: a download fails at once, before any name is looked up,
  // with curl's "couldn't resolve proxy", which ExternalProject's download step does not retry.
  // One where nothing listens fails with "couldn't connect", and one whose name alone is wrong
  // fails in CMake 3.31 on Linux with "couldn't resolve host": both are retried, with waits of up
  // to a minute and a half. A program that reads the port in another way still finds a name that
  // never resolves (RFC 6761 reserves `.invalid`).
  constexpr std::string_view dead_proxy = "http://mud-offline.invalid:99999";
  std::map<std::string, std::string> env;
  for (const char* name : {"HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY"}) {
    env[name] = dead_proxy;
    env[lower(name)] = dead_proxy;
  }
  env["GIT_ALLOW_PROTOCOL"] = "file";
  env["GIT_CEILING_DIRECTORIES"] = home.string();
  return env;
}

} // namespace mud

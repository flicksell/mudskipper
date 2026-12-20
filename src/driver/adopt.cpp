// Adoption of a CMake project that does not use mud yet: the project's own toolchain file, mud
// init's observing configure and what `mud status` reads of the last configure.
// Rules: docs/adopting.md, docs/contracts/cli.md (`init`, `status`) and interception.md ("Left
// to the machine").
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "driver/driver.hpp"
#include "driver/wrapped.hpp"
#include "gen/gen.hpp"
#include "intercept/intercept.hpp"
#include "manifest/manifest.hpp"
#include "nlohmann/json.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// A toolchain file as `[cmake] toolchain` names it: relative to the project when inside it.
// Nothing for a value with CMake preset macros other than ${sourceDir} and $env/$penv.
std::optional<std::string> toolchain_entry(const fs::path& project_root, std::string value) {
  for (const std::string_view macro : {"${sourceDir}/", "${sourceDir}\\"}) {
    if (value.starts_with(macro)) value.erase(0, macro.size());
  }
  if (value.starts_with("$penv{")) value.replace(0, 6, "$env{");
  std::replace(value.begin(), value.end(), '\\', '/');
  if (value.empty() || value.find("${") != std::string::npos ||
      value.find('$', value.starts_with("$env{") ? 1 : 0) != std::string::npos) {
    return std::nullopt;
  }
  const fs::path path(value);
  if (path.is_absolute()) {
    std::error_code error;
    const fs::path relative = fs::relative(path, project_root, error);
    if (!error && !relative.empty() && !relative.generic_string().starts_with("..")) {
      value = relative.generic_string();
    }
  }
  if (!resolve_toolchain(project_root, value)) return std::nullopt;
  return value;
}

// The toolchain file named by a configure preset of CMakePresets.json, the first that names one.
std::optional<std::string> preset_toolchain(const fs::path& project_root) {
  const auto text = read_file(project_root / "CMakePresets.json");
  if (!text) return std::nullopt;
  const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) return std::nullopt;
  const auto presets = json.find("configurePresets");
  if (presets == json.end() || !presets->is_array()) return std::nullopt;
  for (const nlohmann::json& preset : *presets) {
    if (!preset.is_object()) continue;
    std::string value;
    if (const auto file = preset.find("toolchainFile");
        file != preset.end() && file->is_string()) {
      value = file->get<std::string>();
    } else if (const auto cache = preset.find("cacheVariables");
               cache != preset.end() && cache->is_object()) {
      const auto entry = cache->find("CMAKE_TOOLCHAIN_FILE");
      if (entry != cache->end() && entry->is_string()) {
        value = entry->get<std::string>();
      } else if (entry != cache->end() && entry->is_object() && entry->contains("value") &&
                 (*entry)["value"].is_string()) {
        value = (*entry)["value"].get<std::string>();
      }
    }
    if (value.empty()) continue;
    if (auto entry = toolchain_entry(project_root, value)) return entry;
  }
  return std::nullopt;
}

std::string tail(std::string_view text, std::size_t lines) {
  std::size_t at = text.size();
  if (at > 0 && text[at - 1] == '\n') --at;
  for (std::size_t seen = 0; at > 0; --at) {
    if (text[at - 1] == '\n' && ++seen == lines) break;
  }
  return std::string(text.substr(at));
}

// The pkg-config modules a configure found, from its cache: FindPkgConfig keeps
// `<prefix>_MODULE_NAME` and `<prefix>_PREFIX` for each module it found.
std::vector<FoundModule> found_modules(const fs::path& build_dir) {
  std::vector<FoundModule> found;
  const auto text = read_file(build_dir / "CMakeCache.txt");
  if (!text) return found;
  std::map<std::string, std::string> names;    // cache prefix -> module
  std::map<std::string, std::string> prefixes; // cache prefix -> its prefix variable
  std::string_view rest = *text;
  while (!rest.empty()) {
    const std::size_t end = rest.find('\n');
    std::string_view line = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    const std::size_t colon = line.find(":INTERNAL=");
    if (colon == std::string_view::npos) continue;
    const std::string_view key = line.substr(0, colon);
    const std::string value(line.substr(colon + 10));
    for (const auto& [suffix, into] : {std::pair{std::string_view("_MODULE_NAME"), &names},
                                       std::pair{std::string_view("_PREFIX"), &prefixes}}) {
      if (key.ends_with(suffix) && key.size() > suffix.size()) {
        (*into)[std::string(key.substr(0, key.size() - suffix.size()))] = value;
      }
    }
  }
  for (const auto& [key, name] : names) {
    if (name.empty()) continue;
    const auto prefix = prefixes.find(key);
    FoundModule module{name, prefix == prefixes.end() ? "" : prefix->second};
    const auto same = std::ranges::find(found, name, &FoundModule::name);
    if (same == found.end()) {
      found.push_back(std::move(module));
    } else if (same->prefix.empty()) {
      same->prefix = module.prefix;
    }
  }
  std::ranges::sort(found, {}, &FoundModule::name);
  return found;
}

Lookups lookups_of(const fs::path& build_dir) {
  Lookups lookups;
  if (auto requests = read_requests(build_dir / names::project_hook_dir)) {
    lookups.requests = std::move(*requests);
  }
  lookups.modules = found_modules(build_dir);
  lookups.variables = read_machine_variables(build_dir / names::project_hook_dir);
  if (wrapped::has_reply(build_dir)) {
    if (auto subprojects = wrapped::subprojects(build_dir)) {
      lookups.subprojects = std::move(*subprojects);
    }
  }
  return lookups;
}

void remove_quietly(const fs::path& path) {
  std::error_code error;
  fs::remove_all(path, error);
}

} // namespace

std::optional<ProjectToolchain> find_project_toolchain(const fs::path& project_root) {
  if (auto entry = preset_toolchain(project_root)) return ProjectToolchain{*entry, "CMakePresets.json"};
  if (const auto value = get_env("CMAKE_TOOLCHAIN_FILE")) {
    if (auto entry = toolchain_entry(project_root, *value)) {
      return ProjectToolchain{*entry, "CMAKE_TOOLCHAIN_FILE"};
    }
  }
  std::error_code error;
  if (fs::is_regular_file(project_root / "vcpkg.json", error)) {
    // VCPKG_ROOT only: CI images set VCPKG_INSTALLATION_ROOT whether or not the project uses
    // vcpkg there.
    if (auto entry =
            toolchain_entry(project_root, "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")) {
      return ProjectToolchain{*entry, "VCPKG_ROOT"};
    }
  }
  for (const char* folder :
       {"build", "build/generators", "build/Release/generators", "build/Debug/generators"}) {
    const std::string file = std::string(folder) + "/conan_toolchain.cmake";
    if (fs::is_regular_file(project_root / file, error)) {
      return ProjectToolchain{file, "Conan"};
    }
  }
  return std::nullopt;
}

Result<Observation> observe(const fs::path& project_root,
                            const std::optional<std::string>& toolchain) {
  fs::path chained;
  if (toolchain) {
    auto resolved = resolve_toolchain(project_root, *toolchain);
    if (!resolved) return std::unexpected(resolved.error());
    chained = std::move(*resolved);
  }
  auto tools = ensure_tools();
  if (!tools) return std::unexpected(tools.error());
  auto compiler = detect_compiler();
  if (!compiler) return std::unexpected(compiler.error());
  auto home = home_dir();
  if (!home) return std::unexpected(home.error());
  auto hook_file = install_hook(*home);
  if (!hook_file) return std::unexpected(hook_file.error());
  auto hook = hook_state(Graph{}, *tools, *compiler);
  if (!hook) return std::unexpected(hook.error());

  const fs::path dir = project_root / names::project_dir;
  std::error_code error;
  const bool had_dir = fs::exists(dir, error);
  const fs::path build_dir = dir / "observe";
  const fs::path plain_dir = dir / "observe-plain";
  // Whatever happens, nothing of the observation stays. Declared before the project lock, so that
  // the lock is let go of first and `.mud` can go too.
  struct Cleanup {
    fs::path dir, build_dir, plain_dir;
    bool had_dir;
    bool armed = false; // only once `.mud` is known not to be a link
    ~Cleanup() {
      if (!armed) return;
      remove_quietly(build_dir);
      remove_quietly(plain_dir);
      if (!had_dir) remove_quietly(dir);
    }
  } cleanup{dir, build_dir, plain_dir, had_dir};
  // `.mud` as every command takes it: refused when it is a link (generated-cmake.md).
  auto lock = lock_project(project_root);
  if (!lock) return std::unexpected(lock.error());
  cleanup.armed = true;
  remove_quietly(build_dir);
  remove_quietly(plain_dir);

  // Every lookup goes to the machine: what is found there is what the project uses today.
  const std::map<std::string, std::string> user = inherited_environment();
  // On Linux the hook's judgement of what find_library and kin find under /usr stays on: what it
  // refuses is what the project's own calls find only on the machine. Inside find_package, where
  // everything is the machine's, it is off.
  hook->machine = {"*"};
  hook->machine_variables = {"*"};
  hook->observe = true;
  hook->machine_environment_names = machine_environment_names(user);
  for (const std::string& name : hook->machine_environment_names) {
    if (const auto it = user.find(name); it != user.end()) {
      hook->machine_environment.emplace(name, it->second);
    }
  }
  hook->machine_pkg_config = machine_pkg_config_program(user);
  const fs::path hook_dir = build_dir / names::project_hook_dir;
  if (auto written = write_hook_state(hook_dir, *hook); !written) {
    return std::unexpected(written.error());
  }
  if (auto written = write_file(wrapped::query_file(build_dir), ""); !written) {
    return std::unexpected(written.error());
  }
  const Profile profile = make_profile(*compiler, *tools, ProfileName::dev, 20, false);
  const fs::path toolchain_path = build_dir / "toolchain.cmake";
  if (auto written =
          write_file(toolchain_path, toolchain_file(profile, false, chained, wrapped_error_file));
      !written) {
    return std::unexpected(written.error());
  }

  // pkg-config as the user runs it: their program, their search path.
  std::map<std::string, std::string> env = build_environment(*compiler);
  for (const char* name : {"PKG_CONFIG_PATH", "PKG_CONFIG_LIBDIR", "PKG_CONFIG_SYSROOT_DIR"}) {
    if (const auto it = user.find(name); it != user.end()) env[name] = it->second;
  }
  if (!hook->machine_pkg_config.empty()) env["PKG_CONFIG"] = hook->machine_pkg_config.string();

  Command configure;
  configure.program = tools->cmake;
  configure.base_env = env;
  configure.args = {"-S", project_root.string(), "-B", build_dir.string(), "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.string(),
                    "-DCMAKE_TOOLCHAIN_FILE=" + toolchain_path.string(),
                    "-DCMAKE_BUILD_TYPE=" + profile.build_type,
                    "-DMUD_PROFILE=dev"};
  for (std::string& argument : hook_arguments(*hook_file, hook_dir, {})) {
    configure.args.push_back(std::move(argument));
  }
  if (!tools->python.empty()) {
    for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
      configure.args.push_back("-D" + std::string(name) + "=" + tools->python.string());
    }
  }
  configure.args.push_back("-DCPM_USE_LOCAL_PACKAGES=ON");
  configure.args.push_back("-DCMAKE_POLICY_VERSION_MINIMUM=3.5");
  configure.args.push_back("--no-warn-unused-cli");
  detail(display(configure));
  auto result = capture(configure);
  if (!result) return std::unexpected(result.error());

  Observation observation;
  observation.configured = result->exit_code == 0;
  observation.lookups = lookups_of(build_dir);
  if (observation.configured) return observation;
  // The toolchain check says what went wrong itself (toolchain.md, "A chained toolchain file").
  if (const auto text = read_file(build_dir / wrapped_error_file); text && !text->empty()) {
    const std::size_t newline = text->find('\n');
    std::string help = newline == std::string::npos ? "" : text->substr(newline + 1);
    while (!help.empty() && (help.back() == '\n' || help.back() == '\r')) help.pop_back();
    return fail(text->substr(0, newline), std::move(help), exit_usage);
  }

  // Plain CMake, as the user would run it here: whose failure is it?
  Command plain;
  plain.program = tools->cmake;
#ifdef _WIN32
  plain.base_env = compiler->environment;
#endif
  plain.args = {"-S", project_root.string(), "-B", plain_dir.string(), "-G", "Ninja",
                "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.string(),
                "-DCMAKE_C_COMPILER=" + compiler->cc.string(),
                "-DCMAKE_CXX_COMPILER=" + compiler->cxx.string(),
                "-DCMAKE_BUILD_TYPE=" + profile.build_type};
  if (!chained.empty()) plain.args.push_back("-DCMAKE_TOOLCHAIN_FILE=" + chained.string());
  detail(display(plain));
  auto plain_result = capture(plain);
  if (!plain_result) return std::unexpected(plain_result.error());
  observation.plain_configured = plain_result->exit_code == 0;
  const Captured& failed = observation.plain_configured ? *result : *plain_result;
  // From CMake's first error, which explains the failure, else the end.
  const std::string all = failed.out + failed.err;
  const std::size_t first_error = all.find("CMake Error");
  observation.output = first_error == std::string::npos ? tail(all, 40)
                                                        : all.substr(first_error, 6000) + "\n";
  return observation;
}

std::optional<Lookups> last_configure(const fs::path& project_root) {
  for (const char* profile : {"dev", "release"}) {
    const fs::path build_dir = project_root / names::project_dir / "build" / profile;
    if (has_requests(build_dir / names::project_hook_dir)) return lookups_of(build_dir);
  }
  return std::nullopt;
}

} // namespace mud

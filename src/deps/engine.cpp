// The dependency engine: fetches, configures through the hook, reads the request log, builds,
// checks and installs each package into the store, keeps mud.lock up to date, and edits the
// manifest for `add`, `remove` and `update`. Every decision is made by the functions of
// plan.hpp; this file gathers their input and carries out their answers.
#include "deps/deps.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "deps/backends.hpp"
#include "deps/downloads.hpp"
#include "deps/failure.hpp"
#include "deps/host_programs.hpp"
#include "deps/plan.hpp"
#include "deps/unbuilt.hpp"
#include "deps/trim.hpp"
#include "gen/gen.hpp"
#include "index/index.hpp"
#include "inspect/inspect.hpp"
#include "intercept/intercept.hpp"
#include "intercept/system_pkgconfig.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/workspace.hpp"
#include "model/package.hpp"
#include "nlohmann/json.hpp"
#include "source/source.hpp"
#include "store/store.hpp"
#include "util/build_output.hpp"
#include "util/distribution.hpp"
#include "util/fetch.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;
using deps::ManifestDep;
using deps::PackageSpec;

std::string ticked(std::string_view name) { return "`" + std::string(name) + "`"; }

// An error about dependency `name`, which every such error names (cli.md, "Dependency errors").
Error about(std::string_view name, Error error) {
  if (error.message.find(ticked(name)) == std::string::npos) {
    error.message = ticked(name) + ": " + error.message;
  }
  return error;
}

std::string lower(std::string text) {
  for (char& c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

Os current_os() {
#if defined(__APPLE__)
  return Os::macos;
#elif defined(_WIN32)
  return Os::windows;
#else
  return Os::linux_os;
#endif
}

// The system `compiler` builds for; not set when it is none of the three.
std::optional<Os> system_built_for(const Compiler& compiler) {
  if (!compiler.target) {
    return current_os();
  }
  const std::string system = system_of(*compiler.target);
  for (const Os os : {Os::linux_os, Os::macos, Os::windows}) {
    if (system == to_string(os)) {
      return os;
    }
  }
  return std::nullopt;
}

// Whether the machine's own libraries are for another system than `compiler` builds for.
bool foreign(const Compiler& compiler) { return compiler.target && compiler.target->foreign; }

// The commands of `targets`, or of all that Ninja builds by default in `build_dir`, one a line.
// Empty when it cannot say.
std::string commands_in(const Tools& tools, const fs::path& build_dir,
                        const std::vector<std::string>& targets = {}) {
  Command list;
  list.program = tools.ninja;
  list.args = {"-C", build_dir.string(), "-t", "commands"};
  list.args.insert(list.args.end(), targets.begin(), targets.end());
  auto printed = capture(list);
  return printed && printed->exit_code == 0 ? std::move(printed->out) : std::string();
}

// Whether the `configure` in `work_dir` that a recipe for autoconf's scripts runs is not one.
bool own_configure_script(const CommandsRecipe& recipe, const fs::path& work_dir) {
  return deps::build_system(recipe) == deps::BuildSystem::autoconf &&
         !deps::made_by_autoconf(read_file(work_dir / "configure").value_or(""));
}

// Why a library's recipe cannot be aimed at the target of `compiler`, when it cannot (backends.md,
// "For another system"). `work_dir` is empty while its source is not fetched.
std::optional<Error> unreached_by_target(const std::string& name, const Settings& settings,
                                         const Compiler& compiler, const fs::path& work_dir) {
  if (!compiler.target || !settings.commands || settings.build != "commands" ||
      std::ranges::all_of(settings.commands->tools, [](const std::string& tool) {
        return tool == "cmake" || tool == "ninja"; // CMake finds the toolchain file by itself
      })) {
    return std::nullopt;
  }
  const deps::BuildSystem system = deps::build_system(*settings.commands);
  const TargetCommands& commands = compiler.target->commands;
  const std::string help = "switch off what needs it with `options`, or build it for that system "
                           "yourself and link it in the project's CMake";
  if (commands.processors > 1 && system != deps::BuildSystem::other) {
    return Error{ticked(name) + " is built by its own build system, which " +
                     std::string(names::tool) + " can aim at one processor only, and " +
                     ticked(compiler.target->file.generic_string()) + " names " +
                     std::to_string(commands.processors),
                 "name one processor in CMAKE_OSX_ARCHITECTURES, or " + help, exit_failure};
  }
  if (system != deps::BuildSystem::other &&
      (system != deps::BuildSystem::autoconf || !commands.crosses || !commands.triple.empty()) &&
      (work_dir.empty() || !own_configure_script(*settings.commands, work_dir))) {
    return std::nullopt;
  }
  return Error{ticked(name) + " is built by its own build system, which " +
                   std::string(names::tool) + " cannot aim at " + compiler.target->name + " yet",
               help, exit_failure};
}

// Why a library with `settings`, but for that request, cannot be built as a shared one, when it cannot
// (interception.md, "Shared libraries").
std::optional<Error> shared_refused(const std::string& name, const Settings& settings,
                                    const fs::path& work_dir, bool mud_project,
                                    const Profile& profile) {
  const std::string option(shared_option);
  const auto refuse = [&](const std::string& why, std::string help) {
    return Error{ticked(name) + " is asked for as a shared library (" + ticked(option) + "), " + why,
                 std::move(help), exit_failure};
  };
  const std::string without = "remove " + ticked(option) + " from its entry for the static library";
  if (mud_project) {
    return refuse("and it is a mud project, which mud builds as a static one", without);
  }
  if (settings.build == "commands" &&
      (current_os() == Os::windows ||
       deps::build_system(*settings.commands) == deps::BuildSystem::other ||
       own_configure_script(*settings.commands, work_dir))) {
    return refuse("and it is built by the commands of a recipe, which make a static one",
                  without + "; a library with a CMake build of its own or a `sources` recipe can be "
                            "a shared one, and on Linux and macOS one with an `autotools` or "
                            "`meson` recipe");
  }
  if (profile.msvc_runtime && profile.msvc_runtime->starts_with("MT")) {
    return refuse("and this project links the static MSVC runtime, of which each DLL would have a "
                  "copy of its own",
                  "use the DLL runtime, or " + without);
  }
  return std::nullopt;
}

// The folders of the Vulkan SDK that VULKAN_SDK names: that one, and on macOS MoltenVK beside it,
// where CMake's Find module looks too.
std::vector<fs::path> vulkan_sdk_folders() {
  const std::string sdk = get_env("VULKAN_SDK").value_or("");
  if (sdk.empty()) {
    return {};
  }
  std::vector<fs::path> folders = {sdk};
  if (current_os() == Os::macos) {
    folders.push_back((fs::path(sdk) / ".." / "MoltenVK").lexically_normal());
  }
  return folders;
}

// What the hook is told about `packages`: each with the closure of what it was built against,
// found among `all`.
HookState make_hook_state(const std::vector<const ResolvedPackage*>& packages,
                          const std::map<std::string, const ResolvedPackage*>& all,
                          bool python, const Compiler& compiler) {
  HookState state;
  state.known = deps::known_packages(packages, all);
  state.system_allowlist = system_allowlist(system_built_for(compiler));
  state.tool_allowlist = tool_allowlist(python);
  for (const ResolvedPackage* package : packages) {
    for (const fs::path& library : package->shared) {
      if (const fs::path folder = library.parent_path();
          std::ranges::find(state.run_paths, folder) == state.run_paths.end()) {
        state.run_paths.push_back(folder);
      }
    }
  }
  if (foreign(compiler)) {
    return state; // the Vulkan SDK of this machine is for this machine
  }
  // Vulkan's loader is searched on the machine, with the user's VULKAN_SDK (interception.md).
  state.system_machine = system_machine_allowlist();
  set_machine_environment(state, inherited_environment());
  if (std::ranges::any_of(packages, &ResolvedPackage::vulkan_sdk)) {
    state.sdks = vulkan_sdk_folders();
  }
  return state;
}

void remove_quietly(const fs::path& path) {
  (void)remove_tree(path);
}

void print_output(const Captured& captured) {
  if (verbosity() == Verbosity::verbose) {
    return; // shown as it arrived
  }
  print_tool_output(captured);
}

// One step of a dependency build. Its output goes to the log, and with -v to stderr as well.
// The caller prints `out` when the step's failure is the error.
Result<Captured> run_logged(const Command& command, const fs::path& log, bool builds = false) {
  detail(display(command));
  std::error_code ignored;
  fs::create_directories(log.parent_path(), ignored);
  std::ofstream(log, std::ios::app) << "$ " << display(command) << '\n';
  const auto run_step = [&]() -> Result<Captured> {
    if (verbosity() == Verbosity::verbose) {
      return capture_and_print(command); // shown as it arrives
    }
    if (!builds || !shows_progress()) {
      return capture(command);
    }
    BuildOutput steps({.terminal = true, .steps_only = true, .root = {}, .started = {}});
    Command step = command;
    step.on_output = [&](std::string_view text) { steps.write(text); };
    auto captured = capture(step);
    steps.finish();
    end_if_interrupted();
    return captured;
  };
  auto captured = run_step();
  if (!captured) {
    return std::unexpected(captured.error());
  }
  std::ofstream(log, std::ios::app) << captured->out << captured->err;
  return captured;
}

// The help of a configure, build or install that failed with `output`, of the package whose source
// is in `source_dir`, or was built from `copy`, the private copy of it: the log, and that the disk
// was full, which submodule was not fetched, or that a program built for the target of `compiler`
// was started here, when the output says so. `recipe`: its build is not CMake's.
std::string failure_help(const fs::path& log, const Captured& output, const fs::path& source_dir,
                         const fs::path& copy, const Pin& pin, const Compiler& compiler,
                         bool recipe = false) {
  std::string help = "see " + log.string();
  const std::string text = output.out + "\n" + output.err;
  if (disk_full(text)) {
    return "the disk is full: free some space and build again; " + help;
  }
  if (compiler.target && deps::wants_to_run(text)) {
    return "its configure runs a program that it has just built, for " + compiler.target->name +
           ", which this machine cannot start" +
           (compiler.target->emulator.empty()
                ? ": set CMAKE_CROSSCOMPILING_EMULATOR in " +
                      ticked(compiler.target->file.generic_string()) +
                      " to a program that runs those"
                : ", also through " + ticked(compiler.target->emulator.front())) +
           "; " + help;
  }
  if (recipe && compiler.target && deps::foreign_program(text, "")) {
    return "its build runs a program that it has just built, for " + compiler.target->name +
           ", which this machine cannot start: this library cannot be built for another system by "
           "its own build system; build it there and link it in the project's CMake, or switch off "
           "what needs it; " + help;
  }
  // The log is beside the build folder, under its name.
  if (compiler.target &&
      deps::foreign_program(text, read_file(fs::path(log).replace_extension() / "build.ninja")
                                      .value_or(""))) {
    return "its build runs a program that it has just built, for " + compiler.target->name +
           ", which this machine cannot start, and " + std::string(names::tool) +
           " could not put one for this machine in its place: set CMAKE_CROSSCOMPILING_EMULATOR in " +
           ticked(compiler.target->file.generic_string()) + " to a program that runs those; " + help;
  }
  if (pin.kind == Pin::Kind::git) {
    const std::vector<std::string> folders = unfetched_submodules(source_dir);
    if (const auto folder = deps::unfetched_submodule(
            text, folders, {source_dir.generic_string(), copy.generic_string()})) {
      const bool nested = std::ranges::any_of(pin.submodules.paths, [&](const std::string& path) {
        return folder->starts_with(path + "/");
      });
      help += folder->empty() ? "; its source has submodules that were not fetched: list those it "
                                "needs in `submodules`, or set `submodules = true`"
              : nested        ? "; " + ticked(*folder) + " in its source is a submodule of a "
                                "submodule, which was not fetched: set `submodules = true`"
                              : "; " + ticked(*folder) + " in its source is a submodule, which was "
                                "not fetched: add it to `submodules`, or set `submodules = true`";
    }
  }
  if (const std::string file = lfs_pointer(source_dir);
      !file.empty() && pin.kind != Pin::Kind::path) {
    help += "; its source keeps files in Git LFS, such as `" + file + "`, which mud does not "
            "fetch: if the build needs them, use a release archive that holds them, or a `path` to "
            "a clone";
  }
  return help;
}

// What a declared PATCH_COMMAND applies, for a status line: the names of the patch files it names, or
// the command itself when it names none.
std::string patch_files(const std::string& command) {
  std::string files;
  std::size_t start = 0;
  while (start < command.size()) {
    std::size_t end = command.find(' ', start);
    if (end == std::string::npos) {
      end = command.size();
    }
    const fs::path word(command.substr(start, end - start));
    if (word.extension() == ".patch" || word.extension() == ".diff") {
      files += (files.empty() ? "" : ", ") + word.filename().string();
    }
    start = end + 1;
  }
  return files.empty() ? "`" + command + "`" : files;
}

// The CMake builds that a dependency's build started by itself (ExternalProject, a nested
// `cmake`): every folder under its build folder, other than that folder and anything under a
// CMakeFiles folder, that holds a CMakeCache.txt. Sorted, so the first leak reported is the same on every run.
std::vector<fs::path> nested_builds(const fs::path& build_dir) {
  std::vector<fs::path> out;
  std::error_code error;
  for (fs::recursive_directory_iterator
           it(build_dir, fs::directory_options::skip_permission_denied, error),
       end;
       !error && it != end; it.increment(error)) {
    // CMake's own check projects (check_language, try_compile: CMakeFiles/CheckCXX,
    // CMakeScratch, CMakeTmp) give the configure that ran them only their result, which is in
    // its own cache.
    std::error_code not_folder;
    if (it->path().filename() == "CMakeFiles" && it->is_directory(not_folder)) {
      it.disable_recursion_pending();
      continue;
    }
    if (it->path().filename() == "CMakeCache.txt" && it->path().parent_path() != build_dir) {
      out.push_back(it->path().parent_path());
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

// A leak the checks found, as the error of `name`'s build.
Error leaked(std::string_view name, const std::vector<Leak>& leaks, const fs::path& source) {
  const Leak& leak = leaks.front();
  // One in the library's own folder is refused for where a link leads.
  const fs::path inside = leak.path.lexically_normal().lexically_relative(source.lexically_normal());
  if (!inside.empty() && *inside.begin() != "..") {
    std::error_code error;
    return Error{ticked(name) + " is built from " + leak.path.string() +
                     ", which a link leads out of its folder, to " +
                     fs::weakly_canonical(leak.path, error).string(),
                 "a library used as a dependency is built from its own folder alone: move what the "
                 "link leads to into it",
                 exit_failure};
  }
  return Error{ticked(name) + " picked up " + leak.path.string() + " from the machine (" +
                   leak.where + ")",
               "declare the package it belongs to as a dependency, or switch the feature off "
               "with `options`",
               exit_failure};
}

// On Linux: what under the platform roots is the platform's (interception.md, "Leak checks").
// The system .pc folder, refreshed here, holds what the platform's packages are.
// Nothing for another system, whose platform is a sysroot: all of it, as an SDK is.
Result<std::optional<PlatformContents>> platform_contents(const fs::path& home,
                                                          const Compiler& compiler) {
  if (current_os() != Os::linux_os || foreign(compiler)) {
    return std::nullopt;
  }
  if (auto refreshed = hook_environment(home, {}); !refreshed) {
    return std::unexpected(refreshed.error());
  }
  return linux_platform_contents(system_pc_dir(home));
}

// Tells the hook what the platform's libraries and headers are.
void set_platform(HookState& state, const std::optional<PlatformContents>& platform,
                  const Compiler& compiler) {
  if (platform) {
    state.platform_roots = platform_roots(compiler);
    state.platform_libraries = platform->libraries;
    state.platform_headers = platform->headers;
  } else {
    state.platform_sdk = platform_roots(compiler);
  }
}

#ifdef _WIN32
constexpr char path_separator = ';'; // of PATH
#else
constexpr char path_separator = ':'; // of PATH
#endif

// The version that `meson --version` answered with, or empty.
std::string version_said(const Captured& answer) {
  return answer.exit_code == 0 ? answer.out.substr(0, answer.out.find_first_not_of("0123456789."))
                               : std::string();
}

struct IndexTool {
  fs::path program; // of the index's package of the tool's name; empty when there is none to use
  std::string why;  // it has one that this machine cannot use: which, and the reason
};

// backends.md, "Running", step 1: each tool of a `commands` recipe, looked for in the build
// environment's PATH (on Windows Visual Studio's, which holds nmake) and then in the user's;
// `own` holds mud's CMake and Ninja, for a machine without them, and the Python it chose. A Meson
// older than the library's own meson.build, in `source`, asks for is passed over. What the machine
// lacks `from_index` may give, at the least version given (empty: any).
Result<std::map<std::string, fs::path>> find_tools(std::string_view name,
                                                   const std::vector<std::string>& tools,
                                                   const Compiler& compiler, const Tools& own,
                                                   const fs::path& source,
                                                   const std::function<IndexTool(
                                                       const std::string&, const std::string&,
                                                       const std::string&)>& from_index) {
  const std::string paths[] = {build_environment(compiler)["PATH"],
                               get_env("PATH").value_or("")};
  std::map<std::string, fs::path> found;
  for (const std::string& tool : tools) {
#ifdef _WIN32
    // python.org's Python has no python3.exe there, and the Microsoft Store's stub is one.
    if (tool == "python3" && !own.python.empty()) {
      found[tool] = own.python;
      continue;
    }
#endif
    fs::path passed_over; // Windows: an MSYS or Cygwin program of that name
    const std::string needed =
        tool == "meson" ? deps::meson_needed(read_file(source / "meson.build").value_or(""))
                        : std::string();
    std::string old; // "/usr/bin/meson is 1.3.2"
    // With a version to look for, each folder by itself: a newer one may stand behind an older.
    std::vector<std::string> places(std::begin(paths), std::end(paths));
    if (!needed.empty()) {
      places.clear();
      for (const std::string& path : paths) {
        for (std::size_t begin = 0; begin <= path.size();) {
          const std::size_t end = std::min(path.find(path_separator, begin), path.size());
          places.push_back(path.substr(begin, end - begin));
          begin = end + 1;
        }
      }
      std::erase(places, "");
    }
    for (const std::string& path : places) {
      if (auto program = find_program(tool, path, &passed_over)) {
        if (!needed.empty()) {
          Command ask;
          ask.program = *program;
          ask.args = {"--version"};
          const auto answer = capture(ask);
          const std::string version = answer ? version_said(*answer) : std::string();
          if (!version.empty() && compare_versions(version, needed) < 0) {
            if (old.empty()) {
              old = program->string() + " is " + version;
            }
            continue;
          }
        }
        found[tool] = std::move(*program);
        break;
      }
    }
    if (!found.contains(tool) && (tool == "cmake" || tool == "ninja")) {
      found[tool] = tool == "cmake" ? own.cmake : own.ninja;
    }
    std::string tried; // what came of the index's, when that has one
    if (!found.contains(tool)) {
      IndexTool built = from_index(tool, needed, old);
      if (!built.program.empty()) {
        found[tool] = std::move(built.program);
        continue;
      }
      if (!built.why.empty()) {
        tried = "; " + built.why;
      }
    }
    if (!found.contains(tool) && !needed.empty()) {
      return fail(ticked(name) + " needs " + ticked(tool) + " " + needed + " or newer" +
                      (old.empty() ? ", which is not installed" : ", and " + old) + tried,
                  deps::new_meson_help(needed, current_os(), host_os_release(), !old.empty()));
    }
    if (!found.contains(tool)) {
      std::string help = deps::tool_install_help(tool, current_os(), host_os_release(), "");
      if (!passed_over.empty()) {
        help = passed_over.string() + " is an MSYS or Cygwin program, not a Windows one; " + help;
      }
      return fail(ticked(name) + " needs " + ticked(tool) + ", which is not installed" + tried,
                  std::move(help));
    }
  }
  return found;
}

// ---------------------------------------------------------------------------- the manifest

ManifestDep to_manifest_dep(const Dependency& dep, bool dev) {
  ManifestDep out;
  out.name = dep.name;
  out.dev = dev;
  out.version = dep.version;
  out.asked = dep.asked;
  out.settings = dep.settings;
  out.settles = dep.from_overrides;
  out.only = dep.only;
  if (!dep.source) {
    return out;
  }
  Pin pin;
  if (const auto* git = std::get_if<GitSource>(&*dep.source)) {
    pin.kind = Pin::Kind::git;
    pin.url = git->url;
    if (!git->tag.empty()) {
      pin.ref_kind = "tag";
      pin.ref = git->tag;
    } else if (!git->branch.empty()) {
      pin.ref_kind = "branch";
      pin.ref = git->branch;
    } else if (!git->rev.empty()) {
      pin.ref_kind = "rev";
      pin.ref = git->rev;
    }
  } else if (const auto* path = std::get_if<PathSource>(&*dep.source)) {
    pin.kind = Pin::Kind::path;
    pin.url = path->path;
  } else {
    const auto& url = std::get<UrlSource>(*dep.source);
    pin.kind = Pin::Kind::url;
    pin.url = url.url;
    pin.sha256 = url.sha256;
  }
  out.source = std::move(pin);
  return out;
}

// The three tables, and what this build leaves out of the first two, sorted by name.
std::vector<ManifestDep> manifest_deps(const Manifest& manifest) {
  std::vector<ManifestDep> out;
  for (const Dependency& dep : manifest.dependencies) {
    out.push_back(to_manifest_dep(dep, false));
  }
  for (const Dependency& dep : manifest.dev_dependencies) {
    out.push_back(to_manifest_dep(dep, true));
  }
  for (const Dependency& dep : manifest.overrides) {
    out.push_back(to_manifest_dep(dep, false));
    out.back().is_override = true;
    out.back().settles = true;
  }
  for (const Dependency& dep : manifest.left_out) {
    out.push_back(to_manifest_dep(dep, false));
    out.back().is_override = true;
    out.back().left_out = true;
  }
  std::sort(out.begin(), out.end(),
            [](const ManifestDep& a, const ManifestDep& b) { return a.name < b.name; });
  return out;
}

// The settings of a library's own file in `dir`, the root of its source with `subdir`; empty
// when it has none (index.md, "The library's own file").
Result<std::optional<Settings>> read_package_file(const fs::path& dir) {
  const fs::path path = dir / names::package_file;
  std::error_code error;
  if (!fs::is_regular_file(path, error)) {
    return std::optional<Settings>();
  }
  auto text = read_file(path);
  if (!text) {
    return std::unexpected(text.error());
  }
  auto file = parse_package_file(*text, names::package_file);
  if (!file) {
    // Found by fetching: exit 1 (cli.md, "Exit codes").
    Error wrong = file.error();
    wrong.exit_code = exit_failure;
    return std::unexpected(std::move(wrong));
  }
  return std::optional<Settings>(std::move(file->settings));
}

// The folder a path source names, absolute with `/`: `path` as written, relative to `base`.
std::string path_folder(const fs::path& base, std::string_view path) {
  std::error_code error;
  const fs::path folder = fs::weakly_canonical(base / fs::path(path), error);
  return (error ? (base / fs::path(path)).lexically_normal() : folder).generic_string();
}

// The warning for a path source outside the project's repository (the nearest folder above the
// project, itself included, with a `.git`; the project itself when there is none), or nothing.
std::optional<std::string> outside_repository(const fs::path& project_root, std::string_view name,
                                              const Pin& pin) {
  std::error_code error;
  fs::path root = fs::weakly_canonical(project_root, error);
  for (fs::path at = root; !at.empty(); at = at.parent_path()) {
    if (fs::exists(at / ".git", error)) {
      root = at;
      break;
    }
    if (at == at.parent_path()) {
      break;
    }
  }
  const fs::path inside = fs::path(pin.dir).lexically_relative(root);
  if ((!inside.empty() && *inside.begin() != "..") || !fs::is_directory(pin.dir, error)) {
    return std::nullopt; // inside, or missing: the build stops on that with its own error
  }
  return ticked(name) + " is the folder " + pin.url +
         ", outside this project's repository: mud.lock records only its path, so it does not "
         "make the build reproducible elsewhere";
}

// The warning for an [overrides] entry that nothing in the graph uses (manifest.md).
std::string unused_override(std::string_view name) {
  return ticked(name) + " is in [overrides], but nothing in the dependency graph uses it";
}

// ---------------------------------------------------------------------------- mud projects

// A dependency whose source holds a mud.toml (manifest.md, "A mud project as a dependency").
// Copies `from`, a file or a folder without its hidden files, with what links lead to in place of
// the links. `open` holds the folders being copied: a link back to one of them is left out.
std::error_code copy_followed(const fs::path& from, const fs::path& to,
                              std::vector<fs::path>& open) {
  std::error_code error;
  if (!fs::is_directory(from, error)) {
    if (fs::copy_file(from, to, fs::copy_options::overwrite_existing, error)) {
      fs::permissions(to, fs::perms::owner_write, fs::perm_options::add, error);
    }
    return error;
  }
  const fs::path real = fs::canonical(from, error);
  if (error || std::ranges::find(open, real) != open.end()) {
    return error;
  }
  open.push_back(real);
  fs::create_directories(to, error);
  for (fs::directory_iterator it(from, error), end; !error && it != end; it.increment(error)) {
    std::error_code dangling;
    if (it->path().filename().string().starts_with('.') || !fs::exists(it->path(), dangling)) {
      continue;
    }
    if (const std::error_code failed = copy_followed(it->path(), to / it->path().filename(), open)) {
      return failed;
    }
  }
  open.pop_back();
  return error;
}

// generated-cmake.md, "A package built as a dependency": puts what a link in one of the public
// include folders `sources` leads to in its place in `include`, where CMake installed the link,
// which leads nowhere from there. No link, nor a folder of `sources` that is one, may lead out of
// `inside`, the library's source.
Result<void> replace_header_links(std::string_view name, const fs::path& include,
                                  const std::vector<fs::path>& sources, const fs::path& inside) {
  std::vector<fs::path> links;
  std::error_code error;
  const fs::path root = fs::weakly_canonical(inside, error);
  const auto check = [&](const std::string& shown, const fs::path& real) -> Result<void> {
    const fs::path within = real.lexically_relative(root);
    if (within.empty() || *within.begin() == "..") {
      return fail(ticked(name) + " installs " + shown + ", a link that leads out of its folder, to " +
                      real.string(),
                  "a library used as a dependency is built from its own folder alone: move what the "
                  "link leads to into it");
    }
    return {};
  };
  for (const fs::path& folder : sources) {
    const fs::path real = fs::canonical(folder, error);
    if (error) continue;
    if (auto checked = check("the headers of " + ticked(folder.filename().string()), real); !checked) {
      return checked;
    }
  }
  for (fs::recursive_directory_iterator it(include, error), end; !error && it != end;
       it.increment(error)) {
    if (it->is_symlink()) {
      links.push_back(it->path());
    }
  }
  for (const fs::path& link : links) {
    const fs::path relative = link.lexically_relative(include);
    const auto source = std::ranges::find_if(sources, [&](const fs::path& folder) {
      std::error_code missing;
      return fs::is_symlink(fs::symlink_status(folder / relative, missing));
    });
    if (source == sources.end()) {
      continue;
    }
    const std::string shown = "the header " + ticked("include/" + relative.generic_string());
    const fs::path real = fs::canonical(*source / relative, error);
    if (error) {
      return fail(ticked(name) + " installs " + shown + ", a link that leads nowhere",
                  "it is " + (*source / relative).string());
    }
    if (auto checked = check(shown, real); !checked) {
      return checked;
    }
    std::vector<fs::path> open;
    if (!fs::remove(link, error) || (error = copy_followed(real, link, open))) {
      return fail("cannot write " + link.string() + ": " + os_message(error));
    }
  }
  return {};
}

struct MudProject {
  Manifest manifest;
  // Native mode: the package, whose library mud generates a build for. Wrapped mode: none; the
  // project's own CMake build is built, with the dependencies of its manifest provided.
  std::optional<Package> package;
  fs::path cmake_dir; // wrapped mode: the folder of its top-level CMakeLists.txt
};

Result<MudProject> load_mud_project(std::string_view name, const fs::path& dir,
                                    ProfileName profile) {
  const auto as_failure = [&](Error error) {
    error.exit_code = exit_failure; // found once the source is fetched (cli.md, "Exit codes")
    return std::unexpected(about(name, std::move(error)));
  };
  auto manifest = load_manifest(dir / names::manifest);
  if (!manifest) {
    return as_failure(manifest.error());
  }
  choose_build(*manifest, to_string(profile));
  if (manifest->name.empty()) {
    return fail(ticked(name) + " is a workspace of several mud packages, not a package",
                "name the folder of the one to use in the entry of " + ticked(name) +
                    ": `subdir = \"<folder>\"`");
  }
  if (manifest->name != name) {
    return fail(ticked(name) + " is the mud package " + ticked(manifest->name),
                "name the dependency after the package it is: " + manifest->name + " = { ... }");
  }
  MudProject project;
  if (manifest->root) {
    project.cmake_dir = (dir / *manifest->root).parent_path();
    std::error_code error;
    if (!fs::is_regular_file(dir / *manifest->root, error)) {
      return fail(ticked(name) + ": its mud.toml names " + ticked(*manifest->root) +
                  " in [cmake] root, which does not exist");
    }
  } else {
    auto package = load_used_package(dir, *manifest);
    if (!package) {
      return as_failure(package.error());
    }
    if (!package->library) {
      return fail(ticked(name) + " is a mud project without a library",
                  "only a library can be a dependency; give it one (`include/`, sources under "
                  "`src/`, or a [lib] table)");
    }
    project.package = std::move(*package);
  }
  project.manifest = std::move(*manifest);
  return project;
}

// ---------------------------------------------------------------------------- one run

class Engine {
public:
  Engine(std::vector<ManifestDep> entries, Index index, const Compiler& compiler,
         const Tools& tools, const DepsRequest& request, int project_cpp,
         std::string project_name, deps::Minimums minimums,
         std::map<std::string, std::string> asked_by, std::set<std::string>& said)
      : entries_(std::move(entries)), available_(std::move(index)),
        minimums_(std::move(minimums)), asked_by_(std::move(asked_by)), compiler_(compiler),
        tools_(tools), request_(request), project_cpp_(project_cpp),
        project_name_(std::move(project_name)), said_(said), on_host_(request.on_host) {}

  Result<Graph> run();

  // The libraries of the project's mud.toml that mud does not build: nothing is built against one.
  void keep_apart(const std::vector<Unbuilt>& libraries) {
    for (const Unbuilt& library : libraries) {
      if (library.only_on.empty() && has_system(library.only)) {
        apart_from_.emplace(library.name, library.path.empty() ? "takes from this machine"
                                                               : "has as prebuilt files");
      }
    }
  }

  // Set when run() stopped because a library of the graph asked for another version of a package
  // than the one it had chosen: the graph is resolved again, with what is asked for by now
  // (index.md, "Which version a build uses").
  const std::optional<std::string>& chosen_again() const { return chosen_again_; }
  // Whether a library of the graph asked for a package, or a version of one, that the index given
  // lacks, which a newer index may have (index.md, "When it is refreshed").
  bool index_lacks() const { return index_lacks_; }
  const deps::Minimums& minimums() const { return minimums_; }
  const std::map<std::string, std::string>& asked_by() const { return asked_by_; }

private:
  const ManifestDep* entry(std::string_view name) const {
    if (const ManifestDep* own = deps::manifest_entry(entries_, name)) {
      return own;
    }
    const auto it = populated_.find(std::string(name));
    return it == populated_.end() ? nullptr : &it->second;
  }
  // The entry the graph builds `name` from: the project's own, else the one a library that is
  // a mud project gave (manifest.md, "A mud project as a dependency"), laid over the index's, and
  // that over `file`, the settings of the package's own file, once they are read.
  Result<PackageSpec> spec_for(const std::string& name, const Settings* file = nullptr) const {
    const ManifestDep* own = entry(name);
    if (const auto it = library_entries_.find(name); own == nullptr && it != library_entries_.end()) {
      own = &it->second.dep;
    }
    auto spec = deps::combine(name, own, index_entry(name), file);
    if (!spec) {
      return std::unexpected(deps::with_guess(std::move(spec.error()), name, own, index_));
    }
    if (const auto minimum = minimums_.find(name); spec->from_index && minimum != minimums_.end()) {
      spec->min_version = minimum->second;
      // What select_versions could not choose fails here, where it is needed.
      if (auto chosen = deps::choose_version(available_, name, spec->min_version);
          !chosen && !kept_.contains(name)) {
        return std::unexpected(chosen.error());
      }
    }
    return spec;
  }
  // Whether the project's own mud.toml or a declaration of its CMake says which `name` is used,
  // whatever version a library asks for: an [overrides] entry with a version, or a source.
  bool settled(std::string_view name) const {
    const ManifestDep* own = entry(name);
    return own != nullptr && (own->source || own->declared || deps::settles_version(*own));
  }
  // `library` asks for `version` of a package, or a higher one. When that means another version
  // than the one in use, an error, with chosen_again() set; when it does not fit together with
  // what another part of the build asks for, the error that says so (index.md, "Which version a
  // build uses").
  Result<void> ask_for(const std::string& name, const std::string& version,
                       const std::string& library);
  // Which library's file the `commands` recipe in `settings`, those `name` is built with, comes
  // from, as messages say it. Empty when it is the index's or the project's own, or there is none.
  std::string library_recipe(const std::string& name, const Settings& settings) const {
    const ManifestDep* own = entry(name);
    if (!settings.commands || (own != nullptr && own->settings.commands)) {
      return {};
    }
    const auto library = library_entries_.find(name);
    if (own == nullptr && library != library_entries_.end() &&
        library->second.dep.settings.commands == settings.commands) {
      return ticked(library->second.from) + "'s " + std::string(names::manifest);
    }
    const IndexEntry* indexed = index_entry(name);
    return indexed != nullptr && indexed->settings.commands
               ? std::string()
               : "its own " + std::string(names::package_file);
  }
  // The index entry `name` is built over: none for a declaration from another source.
  const IndexEntry* index_entry(std::string_view name) const {
    const ManifestDep* own = entry(name);
    return own != nullptr && own->unindexed ? nullptr : index_.find(name);
  }
  // What the mud project `library` does not build itself (manifest.md, "Libraries that `mud` does not
  // build"): one that this project has built takes its place, and those of the platform are found by
  // its own build. Any other is refused: the store holds nothing of the machine.
  Result<void> take_unbuilt(const std::string& library, MudProject& project) const;
  Result<void> add_library_entries(const std::string& library, const Manifest& manifest,
                                   const Pin& library_pin, const fs::path& library_dir);
  Result<LockedPackage> pin(const PackageSpec& spec);
  void pin_left_out(const std::string& name);
  // For the help of a failed configure on Linux: what the index says that the machine needs first
  // for `name`, which the lockfile's copy of the entry leaves out; empty when it says nothing for
  // this distribution, or the build is for another system, whose packages are not this machine's.
  std::string needed_first(std::string_view name) const {
    if (compiler_.target) {
      return {};
    }
    const Distribution distribution = distribution_of(host_os_release());
    constexpr PackageNames managers = {"apt", "dnf", "", "pacman", ""};
    const IndexEntry* indexed = index_entry(name) != nullptr ? available_.find(name) : nullptr;
    if (indexed == nullptr) {
      return {};
    }
    const auto packages =
        indexed->about.install_first.find(std::string(name_in(managers, distribution)));
    return packages == indexed->about.install_first.end()
               ? std::string()
               : "; it needs packages of the system, so if they are not installed: " +
                     install_command(distribution, packages->second);
  }
  // For a library that asks pkg-config for libraries of the index, which no hook sees.
  std::string asked_by_module(std::string_view name, std::string_view output) const {
    std::string libraries;
    for (const std::string& module : deps::missing_modules(output)) {
      const std::vector<std::string> packages = packages_installing_module(load_installs(), module);
      const std::string package = packages.size() == 1 ? packages.front() : module;
      if (package != name && available_.find(package) != nullptr) {
        libraries += (libraries.empty() ? "\"" : ", \"") + package + "\"";
      }
    }
    return libraries.empty() ? std::string()
                             : "; it asks pkg-config for a library, which its entry has to name: "
                               "deps = [" + libraries + "]";
  }
  void warn_once(const std::string& message) {
    if (said_.insert(message).second) {
      warning(message);
    }
  }
  Result<const ResolvedPackage*> ensure(const std::string& name);
  std::vector<const ResolvedPackage*> closure_of(const std::set<std::string>& deps) const;
  // `host_programs`: those of KeyInput::host_programs.
  HookState hook_state_for(const std::vector<const ResolvedPackage*>& closure,
                           const std::map<std::string, std::string>& host_programs = {}) const;

  // What a build for another system runs on this machine (toolchain.md, "Programs that run on this
  // machine").
  bool builds_for_host() const { return foreign(compiler_) && request_.host != nullptr; }
  // Programs of a library's own build, wanted for this machine: the CMake targets that make them,
  // the folder they go to, and then where each is.
  struct Programs {
    std::string package;
    std::set<std::string> targets;
    fs::path folder;
    std::map<std::string, std::string> made = {};
  };
  // `name` as this machine's own build has it: its entry, or with `programs` those programs alone.
  Result<const ResolvedPackage*> ensure_on_host(const std::string& name, const std::string& user,
                                                Programs* programs = nullptr);
  // The entry of `name` for this machine, whose programs the build of `user` runs.
  Result<const ResolvedPackage*> host_entry(const std::string& name, const std::string& user);
  // Keeps the lookups of `name`'s final pass, less those of packages it was given anyway.
  void keep_lookups(const std::string& name, std::vector<deps::RecordedLookup> lookups,
                    const std::set<std::string>& deps) {
    std::erase_if(lookups, [&](const deps::RecordedLookup& lookup) {
      return lookup.package && deps.contains(*lookup.package);
    });
    lookups_[name] = std::move(lookups);
  }
  std::vector<KnownUrl> urls_of(const std::string& name) const {
    const auto it = urls_of_.find(name);
    return it == urls_of_.end() ? std::vector<KnownUrl>() : it->second;
  }

  struct Build {
    std::string name;
    std::string label;
    PackageSpec spec;
    Pin pin;
    std::string version;
    std::string key;
    fs::path source_dir;
    fs::path toolchain;
    std::string build_type;
    Profile profile; // the dependency profile it is built with
    std::set<std::string> deps;
    std::vector<std::string> optional_not_found;
    std::vector<std::string> own_lookups;
    std::vector<std::string> vendored;
    fs::path work_dir;                          // the source folder with `subdir`
    // Whose install rules mud writes: the public include folders, relative to `work_dir`.
    std::vector<std::string> include_folders;
    std::map<std::string, fs::path> tools;      // `commands` only: name -> where it was found
    std::string recipe_from; // the library's file the `commands` recipe is from, for messages
    // Built in a private copy of its source, because the build writes into its source, which
    // is read-only (store.md, "Sources"). `work_dir` is then in the copy; `source_dir` stays
    // the shared folder.
    bool private_source = false;
    // Downloads its configure makes that mud gives it (interception.md, "Downloads during a
    // configure"), each with its destination relative to the build folder, which changes with
    // the dependency set: placed again before every pass.
    std::vector<Download> downloads;
    // What its configure populates, whose packages are in `deps`.
    std::vector<deps::Populated> populated;
    // What its configure took from the machine, by the names of KeyInput::machine: found by
    // configuring, as the trimmed options are, and only ever added to while it is resolved.
    std::set<std::string> machine;
    // KeyInput::host_programs, found in the same way.
    std::map<std::string, std::string> host_programs;
    bool static_only = false; // EntryMeta's
  };
  // What the CMake processes and commands of `build` get, which sees `closure`.
  Result<std::map<std::string, std::string>>
  environment(const std::vector<const ResolvedPackage*>& closure, const Build& build) const;
  // Scratch folders of one build, next to its build folder (backends.md).
  fs::path generated_dir(const Build& build) const {
    return layout_.build() / (build.name + "-" + short_key(build.key) + ".src");
  }
  fs::path tools_dir(const Build& build) const {
    return layout_.build() / (build.name + "-" + short_key(build.key) + ".tools");
  }
  // build/<name>-<key16>.source: the private copy of a source the build writes into.
  fs::path private_source_dir(const Build& build) const {
    return layout_.build() / (build.name + "-" + short_key(build.key) + ".source");
  }
  // build/<name>-<key16>.given/<name>: the sources its configure is given for what it takes with
  // FetchContent, when they are copied.
  fs::path given_sources_dir(const Build& build) const {
    return layout_.build() / (build.name + "-" + short_key(build.key) + ".given");
  }
  // `shared`, a source under src/, as given to the configure of `build`: itself when it is
  // read-only for this process, else a copy made afresh (store.md, "Sources").
  Result<fs::path> given_source(const Build& build, const std::string& name,
                                const fs::path& shared) const;
  // The same for one the project's own configure is given, copied once into its
  // .mud/src/<profile>, as FetchContent has a copy in each build folder.
  Result<fs::path> project_source(const std::string& name, const fs::path& shared) const;
  // src/<name>-<source id>.writes: says that a build of the source wrote into it, so that later
  // builds of it start in a private copy.
  static fs::path writes_marker(const Build& build) {
    fs::path marker = build.source_dir;
    marker += ".writes";
    return marker;
  }
  // build/<name>-<key16>.host: programs of its own build, made for this machine.
  fs::path host_programs_dir(const Build& build) const {
    return layout_.build() / (build.name + "-" + short_key(build.key) + ".host");
  }
  // What only one build needed: removed when it succeeds or starts again, kept when it fails.
  void remove_scratch(const Build& build) const {
    for (const fs::path& path :
         {layout_.build_dir(build.name, build.key), layout_.hook_dir(build.name, build.key),
          layout_.log_file(build.name, build.key), generated_dir(build), tools_dir(build),
          private_source_dir(build), given_sources_dir(build), host_programs_dir(build)}) {
      remove_quietly(path);
    }
  }
  Result<void> use_private_source(Build& build) const;
  Result<void> write_toolchain(Build& build, const std::string& text) const;
  Result<std::pair<Pin, std::string>> pin_declared_archive(const Declaration& declaration) const;
  // The source a declaration names, pinned: a tag or branch resolved, an archive hashed.
  Result<LockedPackage> pin_declaration(const Declaration& declaration,
                                        const std::string& name) const;
  // A FetchContent_Populate that `dependency`'s configure made: pinned (or as the lockfile
  // pins it already) and made a package; returns its name.
  Result<std::string> populate_for(const std::string& dependency,
                                   const deps::Populated& content);
  // Before a source is fetched: a pin that so far is only the lockfile's word is checked with
  // the remote, and one known to be right is remembered (lockfile.md, "What the
  // repository is asked").
  Result<void> check_pin(const LockedPackage& locked) const;
  bool wants_private_source(const Build& build);
  Roots leak_roots(const Build& build) const;
  // Whether VULKAN_SDK is in the key of `build` or of something it is built against.
  bool uses_vulkan_sdk(const Build& build) const;
  Result<EntryMeta> build_entry(const Build& build);
  // The programs of `build`, for this machine, in the place of those it runs of its own: where the
  // target's run here, those themselves.
  Result<void> give_host_programs(const Build& build);
  // For this machine: makes `wanted_programs_` in the configured `build`, in place of its entry.
  Result<EntryMeta> build_programs(const Build& build);
  bool wants_programs_of(const std::string& name) const {
    return wanted_programs_ != nullptr && wanted_programs_->package == name;
  }
  Result<EntryMeta> build_commands(const Build& build);
  // The program of the index's package `tool`, built for this machine, which has none that the
  // recipe of `name` can use (`old`, "/usr/bin/meson is 1.3.2", when it has an older one than the
  // `needed`). One that cannot be built here, or does not run, is no error: the library's build goes
  // on as without it.
  IndexTool tool_from_index(const std::string& name, const std::string& tool,
                            const std::string& needed, const std::string& old);
  Result<EntryMeta> inspect_entry(const Build& build, const std::map<std::string, std::string>& env,
                                  const Roots& roots, CacheFindings findings,
                                  std::map<std::string, std::string> nested_machine = {});
  std::vector<std::string> files_beside(const Build& build, const fs::path& dir) const;
  std::set<std::string> taken_from_machine(const Build& build,
                                           const std::vector<Request>& requests) const;
  std::vector<std::string> lacks(const Build& build) const;
  std::string machine_identity(const std::string& what);
  Result<std::string> standard_flag(const Profile& profile);
  void record_resolution(const std::string& record_id, deps::Resolution resolution) const;
  Result<const ResolvedPackage*> finish(const Build& build, EntryMeta meta);

  // What the steps of ensure() share, for one library: made once, and each step adds what it finds.
  struct Job {
    Build build;
    Source source; // what was fetched
    std::vector<std::pair<std::string, fs::path>> vendor_dirs;
    std::optional<MudProject> project; // set for a library that is a mud project
    // `sources`: the CMakeLists.txt mud writes, once its `deps` are built.
    std::optional<deps::SourcesLayout> sources_layout;
    // The files of the build mud writes, by name: `sources`, and a library that is a mud project.
    std::map<std::string, std::string> generated;
    // The packages a build is written to link: in its dependency set from the start, built
    // first, and their closure linked. A `sources` recipe's `deps`, and a mud project's
    // [dependencies].
    std::vector<std::string> linked;
    std::map<std::string, std::string> options; // what its configure is given, but for `trimmed`
    bool trim = false;                          // whether options are trimmed (interception.md)
    std::map<std::string, std::string> trimmed;
    KeyInput input;
    bool denied = false; // a step failed writing into the source, and the build was copied
    std::string record_id; // of its recorded resolutions
    // What the loop has seen. A loop that starts from a record keeps the record's lookups, so the
    // record it writes says why each package is in the set.
    std::vector<deps::RecordedLookup> seen;
    std::vector<std::string> optional_not_found;
    bool cut = false;
    bool announced = false;
    bool short_names = false; // of the object files and their folders
    bool guessed = false;     // `trimmed` is a guess that no configure has confirmed
  };
  // What the steps of one pass of the loop share: one configure, under the key of what is known by
  // then. The entry's lock is held until the pass ends.
  struct Pass {
    fs::path build_dir;
    fs::path hook_dir;
    fs::path log;
    FileLock lock;
    std::vector<const ResolvedPackage*> closure;
    Command configure;
    std::map<std::string, std::string> passed; // the options given
    std::vector<Download> given;               // the downloads given
    Captured configured;
    std::vector<Request> requests;
    deps::PassDecision decision;
  };
  // The steps of ensure(), in their order; what each does is said there. One that gives a package
  // has ended it, unless that is null.
  Result<PackageSpec> asked_for(const std::string& name);
  Result<void> fetch_source(Job& job);
  Result<void> read_own_settings(Job& job);
  Result<void> fetch_vendored(Job& job);
  Result<void> open_source(Job& job);
  Result<const ResolvedPackage*> give_source(Job& job);
  Result<void> prepare_backend(Job& job);
  Result<void> choose_profile(Job& job);
  Result<void> choose_options(Job& job);
  Result<void> start_key(Job& job);
  Result<void> name_linked(Job& job);
  Result<void> build_named(Job& job);
  void write_build(Job& job);
  Result<const ResolvedPackage*> build_with_commands(Job& job);
  Result<const ResolvedPackage*> use_record(Job& job);
  Result<const ResolvedPackage*> resolve(Job& job);
  // Those of one pass of resolve(). One that gives true, or a null package, has ended the pass and
  // released its lock: the library is configured again.
  Result<void> start_pass(Job& job, Pass& pass);
  Result<void> prepare_configure(Job& job, Pass& pass);
  Result<void> run_configure(Job& job, Pass& pass);
  bool trims_more(Job& job, Pass& pass);
  Result<void> decide(Job& job, Pass& pass);
  bool needs_copy(Job& job, Pass& pass);
  void keep_decision(Job& job, const Pass& pass);
  Result<bool> build_added(Job& job, Pass& pass);
  Result<bool> give_downloads(Job& job, Pass& pass);
  Result<bool> build_host_programs(Job& job, Pass& pass);
  bool key_changed(Job& job, Pass& pass);
  void record_result(Job& job, Pass& pass);
  Result<const ResolvedPackage*> build_resolved(Job& job, Pass& pass);
  // The build key with the dependencies, and what the configures found, as they are now.
  std::string key_for(Job& job);
  // A package only the machine may give `name` (DepsRequest::open).
  bool of_the_machine(const std::string& name, const std::string& dep) const {
    return request_.open && declared_.contains(name) && !roots_.contains(dep);
  }

  // What run() does before it pins and builds: chooses the versions, by `lockfile`, and makes the
  // names of the graph known.
  Result<void> prepare(Lockfile lockfile);

  // FetchContent declarations of the project's CMake, pinned: those the lockfile records, and
  // those of `request_.declared`, which go into the lockfile once built.
  Result<void> pin_declarations(const NameMap& map);
  // `locked` as mud.lock has it: a declared folder relative to the project.
  LockedPackage as_locked(LockedPackage locked) const {
    if (locked.declared && locked.source.kind == Pin::Kind::path) {
      const fs::path folder = path_folder(request_.project_root, locked.source.url);
      const fs::path relative =
          folder.lexically_relative(path_folder(request_.project_root, "."));
      locked.source.url = (relative.empty() ? folder : relative).generic_string();
    }
    return locked;
  }
  bool is_declared(std::string_view name) const {
    const ManifestDep* dep = entry(name);
    return dep != nullptr && dep->declared;
  }

  std::vector<ManifestDep> entries_; // mud.toml's dependencies, then the declared packages
  // The [dependencies] of libraries that are mud projects, by package, with the library that
  // asked; the project's own entries take their place.
  struct LibraryEntry {
    ManifestDep dep;
    std::string from;
  };
  std::map<std::string, LibraryEntry> library_entries_;
  Index available_; // every version there is
  Index index_;     // the one version of each library that this run uses
  deps::Minimums minimums_;
  std::map<std::string, std::string> asked_by_; // package -> who asks for its minimum
  std::set<std::string> kept_; // the packages whose version the lockfile gave
  std::set<std::string> settings_only_; // deps::Selection's
  std::optional<std::string> chosen_again_;
  bool apart_ = false; // two parts of the build ask for versions that do not fit together
  bool index_lacks_ = false;
  const Compiler& compiler_;
  const Tools& tools_;
  const DepsRequest& request_;
  int project_cpp_;
  std::string project_name_; // the project's package name, which names what it populates
  // The warnings about versions given so far, which another run of the same build does not repeat.
  std::set<std::string>& said_;

  NameMap names_;
  std::map<std::string, std::vector<KnownUrl>> urls_of_; // package -> normalised URLs
  std::set<std::string> roots_;
  // Entries of the manifest, and of those of libraries that are mud projects, that the index
  // builds on other systems only: pinned, never built here.
  std::set<std::string> elsewhere_;
  std::vector<LeftOut> left_out_; // of this build; some may turn out to be needed all the same
  Lockfile lockfile_;
  fs::path lock_path_;
  // Packages whose pin is so far only the lockfile's word (LockAnswer::proven).
  std::set<std::string> unproven_;
  std::map<std::string, LockedPackage> declared_; // package -> its pin, for a declaration
  std::set<std::string> wanted_overrides_; // [overrides] entries a declaration asks for
  // Sources of declarations that a mud.toml entry takes the place of by name: the entry answers
  // to them too, so that the hook gives the project's request to it.
  std::map<std::string, std::vector<std::string>> claimed_urls_;
  // Packages a dependency's configure populates with FetchContent_Populate, by package name:
  // only fetched, pinned in the lockfile (lockfile.md, "populate"), and given to that configure
  // as FETCHCONTENT_SOURCE_DIR_<NAME>. Neither in mud.toml nor the project's declarations.
  std::map<std::string, ManifestDep> populated_;
  // The SOURCE_SUBDIR each declared package was declared with, when it gave one.
  std::map<std::string, std::string> declared_subdirs_;
  // The GIT_SUBMODULES each declared package was declared with, when it gave one.
  std::map<std::string, std::vector<std::string>> declared_submodules_;
  std::map<std::string, std::string> announced_;  // new declarations: package -> where
  std::map<std::string, std::string> patches_;    // new declarations: package -> PATCH_COMMAND
  Layout layout_;
  fs::path hook_file_;
  std::map<std::string, ResolvedPackage> built_;
  std::map<std::string, std::string> apart_from_; // keep_apart's names, and what mud.toml says of each
  std::vector<std::string> stack_; // packages being resolved, outermost first
  std::set<std::string> building_tools_; // the index's, for recipes: none is needed to build itself
  std::map<std::string, std::string> machine_; // machine_identity's answers
  std::map<int, std::string> standard_flags_;  // standard_flag's, by the C++ standard
  // Set when a step of the build at hand failed because it writes into its read-only source,
  // and cleared by whoever starts the build again in a copy.
  bool copy_wanted_ = false;
  std::map<std::string, std::vector<deps::RecordedLookup>> lookups_; // package -> its lookups
  // On Linux: what under the platform roots is the platform's (interception.md, "Leak checks").
  std::optional<PlatformContents> platform_;

  // The same graph for this machine, made when a build for another system first needs it, and the
  // entries it gave.
  std::unique_ptr<Engine> host_;
  DepsRequest host_request_;
  deps::Minimums host_minimums_;
  std::map<std::string, std::string> host_asked_by_;
  std::map<std::string, ResolvedPackage> host_entries_;
  // Of that one: it is it, and what of a library it is to make in place of its entry.
  bool on_host_;
  Programs* wanted_programs_ = nullptr;
  ResolvedPackage no_entry_; // what ensure() then gives
};

// Every build agrees on one mud.lock, so what this one leaves out is pinned too, as far as that
// takes no network and says nothing: the build that uses it does the rest (lockfile.md).
void Engine::pin_left_out(const std::string& name) {
  const auto spec = spec_for(name);
  if (!spec) {
    return;
  }
  const LockedPackage* locked = lockfile_.find(name);
  const std::string version = locked != nullptr ? locked->version : std::string();
  const auto plan = deps::plan_pin(*spec, locked);
  if (!plan || plan->action == deps::PinPlan::Action::keep ||
      plan->action == deps::PinPlan::Action::resolve || !plan->proven) {
    return;
  }
  if (spec->from_index && plan->package.version != version &&
      !deps::choose_version(available_, name, spec->min_version)) {
    return;
  }
  lockfile_.set(plan->package);
}

Result<LockedPackage> Engine::pin(const PackageSpec& spec) {
  // A declaration is pinned already, and recorded once it is built.
  if (is_declared(spec.name)) {
    return declared_.at(spec.name);
  }
  // So is what a dependency populates, by populate_for.
  if (populated_.contains(spec.name) && deps::manifest_entry(entries_, spec.name) == nullptr) {
    if (const LockedPackage* locked = lockfile_.find(spec.name)) {
      return *locked;
    }
  }
  const LockedPackage* locked = lockfile_.find(spec.name);
  const std::string locked_version = locked != nullptr ? locked->version : std::string();
  auto planned = deps::plan_pin(spec, locked);
  if (!planned) {
    return std::unexpected(planned.error());
  }
  deps::PinPlan& plan = *planned;
  if (spec.from_index && plan.package.version != locked_version) {
    // A new use: not of a version that is withdrawn, nor of a pre-release that nobody named.
    if (auto chosen = deps::choose_version(available_, spec.name, spec.min_version); !chosen) {
      return std::unexpected(chosen.error());
    }
  } else if (!spec.withdrawn.empty() && plan.package.version == spec.index_version) {
    // A lockfile that pins it still builds; the user is told once.
    const auto update =
        deps::updated_version(available_, spec.name, spec.index_version, spec.min_version);
    // The one beyond a breaking release has to be named, which mud.toml must allow.
    const IndexEntry* any = available_.newest(spec.name);
    const bool named = !update && any != nullptr &&
                       (!is_library_version(spec.min_version) ||
                        compare_versions(any->version, spec.min_version) >= 0);
    warn_once(ticked(spec.name) + " " + spec.index_version + " is withdrawn: " + spec.withdrawn +
              " (`mud update " + spec.name +
              (named ? "@" + any->version : std::string()) + "` takes another version)");
  }
  if (!plan.proven) {
    unproven_.insert(spec.name);
  }
  if (!plan.warning.empty()) {
    warn_once(plan.warning);
  }
  if (plan.action == deps::PinPlan::Action::resolve) {
    const Pin& wanted = plan.package.source;
    auto resolved = resolve_git(GitRequest{wanted.url, wanted.ref_kind, wanted.ref});
    if (!resolved) {
      return std::unexpected(about(spec.name, resolved.error()));
    }
    plan.package.source.commit = resolved->commit;
    remember_pin(layout_, deps::pin_claim(plan.package));
  }
  if (plan.action != deps::PinPlan::Action::keep) {
    lockfile_.set(plan.package);
    if (plan.package.source.kind == Pin::Kind::path) {
      Pin folder = plan.package.source;
      folder.dir = path_folder(request_.project_root, folder.url);
      if (const auto outside = outside_repository(request_.project_root, spec.name, folder)) {
        warning(*outside);
      }
    }
  }
  return plan.package;
}

// The [dependencies] of `library`, a mud project, join the graph as entries of their packages
// (manifest.md, "A mud project as a dependency"). Its [dev-dependencies] and [overrides] do not.
Result<void> Engine::take_unbuilt(const std::string& library, MudProject& project) const {
  std::vector<Unbuilt> found_here;
  for (const Unbuilt& unbuilt : project.manifest.unbuilt) {
    if (unbuilt.dev || !unbuilt.used_here()) {
      continue;
    }
    const ManifestDep* own = entry(unbuilt.name);
    if (own == nullptr && unbuilt.path.empty() && !unbuilt.libs.empty()) {
      found_here.push_back(unbuilt);
      continue;
    }
    if (own == nullptr) {
      return fail(ticked(library) + " has " + ticked(unbuilt.name) +
                      (unbuilt.path.empty() ? " from the machine" : " as prebuilt files") +
                      ", and a library that " + std::string(names::tool) +
                      " builds holds nothing that it did not build",
                  "to have " + std::string(names::tool) + " build " + unbuilt.name + " for it: " +
                      build_instead(unbuilt.name) + "; or make " + library +
                      " a member of a workspace with this project");
    }
    Dependency dependency;
    dependency.name = unbuilt.name;
    project.manifest.dependencies.push_back(dependency);
    std::ranges::sort(project.manifest.dependencies, {}, &Dependency::name);
  }
  project.manifest.unbuilt = std::move(found_here);
  if (project.package) {
    project.package->manifest.dependencies = project.manifest.dependencies;
    project.package->manifest.unbuilt = project.manifest.unbuilt;
  }
  return {};
}

Result<void> Engine::add_library_entries(const std::string& library, const Manifest& manifest,
                                         const Pin& library_pin, const fs::path& library_dir) {
  for (const Dependency& dependency : manifest.dependencies) {
    ManifestDep dep = to_manifest_dep(dependency, false);
    if (!dep.source && is_library_version(dep.version)) {
      if (auto asked = ask_for(dep.name, dep.version, library); !asked) {
        return asked;
      }
    }
    if (entry(dep.name) != nullptr) {
      continue; // the project's own entry settles its source and settings
    }
    index_lacks_ = index_lacks_ || (!dep.source && available_.find(dep.name) == nullptr);
    const std::string settle = "settle it in the project's mud.toml: an entry for " +
                               ticked(dep.name) + " in [overrides] takes the place of both";
    if (dep.source && dep.source->kind == Pin::Kind::path) {
      // Relative to the library's folder; the project's entries are relative to the project.
      if (library_pin.kind != Pin::Kind::path) {
        return fail(ticked(library) + " depends on " + ticked(dep.name) + " by path, which only a "
                    "library that is itself a path dependency can",
                    "give " + ticked(dep.name) + " a source in the project's [overrides]");
      }
      const fs::path folder(path_folder(library_dir, dep.source->url));
      const fs::path relative = folder.lexically_relative(request_.project_root);
      dep.source->url = (relative.empty() ? folder : relative).generic_string();
    }
    const auto known = library_entries_.find(dep.name);
    if (known != library_entries_.end()) {
      ManifestDep& other = known->second.dep;
      if (other.source != dep.source || other.settings != dep.settings) {
        return fail(ticked(library) + " and " + ticked(known->second.from) + " ask for " +
                        ticked(dep.name) + " in different ways",
                    settle);
      }
      continue;
    }
    if (built_.contains(dep.name) && (dep.source || dep.settings != Settings{})) {
      return fail(ticked(library) + " asks for " + ticked(dep.name) +
                      " with a source or settings of its own, but the graph has it already",
                  settle);
    }
    const std::string package = dep.name;
    library_entries_.emplace(package, LibraryEntry{std::move(dep), library});
  }
  return {};
}

Result<void> Engine::ask_for(const std::string& name, const std::string& version,
                             const std::string& library) {
  const IndexEntry* used = index_.find(name);
  if (used == nullptr || settled(name)) {
    return {};
  }
  std::string& minimum = minimums_[name];
  std::string& asked_by = asked_by_[name];
  const bool first = minimum.empty();
  const bool higher_minimum = first || compare_versions(version, minimum) > 0;
  // What the lockfile pins is enough, also when the index in use lacks it or has withdrawn it.
  if (const LockedPackage* locked = lockfile_.find(name);
      kept_.contains(name) && compare_versions(locked->version, version) >= 0) {
    if (!compatible_versions(version, locked->version, used->breaks_at)) {
      warn_once(ticked(library) + " asks for " + ticked(name) + " " + version + ", and " +
                locked->version + ", which " + std::string(names::lockfile) +
                " pins, may not work with it");
    }
    if (higher_minimum) {
      minimum = version;
      asked_by = ticked(library);
    }
    return {};
  }
  // One that is higher than any the index has is that error first, which a newer index may mend.
  if (!first && !compatible_versions(version, minimum, used->breaks_at) &&
      compare_versions(available_.versions(name).back()->version, version) >= 0) {
    apart_ = true;
    const ManifestDep* own = deps::manifest_entry(entries_, name);
    return std::unexpected(deps::versions_apart(available_, name, {asked_by, minimum},
                                                {ticked(library), version},
                                                own != nullptr && (!own->is_override || own->left_out)));
  }
  if (!higher_minimum) {
    return {};
  }
  auto chosen = deps::choose_version(available_, name, version);
  if (!chosen) {
    index_lacks_ = true;
    if (const IndexEntry* newest = available_.find(name);
        compare_versions(available_.versions(name).back()->version, version) < 0) {
      return fail_index_lacks(
          ticked(library) + " asks for " + ticked(name) + " " + version +
              " or higher, but the index has " + newest->version,
          "take that version from its repository in the project's mud.toml: " + name +
              " = { git = \"<url>\", tag = \"<tag>\" }");
    }
    return std::unexpected(about(library, chosen.error()));
  }
  minimum = version;
  asked_by = ticked(library);
  if (compare_versions((*chosen)->version, used->version) == 0) {
    return {};
  }
  const bool higher = compare_versions((*chosen)->version, used->version) > 0;
  chosen_again_ = (higher ? name + " " + used->version + " to " : name + " ") +
                  (*chosen)->version + ", which " + library + " asks for";
  status(higher ? "Raising" : "Choosing", *chosen_again_);
  return fail("another version of " + ticked(name) + " is asked for");
}

std::vector<const ResolvedPackage*> Engine::closure_of(const std::set<std::string>& deps) const {
  std::map<std::string, std::vector<std::string>> edges;
  for (const auto& [name, package] : built_) {
    edges[name] = package.deps;
  }
  std::vector<const ResolvedPackage*> out;
  for (const std::string& name : deps::build_order(edges, {deps.begin(), deps.end()})) {
    out.push_back(&built_.at(name));
  }
  return out;
}

HookState Engine::hook_state_for(const std::vector<const ResolvedPackage*>& closure,
                                 const std::map<std::string, std::string>& host_programs) const {
  std::map<std::string, const ResolvedPackage*> all;
  for (const auto& [name, package] : built_) {
    all[name] = &package;
  }
  HookState state = make_hook_state(closure, all, !tools_.python.empty(), compiler_);
  for (KnownPackage& known : state.known) {
    if (host_programs.contains(known.name)) {
      known.host_prefix = host_entries_.at(known.name).prefix;
    }
  }
  // A dependency's entry is shared and its key does not hold the machine's programs, so what
  // only makes extras is not found unless the library requires it (interception.md, "Tools in a
  // dependency's build").
  state.tools_when_required = tools_when_required();
  state.program_folders = user_program_folders(build_environment(compiler_));
  for (const auto& [find, package] : names_.by_find) {
    state.package_names.push_back(find);
  }
  set_platform(state, platform_, compiler_);
  return state;
}

Result<std::map<std::string, std::string>>
Engine::environment(const std::vector<const ResolvedPackage*>& closure, const Build& build) const {
  std::map<std::string, std::string> env = build_environment(compiler_);
  add_git(env);
  for (const auto& [key, value] : nested_cmake_environment(build.toolchain, tools_.ninja)) {
    env[key] = value;
  }
  std::vector<fs::path> pc_dirs;
  for (const ResolvedPackage* package : closure) {
    for (const std::string& dir : package->meta.pkgconfig_dirs) {
      pc_dirs.push_back(package->prefix / dir);
    }
  }
  if (compiler_.target) {
    for (const auto& [key, value] : compiler_.target->environment) {
      env[key] = value;
    }
  }
  auto hook_env = hook_environment(layout_.home, pc_dirs, !foreign(compiler_));
  if (!hook_env) {
    return std::unexpected(hook_env.error());
  }
  for (const auto& [key, value] : *hook_env) {
    env[key] = value;
  }
#ifdef _WIN32
  constexpr char separator = ';';
#else
  constexpr char separator = ':';
#endif
  // The library may point pkg-config at the machine's folders itself, as some do for Homebrew's.
  env[std::string(names::env_pkg_config_roots)] =
      layout_.home.string() + separator + build.source_dir.string();
#ifndef _WIN32
  // mud's own pkg-config answers, whether or not the machine has one: through PKG_CONFIG, and by its
  // bare name for a build that runs it so.
  auto pkg_config = own_pkg_config(layout_.home);
  if (!pkg_config) {
    return std::unexpected(pkg_config.error());
  }
  env["PKG_CONFIG"] = pkg_config_value(*pkg_config);
  env["PATH"] = pkg_config->parent_path().string() + separator + env["PATH"];
#endif
  for (const auto& [key, value] : offline_environment(layout_.home)) {
    env[key] = value;
  }
  // What the hook does for this configure, for a build that it starts itself.
  std::vector<fs::path> prefixes;
  for (const ResolvedPackage* package : closure) {
    if (!package->in_tree) {
      prefixes.push_back(package->prefix);
    }
  }
  if (std::string flags = link_flags(prefixes); !flags.empty()) {
    env["LDFLAGS"] = std::move(flags);
  }
  std::vector<fs::path> shared;
  for (const ResolvedPackage* package : closure) {
    shared.insert(shared.end(), package->shared.begin(), package->shared.end());
  }
  add_dll_folders(env, shared);
  return env;
}

// The systems `spec`'s index entry is built on, as text ("windows", "linux and macos"), when
// they leave out the one mud runs on (index.md, "Systems"); else empty.
namespace {
std::string built_elsewhere(const std::vector<std::string>& systems) {
  if (systems.empty() || std::find(systems.begin(), systems.end(), target_system()) != systems.end()) {
    return {};
  }
  std::string text;
  for (std::size_t i = 0; i < systems.size(); ++i) {
    text += (i == 0 ? "" : i + 1 == systems.size() ? " and " : ", ") + systems[i];
  }
  return text;
}
std::string built_elsewhere(const PackageSpec& spec) { return built_elsewhere(spec.systems); }
} // namespace

// From a name to a built library, in these steps. Each is a function of its own, below in this
// order.
//
//  1. asked_for: refuses what mud.toml takes from the machine, and what is not built for this
//     system; gives the settings that the index and mud.toml have for it.
//  2. fetch_source: pins its version and source, and fetches it.
//  3. read_own_settings: lays the settings over those of the library's own file, which is here now.
//  4. fetch_vendored: fetches the sources its own build is given.
//  5. open_source: the folder it is built in, and its mud.toml when it is a mud project.
//  6. give_source: ends here for one that the project's own build compiles.
//  7. prepare_backend: what its kind of build needs: the layout of `sources`, the tools of
//     `commands`, a CMakeLists.txt.
//  8. choose_profile, choose_options, start_key: everything in its build key but the dependencies.
//  9. name_linked, build_named, write_build: builds the dependencies it names, each by ensure(),
//     and writes the build of one that has none of its own for CMake.
// 10. build_with_commands: ends here for a recipe of `commands`: the key, the store, the lock, the
//     build.
// 11. use_record: takes what an earlier build found it to need, and ends here when the store has
//     the entry.
// 12. resolve: configures it until nothing more is found that it needs, then builds it. One pass:
//     start_pass (the key, the lock), prepare_configure, run_configure, trims_more, decide (what
//     its lookups mean), needs_copy, keep_decision, build_added, give_downloads (or why it failed),
//     build_host_programs, key_changed, record_result, build_resolved (the store, or the build).
//
// Steps 2 to 12 share one Job. Any step can end it with an error. What was installed is checked and
// recorded by inspect_entry, which the builds call; finish() then makes it known to the rest.
Result<const ResolvedPackage*> Engine::ensure(const std::string& name) {
  if (const auto it = built_.find(name); it != built_.end() && !wants_programs_of(name)) {
    return &it->second;
  }
  auto spec = asked_for(name);
  if (!spec) {
    return std::unexpected(spec.error());
  }
  Job job;
  job.build.name = name;
  job.build.spec = std::move(*spec);
  if (auto done = fetch_source(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = read_own_settings(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = fetch_vendored(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = open_source(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = give_source(job); !done || *done != nullptr) {
    return done;
  }
  if (auto done = prepare_backend(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = choose_profile(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = choose_options(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = start_key(job); !done) {
    return std::unexpected(done.error());
  }

  stack_.push_back(name);
  struct Pop {
    std::vector<std::string>& stack;
    ~Pop() { stack.pop_back(); }
  } pop{stack_};

  if (auto done = name_linked(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = build_named(job); !done) {
    return std::unexpected(done.error());
  }
  write_build(job);
  if (job.build.spec.settings.build == "commands") {
    return build_with_commands(job);
  }
  if (auto done = use_record(job); !done || *done != nullptr) {
    return done;
  }
  return resolve(job);
}

Result<PackageSpec> Engine::asked_for(const std::string& name) {
  // One name, one source (manifest.md, "Libraries that `mud` does not build").
  if (const auto apart = apart_from_.find(name); apart != apart_from_.end() && !stack_.empty()) {
    const std::string& by = stack_.back();
    return fail(ticked(by) + " needs " + ticked(name) + ", which mud.toml " + apart->second,
                std::string(names::tool) + " builds a library only against libraries it built: " +
                    build_instead(name) + " has it build " + name + " too; or take " + by +
                    " from this machine as well: " + by + " = { from-machine = true }",
                exit_usage);
  }
  // The lockfile pins a source that nothing gives any more: the version is chosen as for a package
  // without a pin.
  if (const auto library = library_entries_.find(name);
      settings_only_.contains(name) &&
      (library == library_entries_.end() || !library->second.dep.source)) {
    settings_only_.erase(name);
    const auto minimum = minimums_.find(name);
    const auto chosen = deps::choose_version(
        available_, name, minimum == minimums_.end() ? std::string() : minimum->second);
    const auto used = std::ranges::find(index_.entries, name, &IndexEntry::name);
    if (chosen && *chosen != nullptr && used != index_.entries.end()) {
      *used = **chosen;
    }
  }
  auto spec = spec_for(name);
  if (!spec) {
    return std::unexpected(spec.error());
  }
  // A package that is only fetched is not built anywhere: where the index builds it does not
  // matter (textadept compiles libtermkey's files itself, on Windows too).
  const ManifestDep* fetched_only = entry(name);
  const bool only_fetched =
      fetched_only != nullptr &&
      (!fetched_only->populate.empty() ||
       (fetched_only->declared &&
        (declared_.at(name).in_tree || spec->settings.build == "sources" ||
         spec->settings.build == "commands")));
  if (const std::string systems = built_elsewhere(*spec); !systems.empty() && !only_fetched) {
    return fail(ticked(name) + " is built on " + systems + " only, not on " +
                    std::string(target_system()),
                "its index entry's `systems` says where it is built; on " +
                    std::string(target_system()) + ", switch off what needs it with `options`");
  }
  if (!only_fetched) {
    if (auto refused = unreached_by_target(name, spec->settings, compiler_, {})) {
      return std::unexpected(std::move(*refused));
    }
  }
  return spec;
}

Result<void> Engine::fetch_source(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  auto locked = pin(build.spec);
  if (!locked) {
    return std::unexpected(locked.error());
  }
  if (auto checked = check_pin(*locked); !checked) {
    return std::unexpected(checked.error());
  }
  build.label = deps::label(*locked) + (on_host_ ? " for this machine" : "");
  build.pin = locked->source;
  build.version = locked->version;
  // The commit pins them; which ones are fetched is a setting (store.md, "Submodules"). A
  // project's declaration names a version of its own, which the index entry's list was not
  // written for: of the listed submodules, it gets those its commit has.
  build.pin.submodules = build.spec.settings.submodules;
  build.pin.submodules.only_present = is_declared(name);
  // The patches and files that the index has for exactly this version of its own source.
  if (build.spec.from_index && locked->version == build.spec.index_version) {
    build.pin.changes = build.spec.changes;
  }

  // A folder is not fetched: what it holds now is the source, known by its fingerprint
  // (store.md, "Path sources").
  std::error_code error;
  if (build.pin.kind == Pin::Kind::path) {
    build.pin.dir = path_folder(request_.project_root, build.pin.url);
    if (fs::is_directory(build.pin.dir, error)) {
      auto fingerprint = path_fingerprint(build.pin.dir);
      if (!fingerprint) {
        return std::unexpected(about(name, fingerprint.error()));
      }
      build.pin.fingerprint = std::move(*fingerprint);
    }
  } else if (!fs::exists(layout_.source_dir(name, build.pin), error)) {
    status("Fetching", build.label);
  }
  auto source = ensure_source(layout_, name, build.pin, [&] {
    status("Waiting", "for " + build.label + ", which another mud process is fetching");
  });
  if (!source) {
    return std::unexpected(about(name, source.error()));
  }
  build.source_dir = source->dir;
  // The index's packages are known to build without them.
  if (const std::string file = source->fetched && locked->version.empty()
                                   ? lfs_pointer(source->dir)
                                   : std::string();
      !file.empty()) {
    warning(ticked(name) + " keeps files in Git LFS, such as `" + file +
            "`, which mud does not fetch: its build gets the short text files that stand for them");
  }
  job.source = std::move(*source);
  return {};
}

Result<void> Engine::read_own_settings(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  // The library's own file, under the index's and mud.toml's settings. It cannot set `subdir`
  // or `submodules`, so what was fetched, and where the file is, stay as they are.
  const fs::path own_dir = build.spec.settings.subdir.empty()
                               ? job.source.dir
                               : job.source.dir / build.spec.settings.subdir;
  auto own = read_package_file(own_dir);
  if (!own) {
    return std::unexpected(about(name, own.error()));
  }
  if (*own) {
    auto spec = spec_for(name, &**own);
    if (!spec) {
      // Found by fetching: exit 1 (cli.md, "Exit codes").
      Error combined = about(name, spec.error());
      combined.exit_code = exit_failure;
      return std::unexpected(std::move(combined));
    }
    build.spec = *spec;
  }
  // The user can refuse commands that a library's repository chose, before any runs.
  build.recipe_from = library_recipe(name, build.spec.settings);
  if (const auto refuse = get_env(names::env_no_package_commands);
      !build.recipe_from.empty() && refuse && !refuse->empty()) {
    return fail(ticked(name) + " would be built with the `commands` recipe of " +
                    build.recipe_from + ", which " + std::string(names::env_no_package_commands) +
                    " refuses",
                "give it a recipe of your own in mud.toml (`build` with `commands` or "
                "`sources`), or unset " +
                    std::string(names::env_no_package_commands));
  }
  return {};
}

Result<void> Engine::fetch_vendored(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  std::error_code error;
  for (const auto& [vendored, vendor_pin] : settings.vendor) {
    if (!fs::exists(layout_.source_dir(vendored, vendor_pin), error)) {
      status("Fetching", vendored + " (for " + name + ")");
    }
    auto vendor_source = ensure_source(layout_, vendored, vendor_pin, [&] {
      status("Waiting", "for " + vendored + " (for " + name + "), which another mud process is "
                        "fetching");
    });
    if (!vendor_source) {
      return std::unexpected(about(name, vendor_source.error()));
    }
    job.input.vendor[vendored] = source_identity(vendor_pin);
    job.vendor_dirs.emplace_back(vendored, vendor_source->dir);
    build.vendored.push_back(vendored);
  }
  return {};
}

Result<void> Engine::open_source(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  build.work_dir = settings.subdir.empty() ? job.source.dir : job.source.dir / settings.subdir;
  // check_subdir keeps the text inside the source; a link in the source could still lead out.
  if (!settings.subdir.empty() && !resolves_inside(build.work_dir, job.source.dir)) {
    return fail(ticked(name) + ": its `subdir` " + ticked(settings.subdir) +
                    " leads outside its source through a symbolic link",
                "`subdir` names a folder of the library's own source");
  }
  const std::string& backend = settings.build;
  std::error_code error;
  // A source with a mud.toml is a mud project, built as one unless a recipe says otherwise.
  if ((backend.empty() || backend == "cmake") &&
      fs::is_regular_file(build.work_dir / names::manifest, error)) {
    auto loaded = load_mud_project(name, build.work_dir, request_.profile);
    if (!loaded) {
      return std::unexpected(loaded.error());
    }
    job.project = std::move(*loaded);
    if (auto taken = take_unbuilt(name, *job.project); !taken) {
      return std::unexpected(taken.error());
    }
    if (auto added = add_library_entries(name, job.project->manifest, build.pin, build.work_dir);
        !added) {
      return std::unexpected(added.error());
    }
    if (!job.project->package) {
      build.work_dir = job.project->cmake_dir;
    }
  }
  return {};
}

Result<const ResolvedPackage*> Engine::give_source(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  const std::string& backend = settings.build;
  std::error_code error;
  // One given to FetchContent by its source, without a store entry (wrapped.md, "Built with the
  // project"): what a configure populates, and a declared library when the store's copy cannot
  // stand in for it, or when it has no CMake build of its own, which FetchContent only populates
  // for the project to compile its files. So too one the index builds from a recipe.
  const ManifestDep* own_entry = entry(name);
  const bool populated = own_entry != nullptr && !own_entry->populate.empty();
  const auto pinned = declared_.find(name);
  if (populated ||
      (is_declared(name) &&
       (pinned->second.in_tree ||
        (!job.project && (backend == "sources" || backend == "commands" ||
                          !fs::is_regular_file(build.work_dir / "CMakeLists.txt", error)))))) {
    if (!populated) {
      pinned->second.in_tree = true;
    }
    // FetchContent clones a repository with its submodules, recursively, or with those
    // GIT_SUBMODULES lists, and so is what mud hands it (devilutionX compiles libzt's).
    if (build.pin.kind == Pin::Kind::git &&
        fs::is_regular_file(build.source_dir / ".gitmodules", error)) {
      const auto listed = declared_submodules_.find(name);
      build.pin.submodules = listed == declared_submodules_.end()
                                 ? Submodules{true, {}, true}
                                 : Submodules{false, listed->second, true};
      if (!fs::exists(layout_.source_dir(name, build.pin), error)) {
        status("Fetching", build.label + " with its submodules");
      }
      auto whole = ensure_source(layout_, name, build.pin, [&] {
        status("Waiting", "for " + build.label + ", which another mud process is fetching");
      });
      if (!whole) {
        return std::unexpected(about(name, whole.error()));
      }
      build.source_dir = whole->dir;
    }
    ResolvedPackage package;
    package.name = name;
    package.label = build.label;
    package.pin = build.pin;
    package.settings = settings;
    package.key = source_identity(build.pin);
    package.source_dir = build.source_dir;
    package.urls = urls_of(name);
    package.declared = is_declared(name);
    if (package.declared && build.pin.kind != Pin::Kind::path) {
      auto given = project_source(name, build.source_dir);
      if (!given) {
        return std::unexpected(given.error());
      }
      package.source_dir = std::move(*given);
    }
    if (pinned != declared_.end()) {
      package.url_hash = pinned->second.url_hash;
    }
    package.in_tree = true;
    if (populated) {
      package.populate = own_entry->populate;
    }
    return &built_.insert_or_assign(name, std::move(package)).first->second;
  }
  return nullptr; // built in the store
}

Result<void> Engine::prepare_backend(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  const std::string& backend = settings.build;
  std::error_code error;
  // A `sources` build only reads its source: mud writes its CMakeLists.txt elsewhere. Root is not
  // stopped by a read-only source, so it never builds in the shared one.
  build.private_source =
      backend != "sources" && (!read_only_binds() || fs::exists(writes_marker(build), error));
  if (backend == "sources") {
    auto layout = deps::expand_sources(name, build.version, *settings.sources, system_built_for(compiler_),
                                       build.work_dir, list_files(build.work_dir));
    if (!layout) {
      return std::unexpected(about(name, layout.error()));
    }
    job.sources_layout = std::move(*layout);
    job.sources_layout->shared = asks_for_shared(settings);
    for (deps::SourcesLayout& library : job.sources_layout->libraries) {
      library.shared = job.sources_layout->shared;
    }
  } else if (job.project && job.project->package) {
    // Written once its dependencies are built: it links what they export.
  } else if (backend == "commands") {
    // The library's own file may have the recipe, and its source has the script.
    if (auto refused = unreached_by_target(name, settings, compiler_, build.work_dir)) {
      return std::unexpected(std::move(*refused));
    }
    if (!request_.macos_target.architectures.empty()) {
      std::string list;
      for (const std::string& architecture : request_.macos_target.architectures) {
        list += (list.empty() ? "" : " and ") + architecture;
      }
      return fail(ticked(name) + " is built by its own script, for this machine's processor alone, "
                                 "and the project is built for " + list,
                  "take CMAKE_OSX_ARCHITECTURES out of the project's settings");
    }
    auto tools =
        find_tools(name, settings.commands->tools, compiler_, tools_, build.work_dir,
                   [&](const std::string& tool, const std::string& needed, const std::string& old) {
                     return tool_from_index(name, tool, needed, old);
                   });
    if (!tools) {
      return std::unexpected(tools.error());
    }
    build.tools = std::move(*tools);
  } else if (!fs::is_regular_file(build.work_dir / "CMakeLists.txt", error)) {
    return fail(ticked(name) + " has no CMakeLists.txt" +
                    (settings.subdir.empty() ? std::string() : " in " + settings.subdir),
                "set `subdir` to the folder that holds it; a library without a CMake build "
                "needs a `build` recipe, in mud.toml or in the library's own " +
                    std::string(names::package_file) +
                    (build.pin.kind == Pin::Kind::path
                         ? "; of one that is built already, name the files with `libs` and `include`"
                         : ""));
  }
  return {};
}

Result<void> Engine::choose_profile(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  // A mud project is built with its own standard unless the entry names another.
  const int own_cpp = job.project && (job.project->package || job.project->manifest.cpp_set)
                          ? job.project->manifest.cpp
                          : project_cpp_;
  const Profile profile =
      make_profile(compiler_, tools_, request_.profile, settings.cpp.value_or(own_cpp), true,
                   request_.msvc_runtime, request_.debug_dependencies, request_.macos_target);
  if (auto refused = shared_refused(name, settings, build.work_dir,
                                    job.project && job.project->package, profile)) {
    if (asks_for_shared(settings)) {
      return std::unexpected(std::move(*refused));
    }
    build.static_only = true;
  }
  job.input.profile = profile_key(profile);
  build.build_type = profile.build_type;
  build.profile = profile;
  if (auto written = write_toolchain(build, toolchain_file(profile)); !written) {
    return std::unexpected(written.error());
  }
  return {};
}

Result<void> Engine::choose_options(Job& job) {
  const Settings& settings = job.build.spec.settings;
  const std::string& name = job.build.name;
  // A mud project's [cmake].options, under mud's defaults and the entry's options.
  if (job.project) {
    for (const auto& [key, value] : job.project->manifest.cmake_options) {
      job.options[key] = option_text(value);
    }
  }
  for (auto& [key, value] : dependency_default_options(tools_.python)) {
    job.options[key] = std::move(value);
  }
  for (const auto& [key, value] : settings.options) {
    if (job.project && job.project->package) {
      if (const std::string help = generated_variable_help(job.project->manifest, key);
          !help.empty()) {
        return fail("the option " + ticked(key) + " of " + ticked(name) +
                        " would have no effect: it is a mud project, whose generated build sets "
                        "this variable itself",
                    key == "CMAKE_CXX_STANDARD" ? "set `cpp` in the entry of " + ticked(name)
                                                : "remove the option");
      }
    }
    job.options[key] = value;
  }
  return {};
}

Result<void> Engine::start_key(Job& job) {
  const Build& build = job.build;
  const Settings& settings = build.spec.settings;
  const std::string& backend = settings.build;
  const Profile& profile = build.profile;
  job.input.name = build.name;
  job.input.source = source_identity(build.pin);
  job.input.settings = settings;
  if (backend != "commands") { // which configures nothing with them
    job.input.options = job.options;
    // The interpreter is given to every library and used by few: `machine` has it for those.
    for (const std::string_view variable : python_variables) {
      if (!settings.options.contains(std::string(variable))) {
        job.input.options.erase(std::string(variable));
      }
    }
  } else {
    if (asks_for_shared(settings)) { // the one option that means something to a recipe
      job.input.options[std::string(shared_option)] = "ON";
    }
    if (const deps::BuildSystem system = deps::build_system(*settings.commands);
        compiler_.target && system != deps::BuildSystem::other) {
      const auto standard = standard_flag(profile);
      if (!standard) {
        return std::unexpected(standard.error());
      }
      const deps::CompilerFlags flags =
          deps::profile_flags(profile, *standard, asks_for_shared(settings));
      job.input.generated["target"] =
          sha256_hex(deps::aim(system, profile, flags, flags.ldflags, {}, {}).identity);
    }
  }
  for (const auto& [tool, path] : build.tools) {
    job.input.tools[tool] = tool_identity(path);
  }
  // Trimming (interception.md): a `sources` build and a mud project's generated build have none
  // of the library's options, and a `commands` build no configure.
  job.trim = backend != "sources" && backend != "commands" &&
             !(job.project && job.project->package) && settings.trim.value_or(true);
  if (job.trim) {
    job.input.trimmed.emplace();
  }
  return {};
}

std::string Engine::key_for(Job& job) {
  const Build& build = job.build;
  if (job.trim) {
    job.input.trimmed = job.trimmed;
  }
  job.input.deps.clear();
  for (const std::string& dep : build.deps) {
    job.input.deps[dep] = built_.at(dep).key;
  }
  job.input.given.clear();
  for (const ResolvedPackage* package : closure_of(build.deps)) {
    job.input.given[package->name] = deps::given_json(*package);
  }
  job.input.machine.clear();
  for (const std::string& what : build.machine) {
    job.input.machine[what] = machine_identity(what);
  }
  job.input.host_programs = build.host_programs;
  return build_key(job.input);
}

Result<void> Engine::name_linked(Job& job) {
  const std::string& name = job.build.name;
  const Settings& settings = job.build.spec.settings;
  if (job.sources_layout) {
    job.linked = settings.sources->deps;
  } else if (job.project) {
    for (const Dependency& dependency : job.project->manifest.dependencies) {
      // Left out here and pinned, as one of the project's own manifest is (index.md, "Systems").
      auto wanted = spec_for(dependency.name);
      if (!wanted) {
        return std::unexpected(wanted.error());
      }
      if (const std::string systems = built_elsewhere(*wanted); !systems.empty()) {
        if (auto pinned_only = pin(*wanted); !pinned_only) {
          return std::unexpected(pinned_only.error());
        }
        if (elsewhere_.insert(dependency.name).second) {
          status("Skipping", ticked(dependency.name) + " (for " + name +
                                 "), which the index builds on " + systems + " only");
        }
        continue;
      }
      job.linked.push_back(dependency.name);
    }
  }
  return {};
}

Result<void> Engine::build_named(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  // What the entry says its CMake build needs: in the set from the start, linked by nothing here.
  for (const std::string& dep : settings.deps) {
    if (std::find(stack_.begin(), stack_.end(), dep) != stack_.end()) {
      return fail(ticked(name) + " and " + ticked(dep) + " depend on each other");
    }
    if (auto ensured = ensure(dep); !ensured) {
      return std::unexpected(ensured.error());
    }
    build.deps.insert(dep);
  }
  for (const std::string& dep : job.linked) {
    if (std::find(stack_.begin(), stack_.end(), dep) != stack_.end()) {
      return fail(ticked(name) + " and " + ticked(dep) + " depend on each other");
    }
    auto ensured = ensure(dep);
    if (!ensured) {
      return std::unexpected(ensured.error());
    }
    if ((*ensured)->link_targets.empty()) {
      auto targets = deps::link_targets(dep, (*ensured)->settings, (*ensured)->meta, true);
      return std::unexpected(targets ? Error{ticked(dep) + ", which " + ticked(name) +
                                                 " depends on, has no library to link",
                                             {}, exit_failure}
                                     : targets.error());
    }
    build.deps.insert(dep);
  }
  return {};
}

void Engine::write_build(Job& job) {
  Build& build = job.build;
  const Settings& settings = build.spec.settings;
  LinkPlan plan;
  if (!job.linked.empty()) {
    Graph closure;
    for (const ResolvedPackage* package : closure_of(build.deps)) {
      closure.packages.push_back(*package);
    }
    closure.roots = job.linked;
    plan = link_plan(closure);
  }
  if (job.sources_layout) {
    build.include_folders = job.sources_layout->include;
    for (const deps::SourcesLayout& library : job.sources_layout->libraries) {
      build.include_folders.insert(build.include_folders.end(), library.include.begin(),
                                   library.include.end());
    }
    job.sources_layout->finds = plan.finds;
    job.sources_layout->dep_targets = plan.targets;
    job.generated["CMakeLists.txt"] = deps::sources_cmakelists(*job.sources_layout);
    // For the key without the folder of the source, which its identity names.
    job.sources_layout->root.clear();
    job.input.generated["CMakeLists.txt"] =
        sha256_hex(deps::sources_cmakelists(*job.sources_layout));
  } else if (job.project && job.project->package) {
    DependencyLinks links;
    for (const LinkPlan::Find& find : plan.finds) {
      links.finds.push_back(DependencyLinks::Find{find.name, find.module_mode, find.components});
    }
    links.targets = plan.targets;
    Package package = *job.project->package;
    build.include_folders = package.library->public_includes;
    package.manifest.cpp = settings.cpp.value_or(package.manifest.cpp);
    job.generated = generate_installable(package, links).files;
    for (const auto& [file, text] : job.generated) {
      job.input.generated[file] = sha256_hex(text);
    }
  }
}

Result<const ResolvedPackage*> Engine::build_with_commands(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  // `commands`: the dependency set is the recipe's `deps`; there is no discovery loop.
  for (const std::string& dep : settings.commands->deps) {
    if (std::find(stack_.begin(), stack_.end(), dep) != stack_.end()) {
      return fail(ticked(name) + " and " + ticked(dep) + " depend on each other");
    }
    if (auto ensured = ensure(dep); !ensured) {
      return std::unexpected(ensured.error());
    }
    build.deps.insert(dep);
  }
  build.key = key_for(job);
  auto lock = lock_entry(layout_, name, build.key, [&] {
    status("Waiting", "for " + build.label + ", which another mud process is building");
  });
  if (!lock) {
    return std::unexpected(lock.error());
  }
  auto existing = read_entry(layout_, name, build.key, source_identity(build.pin));
  if (!existing) {
    return std::unexpected(existing.error());
  }
  if (*existing) {
    return finish(build, std::move(**existing));
  }
  if (auto reset = reset_entry(layout_, name, build.key); !reset) {
    return std::unexpected(reset.error());
  }
  remove_scratch(build);
  if (build.private_source) {
    if (auto copied = use_private_source(build); !copied) {
      return std::unexpected(copied.error());
    }
  }
  auto meta = build_commands(build);
  if (!meta && std::exchange(copy_wanted_, false)) {
    remove_scratch(build);
    if (auto reset = reset_entry(layout_, name, build.key); !reset) {
      return std::unexpected(reset.error());
    }
    build.private_source = true;
    if (auto copied = use_private_source(build); !copied) {
      return std::unexpected(copied.error());
    }
    meta = build_commands(build);
    job.denied = true;
  }
  lock->release();
  if (!meta) {
    return std::unexpected(meta.error());
  }
  if (job.denied) {
    (void)write_file(writes_marker(build), "");
  }
  return finish(build, std::move(*meta));
}

Result<const ResolvedPackage*> Engine::use_record(Job& job) {
  Build& build = job.build;
  const std::string& name = build.name;
  // Step 1 of the discovery loop (interception.md): a valid recorded resolution. One that names a package being resolved is not used:
  // the loop meets that lookup again and applies the cycle rule to it.
  job.record_id = name + "-" + short_key(resolution_id(job.input));
  const fs::path record_path = layout_.resolved() / (job.record_id + ".json");
  const std::vector<deps::Resolution> records =
      deps::parse_resolutions(read_file(record_path).value_or(""));
  const auto in_stack = [&](const std::string& dep) {
    return std::find(stack_.begin(), stack_.end(), dep) != stack_.end();
  };
  for (const deps::Resolution& record : records) {
    // A package is known by mud.toml, a library, a declaration, the index or this record: one
    // that is not (a record of an older mud) says nothing of where it comes from.
    const auto known = [&](const std::string& dep) {
      return entry(dep) != nullptr || library_entries_.contains(dep) ||
             index_.find(dep) != nullptr ||
             std::any_of(record.populated.begin(), record.populated.end(),
                         [&](const deps::Populated& content) {
                           return deps::populated_package(name, content.name) == dep;
                         });
    };
    if (!deps::resolution_valid(record, names_, roots_) ||
        std::any_of(record.deps.begin(), record.deps.end(), in_stack) ||
        !std::all_of(record.deps.begin(), record.deps.end(), known) ||
        (!record.host_programs.empty() && !builds_for_host())) {
      continue;
    }
    if (const auto left = std::find_if(
            record.deps.begin(), record.deps.end(),
            [&](const std::string& dep) { return of_the_machine(name, dep); });
        left != record.deps.end()) {
      return deps::machine_dependency_error(name, *left);
    }
    for (const deps::Populated& content : record.populated) {
      if (auto package = populate_for(name, content); !package) {
        return std::unexpected(package.error());
      }
    }
    build.populated = record.populated;
    for (const std::string& dep : record.deps) {
      if (auto ensured = ensure(dep); !ensured) {
        return std::unexpected(ensured.error());
      }
      build.deps.insert(dep);
    }
    for (const std::string& dep : record.host_programs) {
      auto entry_here = host_entry(dep, name);
      if (!entry_here) {
        return std::unexpected(entry_here.error());
      }
      build.host_programs[dep] = (*entry_here)->key;
    }
    job.trimmed = record.trimmed;
    build.machine.insert(record.machine.begin(), record.machine.end());
    build.key = key_for(job);
    auto existing = read_entry(layout_, name, build.key, source_identity(build.pin));
    if (!existing) {
      return std::unexpected(existing.error());
    }
    if (*existing && !wants_programs_of(name)) {
      keep_lookups(name, record.lookups, build.deps);
      return finish(build, std::move(**existing));
    }
    job.seen = record.lookups;
    break; // the loop starts from the recorded set
  }
  return nullptr;
}

Result<const ResolvedPackage*> Engine::resolve(Job& job) {
  // Steps 2 to 6 of the discovery loop (interception.md).
  // Without a record, what the library's CMakeLists.txt says of its options saves a pass: a
  // configure with its tests on, which takes the longest. That pass's cache confirms it.
  if (job.trim && job.trimmed.empty() && job.seen.empty()) {
    job.trimmed = deps::trim_guess(job.build.work_dir, job.options);
    job.guessed = !job.trimmed.empty();
  }
  while (true) {
    Pass pass;
    if (auto done = start_pass(job, pass); !done) {
      return std::unexpected(done.error());
    }
    if (auto done = prepare_configure(job, pass); !done) {
      return std::unexpected(done.error());
    }
    if (auto done = run_configure(job, pass); !done) {
      return std::unexpected(done.error());
    }
    if (trims_more(job, pass)) {
      continue;
    }
    if (auto done = decide(job, pass); !done) {
      return std::unexpected(done.error());
    }
    if (needs_copy(job, pass)) {
      continue;
    }
    keep_decision(job, pass);
    if (auto again = build_added(job, pass); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (auto again = give_downloads(job, pass); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (auto again = build_host_programs(job, pass); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (key_changed(job, pass)) {
      continue;
    }
    record_result(job, pass);
    if (auto done = build_resolved(job, pass); !done || *done != nullptr) {
      return done;
    }
  }
}

Result<void> Engine::start_pass(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  build.key = key_for(job);
  pass.build_dir = layout_.build_dir(name, build.key);
  pass.hook_dir = layout_.hook_dir(name, build.key);
  pass.log = layout_.log_file(name, build.key);
  auto lock = lock_entry(layout_, name, build.key, [&] {
    status("Waiting", "for " + build.label + ", which another mud process is building");
  });
  if (!lock) {
    return std::unexpected(lock.error());
  }
  pass.lock = std::move(*lock);
  if (auto reset = reset_entry(layout_, name, build.key); !reset) {
    return std::unexpected(reset.error());
  }
  if (!job.announced) {
    status("Resolving", build.label);
    job.announced = true;
  }
  pass.closure = closure_of(build.deps);
  return {};
}

Result<void> Engine::prepare_configure(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  const Settings& settings = build.spec.settings;
  HookState told = hook_state_for(pass.closure, build.host_programs);
  if (asks_for_shared(settings)) { // its libraries may load one another
    told.run_paths.push_back(layout_.entry_dir(name, build.key) / "lib");
  }
  if (auto written = write_hook_state(pass.hook_dir, told); !written) {
    return std::unexpected(written.error());
  }
  auto env = environment(pass.closure, build);
  if (!env) {
    return std::unexpected(env.error());
  }
  std::vector<fs::path> closure_prefixes;
  for (const ResolvedPackage* package : pass.closure) {
    if (!package->in_tree) {
      closure_prefixes.push_back(package->prefix);
    }
  }
  if (build.private_source) {
    if (auto copied = use_private_source(build); !copied) {
      return std::unexpected(copied.error());
    }
  }
  pass.configure.program = tools_.cmake;
  pass.configure.base_env = *env;
  fs::path cmake_source = build.work_dir;
  if (!job.generated.empty()) {
    cmake_source = generated_dir(build);
    for (const auto& [file, text] : job.generated) {
      if (auto written = write_file(cmake_source / file, text); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  pass.configure.args = {"-S", cmake_source.generic_string(), "-B", pass.build_dir.generic_string(),
                         "-G", "Ninja",
                         "-DCMAKE_MAKE_PROGRAM=" + tools_.ninja.generic_string(),
                         "-DCMAKE_TOOLCHAIN_FILE=" + build.toolchain.generic_string(),
                         "-DCMAKE_BUILD_TYPE=" + build.build_type,
                         "-DCMAKE_INSTALL_PREFIX=" +
                             layout_.entry_dir(name, build.key).generic_string()};
  for (std::string& argument : hook_arguments(hook_file_, pass.hook_dir, closure_prefixes)) {
    pass.configure.args.push_back(std::move(argument));
  }
  if (compiler_.stdlib == "msvc") {
    // The toolchain file says so too, but it is read by project(), after the library's
    // cmake_minimum_required: too late for one that asks for a CMake older than the policy.
    for (const char* policy : {"CMP0091", "CMP0141"}) {
      pass.configure.args.push_back(std::string("-DCMAKE_POLICY_DEFAULT_") + policy + "=NEW");
    }
  }
  for (const auto& [vendored, dir] : job.vendor_dirs) {
    std::string upper = vendored;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    auto given = given_source(build, vendored, dir);
    if (!given) {
      return std::unexpected(given.error());
    }
    pass.configure.args.push_back("-DFETCHCONTENT_SOURCE_DIR_" + upper + "=" +
                                  given->generic_string());
  }
  // What it populates with FetchContent_Populate, from the source mud pinned for it.
  for (const ResolvedPackage* package : pass.closure) {
    if (!package->populate.empty()) {
      auto given = given_source(build, package->name,
                                layout_.source_dir(package->name, package->pin));
      if (!given) {
        return std::unexpected(given.error());
      }
      for (const std::string& variable : {source_dir_variable(package->populate),
                                          cpm_source_variable(package->populate)}) {
        pass.configure.args.push_back("-D" + variable + "=" + given->generic_string());
      }
    }
  }
  pass.configure.args.push_back("--no-warn-unused-cli");
  if (job.short_names) {
    pass.configure.args.push_back("-DCMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT");
  }
  if (job.project) { // as its own configure gives them
    pass.configure.args.push_back("-DMUD_PROFILE=" + std::string(to_string(request_.profile)));
    if (job.project->package) {
      pass.configure.args.push_back("-DMUD_PROJECT_DIR=" + build.work_dir.generic_string());
    }
  }
  pass.passed = job.options;
  pass.passed.insert(job.trimmed.begin(), job.trimmed.end());
  for (const auto& [key, value] : pass.passed) {
    pass.configure.args.push_back("-D" + key + "=" + value);
  }
  for (const Download& download : build.downloads) {
    Download here = download;
    here.destination = pass.build_dir / download.destination;
    if (auto placed = provide_download(here, layout_.home, tools_.cmake); !placed) {
      return std::unexpected(placed.error());
    }
    pass.given.push_back(std::move(here));
  }
  return {};
}

Result<void> Engine::run_configure(Job& job, Pass& pass) {
  Build& build = job.build;
  auto configured = run_logged(pass.configure, pass.log);
  if (!configured) {
    return std::unexpected(configured.error());
  }
  pass.configured = std::move(*configured);
  auto requests = read_requests(pass.hook_dir);
  if (!requests) {
    return std::unexpected(requests.error());
  }
  pass.requests = std::move(*requests);
  build.machine.merge(taken_from_machine(build, pass.requests));
  return {};
}

bool Engine::trims_more(Job& job, Pass& pass) {
  const Build& build = job.build;
  // Trimming comes before the lookups: what the tests or tools looked up is not needed.
  if (std::exchange(job.guessed, false)) {
    const std::map<std::string, std::string> declared =
        deps::trim_declared(read_file(pass.build_dir / "CMakeCache.txt").value_or(""), job.trimmed);
    if (declared != job.trimmed) {
      job.trimmed = declared;
      remove_scratch(build);
      pass.lock.release();
      return true;
    }
  }
  if (job.trim) {
    if (const auto cache = read_file(pass.build_dir / "CMakeCache.txt")) {
      const std::map<std::string, std::string> more = deps::trim_options(*cache, pass.passed);
      if (!more.empty()) {
        job.trimmed.insert(more.begin(), more.end());
        remove_scratch(build);
        pass.lock.release();
        return true;
      }
    }
  }
  return false;
}

Result<void> Engine::decide(Job& job, Pass& pass) {
  const Build& build = job.build;
  const std::string& name = build.name;
  add_reasons(pass.requests, pass.configured.err);

  deps::PassInput input;
  input.self = name;
  for (Request& request : pass.requests) {
    deps::Lookup lookup;
    lookup.url_key = request.url.empty() ? std::string() : normalize_url(request.url);
    lookup.package = deps::package_for(request, lookup.url_key, names_);
    if (const auto claims = names_.by_url.find(lookup.url_key);
        !lookup.package && request.kind == Request::Kind::fetch_content &&
        claims != names_.by_url.end() && claims->second.size() > 1) {
      lookup.shared = claims->second;
    }
    lookup.request = std::move(request);
    input.lookups.push_back(std::move(lookup));
  }
  std::string newest; // what the index has of a library that `name` requires a higher version of
  // A lookup it cannot do without, that the version in use is too old for.
  for (const deps::Lookup& lookup : input.lookups) {
    const Request& asked = lookup.request;
    const std::string wanted = asked.version.substr(0, asked.version.find("..."));
    const IndexEntry* used = lookup.package ? index_.find(*lookup.package) : nullptr;
    if (asked.answer != Request::Answer::store_rejected || !asked.required || used == nullptr ||
        !is_library_version(wanted) || compare_versions(used->version, wanted) >= 0) {
      continue;
    }
    if (!deps::choose_version(available_, used->name, wanted)) {
      if (!settled(used->name)) {
        index_lacks_ = true;
        newest = "the newest version of " + ticked(used->name) + " in the index is " +
                 available_.find(used->name)->version;
      }
      continue;
    }
    if (auto raised = ask_for(used->name, wanted, name); !raised) {
      remove_scratch(build);
      return std::unexpected(raised.error());
    }
  }
  input.deps = build.deps;
  input.roots = roots_;
  input.stack.assign(stack_.begin(), stack_.end() - 1);
  input.configure_failed = pass.configured.exit_code != 0;
  input.configure_errors = pass.configured.err;
  input.names = names_;
  auto decision = deps::decide_pass(input);
  if (!decision) {
    Error failed = decision.error();
    // A newer index may have what it cannot do without and nothing here is.
    index_lacks_ = index_lacks_ || std::ranges::any_of(input.lookups, [](const deps::Lookup& lookup) {
      const Request& asked = lookup.request;
      return asked.kind == Request::Kind::find_package && asked.required && !lookup.package &&
             asked.answer == Request::Answer::not_found;
    });
    if (!newest.empty()) {
      failed.help = newest + (failed.help.empty() ? "" : "; " + failed.help);
      failed.index_lacks = true;
    }
    return std::unexpected(std::move(failed));
  }
  pass.decision = std::move(*decision);
  if (pass.decision.missing_system) {
    return fail(ticked(name) + " requires " + ticked(*pass.decision.missing_system) +
                    ", a system package that is not installed",
                deps::system_install_help(*pass.decision.missing_system, host_os_release()));
  }
  if (pass.decision.missing_tool) {
    const std::string program = tool_program(*pass.decision.missing_tool, current_os());
    return fail(ticked(name) + " needs " + ticked(program) + ", which is not installed",
                deps::dependency_tool_help(program, current_os(), host_os_release()));
  }
  return {};
}

bool Engine::needs_copy(Job& job, Pass& pass) {
  Build& build = job.build;
  // A configure that failed for no lookup it had to have, and that writes into its source, runs
  // again in a copy of it before anything is guessed from the failure. This pass's lookups
  // are seen again.
  const bool unexplained =
      pass.decision.configure_error ||
      std::any_of(pass.decision.added.begin(), pass.decision.added.end(),
                  [](const deps::Addition& addition) { return addition.promoted; });
  if (unexplained && wants_private_source(build)) {
    copy_wanted_ = false; // made now, so a later failure is not a reason for another
    remove_scratch(build);
    pass.lock.release();
    build.private_source = true;
    job.denied = true;
    return true;
  }
  return false;
}

void Engine::keep_decision(Job& job, const Pass& pass) {
  for (const std::string& message : pass.decision.warnings) {
    warning(message);
  }
  job.cut = job.cut || pass.decision.cut;
  std::erase_if(job.seen, [](const deps::RecordedLookup& lookup) {
    return lookup.decision == "refused";
  });
  job.seen.insert(job.seen.end(), pass.decision.record.begin(), pass.decision.record.end());
  // What an earlier pass refused and this one did not is not refused: only the final pass's
  // refusals are kept.
  job.optional_not_found.assign(pass.decision.optional_not_found.begin(),
                                pass.decision.optional_not_found.end());
}

Result<bool> Engine::build_added(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  if (pass.decision.added.empty()) {
    return false;
  }
  // One entry lock at a time: this one goes before anything it needs is built, and only
  // after this pass's folders are gone, so a process waiting for it starts clean.
  remove_scratch(build);
  pass.lock.release();
  for (const deps::Addition& addition : pass.decision.added) {
    if (of_the_machine(name, addition.package)) {
      return deps::machine_dependency_error(name, addition.package);
    }
    if (auto added = spec_for(addition.package); added) {
      if (const std::string systems = built_elsewhere(*added); !systems.empty()) {
        return fail(ticked(name) + " requires " + ticked(addition.lookup) + ", and the index "
                        "builds " + ticked(addition.package) + " on " + systems + " only",
                    "switch off what needs it on " + std::string(target_system()) +
                        " with `options`");
      }
    }
    auto ensured = ensure(addition.package);
    if (!ensured) {
      Error failed = ensured.error();
      if (addition.fetch_content && failed.message.find("installs no CMake package") !=
                                        std::string::npos) {
        failed.help = ticked(name) + " fetches " + ticked(addition.lookup) +
                      " and needs its option to use the installed copy; set it in `options`";
      }
      return std::unexpected(std::move(failed));
    }
    build.deps.insert(addition.package);
  }
  return true;
}

Result<bool> Engine::give_downloads(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  // A FetchContent_Populate that found no source is a warning only under an old policy, and
  // the configure goes on without the content. An entry is used again by every project that
  // asks for the same key, which says nothing of what it lacks: so that is an error here.
  const bool unsatisfied = pass.configured.exit_code == 0 &&
                           populate_unsatisfied(pass.configured.out + pass.configured.err);
  if (!pass.decision.configure_error && !unsatisfied) {
    return false;
  }
  // A download the configure made itself, stopped by the offline environment: given to it
  // when it has a hash, else the error.
  const std::size_t before = pass.given.size();
  std::set<std::string> given_sources;
  for (const ResolvedPackage* package : pass.closure) {
    if (!package->populate.empty()) {
      std::string lower_name = package->populate;
      std::transform(lower_name.begin(), lower_name.end(), lower_name.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      given_sources.insert(std::move(lower_name));
    }
  }
  // The source the configure read: a private copy, for a build that writes into it.
  const fs::path configured_source =
      build.private_source ? private_source_dir(build) : build.source_dir;
  auto downloads = handle_downloads(
      name, {configured_source}, pass.build_dir, configured_source, true,
      pass.configured.out + pass.configured.err, pass.given, given_sources,
      [&](const std::vector<std::string>& trace) -> Result<int> {
        Command traced = pass.configure;
        traced.args.insert(traced.args.end(), trace.begin(), trace.end());
        auto ran = run_logged(traced, pass.log);
        if (!ran) {
          return std::unexpected(ran.error());
        }
        return ran->exit_code;
      },
      layout_.home, tools_.cmake);
  if (!downloads) {
    return std::unexpected(downloads.error());
  }
  if (downloads->retry) {
    for (std::size_t i = before; i < pass.given.size(); ++i) {
      Download download = pass.given[i];
      download.destination = fs::weakly_canonical(download.destination)
                                 .lexically_relative(fs::weakly_canonical(pass.build_dir));
      build.downloads.push_back(std::move(download));
    }
    // Configured again with them; this pass's lookups are seen again.
    job.seen.resize(job.seen.size() - pass.decision.record.size());
    remove_scratch(build);
    pass.lock.release();
    return true;
  }
  if (!downloads->populate.empty()) {
    // Content it populates: its source is fetched and given to the next pass.
    job.seen.resize(job.seen.size() - pass.decision.record.size());
    remove_scratch(build);
    pass.lock.release();
    for (const Download& download : downloads->populate) {
      const deps::Populated content{download.populate, download.url,  download.git,
                                    download.ref,      download.hash,
                                    download_place(download, configured_source)};
      auto package = populate_for(name, content);
      if (!package) {
        return std::unexpected(package.error());
      }
      if (auto ensured = ensure(*package); !ensured) {
        return std::unexpected(ensured.error());
      }
      build.deps.insert(*package);
      build.populated.push_back(content);
    }
    return true;
  }
  if (pass.decision.configure_error) {
    print_output(pass.configured);
  }
  if (downloads->error) {
    Error stopped = std::move(*downloads->error);
    if (!pass.decision.configure_error) {
      stopped.message = ticked(name) + " is configured without a download mud stopped: " +
                        downloads->stopped;
    }
    stopped.help += "; see " + pass.log.string();
    return std::unexpected(std::move(stopped));
  }
  if (pass.decision.configure_error) {
    return fail("configuring " + ticked(name) + " failed",
                failure_help(pass.log, pass.configured, job.source.dir, private_source_dir(build),
                             build.pin, compiler_) +
                    asked_by_module(name, pass.configured.out + pass.configured.err) +
                    needed_first(name));
  }
  return fail(ticked(name) + " is configured without content that its FetchContent_Populate "
                             "found no source for",
              "configures run offline; CMake's warning in " + pass.log.string() +
                  " says which: pin a source for it with `vendor` in " + ticked(name) +
                  "'s entry in mud.toml");
}

Result<bool> Engine::build_host_programs(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  // Programs of its dependencies that it runs are built for this machine first, and it is
  // configured again to find those.
  if (!builds_for_host()) {
    return false;
  }
  std::vector<const ResolvedPackage*> others;
  for (const ResolvedPackage* package : pass.closure) {
    if (!build.host_programs.contains(package->name)) {
      others.push_back(package);
    }
  }
  if (const auto used = programs_run(tools_, pass.build_dir, others); !used.empty()) {
    job.seen.resize(job.seen.size() - pass.decision.record.size());
    remove_scratch(build);
    pass.lock.release();
    for (const std::string& dep : used) {
      auto entry_here = host_entry(dep, name);
      if (!entry_here) {
        return std::unexpected(entry_here.error());
      }
      build.host_programs[dep] = (*entry_here)->key;
    }
    return true;
  }
  return false;
}

bool Engine::key_changed(Job& job, Pass& pass) {
  const Build& build = job.build;
  // The dependency set is final, and what this pass took from the machine is known only now:
  // built in a pass whose key says so.
  const std::string configured_for = build.key;
  if (key_for(job) != configured_for) {
    job.seen.resize(job.seen.size() - pass.decision.record.size());
    remove_scratch(build);
    pass.lock.release();
    return true;
  }
  return false;
}

void Engine::record_result(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  // Step 6 of the discovery loop: nothing more changes the key.
  if (!job.trimmed.empty() && verbosity() == Verbosity::verbose) {
    std::string list;
    for (const auto& [option, value] : job.trimmed) {
      list += (list.empty() ? "" : ", ") + option + "=" + value;
    }
    status("Trimming", build.label + ": " + list);
  }
  keep_lookups(name, job.seen, build.deps);
  if (!job.cut) {
    std::vector<std::string> host_programs;
    for (const auto& [dep, key] : build.host_programs) {
      host_programs.push_back(dep);
    }
    record_resolution(job.record_id, deps::Resolution{{build.deps.begin(), build.deps.end()},
                                                      job.seen,
                                                      job.trimmed,
                                                      {build.machine.begin(), build.machine.end()},
                                                      build.populated,
                                                      std::move(host_programs)});
  }
  build.optional_not_found = job.optional_not_found;
  build.own_lookups = std::move(pass.decision.own_lookups);
}

Result<const ResolvedPackage*> Engine::build_resolved(Job& job, Pass& pass) {
  Build& build = job.build;
  const std::string& name = build.name;
  auto existing = read_entry(layout_, name, build.key, source_identity(build.pin));
  if (!existing) {
    return std::unexpected(existing.error());
  }
  if (*existing && !wants_programs_of(name)) {
    remove_scratch(build);
    pass.lock.release();
    return finish(build, std::move(**existing));
  }
  // An object file's path is too long for the compiler (260 characters on Windows), and
  // CMake says so: configured again with names it makes short. Not always, since those say
  // nothing of the file a build's output is about.
  if (!job.short_names && (pass.configured.out + pass.configured.err)
                              .find("cannot be safely placed under this directory") !=
                          std::string::npos) {
    remove_scratch(build);
    pass.lock.release();
    job.short_names = true;
    return nullptr;
  }
  auto meta = wants_programs_of(name) ? build_programs(build) : build_entry(build);
  if (!meta && std::exchange(copy_wanted_, false)) {
    // Configured and built again in a copy of the source.
    remove_scratch(build);
    pass.lock.release();
    build.private_source = true;
    job.denied = true;
    return nullptr;
  }
  pass.lock.release();
  if (!meta) {
    return std::unexpected(meta.error());
  }
  if (job.denied) {
    (void)write_file(writes_marker(build), "");
  }
  if (wants_programs_of(name)) {
    return &no_entry_;
  }
  return finish(build, std::move(*meta));
}

Result<const ResolvedPackage*> Engine::ensure_on_host(const std::string& name,
                                                      const std::string& user,
                                                      Programs* programs) {
  const OnThisMachine settings;
  while (true) {
    if (!host_) {
      auto index = load_index();
      if (!index) {
        return std::unexpected(index.error());
      }
      host_request_ = request_;
      host_request_.host = nullptr;
      host_request_.host_manifest = nullptr;
      host_request_.on_host = true;
      host_request_.macos_target = {}; // the project's, and these run here
      host_ = std::make_unique<Engine>(manifest_deps(*request_.host_manifest), std::move(*index),
                                       *request_.host, tools_, host_request_, project_cpp_,
                                       project_name_, host_minimums_, host_asked_by_, said_);
      if (auto prepared = host_->prepare(lockfile_); !prepared) {
        host_.reset();
        return std::unexpected(prepared.error());
      }
      for (const auto& [dep, from] : library_entries_) {
        host_->library_entries_.emplace(dep, from);
      }
    }
    host_->wanted_programs_ = programs;
    auto ensured = host_->ensure(name);
    host_->wanted_programs_ = nullptr;
    if (!ensured && host_->chosen_again()) {
      host_minimums_ = host_->minimums();
      host_asked_by_ = host_->asked_by();
      host_.reset();
      continue;
    }
    if (!ensured) {
      apart_ = apart_ || host_->apart_;
      Error error = ensured.error();
      error.message += "; it is built for this machine because the build of " + ticked(user) +
                       " for " + compiler_.target->name + " runs a program of it";
      return std::unexpected(std::move(error));
    }
    // What only this machine's build needed is pinned as well.
    for (const LockedPackage& locked : host_->lockfile_.packages) {
      if (lockfile_.find(locked.name) == nullptr) {
        lockfile_.set(locked);
      }
    }
    return ensured;
  }
}

Result<const ResolvedPackage*> Engine::host_entry(const std::string& name,
                                                  const std::string& user) {
  if (const auto known = host_entries_.find(name); known != host_entries_.end()) {
    return &known->second;
  }
  auto ensured = ensure_on_host(name, user);
  if (!ensured) {
    return std::unexpected(ensured.error());
  }
  return &host_entries_.emplace(name, **ensured).first->second;
}

Result<void> Engine::give_host_programs(const Build& build) {
  if (!compiler_.target || (foreign(compiler_) && !builds_for_host())) {
    return {};
  }
  const std::vector<std::string>& emulator = compiler_.target->emulator;
  const std::string runner = emulator.empty() ? std::string() : emulator.front();
  const fs::path build_dir = layout_.build_dir(build.name, build.key);
  const std::string text = read_file(build_dir / "build.ninja").value_or("");
  const std::vector<deps::OwnProgram> programs = deps::own_programs(text);
  if (programs.empty()) {
    return {};
  }
  Programs wanted{build.name,
                  deps::own_programs_used(commands_in(tools_, build_dir), programs,
                                          build_dir.string(), runner),
                  host_programs_dir(build)};
  if (wanted.targets.empty()) {
    return {};
  }
  if (!builds_for_host()) {
    // The target's own run here, and CMake left out where they are.
    for (auto& [target, file] : own_program_files(build_dir)) {
      if (wanted.targets.contains(target)) {
        wanted.made[target] = file;
      }
    }
  } else if (auto made = ensure_on_host(build.name, build.name, &wanted); !made) {
    return std::unexpected(made.error());
  }
  return write_file(build_dir / "build.ninja",
                    deps::with_programs(text, programs, build_dir.string(), wanted.made, runner));
}

Result<EntryMeta> Engine::build_programs(const Build& build) {
  const fs::path build_dir = layout_.build_dir(build.name, build.key);
  const fs::path log = layout_.log_file(build.name, build.key);
  const auto see_log = [&](const Captured& output) {
    return failure_help(log, output, build.source_dir, private_source_dir(build), build.pin,
                        compiler_);
  };
  std::string names;
  for (const std::string& target : wanted_programs_->targets) {
    names += (names.empty() ? "" : ", ") + target;
  }
  status("Building", names + " of " + build.label);
  auto env = environment(closure_of(build.deps), build);
  if (!env) {
    return std::unexpected(env.error());
  }
  Command compile;
  compile.program = tools_.cmake;
  compile.base_env = *env;
  compile.args = {"--build", build_dir.generic_string(), "--target"};
  compile.args.insert(compile.args.end(), wanted_programs_->targets.begin(),
                      wanted_programs_->targets.end());
  if (request_.jobs) {
    compile.args.insert(compile.args.end(), {"-j", std::to_string(*request_.jobs)});
  }
  auto compiled = run_logged(compile, log, true);
  if (!compiled) {
    return std::unexpected(compiled.error());
  }
  if (compiled->exit_code != 0) {
    if (!wants_private_source(build)) {
      print_output(*compiled);
    }
    return fail("building " + names + " of " + ticked(build.name) + " failed", see_log(*compiled));
  }
  for (const deps::OwnProgram& program :
       deps::own_programs(read_file(build_dir / "build.ninja").value_or(""))) {
    if (!wanted_programs_->targets.contains(program.target)) {
      continue;
    }
    const fs::path file = (wanted_programs_->folder / program.file).make_preferred();
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (!error) {
      fs::copy_file(build_dir / program.file, file, fs::copy_options::overwrite_existing, error);
    }
    if (error) {
      return fail("cannot create " + file.string() + ": " + os_message(error));
    }
    wanted_programs_->made[program.target] = file.string();
  }
  remove_scratch(build);
  return EntryMeta{};
}

// toolchain.md, "Toolchain file": the file is named by the hash of its text, so that one name
// never holds two texts. Two compilers with one profile key (the same compiler at two paths)
// get two files; two processes that write one file write the same bytes, each atomically.
// lockfile.md, "Declared entries": an archive declared without a SHA-256 is pinned by the
// SHA-256 of what is downloaded now, after it is checked against the hash the declaration gives
// in another algorithm. CMake computes that hash, as FetchContent itself would. Returns the pin
// and the hash to record, empty when none was declared.
Result<std::pair<Pin, std::string>> Engine::pin_declared_archive(
    const Declaration& declaration) const {
  if (declaration.hash.empty()) {
    auto archive = pin_archive(declaration.url);
    if (!archive) {
      return std::unexpected(archive.error());
    }
    return std::pair{std::move(*archive), std::string()};
  }
  const auto hash = deps::parse_url_hash(declaration.hash);
  if (!hash) {
    return fail("URL_HASH `" + declaration.hash + "` is not a hash CMake can check",
                "give `<algorithm>=<hash>` with one of MD5, SHA1, SHA224, SHA256, SHA384, SHA512, "
                "SHA3_224, SHA3_256, SHA3_384 or SHA3_512, and the hash in hexadecimal");
  }
  const auto check = [&](const fs::path& file) -> Result<void> {
    const fs::path script = file.parent_path() / "url-hash.cmake";
    if (auto written = write_file(script, "file(${ALGORITHM} \"${FILE}\" hash)\n"
                                          "message(\"${hash}\")\n");
        !written) {
      return std::unexpected(written.error());
    }
    Command command;
    command.program = tools_.cmake;
    command.args = {"-DALGORITHM=" + hash->algorithm, "-DFILE=" + file.generic_string(), "-P",
                    script.generic_string()};
    auto computed = capture(command);
    if (!computed) {
      return std::unexpected(computed.error());
    }
    std::string actual = computed->err;
    while (!actual.empty() && (actual.back() == '\n' || actual.back() == '\r')) {
      actual.pop_back();
    }
    if (computed->exit_code != 0 || deps::UrlHash{hash->algorithm, actual}.recorded() !=
                                        hash->recorded()) {
      return fail("the archive at " + declaration.url + " does not have the " + hash->algorithm +
                      " its URL_HASH gives: expected " + hash->hex + ", found " +
                      (computed->exit_code == 0 ? actual : computed->err),
                  "check the URL and URL_HASH the declaration gives");
    }
    return {};
  };
  auto archive = pin_archive(declaration.url, check);
  if (!archive) {
    return std::unexpected(archive.error());
  }
  return std::pair{std::move(*archive), hash->recorded()};
}

Result<void> Engine::write_toolchain(Build& build, const std::string& text) const {
  build.toolchain = layout_.toolchain_file(sha256_hex(text));
  // Compared, not only looked for: one that was cut short would build without mud's flags.
  if (auto written = write_file_if_changed(build.toolchain, text); !written) {
    return std::unexpected(written.error());
  }
  return {};
}

// store.md, "Sources": a build that writes into its source gets a copy of it, under the build
// folder, and works there; the shared folder stays as it was unpacked. Called with the entry's
// lock held, before each configure.
Result<void> Engine::use_private_source(Build& build) const {
  const fs::path copy = private_source_dir(build);
  if (const std::error_code error = remove_tree(copy)) {
    return fail(ticked(build.name) + ": cannot remove " + copy.string() + ": " +
                os_message(error));
  }
  if (auto copied = copy_tree(build.source_dir, copy); !copied) {
    return std::unexpected(about(build.name, copied.error()));
  }
  const std::string& subdir = build.spec.settings.subdir;
  build.work_dir = subdir.empty() ? copy : copy / subdir;
  return {};
}

Result<fs::path> Engine::given_source(const Build& build, const std::string& name,
                                      const fs::path& shared) const {
  if (read_only_binds()) {
    return shared;
  }
  const fs::path copy = given_sources_dir(build) / name;
  if (const std::error_code error = remove_tree(copy)) {
    return fail(ticked(name) + ": cannot remove " + copy.string() + ": " + os_message(error));
  }
  if (auto copied = copy_tree(shared, copy); !copied) {
    return std::unexpected(about(name, copied.error()));
  }
  return copy;
}

Result<fs::path> Engine::project_source(const std::string& name, const fs::path& shared) const {
  if (read_only_binds()) {
    return shared;
  }
  const fs::path copy = request_.project_root / names::project_dir / "src" /
                        std::string(to_string(request_.profile)) / shared.filename();
  std::error_code error;
  if (fs::is_directory(copy, error)) {
    return copy;
  }
  // Moved into place when it is complete. The project lock is held, so what is there is left over.
  fs::path partial = copy;
  partial += ".tmp";
  if (error = remove_tree(partial); error) {
    return fail(ticked(name) + ": cannot remove " + partial.string() + ": " + os_message(error));
  }
  if (auto copied = copy_tree(shared, partial); !copied) {
    return std::unexpected(about(name, copied.error()));
  }
  rename_path(partial, copy, error);
  if (error) {
    return fail(ticked(name) + ": cannot create " + copy.string() + ": " + os_message(error));
  }
  return copy;
}

// Whether the step of `build` that just failed failed because it writes into its read-only
// source, with the source not copied yet: then the build starts again in a copy, once.
bool Engine::wants_private_source(const Build& build) {
  copy_wanted_ = !build.private_source && build.spec.settings.build != "sources" &&
                 deps::denied_write(read_file(layout_.log_file(build.name, build.key)).value_or(""));
  if (copy_wanted_) {
    status("Copying", "the source of " + build.label + ", which its build writes into");
  }
  return copy_wanted_;
}

// Adds `resolution` to the record file `record_id`, under a lock of that name, so that two
// processes recording different sets for one package both keep theirs. A record that cannot be
// written costs a configure next time and changes nothing.
void Engine::record_resolution(const std::string& record_id, deps::Resolution resolution) const {
  auto lock = lock_file(layout_.locks() / ("resolved-" + record_id + ".lock"));
  if (!lock) {
    return;
  }
  const fs::path path = layout_.resolved() / (record_id + ".json");
  std::vector<deps::Resolution> records = deps::parse_resolutions(read_file(path).value_or(""));
  deps::add_resolution(records, std::move(resolution));
  (void)write_file(path, deps::resolutions_json(records));
}

// store.md, "Building an entry", steps 4 to 11, after the final configure.
Result<EntryMeta> Engine::build_entry(const Build& build) {
  const std::string& name = build.name;
  const fs::path build_dir = layout_.build_dir(name, build.key);
  const fs::path hook_dir = layout_.hook_dir(name, build.key);
  const fs::path log = layout_.log_file(name, build.key);
  const fs::path prefix = layout_.entry_dir(name, build.key);
  const auto see_log = [&](const Captured& output) {
    return failure_help(log, output, build.source_dir, private_source_dir(build), build.pin,
                        compiler_);
  };
  status("Building", build.label);

  const auto closure = closure_of(build.deps);
  auto env = environment(closure, build);
  if (!env) {
    return std::unexpected(env.error());
  }
  const Roots roots = leak_roots(build);
  const auto leak_error = [&](const std::vector<Leak>& leaks) {
    return leaked(name, leaks, build.private_source ? private_source_dir(build) : build.source_dir);
  };

  // 4. Cache check.
  auto cache = read_file(build_dir / "CMakeCache.txt");
  if (!cache) {
    return std::unexpected(cache.error());
  }
  CacheFindings findings = check_cache(*cache, roots);
  if (!findings.leaks.empty()) {
    return std::unexpected(leak_error(findings.leaks));
  }

  // 5. Build.
  if (auto given = give_host_programs(build); !given) {
    return std::unexpected(given.error());
  }
  Command compile;
  compile.program = tools_.cmake;
  compile.base_env = *env;
  compile.args = {"--build", build_dir.generic_string()};
  if (request_.jobs) {
    compile.args.insert(compile.args.end(), {"-j", std::to_string(*request_.jobs)});
  }
  auto compiled = run_logged(compile, log, true);
  if (!compiled) {
    return std::unexpected(compiled.error());
  }
  if (compiled->exit_code != 0) {
    if (wants_private_source(build)) {
      return fail("building " + ticked(name) + " failed", see_log(*compiled));
    }
    print_output(*compiled);
    return fail("building " + ticked(name) + " failed", see_log(*compiled));
  }

  // 6. Header check. A CMake build the build started by itself (ExternalProject) was configured
  // after step 4, so its cache is checked here, and its headers with this build's.
  std::vector<fs::path> ninja_builds = {build_dir};
  std::map<std::string, std::string> nested_machine;
  for (const fs::path& nested : nested_builds(build_dir)) {
    auto nested_cache = read_file(nested / "CMakeCache.txt");
    if (!nested_cache) {
      return std::unexpected(nested_cache.error());
    }
    CacheFindings found = check_cache(*nested_cache, roots);
    if (!found.leaks.empty()) {
      return std::unexpected(leak_error(found.leaks));
    }
    findings.tools_used.insert(findings.tools_used.end(), found.tools_used.begin(),
                               found.tools_used.end());
    findings.system_paths.insert(findings.system_paths.end(), found.system_paths.begin(),
                                 found.system_paths.end());
    if (platform_ || foreign(compiler_)) { // elsewhere it is an SDK, which the profile names
      for (const PathNote& note : found.system_paths) {
        nested_machine[note.path] = file_identity(note.path);
      }
    }
    std::error_code missing;
    if (fs::is_regular_file(nested / "build.ninja", missing)) {
      ninja_builds.push_back(nested);
    }
    for (const std::string& file : files_beside(build, nested)) {
      nested_machine[file] = file_identity(file);
    }
  }
  for (const fs::path& dir : ninja_builds) {
    Command headers;
    headers.program = tools_.ninja;
    headers.base_env = *env;
    headers.args = {"-C", dir.string(), "-t", "deps"};
    auto deps_text = capture(headers);
    if (!deps_text) {
      return std::unexpected(deps_text.error());
    }
    if (deps_text->exit_code != 0) {
      return fail("could not read the dependency log of " + ticked(name), deps_text->err);
    }
    HeaderFindings found = check_headers(deps_text->out, dir, roots);
    if (!found.leaks.empty()) {
      return std::unexpected(leak_error(found.leaks));
    }
    findings.programs_link.insert(findings.programs_link.end(), found.programs_link.begin(),
                                  found.programs_link.end());
  }

  // 7 and 8. Install into a staging folder, then move it into place. On Windows, straight
  // into the entry's place: an install script that writes `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}`
  // would join two drive paths there (store.md).
  if (compiler_.stdlib == "msvc") {
    std::error_code error;
    for (fs::recursive_directory_iterator it(build_dir, error), end; !error && it != end;
         it.increment(error)) {
      if (it->path().filename() != "cmake_install.cmake") {
        continue;
      }
      const auto script = read_file(it->path());
      if (!script) {
        return std::unexpected(script.error());
      }
      if (const std::string changed = deps::with_optional_pdb(*script); changed != *script) {
        if (auto written = write_file(it->path(), changed); !written) {
          return std::unexpected(written.error());
        }
      }
    }
  }
  Command install;
  install.program = tools_.cmake;
  install.base_env = *env;
  install.args = {"--install", build_dir.generic_string()};
#ifdef _WIN32
  install.base_env->erase("DESTDIR");
#else
  install.base_env->insert_or_assign("DESTDIR", stage_dir(layout_, name, build.key).string());
#endif
  auto installed = run_logged(install, log);
  if (!installed) {
    return std::unexpected(installed.error());
  }
  if (installed->exit_code != 0) {
    remove_quietly(stage_dir(layout_, name, build.key));
    (void)discard_entry(layout_, name, build.key);
    if (wants_private_source(build)) {
      return fail("installing " + ticked(name) + " failed", see_log(*installed));
    }
    print_output(*installed);
    return fail("installing " + ticked(name) + " failed", see_log(*installed));
  }
#ifdef _WIN32
  if (auto adopted = check_install(layout_, name, build.key, build_dir / "install_manifest.txt");
      !adopted) {
    return std::unexpected(adopted.error());
  }
#else
  if (auto adopted = adopt_stage(layout_, name, build.key); !adopted) {
    return std::unexpected(adopted.error());
  }
#endif

  std::vector<fs::path> include_folders;
  for (const std::string& folder : build.include_folders) {
    include_folders.push_back((build.work_dir / folder).lexically_normal());
  }
  if (auto replaced = replace_header_links(
          name, layout_.entry_dir(name, build.key) / "include", include_folders,
          build.private_source ? private_source_dir(build) : build.source_dir);
      !replaced) {
    (void)discard_entry(layout_, name, build.key);
    return std::unexpected(replaced.error());
  }

  return inspect_entry(build, *env, roots, std::move(findings), std::move(nested_machine));
}

// The files a build of a path source in `dir` starts from that the folder's fingerprint does not
// cover: those outside the folder, and in what it leaves out (store.md, "Path sources").
std::vector<std::string> Engine::files_beside(const Build& build, const fs::path& dir) const {
  std::vector<std::string> out;
  if (build.pin.kind != Pin::Kind::path) {
    return out;
  }
  std::error_code error;
  const fs::path folder = fs::weakly_canonical(build.source_dir, error);
  const fs::path copy = private_source_dir(build);
  const auto below = [](const fs::path& path, const fs::path& root) {
    fs::path relative = path.lexically_relative(root);
    return relative.empty() || *relative.begin() == ".." ? fs::path() : relative;
  };
  const Roots roots = leak_roots(build);
  for (fs::path& file :
       build_inputs(read_file(dir / "build.ninja").value_or(""), dir)) {
    if (const fs::path copied = below(file, copy); !copied.empty()) {
      file = build.source_dir / copied;
    }
    const fs::path real = fs::weakly_canonical(file, error);
    if (!fs::is_regular_file(real, error)) {
      continue;
    }
    const fs::path inside = below(real, folder);
    if (inside.empty() ? allowed_path(real, roots) : in_path_fingerprint(folder, inside)) {
      continue;
    }
    out.push_back(file.generic_string());
  }
  return out;
}

// What the pass just configured took from the machine, and what of the machine would have
// changed it: names of KeyInput::machine. Of its programs only Python is among them (store.md,
// "Libraries of the machine").
std::set<std::string> Engine::taken_from_machine(const Build& build,
                                                 const std::vector<Request>& requests) const {
  std::set<std::string> taken;
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::find_package ||
        request.answer != Request::Answer::system) {
      continue;
    }
    // By the allowlist's spelling, so that one package has one name here.
    for (const std::string& allowed : system_allowlist(system_built_for(compiler_))) {
      if (lower(allowed) != lower(request.name)) {
        continue;
      }
      if (platform_) {
        taken.insert("package " + allowed);
      }
      for (const std::string& machine : system_machine_allowlist()) {
        if (allowed == machine) { // searched with the user's environment: only Vulkan is
          taken.insert("$VULKAN_SDK");
        }
      }
    }
  }
  const fs::path build_dir = layout_.build_dir(build.name, build.key);
  if (deps::uses_python(requests, read_file(build_dir / "CMakeCache.txt").value_or(""),
                        read_file(build_dir / "build.ninja").value_or(""), tools_.python)) {
    taken.insert(std::string(python_of_machine));
  }
  for (std::string& file : files_beside(build, build_dir)) {
    taken.insert(std::move(file));
  }
  // Elsewhere the platform is an SDK, which the profile names; it names a sysroot by its path
  // alone. Of Visual Studio it names the compiler, which an update can leave as it was, and not
  // the DIA SDK beside it.
  const fs::path dia = dia_sdk(compiler_);
  const bool whole = platform_ || foreign(compiler_);
  if (whole || !dia.empty()) {
    const std::string cache =
        read_file(layout_.build_dir(build.name, build.key) / "CMakeCache.txt").value_or("");
    Roots roots = leak_roots(build);
    roots.sdks.clear(); // in the key by its variable
    if (!whole) {
      roots.platform = {dia};
    }
    for (const PathNote& note : check_cache(cache, roots).system_paths) {
      taken.insert(note.path);
    }
    // What it looked for in vain counts as well: once it is installed, the build is another.
    for (const std::string& library : lacks(build)) {
      taken.insert("package " + std::string(system_package_of(library)));
    }
  }
  return taken;
}

// The platform's libraries its last configure looked for and this machine lacks.
std::vector<std::string> Engine::lacks(const Build& build) const {
  if (!platform_) return {};
  return deps::platform_lacks(
      read_missing_finds(layout_.hook_dir(build.name, build.key)),
      read_file(layout_.build_dir(build.name, build.key) / "CMakeCache.txt").value_or(""),
      platform_->libraries);
}

// Asked once in a run, so that a build and its record agree.
std::string Engine::machine_identity(const std::string& what) {
  const auto known = machine_.find(what);
  if (known != machine_.end()) {
    return known->second;
  }
  return machine_.emplace(what, mud::machine_identity(what, layout_.home)).first->second;
}

// Asked once in a run for each C++ standard.
Result<std::string> Engine::standard_flag(const Profile& profile) {
  const auto known = standard_flags_.find(profile.cpp);
  if (known != standard_flags_.end()) {
    return known->second;
  }
  auto flag = cxx_standard_flag(compiler_, profile.cpp, tools_);
  if (flag) {
    standard_flags_.emplace(profile.cpp, *flag);
  }
  return flag;
}

Roots Engine::leak_roots(const Build& build) const {
  Roots roots;
  roots.allowed = {layout_.store(),
                   layout_.src(),
                   private_source_dir(build),
                   given_sources_dir(build),
                   layout_.build_dir(build.name, build.key),
                   layout_.hook_dir(build.name, build.key),
                   generated_dir(build),
                   host_programs_dir(build),
                   build.toolchain,
                   hook_file_,
                   tools_.cmake,
                   tools_.ninja};
  if (build.pin.kind == Pin::Kind::path) {
    roots.allowed.push_back(build.source_dir); // a path source is read where it is
  }
  for (fs::path& root : compiler_roots(compiler_)) {
    roots.allowed.push_back(std::move(root));
  }
  // CMake's own modules and templates, which a generated build rule may depend on (Qt's
  // autogen does): <prefix>/share/cmake-<version> beside <prefix>/bin/cmake.
  std::error_code error;
  const fs::path share =
      fs::weakly_canonical(tools_.cmake, error).parent_path().parent_path() / "share";
  for (fs::directory_iterator it(share, error), end; !error && it != end; it.increment(error)) {
    if (it->path().filename().string().starts_with("cmake")) {
      roots.allowed.push_back(it->path());
    }
  }
  roots.platform = platform_roots(compiler_);
  roots.platform_contents = platform_;
  roots.tools = interpreter_dirs(tools_.python);
#ifdef _WIN32
  const std::string folders = build_environment(compiler_)["LIB"];
  for (std::size_t begin = 0; begin < folders.size();) {
    const std::size_t end = std::min(folders.find(';', begin), folders.size());
    if (end > begin) {
      roots.linker_dirs.emplace_back(folders.substr(begin, end - begin));
    }
    begin = end + 1;
  }
#endif
  if (uses_vulkan_sdk(build)) {
    roots.sdks = vulkan_sdk_folders();
  }
  return roots;
}

bool Engine::uses_vulkan_sdk(const Build& build) const {
  return build.machine.contains("$VULKAN_SDK") ||
         std::ranges::any_of(build.deps, [&](const std::string& dep) {
           return built_.at(dep).vulkan_sdk;
         });
}

IndexTool Engine::tool_from_index(const std::string& name, const std::string& tool,
                                  const std::string& needed, const std::string& old) {
  const IndexEntry* entry = index_.find(tool);
  if (entry == nullptr ||
      (!entry->systems.empty() &&
       std::ranges::find(entry->systems, host_system()) == entry->systems.end())) {
    return {};
  }
  if ((!needed.empty() && compare_versions(entry->version, needed) < 0) ||
      !building_tools_.insert(tool).second) {
    return {};
  }
  status("Using", tool + " " + entry->version + " from the index, which building " + ticked(name) +
                      " needs: " +
                      (old.empty() ? "this machine has none" : old + ", older than " + needed));
  const auto unusable = [&](std::string_view reason) {
    const std::size_t begin = std::min(reason.find_first_not_of(" \r\n"), reason.size());
    std::string line(reason.substr(begin, reason.find_first_of("\r\n", begin) - begin));
    line.erase(line.find_last_not_of(" .") + 1);
    return IndexTool{{}, "the index's " + ticked(tool) + " cannot be used here: " + line};
  };
  auto package = ensure(tool);
  building_tools_.erase(tool);
  if (!package) {
    return unusable(package.error().message);
  }
  auto program = find_program(tool, ((*package)->prefix / "bin").string());
  if (!program) {
    return unusable("it installs no program of that name");
  }
  // Built is not enough: a script needs its interpreter, at a version that it takes, where the
  // recipe's commands look for it.
  Command ask;
  ask.program = *program;
  ask.args = {"--version"};
  ask.base_env = build_environment(compiler_);
  const auto answer = capture(ask);
  if (!answer) {
    return unusable(answer.error().message);
  }
  if (answer->exit_code != 0) {
    const std::string said = answer->err + "\n" + answer->out;
    return unusable(said.find_first_not_of(" \r\n") != std::string::npos
                        ? said
                        : "`" + tool + " --version` exited with " + std::to_string(answer->exit_code));
  }
  if (const std::string version = needed.empty() ? "" : version_said(*answer);
      !version.empty() && compare_versions(version, needed) < 0) { // mud.lock pins an older one
    return unusable("it is " + version);
  }
  return {std::move(*program), {}};
}

// backends.md, "Running": the recipe's commands in the build folder, the install staged.
Result<EntryMeta> Engine::build_commands(const Build& build) {
  const std::string& name = build.name;
  CommandsRecipe recipe = *build.spec.settings.commands;
  const deps::BuildSystem system = deps::build_system(recipe);
  const bool shared_build = asks_for_shared(build.spec.settings);
  const fs::path build_dir = layout_.build_dir(name, build.key);
  const fs::path log = layout_.log_file(name, build.key);
  const auto see_log = [&](const Captured& output) {
    std::string help =
        failure_help(log, output, build.source_dir, private_source_dir(build), build.pin,
                     compiler_, true);
    const std::string home = layout_.home.string();
    if (home.find(' ') != std::string::npos) {
      // No link without a space helps: they write the prefix itself into their commands.
      help = "mud's home, " + ticked(home) + ", has a space in its path, which the configure " +
             "scripts and makefiles of many libraries cannot take: set MUD_HOME to a folder " +
             "without one; " + help;
    }
    return help;
  };
  // Its commands run on this machine: say where they come from (index.md, "The library's own
  // file").
  if (!build.recipe_from.empty()) {
    const bool own = build.recipe_from.starts_with("its own ");
    status("Using", "the `commands` recipe of " +
                        (own ? ticked(name) + "'s" + build.recipe_from.substr(3)
                             : build.recipe_from + " for " + ticked(name)));
  }
  status("Building", build.label);

  std::error_code error;
  fs::create_directories(build_dir, error);
  if (error) {
    return fail("cannot create " + build_dir.string() + ": " + os_message(error));
  }
  const auto closure = closure_of(build.deps);
  auto env = environment(closure, build);
  if (!env) {
    return std::unexpected(env.error());
  }
  // The tools, in one folder put first on PATH (backends.md, "Running").
  const fs::path bin = tools_dir(build);
  fs::create_directories(bin, error);
  if (error) {
    return fail("cannot create " + bin.string() + ": " + os_message(error));
  }
#ifdef _WIN32
  // Windows makes links only with a privilege, and a program there finds its DLLs beside itself:
  // a batch file runs each tool that Visual Studio's PATH does not hold from where it was found.
  // The path is in a variable, because cmd reads a batch file in the machine's old code page.
  for (const auto& [tool, path] : build.tools) {
    if (find_program(tool, (*env)["PATH"])) {
      continue;
    }
    (*env)["MUD_TOOL_" + tool] = path.string();
    if (auto written = write_file(bin / (tool + ".bat"), "@\"%MUD_TOOL_" + tool + "%\" %*\r\n");
        !written) {
      return std::unexpected(written.error());
    }
  }
  (*env)["PATH"] = bin.string() + ";" + (*env)["PATH"];
  // Meson looks its dependencies up with pkg-config, which most Windows machines lack.
  auto pkg_config = own_pkg_config(layout_.home);
  if (!pkg_config) {
    return std::unexpected(pkg_config.error());
  }
  (*env)["PKG_CONFIG"] = pkg_config_value(*pkg_config);
#else
  for (const auto& [tool, path] : build.tools) {
    if (tool == pkg_config_program_name) {
      continue; // mud's own, next on PATH
    }
    fs::create_symlink(path, bin / tool, error);
    if (error) {
      return fail("cannot link " + ticked(tool) + " into " + bin.string() + ": " +
                  error.message());
    }
  }
  (*env)["PATH"] = bin.string() + ":" + (*env)["PATH"];
#endif
  const auto standard = standard_flag(build.profile);
  if (!standard) {
    return std::unexpected(standard.error());
  }
  deps::CompilerFlags flags = deps::profile_flags(build.profile, *standard, shared_build);
  if (compiler_.target && system == deps::BuildSystem::other) {
    flags.ldflags.clear(); // CMake's build, which has them from the toolchain file
  }
  const deps::CompilerFlags own_flags = flags;
  const auto before = [](std::string& text, const std::string& more) {
    text = more + (text.empty() || more.empty() ? "" : " ") + text;
  };
#ifndef _WIN32
  // What it links starts from the store, as with a CMake build (interception.md, "Shared
  // libraries"): the folders of the shared libraries it is built against, and its own.
  std::vector<fs::path> run_paths;
  for (const ResolvedPackage* package : closure) {
    for (const fs::path& library : package->shared) {
      if (std::ranges::find(run_paths, library.parent_path()) == run_paths.end()) {
        run_paths.push_back(library.parent_path());
      }
    }
  }
  if (shared_build) {
    run_paths.push_back(layout_.entry_dir(name, build.key) / "lib");
  }
  before(flags.ldflags, deps::run_path_flags(run_paths));
#endif
  if (const auto folders = env->find("LDFLAGS"); folders != env->end()) {
    before(flags.ldflags, folders->second);
  }
  (*env)["CC"] = compiler_.cc.string();
  (*env)["CXX"] = compiler_.cxx.string();
  (*env)["CFLAGS"] = flags.cflags;
  (*env)["CXXFLAGS"] = flags.cxxflags;
  (*env)["LDFLAGS"] = flags.ldflags;
  std::vector<std::string> added; // to its configure command
  if (compiler_.target && system != deps::BuildSystem::other) {
    const fs::path cross_file = bin / "target.ini";
    const auto program = own_pkg_config(layout_.home);
    if (!program) {
      return std::unexpected(program.error());
    }
    deps::Aim aimed = deps::aim(system, build.profile, own_flags, flags.ldflags, cross_file, *program);
    for (auto& [variable, value] : aimed.environment) {
      (*env)[variable] = std::move(value);
    }
    added = std::move(aimed.args);
    if (!aimed.cross_file.empty()) {
      if (auto written = write_file(cross_file, aimed.cross_file); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  recipe = deps::with_arguments(std::move(recipe), added, shared_build);
#ifndef _WIN32
  // The headers of `deps`, as LDFLAGS has their libraries, for a script that does not ask
  // pkg-config.
  std::string includes;
  for (const std::string& dep : recipe.deps) {
    if (const fs::path folder = built_.at(dep).prefix / "include"; fs::is_directory(folder)) {
      const std::string text = folder.string();
      const std::string quote = text.find_first_of(" '()&;") == std::string::npos ? "" : "\"";
      includes += (includes.empty() ? "-I" : " -I") + quote + text + quote;
    }
  }
  if (!includes.empty()) {
    (*env)["CPPFLAGS"] = includes;
  }
  // A configure script runs the compiler without CFLAGS too: its preprocessor, and the compiler
  // of the programs that the build itself runs. They need the SDK and its version all the same.
  if (!compiler_.sysroot.empty()) {
    (*env)["SDKROOT"] = compiler_.sysroot.string();
  }
  if (build.profile.macos_deployment_target) {
    (*env)["MACOSX_DEPLOYMENT_TARGET"] = *build.profile.macos_deployment_target;
  }
#endif

  const unsigned processors = std::max(1U, std::thread::hardware_concurrency());
  // On Windows the install goes straight into the entry's place, as a CMake build's does
  // (store.md, step 7), and `{destdir}` is empty.
#ifdef _WIN32
  const fs::path stage;
#else
  const fs::path stage = stage_dir(layout_, name, build.key);
#endif
  std::map<std::string, fs::path> paths = {
      {"prefix", layout_.entry_dir(name, build.key)},
      {"destdir", stage},
      {"source", build.work_dir},
      {"build", build_dir},
      {"cc", compiler_.cc},
      {"cxx", compiler_.cxx},
  };
  for (const std::string& dep : recipe.deps) {
    paths["deps." + dep] = built_.at(dep).prefix;
  }
  std::map<std::string, std::string> values = {
      {"jobs", std::to_string(request_.jobs.value_or(static_cast<int>(processors)))},
      {"cflags", flags.cflags},
      {"cxxflags", flags.cxxflags},
      {"ldflags", flags.ldflags},
  };

  for (const auto& [step, verb] :
       {std::pair{&recipe.configure, "configuring"}, std::pair{&recipe.build, "building"},
        std::pair{&recipe.install, "installing"}}) {
    for (const CommandsRecipe::Command& words : *step) {
      for (const auto& [placeholder, path] : paths) {
        values[placeholder] = deps::command_path(path.string(), words.front(), current_os());
      }
      auto expanded = deps::expand_command(words, values);
      if (!expanded) {
        return std::unexpected(about(name, expanded.error()));
      }
      Command command;
      const auto tool = build.tools.find(words.front());
      command.program = tool != build.tools.end() ? tool->second : fs::path(expanded->front());
      // Not a listed tool: the library's own script, which must be in its source or build
      // folder once links are followed (backends.md, "commands").
      if (tool == build.tools.end() && !resolves_inside(command.program, build.source_dir) &&
          !resolves_inside(command.program, build_dir)) {
        return fail(ticked(name) + ": the program " + ticked(words.front()) + " of its `commands` "
                        "is " + command.program.string() + ", which is not in its source or "
                        "build folder once links are followed",
                    "a command starts with a tool in `commands.tools` or with the library's own "
                    "script");
      }
      command.args.assign(expanded->begin() + 1, expanded->end());
      command.cwd = build_dir;
      command.base_env = *env;
      if (step == &recipe.install && !stage.empty()) {
        command.base_env->insert_or_assign("DESTDIR", stage.string());
      }
      auto ran = run_logged(command, log);
#ifndef _WIN32
      // A configure script guesses what it could only learn from a program that runs, as it does
      // for everyone who builds for another system, and stops where it has no guess. Then it is
      // run again with the emulator of the toolchain file before its test programs. Meson has the
      // emulator from the start.
      if (ran && ran->exit_code != 0 && step == &recipe.configure && compiler_.target &&
          system == deps::BuildSystem::autoconf && !compiler_.target->emulator.empty() &&
          deps::wants_to_run(ran->out + ran->err)) {
        for (const char* variable : {"CC", "CXX"}) {
          const fs::path script = bin / ("mud-" + std::string(variable));
          if (auto written = write_file(script, deps::emulated_compiler(
                                                    (*env)[variable], compiler_.target->emulator));
              !written) {
            return std::unexpected(written.error());
          }
          fs::permissions(script, fs::perms::owner_exec, fs::perm_options::add, error);
          (*env)[variable] = script.string();
          command.base_env->insert_or_assign(variable, script.string());
        }
        std::erase_if(command.args, [](const std::string& arg) {
          return arg.starts_with("--build="); // with it, the script does not try
        });
        ran = run_logged(command, log);
      }
#endif
      if (!ran) {
        return std::unexpected(about(name, ran.error()));
      }
      if (ran->exit_code != 0) {
        if (stage.empty()) {
          (void)discard_entry(layout_, name, build.key);
        } else {
          remove_quietly(stage);
        }
        if (wants_private_source(build)) {
          return fail(std::string(verb) + " " + ticked(name) + " failed", see_log(*ran));
        }
        print_output(*ran);
        std::string shown;
        for (const std::string& word : *expanded) {
          shown += (shown.empty() ? "" : " ") + word;
        }
        return fail(std::string(verb) + " " + ticked(name) + " failed: " + ticked(shown) +
                        " exited with " + std::to_string(ran->exit_code),
                    see_log(*ran));
      }
    }
  }
#ifdef _WIN32
  // No install manifest: only whether it installed anything is checked.
  if (auto adopted = check_install(layout_, name, build.key, fs::path()); !adopted) {
    return std::unexpected(adopted.error());
  }
#else
  if (auto adopted = adopt_stage(layout_, name, build.key); !adopted) {
    // An install that ignored DESTDIR wrote straight into the entry's final place.
    const fs::path prefix = layout_.entry_dir(name, build.key);
    if (fs::exists(prefix, error) && !fs::is_empty(prefix, error)) {
      (void)discard_entry(layout_, name, build.key);
      return fail(ticked(name) + " installed into its prefix instead of the staging folder",
                  "its install ignores the environment's DESTDIR: pass `DESTDIR={destdir}` in "
                  "its `install` command");
    }
    return std::unexpected(adopted.error());
  }
#endif
  CacheFindings findings;
  for (const auto& [tool, path] : build.tools) {
    findings.tools_used.push_back(PathNote{tool, path.generic_string()});
  }
  return inspect_entry(build, *env, leak_roots(build), std::move(findings));
}

// store.md, "Building an entry", steps 9 to 11, once the entry is in its final place.
Result<EntryMeta> Engine::inspect_entry(const Build& build,
                                        const std::map<std::string, std::string>& env,
                                        const Roots& roots, CacheFindings findings,
                                        std::map<std::string, std::string> nested_machine) {
  const std::string& name = build.name;
  const fs::path prefix = layout_.entry_dir(name, build.key);
  const auto closure = closure_of(build.deps);
  const auto leak_error = [&](const std::vector<Leak>& leaks) {
    return leaked(name, leaks, build.private_source ? private_source_dir(build) : build.source_dir);
  };
  std::vector<fs::path> built_against;
  for (const ResolvedPackage* package : closure) {
    built_against.push_back(package->prefix);
  }

  // From here a failure removes the entry folder.
  const auto discard = [&](Error error) -> Result<EntryMeta> {
    (void)discard_entry(layout_, name, build.key);
    return std::unexpected(std::move(error));
  };

  // 9. Installed-files check, target discovery, shared-library check.
  auto installed = check_installed_files(prefix, roots, built_against, build.source_dir);
  if (!installed) {
    return discard(installed.error());
  }
  if (!installed->leaks.empty()) {
    return discard(leak_error(installed->leaks));
  }
  for (const UnresolvedRequire& require : installed->unresolved) {
    warning(ticked(name) + ": " + fs::path(require.file).filename().generic_string() +
            " requires " + ticked(require.module) + ", which nothing in this build provides");
  }
  for (const ListFlag& list : installed->list_flags) {
    warning(ticked(name) + ": " + fs::path(list.file).filename().generic_string() + " has " +
            ticked(list.flag) +
            ", a CMake list that pkg-config passes on as one word; a project that reads it "
            "with pkg-config gets a flag no compiler or linker takes");
  }
  for (const MisplacedLibrary& library : installed->misplaced) {
    warning(ticked(name) + ": " + fs::path(library.file).filename().generic_string() + " has " +
            ticked(library.flag) + ", and the library is in " + ticked(library.library) +
            ", a folder the file does not name; a project that reads it with pkg-config does "
            "not find it");
  }
  std::vector<std::string> lacked = lacks(build);
  if (!lacked.empty()) {
    warning(ticked(name) + " looked for libraries this machine does not have, and is built without "
            "what needs them: " + deps::platform_lacks_text(lacked) + "; " +
            deps::platform_lacks_help(lacked, host_os_release()));
  }
  auto shared = find_shared_libraries(prefix);
  if (!shared) {
    return discard(shared.error());
  }
  const bool asked_shared = asks_for_shared(build.spec.settings);
  if (!asked_shared && !shared->empty()) {
    return discard(Error{ticked(name) + " installs a shared library: " + shared->front(),
                         "set the library's own option that switches its shared build off, in "
                         "`options`; for the shared library itself, set " +
                             ticked(std::string(shared_option) + " = true") + " there",
                         exit_failure});
  }
  if (asked_shared) {
    std::vector<fs::path> prefixes = {prefix};
    prefixes.insert(prefixes.end(), built_against.begin(), built_against.end());
    auto leaks = check_shared_libraries(prefix, *shared, roots, prefixes);
    if (!leaks) {
      return discard(leaks.error());
    }
    if (!leaks->empty()) {
      return discard(leak_error(*leaks));
    }
    if (compiler_.stdlib == "msvc" && !shared->empty() && !installs_import_library(prefix)) {
      return discard(Error{ticked(name) + " installs " + shared->front() +
                               ", which exports nothing that a program could link",
                           "its sources mark nothing for export: set "
                           "`CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true` in its `options` to export "
                           "every function",
                           exit_failure});
    }
  }
  ProbeRequest probe;
  probe.tools = tools_;
  probe.toolchain_file = build.toolchain;
  probe.build_type = build.build_type;
  probe.environment = env;
  probe.hook_file = hook_file_;
  probe.work_dir = layout_.build() / (name + "-" + short_key(build.key) + ".probe");
  probe.checked_build = layout_.build_dir(name, build.key);
  ResolvedPackage self;
  self.name = name;
  self.settings = build.spec.settings;
  self.prefix = prefix;
  self.source_dir = build.source_dir;
  self.urls = urls_of(name);
  self.meta.own_lookups = build.own_lookups;
  probe.entry = deps::known_package(self, closure);
  probe.visible = hook_state_for(closure);
  probe.visible.sdks = roots.sdks; // the entry's own too
  probe.components = build.spec.settings.components;
  auto discovery = discover_targets(probe);
  // An entry whose packages define no target gets one written by mud, which the probe then
  // reads like any other. One that installs a package and nothing of a library is a package of
  // CMake modules, and is complete as it is.
  // So is one that installs programs alone, for the recipes that run them.
  std::error_code no_folder;
  const bool programs = discovery && discovery->broken.empty() && discovery->not_found.empty() &&
                        discovery->packages.empty() && !installs_library(prefix) &&
                        fs::directory_iterator(prefix / "bin", no_folder) != fs::directory_iterator();
  std::optional<GeneratedPackage> generated;
  if (discovery && !programs && discovery->broken.empty() &&
      (discovery->packages.empty() || !discovery->not_found.empty() || installs_library(prefix)) &&
      std::all_of(discovery->packages.begin(), discovery->packages.end(),
                  [](const ExportedPackage& package) { return package.targets.empty(); })) {
    std::vector<BuiltAgainst> dependencies;
    for (const ResolvedPackage* package : closure) {
      dependencies.push_back(BuiltAgainst{package->name, package->prefix, package->meta});
    }
    std::vector<SkippedFile> skipped;
    auto made = generate_package(name, prefix, discovery->packages, dependencies, roots, skipped);
    for (const SkippedFile& file : skipped) {
      warning(ticked(name) + ": left out " + file.path + ": " + file.reason);
    }
    if (!made) {
      remove_quietly(probe.work_dir);
      Error error = about(name, made.error());
      if (!discovery->not_found.empty()) {
        const BrokenConfig own = deps::named_config(discovery->not_found, name,
                                                    build.spec.settings.find);
        error.message += "; its CMake package " + ticked(own.find) + " cannot be used: " +
                         deps::config_error(own);
      }
      return discard(std::move(error));
    }
    generated = std::move(*made);
    discovery = discover_targets(probe);
  }
  remove_quietly(probe.work_dir);
  if (!discovery) {
    return discard(discovery.error());
  }
  for (const SkippedFile& file : discovery->skipped) {
    warning(ticked(name) + ": left out " + file.path + ": " + file.reason);
  }
  if (auto wrote = write_target_includes(prefix, discovery->target_includes); !wrote) {
    return discard(wrote.error());
  }
  // What a program that links the entry is linked to.
  std::vector<fs::path> library_prefixes = {prefix};
  library_prefixes.insert(library_prefixes.end(), built_against.begin(), built_against.end());
  if (auto leaks = check_links(discovery->links, roots, library_prefixes); !leaks.empty()) {
    return discard(leak_error(leaks));
  }
  if (auto leaks = check_variables(discovery->variables, roots, library_prefixes);
      !leaks.empty()) {
    return discard(leak_error(leaks));
  }
  // A package that is not found for want of its own dependency is recorded with the broken
  // ones: whoever needs a target of it is told why it is not there.
  discovery->broken.insert(discovery->broken.end(), discovery->not_found.begin(),
                           discovery->not_found.end());
  // Targets of packages that load but have an unusable target still take part in the default
  // rule, so that it never quietly picks another; using one is an error that says why.
  std::vector<ExportedPackage> candidates = discovery->packages;
  for (const BrokenConfig& broken : discovery->broken) {
    if (!broken.targets.empty()) {
      candidates.push_back(ExportedPackage{broken.find, false, {}, broken.targets});
    }
  }
  // Of a library that installs its static build too, the default is the kind that is asked for.
  if (asked_shared) {
    const auto is = [](std::string_view type) {
      return [type](const ExportedTarget& target) { return target.type == type; };
    };
    if (std::ranges::any_of(candidates, [&](const ExportedPackage& package) {
          return std::ranges::any_of(package.targets, is("SHARED_LIBRARY"));
        })) {
      for (ExportedPackage& package : candidates) {
        std::erase_if(package.targets, is("STATIC_LIBRARY"));
      }
    }
  }
  if (candidates.empty() && !programs) {
    if (discovery->broken.empty()) {
      return discard(Error{ticked(name) + " installs no CMake package",
                           "mud links a dependency through the CMake package it installs",
                           exit_failure});
    }
    const BrokenConfig broken = deps::named_config(discovery->broken, name,
                                                   build.spec.settings.find);
    const std::string why = deps::config_error(broken);
    if (discovery->python_development) {
      return discard(Error{ticked(name) + " installs no usable CMake package: " + broken.find +
                               " looks up Python's development files, which mud does not "
                               "provide: it builds no Python and takes none from the machine (" +
                               why + ")",
                           "build a Python module with Python's own build tools (pip with "
                           "scikit-build-core or setuptools), which give CMake the Python the "
                           "module is for",
                           exit_failure});
    }
    return discard(Error{ticked(name) + " installs no usable CMake package: " + broken.find +
                             ": " + why,
                         "set the library's own option that leaves the broken part out, in "
                         "`options`; a package that loads only with components needs them "
                         "named in `components`",
                         exit_failure});
  }
  auto pc_dirs = find_pkgconfig_dirs(prefix);
  if (!pc_dirs) {
    return discard(pc_dirs.error());
  }

  // 10. The metadata file, last: from here on the entry exists.
  EntryMeta meta;
  meta.name = name;
  meta.version = build.version;
  meta.key = build.key;
  meta.static_only = build.static_only;
  meta.source = source_identity(build.pin);
  for (const std::string& dep : build.deps) {
    meta.deps[dep] = built_.at(dep).key;
  }
  meta.packages = discovery->packages;
  meta.broken_configs = discovery->broken;
  meta.default_targets = default_targets(name, build.spec.settings.find, candidates).targets;
  meta.optional_not_found = build.optional_not_found;
  meta.own_lookups = build.own_lookups;
  meta.vendored = build.vendored;
  meta.tools_used = findings.tools_used;
  meta.system_paths = findings.system_paths;
  meta.programs_link = findings.programs_link;
  meta.nested_machine = std::move(nested_machine);
  meta.pkgconfig_dirs = *pc_dirs;
  meta.unresolved_requires = std::move(installed->unresolved);
  meta.platform_lacks = std::move(lacked);
  meta.generated = std::move(generated);
  if (auto committed = commit_entry(layout_, meta); !committed) {
    return discard(committed.error());
  }

  // 11. What only this build needed.
  remove_scratch(build);
  return meta;
}

Result<const ResolvedPackage*> Engine::finish(const Build& build, EntryMeta meta) {
  ResolvedPackage package;
  package.name = build.name;
  package.label = build.label;
  package.pin = build.pin;
  package.settings = build.spec.settings;
  package.key = build.key;
  package.prefix = layout_.entry_dir(build.name, build.key);
  package.source_dir = build.source_dir;
  package.urls = urls_of(build.name);
  package.deps.assign(build.deps.begin(), build.deps.end());
  package.vulkan_sdk = uses_vulkan_sdk(build);
  package.declared = is_declared(build.name);
  if (package.declared) {
    package.url_hash = declared_.at(build.name).url_hash;
  }
  // Here and not only where it is built: an entry of an older mud may have been built all the same.
  if (asks_for_shared(package.settings)) {
    auto shared = find_shared_libraries(package.prefix);
    if (!shared) {
      return std::unexpected(shared.error());
    }
    if (shared->empty()) {
      return fail(ticked(build.name) + " is asked for as a shared library (" +
                      ticked(shared_option) + "), and its build installs none",
                  "set the library's own option for its shared build in `options`, if it has one; "
                  "else remove " + ticked(shared_option) + " from its entry for the static library");
    }
    for (const std::string& library : *shared) {
      package.shared.push_back(package.prefix / library);
    }
  }
  const ManifestDep* own = entry(build.name);
  // A declared package is linked by the project's own CMake, by the names it chooses.
  auto targets = deps::link_targets(build.name, package.settings, meta,
                                    own != nullptr && !own->is_override && !package.declared);
  if (!targets) {
    return std::unexpected(targets.error());
  }
  package.link_targets = std::move(*targets);
  package.meta = std::move(meta);
  // The entry may have been built for a project that names the same source another way: which
  // version it is here, this project's lockfile says.
  package.meta.version = build.version;
  return &built_.insert_or_assign(build.name, std::move(package)).first->second;
}

Result<void> Engine::pin_declarations(const NameMap& map) {
  // What the lockfile records for a declaration stands until mud.toml names the package. It is
  // used before the configure makes the declaration only when a file of the project writes it,
  // and otherwise once the configure has made it: never for a source the project does not name.
  // The package a declaration is for. A populate wants the declared source and nothing else: a
  // package of its own, which takes the place of none the build may need built (devilutionX
  // populates libpng, which SDL2_image looks up).
  const auto package_of =
      [&](const Declaration& declaration) -> Result<std::optional<std::string>> {
    if (declaration.populate) {
      return deps::populated_package(project_name_, declaration.name);
    }
    return deps::declared_package(declaration, map, entries_);
  };
  // The lockfile's pin of `name`, as far as `declaration` allows it.
  const auto locked_for = [&](const std::string& name, const Declaration& declaration)
      -> Result<std::optional<LockedPackage>> {
    const LockedPackage* found = lockfile_.find(name);
    if (found == nullptr) {
      return std::nullopt;
    }
    LockedPackage locked = *found;
    // A folder is known by where it is, however the declaration writes it.
    if (locked.source.kind == Pin::Kind::path && !declaration.git &&
        path_folder(request_.project_root, locked.source.url) ==
            path_folder(request_.project_root, declaration.url)) {
      locked.source.url = declaration.url;
    }
    auto answer = deps::ask_lockfile(deps::LockQuestion{name, nullptr, &declaration}, locked);
    if (!answer) {
      return std::unexpected(answer.error());
    }
    if (answer->package && !answer->proven) {
      unproven_.insert(name);
    }
    return std::move(answer->package);
  };
  for (const LockedPackage& locked : lockfile_.packages) {
    if (!locked.declared || entry(locked.name) != nullptr) {
      continue;
    }
    for (const Declaration& declaration : request_.written) {
      const auto written = deps::declaration_written(declaration, locked);
      if (!written) {
        continue;
      }
      // The lockfile does not say which package the declared source is.
      if (const auto package = package_of(*written); !package || *package != locked.name) {
        continue;
      }
      auto pinned = locked_for(locked.name, *written);
      if (!pinned) {
        return std::unexpected(pinned.error());
      }
      declared_[locked.name] = std::move(**pinned);
      if (!written->subdir.empty()) {
        declared_subdirs_[locked.name] = written->subdir;
      }
      if (written->submodules) {
        declared_submodules_[locked.name] = *written->submodules;
      }
      break;
    }
  }
  std::map<std::string, const Declaration*> seen;
  for (const Declaration& declaration : request_.declared) {
    auto package = package_of(declaration);
    if (!package) {
      return std::unexpected(package.error());
    }
    if (!*package) {
      // mud.toml names it. An override is built only when something needs it, and here the
      // project's own CMake does.
      const ManifestDep* named = deps::declared_entry(declaration, map, entries_);
      if (named != nullptr && named->is_override) {
        wanted_overrides_.insert(named->name);
      }
      if (named != nullptr &&
          map.package_for_url(declaration.url, declaration.ref, declaration.name) != named->name) {
        claimed_urls_[named->name].push_back(declaration.url);
      }
      continue;
    }
    const std::string& name = **package;
    if (const auto it = seen.find(name); it != seen.end()) {
      const Declaration& first = *it->second;
      if (first.url != declaration.url || first.ref != declaration.ref ||
          first.hash != declaration.hash) {
        return fail(ticked(name) + " is declared twice with different sources, at " +
                        (first.where.empty() ? first.name : first.where) + " and " +
                        (declaration.where.empty() ? declaration.name : declaration.where),
                    "declare it once, or add it to mud.toml, which takes the place of both");
      }
      continue;
    }
    seen[name] = &declaration;
    if (!declaration.subdir.empty()) {
      declared_subdirs_[name] = declaration.subdir;
    }
    if (declaration.submodules) {
      declared_submodules_[name] = *declaration.submodules;
    }
    auto recorded = locked_for(name, declaration);
    if (!recorded) {
      return std::unexpected(recorded.error());
    }
    if (*recorded) {
      declared_[name] = std::move(**recorded);
      continue;
    }
    unproven_.erase(name);
    std::error_code error;
    const bool folder = !declaration.git && fs::path(declaration.url).is_absolute() &&
                        fs::is_directory(declaration.url, error);
    Result<LockedPackage> pinned = LockedPackage{name, {}, {}};
    if (folder) {
      // Nothing to pin or fetch: FetchContent takes a folder as it is.
      pinned->source.kind = Pin::Kind::path;
      pinned->source.url = declaration.url;
      if (!request_.open) {
        Pin source = pinned->source;
        source.dir = path_folder(request_.project_root, source.url);
        if (const auto outside = outside_repository(request_.project_root, name, source)) {
          warning(*outside);
        }
      }
    } else {
      pinned = pin_declaration(declaration, name);
    }
    if (!pinned) {
      return std::unexpected(pinned.error());
    }
    pinned->declared = true;
    if (declaration.populate) {
      pinned->populate = declaration.name;
    }
    declared_[name] = std::move(*pinned);
    announced_[name] = declaration.where;
    if (!declaration.patch.empty()) {
      patches_[name] = declaration.patch;
    }
  }
  for (auto& [name, locked] : declared_) {
    // A folder of this machine, the project's own most often, is built with the project.
    // So is one whose source the project patches: FetchContent runs the PATCH_COMMAND there.
    locked.in_tree = locked.in_tree ||
                     ((locked.source.kind == Pin::Kind::path || patches_.contains(name)) &&
                      locked.populate.empty());
  }
  // The project's configure changes targets of these as its own: they are built in its tree.
  for (const auto& [name, why] : request_.in_tree) {
    if (const auto it = declared_.find(name); it != declared_.end() && !it->second.in_tree) {
      it->second.in_tree = true;
      status("Using", deps::label(it->second) + " in the project's build (" + why + ")");
    }
  }
  for (const auto& [name, locked] : declared_) {
    ManifestDep dep;
    dep.name = name;
    dep.source = locked.source;
    dep.declared = true;
    dep.unindexed = index_.find(name) != nullptr &&
                    map.package_for_url(locked.source.url, locked.source.ref, name) != name;
    dep.populate = locked.populate;
    // SOURCE_SUBDIR says where FetchContent looks for the library's CMakeLists.txt, in place
    // of the index's `subdir`; one that holds none (`_no_build_`) makes it only fetched.
    if (const auto subdir = declared_subdirs_.find(name); subdir != declared_subdirs_.end()) {
      auto checked = deps::declared_subdir(subdir->second);
      if (!checked) {
        return std::unexpected(about(name, checked.error()));
      }
      dep.settings.subdir = std::move(*checked);
    }
    entries_.push_back(std::move(dep));
  }
  std::sort(entries_.begin(), entries_.end(),
            [](const ManifestDep& a, const ManifestDep& b) { return a.name < b.name; });
  return {};
}

Result<LockedPackage> Engine::pin_declaration(const Declaration& declaration,
                                              const std::string& name) const {
  LockedPackage pinned;
  pinned.name = name;
  const auto cannot_pin = [&](Error error) {
    if (error.help.empty()) {
      error.help = (declaration.where.empty() ? std::string("the project's CMake")
                                              : declaration.where) +
                   " declares it with FetchContent: check the source it names there, or add "
                   "it to mud.toml, which takes the place of the declaration";
    }
    return std::unexpected(about(name, std::move(error)));
  };
  if (declaration.git) {
    auto resolved = resolve_git_ref(declaration.url, declaration.ref);
    if (!resolved) {
      return cannot_pin(resolved.error());
    }
    pinned.source = std::move(*resolved);
  } else if (const std::string sha256 = deps::declared_sha256(declaration.hash);
             !sha256.empty()) {
    pinned.source.kind = Pin::Kind::url;
    pinned.source.url = declaration.url;
    pinned.source.sha256 = sha256;
  } else {
    auto archive = pin_declared_archive(declaration);
    if (!archive) {
      return cannot_pin(archive.error());
    }
    pinned.source = std::move(archive->first);
    pinned.url_hash = std::move(archive->second);
  }
  return pinned;
}

Result<void> Engine::check_pin(const LockedPackage& locked) const {
  const Pin asked = deps::asked_pin(locked);
  const bool named = asked.kind == Pin::Kind::git && asked.ref_kind != "rev";
  const std::string claim = deps::pin_claim(locked);
  // The index's word is good while that index is in use, and no longer.
  const std::string index = locked.version.empty() ? std::string() : trusted_index();
  const std::string index_claim = "index " + index + "\n" + claim;
  if (!unproven_.contains(locked.name)) {
    if (!locked.version.empty()) {
      if (named && !index.empty()) {
        remember_pin(layout_, index_claim);
      }
    } else if (named || !locked.url_hash.empty()) {
      remember_pin(layout_, claim);
    }
    return {};
  }
  if (pin_known(layout_, claim) || (!index.empty() && pin_known(layout_, index_claim))) {
    return {};
  }
  const auto refuse = [&](const Error& error) {
    const std::string unreachable = network_help(error.message);
    return fail(std::string(names::lockfile) + " pins " + ticked(locked.name) + " to " +
                    to_source_string(locked.source) + ", which cannot be used: " + error.message,
                !error.help.empty() ? error.help
                : !unreachable.empty()
                    ? unreachable
                : locked.declared
                    ? "delete the entry of " + ticked(locked.name) + " from " +
                          std::string(names::lockfile) + ": the next build pins it again"
                    : "somebody moved it there, or changed " + std::string(names::lockfile) +
                          ": find out which; `" + std::string(names::tool) + " update " +
                          locked.name + "` then pins what is there now",
                error.exit_code);
  };
  progress("Checking the pin of " + locked.name + " with " + locked.source.url);
  if (locked.source.kind == Pin::Kind::git) {
    if (auto checked = check_pinned_commit(asked); !checked) {
      return refuse(checked.error());
    }
  } else if (!locked.url_hash.empty()) {
    Declaration declaration;
    declaration.url = locked.source.url;
    declaration.hash = locked.url_hash;
    auto archive = pin_declared_archive(declaration);
    if (!archive) {
      return refuse(archive.error());
    }
    if (archive->first.sha256 != locked.source.sha256) {
      return refuse(Error{"its SHA-256 is " + archive->first.sha256, {}, exit_usage});
    }
  }
  progress({});
  remember_pin(layout_, claim);
  return {};
}

Result<std::string> Engine::populate_for(const std::string& dependency,
                                         const deps::Populated& content) {
  const std::string name = deps::populated_package(dependency, content.name);
  Declaration declaration{content.name, content.url, content.git, content.ref,
                          content.hash, ticked(dependency) + "'s " + content.where};
  declaration.populate = true;
  // As the lockfile pins it, while the dependency's source asks for the same.
  deps::LockAnswer recorded;
  if (const LockedPackage* locked = lockfile_.find(name)) {
    auto answer =
        deps::ask_lockfile(deps::LockQuestion{name, nullptr, &declaration, true}, *locked);
    if (!answer) {
      return std::unexpected(answer.error());
    }
    recorded = std::move(*answer);
  }
  LockedPackage pinned;
  if (recorded.package) {
    pinned = std::move(*recorded.package);
    if (!recorded.proven) {
      unproven_.insert(name);
    }
  } else {
    auto fresh = pin_declaration(declaration, name);
    if (!fresh) {
      return std::unexpected(fresh.error());
    }
    pinned = std::move(*fresh);
    pinned.populate = content.name;
    unproven_.erase(name);
    status("Using", deps::label(pinned) + ", which " + ticked(dependency) + " populates at " +
                        content.where);
  }
  lockfile_.set(pinned);
  ManifestDep dep;
  dep.name = name;
  dep.source = pinned.source;
  dep.populate = content.name;
  dep.unindexed = true;
  populated_[name] = std::move(dep);
  return name;
}

Result<void> Engine::prepare(Lockfile lockfile) {
  lockfile_ = std::move(lockfile);
  // One version of each library, by what is asked for and what the lockfile pins, with the entries
  // the lockfile records in place of the index's (lockfile.md, "Index entries"). MUD_REGISTRY's
  // folder, which is for trying entries out, answers instead of them.
  for (const auto& [name, version] : deps::minimums_of(entries_)) {
    std::string& minimum = minimums_[name];
    if (minimum.empty() || compare_versions(version, minimum) > 0) {
      minimum = version;
      const auto& asked = deps::manifest_entry(entries_, name)->asked;
      const auto member = std::ranges::find(asked, version, &std::pair<std::string, std::string>::second);
      asked_by_[name] = member != asked.end() ? ticked(member->first) : std::string(names::manifest);
    }
  }
  const auto registry = get_env(names::env_registry);
  auto selection = deps::select_versions(available_, entries_, minimums_, lockfile_,
                                         registry && !registry->empty());
  if (!selection) {
    return std::unexpected(selection.error());
  }
  for (const std::string& message : selection->warnings) {
    warn_once(message);
  }
  index_ = std::move(selection->index);
  kept_ = std::move(selection->kept);
  unproven_ = std::move(selection->unproven);
  settings_only_ = std::move(selection->settings_only);
  for (const ManifestDep& dep : entries_) {
    if (auto apart = deps::members_apart(available_, dep); apart && !kept_.contains(dep.name)) {
      return std::unexpected(std::move(*apart));
    }
  }

  // Everything that can be wrong with the manifest, found before anything is fetched.
  std::vector<NameSource> sources;
  for (const ManifestDep& dep : entries_) {
    auto spec = spec_for(dep.name);
    if (dep.left_out) {
      const std::string skipped = ticked(dep.name) + ", which " + std::string(names::manifest) +
                                  " has " + only_text(dep.only);
      if (!on_host_ && said_.insert(skipped).second) {
        status("Skipping", skipped);
      }
      left_out_.push_back(LeftOut{dep.name, dep.only,
                                  spec ? spec->settings.find : dep.settings.find,
                                  dep.source ? dep.source->url : std::string()});
      if (!spec) {
        continue; // what is wrong with it is for the build that uses it to say
      }
    }
    if (!spec) {
      return std::unexpected(spec.error());
    }
    NameSource source{dep.name, spec->settings.find, {}};
    if (dep.source) {
      source.urls.push_back(dep.source->url);
    }
    sources.push_back(std::move(source));
    // A package the index builds on other systems only is left out here, also where the manifest
    // does not say so with `systems`.
    if (const std::string systems = built_elsewhere(*spec); !systems.empty()) {
      elsewhere_.insert(dep.name);
      if (!dep.is_override && !on_host_) { // for the target it was said
        status("Skipping", ticked(dep.name) + ", which the index builds on " + systems + " only");
      }
      continue;
    }
    if (!dep.dev && !dep.is_override) {
      roots_.insert(dep.name);
    }
  }
  auto names = make_name_map(index_, sources);
  if (!names) {
    return std::unexpected(names.error());
  }
  // The packages the project's CMake declares answer to their names and URLs as well.
  if (auto pinned = pin_declarations(*names); !pinned) {
    return std::unexpected(pinned.error());
  }
  for (NameSource& source : sources) {
    if (const auto it = claimed_urls_.find(source.name); it != claimed_urls_.end()) {
      source.urls.insert(source.urls.end(), it->second.begin(), it->second.end());
    }
  }
  if (!declared_.empty() || !claimed_urls_.empty()) {
    for (const auto& [name, locked] : declared_) {
      auto spec = spec_for(name);
      if (!spec) {
        return std::unexpected(spec.error());
      }
      roots_.insert(name);
      // What is populated is handed its folder by FETCHCONTENT_SOURCE_DIR_<NAME>, and answers
      // to no name or URL: its source may well be an index package's (tracy populates imgui).
      if (!locked.populate.empty()) {
        continue;
      }
      sources.push_back(NameSource{name, spec->settings.find, {locked.source.url}});
    }
    names = make_name_map(index_, sources);
    if (!names) {
      return std::unexpected(names.error());
    }
  }
  names_ = std::move(*names);
  for (const auto& [url, claims] : names_.by_url) {
    for (const UrlClaim& claim : claims) {
      urls_of_[claim.package].push_back({url, claims.size() > 1 ? claim.ref_prefix : ""});
    }
  }

  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  layout_.home = *home;
  sweep_stale(layout_);
  auto hook = install_hook(layout_.home);
  if (!hook) {
    return std::unexpected(hook.error());
  }
  hook_file_ = *hook;
  auto platform = platform_contents(layout_.home, compiler_);
  if (!platform) {
    return std::unexpected(platform.error());
  }
  platform_ = std::move(*platform);
  return {};
}

Result<Graph> Engine::run() {
  lock_path_ = lockfile_path(request_);
  auto lockfile = load_lockfile_at(lock_path_);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  if (auto prepared = prepare(std::move(*lockfile)); !prepared) {
    return std::unexpected(prepared.error());
  }

  // Bring mud.lock in line with mud.toml, then build. The lockfile is saved whatever
  // happens: what was pinned stays pinned.
  const auto work = [&]() -> Result<void> {
    // An override is pinned, fetched and built only when something in the graph needs it.
    for (const ManifestDep& dep : entries_) {
      if (dep.is_override && !wanted_overrides_.contains(dep.name)) {
        if (dep.left_out) {
          pin_left_out(dep.name);
        }
        continue;
      }
      auto spec = spec_for(dep.name);
      if (!spec) {
        return std::unexpected(spec.error());
      }
      if (auto pinned = pin(*spec); !pinned) {
        return std::unexpected(pinned.error());
      }
    }
    for (const ManifestDep& dep : entries_) { // name order
      if ((dep.is_override && !wanted_overrides_.contains(dep.name)) ||
          elsewhere_.contains(dep.name)) {
        continue;
      }
      if (const auto it = announced_.find(dep.name); it != announced_.end()) {
        status("Using", deps::label(as_locked(declared_.at(dep.name))) + ", declared " +
                            (it->second.empty() ? "with FetchContent" : "at " + it->second));
        if (const auto patch = patches_.find(dep.name); patch != patches_.end()) {
          status("Using", deps::label(declared_.at(dep.name)) + " in the project's build (its " +
                              "declaration patches it: " + patch_files(patch->second) + ")");
        }
      }
      auto ensured = ensure(dep.name);
      // The store refused the entry for what it installs, or the library does not build on its
      // own: FetchContent would have built it in the project's tree, where what it installs does
      // not matter and the project's settings reach it, and so does mud from now on.
      if (!ensured && dep.declared && !declared_.at(dep.name).in_tree) {
        if (const auto why = deps::store_cannot_stand_in(dep.name, ensured.error())) {
          declared_.at(dep.name).in_tree = true;
          status("Using", deps::label(declared_.at(dep.name)) + " in the project's build (" +
                              *why + ")");
          ensured = ensure(dep.name);
        }
      }
      if (!ensured) {
        return std::unexpected(ensured.error());
      }
      // Recorded once it is built, so that a declaration that cannot be built leaves nothing
      // behind once it is gone.
      if (dep.declared) {
        lockfile_.set(as_locked(declared_.at(dep.name)));
      }
    }
    std::set<std::string> graph;
    for (const auto& [name, package] : built_) {
      graph.insert(name);
    }
    for (const std::string& message : deps::not_offered_warnings(lookups_, graph, roots_)) {
      warning(message);
    }
    return {};
  };
  const Result<void> worked = work();
  if (chosen_again_ || apart_) {
    return std::unexpected(worked.error()); // what was pinned was pinned for another choice
  }
  auto saved = save_lockfile_at(lock_path_, lockfile_);
  if (!worked) {
    return std::unexpected(worked.error());
  }
  if (!saved) {
    return std::unexpected(saved.error());
  }

  Graph graph;
  std::map<std::string, std::vector<std::string>> edges;
  for (const auto& [name, package] : built_) {
    edges[name] = package.deps;
  }
  std::vector<std::string> all;
  for (const ManifestDep& dep : entries_) {
    if ((dep.is_override && !wanted_overrides_.contains(dep.name)) ||
        elsewhere_.contains(dep.name)) {
      continue;
    }
    all.push_back(dep.name);
    if (!dep.declared && !dep.is_override) {
      (dep.dev ? graph.dev_roots : graph.roots).push_back(dep.name);
    }
  }
  for (const std::string& name : deps::build_order(edges, all)) {
    graph.packages.push_back(built_.at(name));
    if (builds_for_host() && request_.host_programs.contains(name)) {
      auto here = host_entry(name, project_name_);
      if (!here) {
        return std::unexpected(here.error());
      }
      graph.packages.back().host_prefix = (*here)->prefix;
    }
    const std::map<std::string, std::string>& nested = graph.packages.back().meta.nested_machine;
    graph.machine.insert(nested.begin(), nested.end());
  }
  std::ranges::copy_if(left_out_, std::back_inserter(graph.left_out),
                       [&](const LeftOut& dep) { return !built_.contains(dep.name); });
  graph.machine.insert(machine_.begin(), machine_.end());
  if (host_) {
    graph.machine.insert(host_->machine_.begin(), host_->machine_.end());
  }
  for (const ManifestDep& dep : entries_) {
    if (dep.is_override && !dep.left_out && !built_.contains(dep.name)) {
      graph.warnings.push_back(unused_override(dep.name));
    }
  }
  return graph;
}

struct ProjectFiles {
  fs::path manifest_path;
  std::string text;
  std::vector<ManifestDep> entries;
  bool workspace = false; // it has [workspace]: `entries` are the root's own
  std::vector<Unbuilt> unbuilt = {};
};

Result<ProjectFiles> read_project(const fs::path& project_root) {
  ProjectFiles files;
  files.manifest_path = project_root / names::manifest;
  auto text = read_file(files.manifest_path);
  if (!text) {
    return std::unexpected(text.error());
  }
  files.text = std::move(*text);
  auto manifest = parse_manifest(files.text, names::manifest);
  if (!manifest) {
    return std::unexpected(manifest.error());
  }
  files.entries = manifest_deps(*manifest);
  files.workspace = manifest->workspace.has_value();
  files.unbuilt = manifest->unbuilt;
  return files;
}

// What `add` and `update` resolved need not be asked again by the next build.
void remember_pinned(const LockedPackage& package) {
  if (auto home = home_dir()) {
    remember_pin(Layout{*home}, deps::pin_claim(package));
  }
}

// Pins a manifest entry afresh, as `add` and `update` do.
// `entry` is the version of it to take from the index.
Result<LockedPackage> pin_afresh(const ManifestDep* dep, std::string_view name,
                                 const IndexEntry* entry, const Index& index) {
  auto spec = deps::combine(name, dep, entry);
  if (!spec) {
    return std::unexpected(deps::with_guess(std::move(spec.error()), name, dep, index));
  }
  auto planned = deps::plan_pin(*spec, nullptr);
  if (!planned) {
    return std::unexpected(planned.error());
  }
  deps::PinPlan& plan = *planned;
  if (plan.action == deps::PinPlan::Action::resolve) {
    const Pin& wanted = plan.package.source;
    auto resolved = resolve_git(GitRequest{wanted.url, wanted.ref_kind, wanted.ref});
    if (!resolved) {
      return std::unexpected(resolved.error());
    }
    plan.package.source.commit = resolved->commit;
    remember_pinned(plan.package);
  }
  return plan.package;
}

} // namespace

// ---------------------------------------------------------------------------- public

namespace {

// What the Vulkan SDK in `folder` is, which stays where it is when it is updated or when a link
// to the one in use moves: its header, which holds its version, and its loader.
std::string sdk_contents(const fs::path& folder) {
  std::string out;
  for (const char* file : {"include/vulkan/vulkan_core.h", "lib/libvulkan.dylib",
                           "lib/libvulkan.so", "lib/vulkan-1.lib"}) {
    if (const std::string identity = file_identity(folder / file); !identity.empty()) {
      out += std::string("\n") + file + " " + identity;
    }
  }
  return out;
}

} // namespace

std::set<std::string> programs_run(const Tools& tools, const fs::path& build_dir,
                                   const std::vector<const ResolvedPackage*>& packages) {
  std::set<std::string> used;
  std::string commands;
  for (const ResolvedPackage* package : packages) {
    if (package->prefix.empty() || !package->host_prefix.empty()) {
      continue;
    }
    if (commands.empty()) {
      commands = commands_in(tools, build_dir);
    }
    for (const std::string& file :
         deps::programs_used_of(commands, package->prefix.string())) {
      std::error_code error;
      if (fs::is_regular_file(package->prefix / file, error)) {
        used.insert(package->name);
      }
    }
  }
  return used;
}

std::set<std::string> own_programs_run(const Tools& tools, const fs::path& build_dir,
                                       const std::string& emulator) {
  const std::vector<deps::OwnProgram> programs =
      deps::own_programs(read_file(build_dir / "build.ninja").value_or(""));
  if (programs.empty()) {
    return {};
  }
  std::string commands = commands_in(tools, build_dir);
  constexpr std::size_t at_once = 200; // a command line has a longest length
  for (std::size_t from = 0; from < programs.size(); from += at_once) {
    std::vector<std::string> targets;
    for (std::size_t i = from; i < std::min(from + at_once, programs.size()); ++i) {
      targets.push_back(programs[i].target);
    }
    commands += commands_in(tools, build_dir, targets);
  }
  return deps::own_programs_used(commands, programs, build_dir.string(), emulator);
}

std::map<std::string, std::string> own_program_files(const fs::path& build_dir) {
  std::map<std::string, std::string> files;
  for (const deps::OwnProgram& program :
       deps::own_programs(read_file(build_dir / "build.ninja").value_or(""))) {
    files[program.target] = (build_dir / program.file).make_preferred().string();
  }
  return files;
}

Result<void> give_own_programs(const fs::path& build_dir,
                               const std::map<std::string, std::string>& made,
                               const std::string& emulator) {
  const fs::path file = build_dir / "build.ninja";
  auto text = read_file(file);
  if (!text) {
    return std::unexpected(text.error());
  }
  std::error_code error;
  const auto configured = fs::last_write_time(file, error);
  if (auto written = write_file(file, deps::with_programs(*text, deps::own_programs(*text),
                                                          build_dir.string(), made, emulator));
      !written) {
    return written;
  }
  if (!error) {
    fs::last_write_time(file, configured, error);
  }
  if (error) {
    return fail("cannot write " + file.string() + ": " + os_message(error));
  }
  return {};
}

std::string unstarted_program_help(const std::string& output, const fs::path& build_dir,
                                   const std::string& target, const std::string& toolchain,
                                   bool replaced) {
  const std::string ninja = read_file(build_dir / "build.ninja").value_or("");
  if (deps::foreign_program(output, ninja)) {
    return "the build runs a program that it has just built, for " + target +
           ", which this machine cannot start: " +
           (replaced ? "" : "install a compiler for this machine, with which " +
                                std::string(names::tool) + " builds such a program, or ") +
           "set CMAKE_CROSSCOMPILING_EMULATOR in " + ticked(toolchain) +
           " to a program that runs it here";
  }
  if (const std::string name = deps::absent_program(output, ninja); !name.empty()) {
    return ticked(name) + " is no program of the build for " + target +
           ", and this machine has none of that name: when it is one of the project's own, its CMake "
           "files are to add it in this build too, and " + std::string(names::tool) +
           " runs one that is built for this machine";
  }
  return {};
}

std::string machine_identity(const std::string& what, const fs::path& home) {
  constexpr std::string_view package = "package ";
  if (what.starts_with('$')) {
    const std::string value = get_env(what.substr(1)).value_or("");
    return value.empty() ? value : value + sdk_contents(value);
  }
  if (what == python_of_machine) {
    return chosen_python().generic_string();
  }
  if (what.starts_with(package)) {
    return system_package_identity(what.substr(package.size()), system_pc_dir(home));
  }
  return file_identity(what);
}

namespace {

Result<Graph> built_dependencies(const Manifest& manifest, const DepsRequest& request,
                                 const Compiler& compiler, const Tools& tools) {
  std::vector<ManifestDep> entries = manifest_deps(manifest);
  // The project's CMake may declare packages too: new ones, or those the lockfile records.
  std::error_code ignored;
  const bool nothing = entries.empty() && request.declared.empty() &&
                       !fs::exists(lockfile_path(request), ignored);
  // MUD_REGISTRY is checked whenever it is set, with dependencies or without.
  const auto registry = get_env(names::env_registry);
  if (nothing && !(registry && !registry->empty())) {
    return Graph{};
  }
  auto index = load_index();
  if (!index) {
    return std::unexpected(index.error());
  }
  // A dependency that the lockfile does not pin yet may need a newer index; a locked build
  // never asks for one (index.md, "When it is refreshed").
  bool refreshed = false; // once in a build
  if (const auto lockfile = load_lockfile_at(lockfile_path(request)); lockfile) {
    if (const auto when = deps::index_refresh_for(entries, *lockfile, *index)) {
      const bool fetched = refresh_index(*when);
      refreshed = fetched || when == IndexRefresh::always;
      if (fetched) {
        index = load_index();
        if (!index) {
          return std::unexpected(index.error());
        }
      }
    }
  }
  if (request.declared.empty() &&
      !fs::exists(lockfile_path(request), ignored) &&
      std::all_of(entries.begin(), entries.end(),
                  [](const ManifestDep& dep) { return dep.is_override && !dep.left_out; })) {
    Graph graph;
    for (const ManifestDep& dep : entries) {
      if (auto spec = deps::combine(dep.name, &dep, index->find(dep.name)); !spec) {
        return std::unexpected(deps::with_guess(std::move(spec.error()), dep.name, &dep, *index));
      }
      graph.warnings.push_back(unused_override(dep.name));
    }
    return graph;
  }
  // Again whenever a library of the graph turns out to ask for another version of a package. What is
  // asked for only grows, and the index has a last version, so this ends; what was built is in the
  // store by then.
  deps::Minimums minimums;
  std::map<std::string, std::string> asked_by;
  std::set<std::string> said;
  while (true) {
    Engine engine(entries, *index, compiler, tools, request,
                  manifest.libraries_cpp.value_or(manifest.cpp), manifest.name, minimums,
                  asked_by, said);
    engine.keep_apart(manifest.unbuilt);
    auto graph = engine.run();
    if (graph) {
      return graph;
    }
    if (engine.chosen_again()) {
      minimums = engine.minimums();
      asked_by = engine.asked_by();
      continue;
    }
    if (!engine.index_lacks() || refreshed) {
      return graph;
    }
    // What the library asks for may be newer than this copy of the index.
    refreshed = true;
    if (!refresh_index(IndexRefresh::always)) {
      return graph;
    }
    index = load_index();
    if (!index) {
      return std::unexpected(index.error());
    }
  }
}

} // namespace

Result<Graph> ensure_dependencies(const Manifest& manifest, const DepsRequest& request,
                                  const Compiler& compiler, const Tools& tools) {
  // First, since what is wrong with these is known before anything is built.
  auto unbuilt = unbuilt_links(manifest, request.project_root, request.profile);
  if (!unbuilt) {
    return std::unexpected(unbuilt.error());
  }
  auto graph = built_dependencies(manifest, request, compiler, tools);
  if (graph) {
    if (auto checked = check_one_source(*unbuilt, graph->packages); !checked) {
      return std::unexpected(checked.error());
    }
    graph->unbuilt = std::move(*unbuilt);
    // As a dependency that the build leaves out: no answer to a lookup of the project's CMake.
    for (const Unbuilt& library : manifest.unbuilt) {
      if (library.left_out) {
        if (!request.on_host) {
          status("Skipping", ticked(library.name) + ", which " + std::string(names::manifest) +
                                 " has " + only_text(library.only));
        }
        graph->left_out.push_back(LeftOut{library.name, library.only, library.find, {}});
      }
    }
    std::ranges::sort(graph->left_out, {}, &LeftOut::name);
  }
  return graph;
}

fs::path lockfile_path(const fs::path& project_root) {
  std::error_code ignored;
  if (fs::is_regular_file(project_root / names::manifest, ignored) ||
      fs::is_regular_file(project_root / names::lockfile, ignored)) {
    return project_root / names::lockfile;
  }
  return project_root / names::project_dir / names::lockfile;
}

std::string built_elsewhere(const LockedPackage& package) {
  if (package.entry.empty()) {
    return {};
  }
  const auto entry = read_index_entry(package.entry, package.name + ".toml");
  return entry ? built_elsewhere(entry->systems) : std::string();
}

Result<Lockfile> load_project_lockfile(const fs::path& project_root) {
  const fs::path path = lockfile_path(project_root);
  if (path != project_root / names::lockfile) {
    if (auto checked = check_no_links(project_root, path.lexically_relative(project_root),
                                      PathKind::file);
        !checked) {
      return std::unexpected(checked.error());
    }
  }
  return load_lockfile_at(path);
}

Result<bool> keep_declared(const fs::path& path, const std::set<std::string>& declared,
                           const std::set<std::string>& sources) {
  std::error_code ignored;
  if (!fs::exists(path, ignored)) {
    return false;
  }
  auto lockfile = load_lockfile_at(path);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  const std::size_t erased = std::erase_if(lockfile->packages, [&](const LockedPackage& package) {
    return package.declared && !declared.contains(package.name) &&
           !sources.contains(package.source.url);
  });
  if (erased == 0) {
    return false;
  }
  return save_lockfile_at(path, *lockfile);
}

Result<HookState> hook_state(const Graph& graph, const Tools& tools, const Compiler& compiler) {
  std::vector<const ResolvedPackage*> packages;
  std::map<std::string, const ResolvedPackage*> all;
  for (const ResolvedPackage& package : graph.packages) {
    packages.push_back(&package);
    all[package.name] = &package;
  }
  HookState state = make_hook_state(packages, all, !tools.python.empty(), compiler);
  state.project = true;
  for (const LeftOut& dep : graph.left_out) {
    state.left_out.push_back(lower(dep.name));
    std::ranges::transform(dep.find, std::back_inserter(state.left_out), lower);
  }
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  auto platform = platform_contents(*home, compiler);
  if (!platform) {
    return std::unexpected(platform.error());
  }
  set_platform(state, *platform, compiler);
  return state;
}

namespace deps {
Result<std::string> edit_with_dependency(std::string_view toml_text, const ManifestDep& entry);
Result<std::string> edit_without_dependency(std::string_view toml_text, std::string_view name);
Error qualify_dep_error(std::string_view name, Error error);
std::vector<Updated> describe_lock_updates(const Lockfile& before, const Lockfile& after);
} // namespace deps

namespace {

// moved_file: by member of a workspace ("" for a project that is none) and dependency, the
// [key, name] pairs its add took off the lists, and ["with", name] for each dependency it brought
// along. What is not of that form is as if not there.
nlohmann::json read_moved(const fs::path& project_root) {
  const auto text = read_file(project_root / names::project_dir / names::moved_file);
  nlohmann::json json = nlohmann::json::parse(text.value_or(""), nullptr, false);
  nlohmann::json out = nlohmann::json::object();
  if (json.is_object()) {
    for (const auto& [member, dependencies] : json.items()) {
      if (dependencies.is_object()) {
        out[member] = dependencies;
      }
    }
  }
  return out;
}

Result<void> write_moved(const fs::path& project_root, const nlohmann::json& record) {
  return write_file(project_root / names::project_dir / names::moved_file, record.dump(2) + "\n");
}

// The dependencies that the add of `name` brought along, in the record of one member.
std::vector<std::string> brought_along(const nlohmann::json& of_member, const std::string& name) {
  std::vector<std::string> out;
  const auto items = of_member.is_object() ? of_member.find(name) : of_member.end();
  if (items == of_member.end() || !items->is_array()) {
    return out;
  }
  for (const auto& item : *items) {
    if (item.is_array() && item.size() == 2 && item[0] == "with" && item[1].is_string()) {
      out.push_back(item[1].get<std::string>());
    }
  }
  return out;
}

// What an add changes, to be written once every library of the command has its place in it.
struct AddEdits {
  std::string text; // of mud.toml
  Lockfile lockfile;
  bool pinned = false; // whether `lockfile` changed
  std::vector<std::string> warnings = {};
};

// Puts `dep`, which plan_add made of `asked`, into `edits`.
Result<Added> add_entry(const AddRequest& request, const AddEntry& asked, ManifestDep dep,
                        const fs::path& folder_edited, const Index& index, AddEdits& edits) {
  std::optional<std::string> outside;
  if (dep.source && dep.source->kind == Pin::Kind::path) {
    Pin folder = *dep.source;
    folder.dir = path_folder(folder_edited, folder.url);
    std::error_code error;
    if (!fs::is_directory(folder.dir, error)) {
      return fail("`--path` names " + asked.path.string() + ", which is not a folder", {},
                  exit_usage);
    }
    outside = outside_repository(request.project_root, dep.name, folder);
  }
  if (dep.source && dep.source->kind == Pin::Kind::url && dep.source->sha256.empty()) {
    auto archive = pin_archive(dep.source->url);
    if (!archive) {
      return std::unexpected(deps::qualify_dep_error(dep.name, archive.error()));
    }
    dep.source->sha256 = archive->sha256;
  }
  auto edited = deps::edit_with_dependency(edits.text, dep);
  // Members have the same settings for a library, so those of another one that has it are this one's.
  std::string settings_of;
  const auto before = request.member.empty() ? Result<Workspace>(fail("no workspace"))
                                             : load_workspace(request.project_root);
  for (const Member& member : before && !dep.source ? before->members : std::vector<Member>()) {
    const auto has = [&](const std::vector<Dependency>& deps) {
      const auto found = std::ranges::find(deps, dep.name, &Dependency::name);
      return found != deps.end() && !found->source;
    };
    if (!settings_of.empty() ||
        !(has(member.manifest.dependencies) || has(member.manifest.dev_dependencies))) {
      continue;
    }
    const auto theirs = read_file(member_folder(request.project_root, member.dir) / names::manifest);
    if (!theirs) {
      return std::unexpected(theirs.error());
    }
    Dependency entry;
    entry.name = dep.name;
    entry.version = dep.version;
    entry.only = dep.only;
    auto with = with_settings_of(edits.text, entry, dep.dev, *theirs);
    if (!with) {
      return std::unexpected(with.error());
    }
    if (*with) {
      edited = std::move(**with);
      settings_of = member.manifest.name;
    }
  }
  if (!edited) {
    return std::unexpected(edited.error());
  }
  std::string text = std::move(*edited);
  // In a workspace the entry is one of several for its package, or means a member, which is not
  // pinned: what holds is what the manifests say together once this line is in.
  std::optional<ManifestDep> pinned_entry = dep;
  bool shared = false; // another member has it already
  if (!request.member.empty()) {
    if (before) {
      const std::vector<ManifestDep> others = manifest_deps(before->manifest);
      const ManifestDep* other = deps::manifest_entry(others, dep.name);
      shared = other != nullptr && !other->is_override;
    }
    auto workspace = load_workspace(request.project_root, EditedManifest{request.member, text});
    if (!workspace) {
      return std::unexpected(workspace.error());
    }
    const std::vector<ManifestDep> combined = manifest_deps(workspace->manifest);
    const ManifestDep* entry = deps::manifest_entry(combined, dep.name);
    pinned_entry = entry != nullptr ? std::optional(*entry) : std::nullopt;
  }
  std::string label = dep.name + (dep.source ? " (" + dep.source->url + ")" : "");
  std::optional<Held> held;
  if (pinned_entry) {
    if (auto apart = deps::members_apart(index, *pinned_entry)) {
      // A version that is pinned already, and that is no lower than any of these, was chosen.
      const LockedPackage* locked = edits.lockfile.find(dep.name);
      if (locked == nullptr || !is_library_version(locked->version) ||
          compare_versions(locked->version, pinned_entry->version) < 0) {
        return std::unexpected(std::move(*apart));
      }
    }
    // Another member of the workspace may ask for a higher version.
    auto entry = deps::choose_version(index, dep.name, pinned_entry->version);
    if (!entry && !pinned_entry->source) {
      return std::unexpected(entry.error());
    }
    // What the other members of a workspace use stays as it is pinned while it is what this one
    // asks for too.
    const LockedPackage* kept = shared ? edits.lockfile.find(dep.name) : nullptr;
    if (kept != nullptr) {
      const IndexEntry* own = kept->version.empty() ? nullptr : index.find(dep.name, kept->version);
      auto spec = deps::combine(dep.name, &*pinned_entry, own != nullptr ? own : index.find(dep.name));
      auto answer = spec ? deps::ask_lockfile(deps::LockQuestion{dep.name, &*spec}, *kept)
                         : Result<deps::LockAnswer>(std::unexpected(spec.error()));
      if (!answer || !answer->package) {
        kept = nullptr;
      }
    }
    if (kept != nullptr) {
      label = deps::label(*kept);
    } else {
      auto locked =
          pin_afresh(&*pinned_entry, dep.name, entry ? *entry : index.find(dep.name), index);
      if (!locked) {
        return std::unexpected(deps::qualify_dep_error(dep.name, locked.error()));
      }
      edits.lockfile.set(*locked);
      edits.pinned = true;
      label = deps::label(*locked);
    }
    if (!pinned_entry->source && !pinned_entry->settles &&
        asked.name.find('@') == std::string::npos) {
      const std::string& version = edits.lockfile.find(dep.name)->version;
      if (const IndexEntry* beyond = deps::version_beyond(index, dep.name, version)) {
        held = Held{dep.name, version, beyond->version};
      }
    }
    if (outside) {
      edits.warnings.push_back(*outside);
    }
  }
  // Adoption: the names the package answers to leave [cmake] from-machine in the same step, so
  // that the dependency, not the machine, answers them now (docs/adopting.md). The lists are
  // read from the manifest as it was: with the new line, a name both listed and a dependency
  // would not parse.
  std::vector<std::pair<std::string, std::string>> moved;
  if (auto manifest = parse_manifest(edits.text, names::manifest); manifest) {
    std::vector<std::string> claims = {dep.name};
    claims.insert(claims.end(), dep.settings.find.begin(), dep.settings.find.end());
    if (const IndexEntry* entry = index.find(dep.name)) {
      claims.insert(claims.end(), entry->settings.find.begin(), entry->settings.find.end());
    }
    const auto same = [](std::string_view a, std::string_view b) {
      return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
      });
    };
    const auto claimed = [&](const std::string& entry_name) {
      return std::ranges::any_of(claims,
                                 [&](const std::string& claim) { return same(claim, entry_name); });
    };
    for (const auto& [key, list] :
         {std::pair<std::string_view, const std::vector<std::string>*>{
              "from-machine", &manifest->from_machine},
          {"pkg-config-from-machine", &manifest->pkg_config_from_machine}}) {
      std::vector<std::string> names;
      for (const std::string& entry_name : *list) {
        if (!entry_name.ends_with('*') && claimed(entry_name)) {
          names.push_back(entry_name);
        }
      }
      if (names.empty()) {
        continue;
      }
      auto shortened = without_machine_entries(text, key, names);
      if (!shortened) {
        return std::unexpected(shortened.error());
      }
      text = std::move(*shortened);
      for (const std::string& name : names) {
        moved.emplace_back(std::string(key), name);
      }
    }
  }
  edits.text = std::move(text);
  Added added{dep.name, std::move(label), dep.dev ? "dev-dependencies" : "dependencies",
              std::move(moved), std::move(held)};
  added.settings_of = std::move(settings_of);
  return added;
}

} // namespace

namespace {

// Puts the entry of a library that is installed on this machine into `edits`.
Result<Added> add_from_machine(const AddEntry& asked, const std::vector<ManifestDep>& entries,
                               const std::vector<Unbuilt>& unbuilt, const Index& index,
                               AddEdits& edits) {
  Unbuilt library;
  library.name = asked.name;
  library.dev = asked.dev;
  library.only = asked.only;
  if (const ManifestDep* there = deps::manifest_entry(entries, asked.name);
      there != nullptr || std::ranges::find(unbuilt, asked.name, &Unbuilt::name) != unbuilt.end()) {
    return fail(ticked(asked.name) + " is already in " + std::string(names::manifest),
                there != nullptr && there->is_override
                    ? "[overrides] says how mud builds it: remove that entry first"
                    : "to take it from this machine instead, run `mud remove " + asked.name +
                          "` first",
                exit_usage);
  }
  if (index.find(asked.name) == nullptr) {
    // The one other name that needs no word more: this machine's pkg-config module of that name.
    auto home = home_dir();
    if (!home) {
      return std::unexpected(home.error());
    }
    const auto modules = machine_pkg_config(*home / "pkgconfig" / "asked", {asked.name},
                                            inherited_environment());
    if (!modules) {
      return std::unexpected(modules.error());
    }
    if (std::ranges::find(modules->modules, asked.name) == modules->modules.end()) {
      return fail(ticked(asked.name) + " is neither in the index nor a pkg-config module of this machine",
                  "write its entry in " + std::string(names::manifest) + ": " + asked.name +
                      " = { from-machine = true, ... }, and " + how_to_find_help(asked.name),
                  exit_usage);
    }
    library.pkg_config = {asked.name};
  }
  auto text = with_machine_library(edits.text, library);
  if (!text) {
    return std::unexpected(text.error());
  }
  if (auto manifest = parse_manifest(*text, names::manifest); !manifest) {
    return std::unexpected(manifest.error()); // another entry has its name as a CMake package
  }
  edits.text = std::move(*text);
  Added added{asked.name, asked.name, asked.dev ? "dev-dependencies" : "dependencies"};
  added.from_machine = true;
  added.buildable = version_to_build(index, asked.name, target_system());
  return added;
}

} // namespace

Result<AddResult> add_dependencies(const AddRequest& request) {
  auto project_lock = lock_project(request.project_root);
  if (!project_lock) {
    return std::unexpected(project_lock.error());
  }
  AddResult result;
  Result<ProjectFiles> files = fail("not loaded");
  std::error_code exists_error;
  // The folder whose mud.toml is edited, and which its paths are relative to.
  const fs::path folder_edited =
      request.member.empty() ? request.project_root
                             : member_folder(request.project_root, request.member);
  const fs::path manifest_path = folder_edited / names::manifest;
  if (!request.initial_manifest.empty() && !fs::exists(manifest_path, exists_error) &&
      !exists_error) {
    auto manifest = parse_manifest(request.initial_manifest, names::manifest);
    if (!manifest) {
      return std::unexpected(manifest.error());
    }
    files = ProjectFiles{manifest_path, request.initial_manifest, manifest_deps(*manifest), false};
    result.created_manifest = true;
  } else {
    files = read_project(folder_edited);
  }
  if (!files) {
    return std::unexpected(files.error());
  }
  // Without mud.toml the lockfile was in .mud/; it moves beside the new mud.toml.
  const fs::path old_lockfile = lockfile_path(request.project_root);
  auto lockfile = load_lockfile_at(old_lockfile);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  std::vector<const AddEntry*> wanted;
  for (const AddEntry& entry : request.entries) {
    const auto unbuilt = std::ranges::find(files->unbuilt, entry.name, &Unbuilt::name);
    if (entry.from_machine && unbuilt != files->unbuilt.end() && unbuilt->path.empty()) {
      const Kept same{entry.name, entry.name + " from this machine",
                      unbuilt->dev ? "dev-dependencies" : "dependencies"};
      if (std::ranges::find(result.kept, same) == result.kept.end()) {
        result.kept.push_back(same);
      }
      continue;
    }
    auto there = entry.from_machine
                     ? std::nullopt
                     : deps::already_there(entry, folder_edited, files->entries, *lockfile);
    if (!there) {
      wanted.push_back(&entry);
    } else if (std::ranges::find(result.kept, *there) == result.kept.end()) {
      result.kept.push_back(std::move(*there));
    }
  }
  if (wanted.empty()) {
    return result;
  }
  // A package added from the index is pinned from the newest index there is.
  if (std::ranges::any_of(wanted, [](const AddEntry* entry) {
        return entry->git.empty() && entry->url.empty();
      })) {
    refresh_index(IndexRefresh::always);
  }
  auto index = load_index();
  if (!index) {
    return std::unexpected(index.error());
  }
  std::vector<ManifestDep> of_members;
  if (!request.member.empty()) {
    if (const auto workspace = load_workspace(request.project_root); workspace) {
      of_members = manifest_deps(workspace->manifest);
    }
  }
  // The version of `name` that the project has already: the pin, else what another member asks for.
  const auto version_here = [&](const std::string& name) {
    const LockedPackage* locked = lockfile->find(name);
    if (locked != nullptr && is_library_version(locked->version)) {
      return locked->version;
    }
    const ManifestDep* other = deps::manifest_entry(of_members, name);
    return other != nullptr && !other->source && is_library_version(other->version)
               ? other->version
               : std::string();
  };
  AddEdits edits{files->text, *lockfile}; // which version_here still asks below
  // Those of the machine first: they pin nothing.
  for (const AddEntry* asked : wanted) {
    if (asked->from_machine) {
      auto added = add_from_machine(*asked, files->entries, files->unbuilt, *index, edits);
      if (!added) {
        return std::unexpected(added.error());
      }
      result.entries.push_back(std::move(*added));
    }
  }
  std::erase_if(wanted, [](const AddEntry* entry) { return entry->from_machine; });
  // One that mud did not build so far is replaced by the one it builds, in the table it was in.
  std::map<std::string, std::string> in_place_of;
  // Every name is checked before the first is pinned, which may take the network.
  std::vector<std::pair<const AddEntry*, ManifestDep>> planned;
  for (const AddEntry* asked : wanted) {
    const AddEntry& entry = *asked;
    std::optional<std::string> url_owner;
    if (!entry.git.empty() || !entry.url.empty()) {
      auto index_names = make_name_map(*index, {});
      if (!index_names) {
        return std::unexpected(index_names.error());
      }
      url_owner = index_names->package_for_url(entry.git.empty() ? entry.url : entry.git,
                                               entry.ref, entry.name);
    }
    auto dep = deps::plan_add(entry, folder_edited, files->entries, *index, url_owner,
                              version_here(entry.name));
    if (!dep) {
      return std::unexpected(dep.error());
    }
    const auto same = std::ranges::find_if(
        planned, [&](const auto& other) { return other.second.name == dep->name; });
    if (same == planned.end()) {
      planned.emplace_back(&entry, std::move(*dep));
    } else if (same->second.version != dep->version) {
      return fail(ticked(dep->name) + " is named twice, at " + same->second.version + " and " +
                      dep->version,
                  "name it once, with the version you want", exit_usage);
    }
  }
  for (auto& [entry, dep] : planned) {
    if (const auto unbuilt = std::ranges::find(files->unbuilt, dep.name, &Unbuilt::name);
        unbuilt != files->unbuilt.end() && !dep.source) {
      auto without = deps::edit_without_dependency(edits.text, dep.name);
      if (!without) {
        return std::unexpected(without.error());
      }
      edits.text = std::move(*without);
      dep.dev = unbuilt->dev;
      if (dep.only.empty()) dep.only = unbuilt->only;
      in_place_of[dep.name] = unbuilt->path.empty() ? "this machine's" : "the prebuilt one";
    }
    auto added = add_entry(request, *entry, std::move(dep), folder_edited, *index, edits);
    if (!added) {
      return std::unexpected(added.error());
    }
    added->in_place_of = in_place_of[added->name];
    result.entries.push_back(std::move(*added));
  }
  const auto along = [](const AddEntry& entry) { return !entry.with.empty(); };
  if (std::ranges::any_of(result.entries,
                          [](const Added& added) { return !added.moved_from_machine.empty(); }) ||
      std::ranges::any_of(request.entries, along)) {
    nlohmann::json record = read_moved(request.project_root);
    for (const Added& added : result.entries) {
      record[request.member][added.name] = added.moved_from_machine;
    }
    for (const AddEntry& entry : request.entries) {
      if (along(entry)) {
        record[request.member][entry.with].push_back(nlohmann::json::array({"with", entry.name}));
      }
    }
    if (auto written = write_moved(request.project_root, record); !written) {
      return std::unexpected(written.error());
    }
  }
  // The lockfile first: when this is stopped between the two, it holds a pin too many, which does
  // no harm. The other way round, a new mud.toml would stand without the pins of .mud/mud.lock.
  if (edits.pinned) {
    if (auto saved = save_lockfile(request.project_root, edits.lockfile); !saved) {
      return std::unexpected(saved.error());
    }
  }
  if (auto written = write_file(files->manifest_path, edits.text); !written) {
    return std::unexpected(written.error());
  }
  if (old_lockfile != request.project_root / names::lockfile) {
    std::error_code ignored;
    fs::remove(old_lockfile, ignored);
  }
  for (const std::string& message : edits.warnings) {
    warning(message);
  }
  return result;
}

std::map<std::string, std::string> added_along(const fs::path& project_root) {
  std::map<std::string, std::string> out;
  const nlohmann::json record = read_moved(project_root);
  for (const auto& [member, dependencies] : record.items()) {
    for (const auto& [name, items] : dependencies.items()) {
      for (std::string& other : brought_along(dependencies, name)) {
        out.emplace(std::move(other), name);
      }
    }
  }
  return out;
}

Result<std::vector<Removed>> remove_dependencies(const std::filesystem::path& project_root,
                                                 const std::vector<std::string>& names,
                                                 const std::string& member) {
  auto project_lock = lock_project(project_root);
  if (!project_lock) {
    return std::unexpected(project_lock.error());
  }
  auto files =
      read_project(member.empty() ? project_root : member_folder(project_root, member));
  if (!files) {
    return std::unexpected(files.error());
  }
  nlohmann::json record = read_moved(project_root);
  std::vector<std::string> all = names;
  std::map<std::string, std::string> with;
  for (const std::string& name : names) {
    for (const std::string& other : brought_along(record[member], name)) {
      const ManifestDep* entry = deps::manifest_entry(files->entries, other);
      if (entry != nullptr && !entry->is_override && std::ranges::find(all, other) == all.end()) {
        all.push_back(other);
        with[other] = name;
      }
    }
  }
  // Those that mud does not build have a line in mud.toml and nothing else.
  std::vector<Removed> unbuilt;
  std::erase_if(all, [&](const std::string& name) {
    const auto library = std::ranges::find(files->unbuilt, name, &Unbuilt::name);
    if (library == files->unbuilt.end()) {
      return false;
    }
    if (std::ranges::find(unbuilt, name, &Removed::name) == unbuilt.end()) {
      unbuilt.push_back(Removed{name, library->dev ? "dev-dependencies" : "dependencies"});
    }
    return true;
  });
  auto removed = deps::plan_remove(all, files->entries);
  if (!removed) {
    return std::unexpected(removed.error());
  }
  removed->insert(removed->begin(), unbuilt.begin(), unbuilt.end());
  auto lockfile = load_lockfile(project_root);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  std::string text = files->text;
  for (Removed& entry : *removed) {
    entry.with = with[entry.name];
    auto edited = deps::edit_without_dependency(text, entry.name);
    if (!edited) {
      return std::unexpected(edited.error());
    }
    text = std::move(*edited);
  }
  // What an add took off the lists of the machine's packages goes back on them, so that the project
  // builds as before it (wrapped.md, "When a library that was moved does not fit").
  bool recorded = false;
  for (Removed& entry : *removed) {
    const auto of_member = record.find(member);
    if (of_member == record.end() || !of_member->is_object() || !of_member->contains(entry.name)) {
      continue;
    }
    const nlohmann::json moved = std::move((*of_member)[entry.name]);
    of_member->erase(entry.name);
    recorded = true;
    const auto manifest = parse_manifest(text, names::manifest);
    for (const auto& item : moved) {
      if (!item.is_array() || item.size() != 2 || !item[0].is_string() || !item[1].is_string()) {
        continue;
      }
      const auto key = item[0].get<std::string>();
      const auto name = item[1].get<std::string>();
      if (key != "from-machine" && key != "pkg-config-from-machine") {
        continue;
      }
      if (!manifest ||
          std::ranges::any_of(key == "from-machine" ? manifest->from_machine
                                                    : manifest->pkg_config_from_machine,
                              [&](const std::string& pattern) {
                                return machine_pattern_matches(pattern, name);
                              })) {
        continue;
      }
      auto edited = with_machine_entries(text, key, {name});
      if (!edited || !parse_manifest(*edited, names::manifest)) {
        warning(ticked(name) + " was in [cmake] " + key + " before " + ticked(entry.name) +
                " was added, and could not be put back: add it by hand");
        continue;
      }
      text = std::move(*edited);
      entry.back_to_machine.emplace_back(key, name);
    }
  }
  // What another member of a workspace still depends on stays pinned.
  std::vector<ManifestDep> kept;
  if (!member.empty()) {
    auto workspace = load_workspace(project_root, EditedManifest{member, text});
    if (!workspace) {
      return std::unexpected(workspace.error());
    }
    kept = manifest_deps(workspace->manifest);
  }
  for (const Removed& entry : *removed) {
    const ManifestDep* still = deps::manifest_entry(kept, entry.name);
    if (still == nullptr || still->is_override) {
      lockfile->erase(entry.name);
    }
  }
  if (auto written = write_file(files->manifest_path, text); !written) {
    return std::unexpected(written.error());
  }
  if (recorded) {
    if (auto written = write_moved(project_root, record); !written) {
      return std::unexpected(written.error());
    }
  }
  if (auto saved = save_lockfile(project_root, *lockfile); !saved) {
    return std::unexpected(saved.error());
  }
  return removed;
}

Result<UpdateResult> update_dependencies(const std::filesystem::path& project_root,
                                         const std::vector<std::string>& given,
                                         const BuiltPackages& built) {
  // Each name, and the version that `<name>@<version>` asks for.
  std::vector<std::string> names;
  std::map<std::string, std::string> versions;
  for (const std::string& text : given) {
    auto [name, version] = deps::name_and_version(text);
    if (text.find('@') != std::string::npos) {
      versions[name] = version;
    }
    names.push_back(std::move(name));
  }
  auto project_lock = lock_project(project_root);
  if (!project_lock) {
    return std::unexpected(project_lock.error());
  }
  auto files = read_project(project_root);
  if (!files) {
    return std::unexpected(files.error());
  }
  if (files->workspace) {
    auto workspace = load_workspace(project_root);
    if (!workspace) {
      return std::unexpected(workspace.error());
    }
    files->entries = manifest_deps(workspace->manifest);
    files->unbuilt = workspace->manifest.unbuilt;
  }
  auto lockfile = load_lockfile(project_root);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  for (const std::string& name : names) {
    if (const auto library = std::ranges::find(files->unbuilt, name, &Unbuilt::name);
        library != files->unbuilt.end()) {
      return fail(ticked(name) + (library->path.empty() ? " comes from this machine" : " is prebuilt") +
                      ", so " + std::string(names::tool) + " has no version of it to update",
                  "update it where it comes from; or, when the index has it, " + build_instead(name) +
                      " has " + std::string(names::tool) + " build it",
                  exit_usage);
    }
  }
  auto plan = deps::plan_update(names, files->entries, *lockfile);
  if (!plan) {
    return std::unexpected(plan.error());
  }
  // A package that only the graph needs, and whose version is named, is pinned to that.
  for (const auto& [name, version] : versions) {
    if (std::erase(plan->indirect, name) > 0) {
      plan->repin.push_back(name);
    } else if (std::ranges::find(plan->repin, name) == plan->repin.end()) {
      return fail(ticked(name) + " is pinned for a FetchContent declaration, which names its "
                                 "version",
                  {}, exit_usage);
    }
  }
  // A package from the index is pinned again from the newest index there is.
  const auto from_index = [&](const std::string& name) {
    const ManifestDep* dep = deps::manifest_entry(files->entries, name);
    return dep != nullptr && !dep->source;
  };
  const auto pinned_from_index = [&](const std::string& name) {
    return !lockfile->find(name)->version.empty();
  };
  if (!versions.empty() || std::ranges::any_of(plan->repin, from_index) ||
      std::ranges::any_of(plan->indirect, pinned_from_index)) {
    refresh_index(IndexRefresh::always);
  }
  auto index = load_index();
  if (!index) {
    return std::unexpected(index.error());
  }
  const Lockfile before = *lockfile;
  UpdateResult result;
  // Says that `name`, now at `version`, stays below a newer one.
  const auto hold = [&](const std::string& name, const std::string& version) {
    if (const IndexEntry* beyond = deps::version_beyond(*index, name, version)) {
      result.held.push_back(Held{name, version, beyond->version});
    }
  };
  // Pins `name` at what mud.toml or the index says now.
  const auto repin = [&](const std::string& name) -> Result<void> {
    const ManifestDep* dep = deps::manifest_entry(files->entries, name);
    const std::string minimum = dep != nullptr ? dep->version : std::string();
    const auto wanted = versions.find(name);
    Result<const IndexEntry*> entry = index->find(name);
    if (wanted != versions.end()) {
      if (dep != nullptr && dep->source) {
        return fail(ticked(name) + " has a source of its own in " + std::string(names::manifest) +
                        ", so no version of the index is used",
                    "change its `tag`, `branch`, `rev` or `url` there, then build: that pins it again",
                    exit_usage);
      }
      entry = *entry != nullptr ? deps::named_version(*index, name, wanted->second) : entry;
      const IndexEntry* settled =
          dep != nullptr && deps::settles_version(*dep) ? index->find(name, minimum) : nullptr;
      if (entry && *entry != nullptr && settled != nullptr && settled->withdrawn.empty() &&
          *entry != settled) {
        return fail("[overrides] of " + std::string(names::manifest) + " says that " +
                        ticked(name) + " is " + minimum,
                    "change it there", exit_usage);
      }
      if (entry && *entry != nullptr && is_library_version(minimum) &&
          compare_versions((*entry)->version, minimum) < 0) {
        return fail(std::string(names::manifest) + " asks for " + ticked(name) + " " + minimum +
                        " or higher",
                    "lower it there first", exit_usage);
      }
    } else if (*entry != nullptr && (dep == nullptr || !dep->source)) {
      // The newest that fits together with what is pinned, unless [overrides] settles another.
      const LockedPackage* locked = lockfile->find(name);
      entry = dep != nullptr && deps::settles_version(*dep)
                  ? deps::choose_version(*index, name, minimum)
                  : deps::updated_version(*index, name,
                                          locked != nullptr ? locked->version : std::string(),
                                          minimum);
      if (!entry && names.empty() && locked != nullptr && !locked->version.empty()) {
        // Withdrawn, with nothing as high to move to: what is pinned stands, and so does the update
        // of everything else.
        warning(entry.error().message + "; it stays pinned, since " + entry.error().help);
        hold(name, locked->version);
        return {};
      }
      if (entry && (dep == nullptr || !deps::settles_version(*dep))) {
        hold(name, (*entry)->version);
      }
    }
    if (!entry) {
      const LockedPackage* locked = lockfile->find(name);
      const IndexEntry* newest = index->newest(name);
      if (wanted == versions.end() && newest != nullptr && locked != nullptr &&
          is_library_version(locked->version) &&
          (!is_library_version(minimum) || compare_versions(newest->version, minimum) >= 0)) {
        return fail(entry.error().message,
                    "mud update " + name + "@" + newest->version +
                        " takes the newest version, which may break code written for " +
                        locked->version,
                    exit_usage);
      }
      return std::unexpected(entry.error());
    }
    auto locked = pin_afresh(dep, name, *entry, *index);
    if (!locked) {
      return std::unexpected(deps::qualify_dep_error(name, locked.error()));
    }
    lockfile->set(std::move(*locked));
    return {};
  };
  // Asks again for the tag, the branch or the default branch that the pin of `name` was asked for by:
  // what asked for it, a declaration or the mud.toml of a library, still says which.
  const auto resolve_again = [&](const std::string& name) -> Result<void> {
    LockedPackage locked = *lockfile->find(name);
    if (locked.source.kind != Pin::Kind::git || locked.source.ref_kind == "rev") {
      return {};
    }
    auto resolved =
        resolve_git(GitRequest{locked.source.url, locked.source.ref_kind, locked.source.ref});
    if (!resolved) {
      return std::unexpected(deps::qualify_dep_error(name, resolved.error()));
    }
    locked.source = std::move(*resolved);
    remember_pinned(locked);
    lockfile->set(std::move(locked));
    return {};
  };
  for (const std::string& name : plan->repin) {
    if (auto pinned = repin(name); !pinned) {
      return std::unexpected(pinned.error());
    }
  }
  for (const std::string& name : plan->redeclare) {
    if (auto resolved = resolve_again(name); !resolved) {
      return std::unexpected(resolved.error());
    }
  }
  // Then what only the graph needs, as each library is now: one that moved may need others.
  const MeasuredNeeds measured = load_measured_needs();
  const auto needed = [&] {
    return deps::needed_packages(files->entries, *lockfile, *index, measured, built);
  };
  for (std::set<std::string> left(plan->indirect.begin(), plan->indirect.end());;) {
    const auto now = needed();
    const auto next = std::ranges::find_if(
        left, [&](const std::string& one) { return !now || now->contains(one); });
    if (next == left.end()) {
      break;
    }
    const std::string name = *next;
    left.erase(next);
    if (pinned_from_index(name) && index->find(name) == nullptr) {
      continue; // an index that lacks it says nothing newer
    }
    const LockedPackage& pinned = *lockfile->find(name);
    const auto last = built.find(name);
    auto moved = Result<void>();
    if (pinned_from_index(name) || deps::manifest_entry(files->entries, name) != nullptr) {
      moved = repin(name);
    } else if (last != built.end() &&
               last->second.source.starts_with(source_identity(pinned.source))) {
      moved = resolve_again(name);
    } // else only the lockfile says where it is from, which is no reason to ask there
    if (!moved) {
      return std::unexpected(moved.error());
    }
  }
  if (const auto now = needed()) {
    std::erase_if(lockfile->packages,
                  [&](const LockedPackage& package) { return !now->contains(package.name); });
  }
  if (auto saved = save_lockfile(project_root, *lockfile); !saved) {
    return std::unexpected(saved.error());
  }
  result.changed = deps::describe_lock_updates(before, *lockfile);
  return result;
}

} // namespace mud

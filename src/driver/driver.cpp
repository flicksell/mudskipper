// Runs the pipeline: load -> generate -> configure -> build, then run or test.
// Rules: docs/contracts/generated-cmake.md ("Files in the project", "Regeneration"),
// toolchain.md ("Configure command") and cli.md.
#include "driver/beside.hpp"
#include "driver/blame.hpp"
#include "driver/driver.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#include "deps/backends.hpp"
#include "deps/deps.hpp"
#include "deps/downloads.hpp"
#include "driver/install.hpp"
#include "driver/modules.hpp"
#include "driver/uses.hpp"
#include "driver/wrapped.hpp"
#include "deps/unbuilt.hpp"
#include "gen/gen.hpp"
#include "index/index.hpp"
#include "model/own_includes.hpp"
#include "model/source_kind.hpp"
#include "intercept/intercept.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/workspace.hpp"
#include "nlohmann/json.hpp"
#include "source/source.hpp"
#include "util/build_output.hpp"
#include "util/credentials.hpp"
#include "util/distribution.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/glob.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view compile_commands = "compile_commands.json";

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string names_of(const std::vector<Target>& targets) {
  std::string list;
  for (const Target& target : targets) {
    list += (list.empty() ? "" : ", ") + target.name;
  }
  return list;
}

std::string listed(const std::vector<std::string>& names) {
  std::string list;
  for (const std::string& name : names) {
    list += (list.empty() ? "" : ", ") + name;
  }
  return list;
}

bool has_target(const std::vector<Target>& targets, std::string_view name) {
  return std::any_of(targets.begin(), targets.end(),
                     [&](const Target& target) { return target.name == name; });
}

// Whether the project has a mud.toml. Without one it is its CMake's alone, built open, and mud
// writes nothing outside .mud (wrapped.md, "Open and isolated builds").
bool has_manifest(const fs::path& project_root) {
  std::error_code error;
  return fs::exists(project_root / names::manifest, error);
}

// What one build works on: a project of one package, or a workspace.
struct Project {
  Package package; // as BuildResult::package
  // What messages call what is built: the package, or the selected members.
  std::string name;
  std::string built;      // `name`, with the version when it is one package
  std::string configured; // what is configured: the same, or the whole workspace
  std::optional<Workspace> workspace;
  std::vector<Package> members;  // as in `workspace->members`
  std::vector<std::string> selected; // the names of the members to build; empty: every one
};

// "game v0.1.0", or "game" without a version (wrapped mode without a manifest).
std::string versioned(const Manifest& manifest) {
  return manifest.name + (manifest.version.empty() ? "" : " v" + manifest.version);
}

Result<Project> load_workspace_project(const BuildOptions& options) {
  auto workspace = load_workspace(options.project_root, {}, to_string(options.profile));
  if (!workspace) {
    return std::unexpected(workspace.error());
  }
  auto members = load_members(*workspace);
  if (!members) {
    return std::unexpected(members.error());
  }
  Project project;
  project.package.manifest = workspace->manifest;
  project.configured = "workspace";
  if (const Member* root = workspace->at(".")) {
    project.configured += " " + root->manifest.name;
  }
  for (const std::string& name : options.members) {
    auto member = workspace->member(name);
    if (!member) {
      return std::unexpected(member.error());
    }
    if (std::ranges::find(project.selected, name) == project.selected.end()) {
      project.selected.push_back(name);
      project.name += (project.name.empty() ? "" : ", ") + name;
      project.built = project.selected.size() == 1 ? versioned((*member)->manifest) : project.name;
    }
  }
  if (project.selected.empty()) {
    project.name = project.built = project.configured;
  }
  for (const Package& member : *members) {
    if (!project.selected.empty() &&
        std::ranges::find(project.selected, member.manifest.name) == project.selected.end()) {
      continue;
    }
    std::vector<Target>& executables = project.package.executables;
    std::vector<Target>& tests = project.package.tests;
    executables.insert(executables.end(), member.executables.begin(), member.executables.end());
    tests.insert(tests.end(), member.tests.begin(), member.tests.end());
    std::ranges::copy(member.script_tests, std::back_inserter(project.package.script_tests));
  }
  std::ranges::sort(project.package.executables, {}, &Target::name);
  std::ranges::sort(project.package.tests, {}, &Target::name);
  project.workspace = std::move(*workspace);
  project.members = std::move(*members);
  return project;
}

// The lockfile of a build: the project's, or the one of its build without CMake files.
fs::path lockfile_of(const BuildOptions& options) {
  return options.pure ? options.project_root / names::project_dir / names::pure_dir / names::lockfile
                      : lockfile_path(options.project_root);
}

// The first build from mud.pure.toml starts with the versions that the project has. What its CMake
// files declare is not in it: mud.pure.toml names those libraries itself.
Result<void> start_pure_lockfile(const BuildOptions& options) {
  const fs::path file = lockfile_of(options);
  std::error_code error;
  if (fs::exists(file, error)) {
    return {};
  }
  auto lockfile = load_project_lockfile(options.project_root);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }
  std::erase_if(lockfile->packages, [](const LockedPackage& package) { return package.declared; });
  if (lockfile->packages.empty()) {
    return {};
  }
  if (auto saved = save_lockfile_at(file, *lockfile); !saved) {
    return std::unexpected(saved.error());
  }
  return {};
}

Result<Project> load_as_written(const BuildOptions& options) {
  if (options.pure) {
    auto package = load_pure_package(options.project_root);
    if (!package) {
      return std::unexpected(package.error());
    }
    if (auto started = start_pure_lockfile(options); !started) {
      return std::unexpected(started.error());
    }
    choose_build(package->manifest, to_string(options.profile));
    // The same libraries as the other build, and not each once more in another standard.
    const auto own = load_manifest(options.project_root / names::manifest);
    package->manifest.libraries_cpp = own ? own->cpp : Manifest{}.cpp;
    Project project;
    project.package = std::move(*package);
    project.name = project.package.manifest.name;
    project.built = versioned(project.package.manifest);
    project.configured = project.built;
    return project;
  }
  if (const auto text = read_file(options.project_root / names::manifest)) {
    // An error in the table is one of the workspace's, which says it.
    const auto own = parse_workspace(*text, names::manifest);
    if (!own || *own) {
      return load_workspace_project(options);
    }
  }
  auto package = load_package(options.project_root);
  if (package) {
    choose_build(package->manifest, to_string(options.profile));
  }
  if (package && !has_manifest(options.project_root)) {
    // The toolchain file its package manager needs, which a mud.toml would name.
    if (auto toolchain = find_project_toolchain(options.project_root, true)) {
      package->manifest.toolchain = std::move(toolchain->entry);
    }
  }
  if (!package) {
    return std::unexpected(package.error());
  }
  Project project;
  project.package = std::move(*package);
  project.name = project.package.manifest.name;
  project.built = project.configured = versioned(project.package.manifest);
  return project;
}

// Windows: the `python3` that starts a script is the Python of the machine, which is called python.exe
// there and may not be on the PATH, where the Microsoft Store has one of that name that is none.
void name_python(Project& project) {
  if (host_system() != "windows") return;
  std::vector<std::vector<ScriptTest>*> lists = {&project.package.script_tests};
  for (Package& member : project.members) lists.push_back(&member.script_tests);
  std::optional<fs::path> python;
  for (std::vector<ScriptTest>* tests : lists) {
    for (ScriptTest& test : *tests) {
      std::string& word = test.command.front();
      if (word != "python3" && word != "python") continue;
      if (!python) python = chosen_python();
      if (!python->empty()) word = python->generic_string();
    }
  }
}

Result<Project> load(const BuildOptions& options) {
  if (options.project_root.string().find(';') != std::string::npos) {
    return fail("the path of the project has a `;`, at which CMake cuts it in two: " +
                    options.project_root.string(),
                "give the folder another name");
  }
#ifdef _WIN32
  if (on_share(options.project_root)) {
    const std::string path = options.project_root.string();
    const std::size_t share = path.find_first_of("\\/", 2) + 1; // after the server's name
    return fail("the project is on a network share: " + path +
                    ", where Windows' cmd.exe, which runs steps of the build, cannot work",
                "give the share a drive letter and build there: `net use S: " +
                    path.substr(0, path.find_first_of("\\/", share)) + "`, or in cmd.exe `pushd " + path +
                    "`");
  }
#endif
  auto project = load_as_written(options);
  if (project) name_python(*project);
  if (project && options.toolchain) {
    project->package.manifest.toolchain = options.toolchain;
  }
  if (project && !options.host_programs.empty()) {
    project->package.manifest.toolchain.reset();
  }
  return project;
}

// The folder of `.mud` that a build works in, relative to the project: `.mud` itself, and with
// --toolchain one named after the file, so that builds for several systems stand side by side. A
// second file of that name gets a number. In each, `toolchain.txt` says whose it is.
std::string work_folder(const BuildOptions& options) {
  const std::string own(names::project_dir);
  if (options.pure) {
    return own + "/" + std::string(names::pure_dir);
  }
  if (!options.host_programs.empty()) {
    return own + "/" + std::string(names::host_dir);
  }
  if (!options.toolchain) {
    return own;
  }
  std::string name = fs::path(*options.toolchain).stem().string();
  for (char& c : name) {
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                       c == '-' || c == '_' || c == '.' || c == '+';
    c = plain ? c : '_';
  }
  const std::string folder = own + "/" + std::string(names::targets_dir) + "/" + name;
  for (int i = 1;; ++i) {
    std::string candidate = folder + (i == 1 ? "" : "-" + std::to_string(i));
    const auto owner = read_file(options.project_root / candidate / "toolchain.txt");
    if (!owner || *owner == *options.toolchain) {
      return candidate;
    }
  }
}

fs::path work_dir(const BuildOptions& options) {
  return options.project_root / work_folder(options);
}

// The part of a ToolchainTarget that state.json keeps.
struct BuiltFor {
  std::string name;                     // "Linux arm64"
  std::string file;                     // `[cmake] toolchain`, as written
  std::vector<std::string> environment; // the names of its variables
  std::vector<std::string> emulator;
  std::string suffix; // of a program's file
  std::vector<std::string> compilers; // Windows: those that are none of Visual Studio's
  bool foreign = false; // another system, whose programs do not run here
  bool host = false;    // and this machine has a compiler, for those that have to
};

// `.mud/state.json`: what the generated files and each build directory were last made from.
struct State {
  std::string hash;                                     // the input hash of the last generation
  std::map<std::string, std::string> configured;        // profile -> what its build directory holds
  std::map<std::string, std::set<std::string>> options; // profile -> [cmake].options names cached
  std::map<std::string, std::string> roots;             // profile -> project root configured for
  // profile -> the store prefixes of the dependency graph, and their folders of .pc files
  std::map<std::string, std::vector<std::string>> prefixes;
  // profile -> the mud_abi those prefixes were built with: a mud with another builds each once more.
  // None in the files of mud 0.1.0, whose number was 13.
  std::map<std::string, int> store_abi;
  std::map<std::string, std::vector<std::string>> pkgconfig;
  // profile -> the DLLs of the graph, which its programs need beside them. Windows only.
  std::map<std::string, std::vector<std::string>> dlls;
  // profile -> the declared packages its last configure gave to FetchContent_Populate, by
  // FETCHCONTENT_SOURCE_DIR_<NAME>: made by that configure, though the hook did not see it.
  std::map<std::string, std::vector<std::string>> populated;
  // profile -> what its last configure left to the machine: left_to_machine's lines
  std::map<std::string, std::vector<std::string>> machine_lists;
  // profile -> the stamp of the .pc files mud wrote (write_modules) that its last configure read
  std::map<std::string, std::string> modules;
  // The folder of each path source of the graph -> its fingerprint when it was last built
  // (store.md, "Path sources"): an edit there is a change of input like an edit to mud.toml.
  std::map<std::string, std::string> paths;
  // What the graph took from this machine -> what that was then (Graph::machine).
  std::map<std::string, std::string> machine;
  // profile -> the files its last configure found of the libraries that mud does not build -> what
  // each was then (file_stamp).
  std::map<std::string, std::map<std::string, std::string>> found_unbuilt;
  // What the last build's compiler was taken from -> what that was then (toolchain_files), and
  // the compiler's and the SDK's versions as they are said (toolchain_text).
  std::map<std::string, std::string> toolchain;
  std::string toolchain_name;
  // profile -> the MSVC runtime the project's last configure used ("MT", ...), which its
  // dependencies are built for (toolchain.md, "MSVC runtime library"). Windows only.
  std::map<std::string, std::string> msvc_runtime;
  // profile -> what the project's last configure builds for, which its dependencies are built for
  // too (toolchain.md, "macOS target"); none where that is mud's default. macOS only.
  std::map<std::string, MacosTarget> macos_target;
  // profile -> the environment of Visual Studio it was configured in (Compiler::environment_id).
  // Windows only.
  std::map<std::string, std::string> msvc_environment;
  // The profiles whose declared libraries are left to FetchContent, because mud's copies did not
  // fit; and those that have been built to the end, each with the stamp of the configure
  // (`configured`) it was last built with. Open builds only.
  std::set<std::string> plain_fetch;
  std::map<std::string, std::string> built;
  // profile -> the names of mud.toml's dependencies in the last build that worked: what was added
  // since is what can have broken it (wrapped.md, "When a library that was moved does not fit").
  std::map<std::string, std::vector<std::string>> built_with;
  // profile -> the configure (configure_id) that was last looked at to its end: what it took from
  // this machine and which declarations it made stay as they were until the next one.
  std::map<std::string, std::string> seen;
  // The profiles whose configure in `seen` took nothing from this machine, though it could have:
  // open builds only.
  std::set<std::string> machine_unused;
  // profile -> the packages whose programs its build runs, in a build for another system, and the
  // store prefixes of their entries for this machine (toolchain.md, "Programs that run on this
  // machine").
  std::map<std::string, std::vector<std::string>> host_programs;
  std::map<std::string, std::vector<std::string>> host_prefixes;
  // profile -> the targets of the project's own programs that such a build runs, and the configure
  // (configure_id) whose commands were given those for this machine.
  std::map<std::string, std::vector<std::string>> own_programs;
  std::map<std::string, std::string> own_programs_given;
  // The profiles of an open build without dependencies whose toolchain file is asked what it names
  // all the same: CMake said that the build is for another system, and it runs programs of its own.
  std::set<std::string> asks_target;
  // profile -> what it was last configured for, when the project's toolchain file named a target:
  // what a build that has nothing to configure still needs to know of it.
  std::map<std::string, BuiltFor> built_for;
};

// What `map`, one of State's, has for `profile`, or an empty one. Its operator[] would add that one
// to the state, and so to the file.
template <class Value>
const Value& recorded_for(const std::map<std::string, Value>& map, const std::string& profile) {
  static const Value none{};
  const auto found = map.find(profile);
  return found == map.end() ? none : found->second;
}

void read_lists(const nlohmann::json& json, const char* key,
                std::map<std::string, std::vector<std::string>>& out) {
  const auto all = json.find(key);
  if (all == json.end() || !all->is_object()) {
    return;
  }
  for (const auto& [profile, list] : all->items()) {
    if (!list.is_array()) {
      continue;
    }
    std::vector<std::string>& paths = out[profile];
    for (const auto& path : list) {
      if (path.is_string()) {
        paths.push_back(path.get<std::string>());
      }
    }
  }
}

// A state file that is missing or unreadable is an empty state: everything is then redone.
State read_state(const fs::path& path) {
  State state;
  const auto text = read_file(path);
  if (!text) {
    return state;
  }
  const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) {
    return state;
  }
  if (const auto hash = json.find("hash"); hash != json.end() && hash->is_string()) {
    state.hash = hash->get<std::string>();
  }
  if (const auto all = json.find("mud_abi"); all != json.end() && all->is_object()) {
    for (const auto& [profile, abi] : all->items()) {
      if (abi.is_number_integer()) {
        state.store_abi[profile] = abi.get<int>();
      }
    }
  }
  if (const auto name = json.find("toolchain_name"); name != json.end() && name->is_string()) {
    state.toolchain_name = name->get<std::string>();
  }
  if (const auto all = json.find("configured"); all != json.end() && all->is_object()) {
    for (const auto& [profile, stamp] : all->items()) {
      if (stamp.is_string()) {
        state.configured[profile] = stamp.get<std::string>();
      }
    }
  }
  if (const auto all = json.find("options"); all != json.end() && all->is_object()) {
    for (const auto& [profile, names] : all->items()) {
      if (!names.is_array()) {
        continue;
      }
      std::set<std::string>& set = state.options[profile];
      for (const auto& name : names) {
        if (name.is_string()) {
          set.insert(name.get<std::string>());
        }
      }
    }
  }
  if (const auto all = json.find("roots"); all != json.end() && all->is_object()) {
    for (const auto& [profile, root] : all->items()) {
      if (root.is_string()) {
        state.roots[profile] = root.get<std::string>();
      }
    }
  }
  read_lists(json, "prefixes", state.prefixes);
  read_lists(json, "pkgconfig", state.pkgconfig);
  read_lists(json, "dlls", state.dlls);
  read_lists(json, "populated", state.populated);
  read_lists(json, "built_with", state.built_with);
  read_lists(json, "host_programs", state.host_programs);
  read_lists(json, "host_prefixes", state.host_prefixes);
  read_lists(json, "own_programs", state.own_programs);
  read_lists(json, "machine_lists", state.machine_lists);
  for (const auto& [key, map] : {std::pair{"paths", &state.paths},
                                 std::pair{"machine", &state.machine},
                                 std::pair{"toolchain", &state.toolchain},
                                 std::pair{"seen", &state.seen},
                                 std::pair{"modules", &state.modules},
                                 std::pair{"own_programs_given", &state.own_programs_given},
                                 std::pair{"msvc_environment", &state.msvc_environment}}) {
    if (const auto all = json.find(key); all != json.end() && all->is_object()) {
      for (const auto& [name, identity] : all->items()) {
        if (identity.is_string()) {
          (*map)[name] = identity.get<std::string>();
        }
      }
    }
  }
  if (const auto all = json.find("found_unbuilt"); all != json.end() && all->is_object()) {
    for (const auto& [profile, files] : all->items()) {
      if (!files.is_object()) {
        continue;
      }
      for (const auto& [file, identity] : files.items()) {
        if (identity.is_string()) {
          state.found_unbuilt[profile][file] = identity.get<std::string>();
        }
      }
    }
  }
  if (const auto all = json.find("msvc_runtime"); all != json.end() && all->is_object()) {
    for (const auto& [profile, runtime] : all->items()) {
      if (runtime.is_string()) {
        state.msvc_runtime[profile] = runtime.get<std::string>();
      }
    }
  }
  if (const auto all = json.find("macos_target"); all != json.end() && all->is_object()) {
    for (const auto& [profile, words] : all->items()) {
      if (!words.is_array() || words.empty() ||
          !std::ranges::all_of(words, [](const auto& word) { return word.is_string(); })) {
        continue;
      }
      auto list = words.template get<std::vector<std::string>>();
      MacosTarget& target = state.macos_target[profile];
      target.deployment_target = std::move(list.front());
      target.architectures.assign(list.begin() + 1, list.end());
    }
  }
  for (const auto& [key, set] : {std::pair{"plain_fetch", &state.plain_fetch},
                                 std::pair{"asks_target", &state.asks_target},
                                 std::pair{"machine_unused", &state.machine_unused}}) {
    if (const auto all = json.find(key); all != json.end() && all->is_array()) {
      for (const auto& profile : *all) {
        if (profile.is_string()) {
          set->insert(profile.get<std::string>());
        }
      }
    }
  }
  if (const auto all = json.find("built_for"); all != json.end() && all->is_object()) {
    for (const auto& [profile, value] : all->items()) {
      if (!value.is_object()) {
        continue;
      }
      BuiltFor& built_for = state.built_for[profile];
      for (const auto& [key, field] : {std::pair{"name", &built_for.name},
                                      std::pair{"file", &built_for.file},
                                      std::pair{"suffix", &built_for.suffix}}) {
        if (const auto found = value.find(key); found != value.end() && found->is_string()) {
          *field = found->get<std::string>();
        }
      }
      std::map<std::string, std::vector<std::string>> lists;
      read_lists(nlohmann::json{{"lists", value}}, "lists", lists);
      built_for.environment = lists["environment"];
      built_for.emulator = lists["emulator"];
      built_for.compilers = lists["compilers"];
      built_for.foreign = value.contains("foreign");
      built_for.host = value.contains("host");
    }
  }
  if (const auto all = json.find("built"); all != json.end()) {
    // An older mud wrote the names of the profiles alone.
    for (const auto& [key, value] : all->items()) {
      if (value.is_string()) {
        const std::string held = value.get<std::string>();
        state.built[all->is_array() ? held : key] = all->is_array() ? std::string() : held;
      }
    }
  }
  return state;
}

Result<void> write_state(const fs::path& path, const State& state) {
  nlohmann::json json = nlohmann::json::object();
  json["hash"] = state.hash;
  json["configured"] = state.configured;
  json["options"] = state.options;
  json["roots"] = state.roots;
  json["prefixes"] = state.prefixes;
  json["mud_abi"] = state.store_abi;
  json["pkgconfig"] = state.pkgconfig;
  if (!state.dlls.empty()) {
    json["dlls"] = state.dlls;
  }
  if (!state.populated.empty()) {
    json["populated"] = state.populated;
  }
  if (!state.plain_fetch.empty()) {
    json["plain_fetch"] = state.plain_fetch;
  }
  if (!state.built.empty()) {
    json["built"] = state.built;
  }
  if (!state.built_with.empty()) {
    json["built_with"] = state.built_with;
  }
  if (!state.host_programs.empty()) {
    json["host_programs"] = state.host_programs;
    json["host_prefixes"] = state.host_prefixes;
  }
  if (!state.asks_target.empty()) {
    json["asks_target"] = state.asks_target;
  }
  if (!state.own_programs_given.empty()) {
    json["own_programs"] = state.own_programs;
    json["own_programs_given"] = state.own_programs_given;
  }
  if (!state.machine_lists.empty()) {
    json["machine_lists"] = state.machine_lists;
  }
  if (!state.modules.empty()) {
    json["modules"] = state.modules;
  }
  json["paths"] = state.paths;
  if (!state.toolchain.empty()) {
    json["toolchain"] = state.toolchain;
    json["toolchain_name"] = state.toolchain_name;
  }
  if (!state.machine.empty()) {
    json["machine"] = state.machine;
  }
  if (!state.found_unbuilt.empty()) {
    json["found_unbuilt"] = state.found_unbuilt;
  }
  if (!state.seen.empty()) {
    json["seen"] = state.seen;
  }
  if (!state.machine_unused.empty()) {
    json["machine_unused"] = state.machine_unused;
  }
  if (!state.msvc_environment.empty()) {
    json["msvc_environment"] = state.msvc_environment;
  }
  if (!state.msvc_runtime.empty()) {
    json["msvc_runtime"] = state.msvc_runtime;
  }
  for (const auto& [profile, target] : state.macos_target) {
    // The deployment target, which may be empty, then the architectures.
    std::vector<std::string> words = target.architectures;
    words.insert(words.begin(), target.deployment_target);
    json["macos_target"][profile] = std::move(words);
  }
  for (const auto& [profile, target] : state.built_for) {
    json["built_for"][profile] = {{"name", target.name},
                                  {"file", target.file},
                                  {"environment", target.environment},
                                  {"emulator", target.emulator},
                                  {"compilers", target.compilers},
                                  {"suffix", target.suffix}};
    if (target.foreign) {
      json["built_for"][profile]["foreign"] = true;
    }
    if (target.host) {
      json["built_for"][profile]["host"] = true;
    }
  }
  return write_file(
      path, json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + "\n");
}

std::string normalized_path(const fs::path& path) {
  std::error_code error;
  const fs::path absolute = fs::absolute(path, error);
  fs::path normal = (error ? path : absolute).lexically_normal();
  if (!normal.has_filename() && normal.has_relative_path()) {
    normal = normal.parent_path();
  }
  return normal.generic_string();
}

// Whether two path texts name the same path. Windows paths ignore case, and CMake
// may write a drive letter or a folder in another case than mud does.
bool same_path(std::string a, std::string b) {
#ifdef _WIN32
  for (std::string* text : {&a, &b}) {
    std::transform(text->begin(), text->end(), text->begin(), [](unsigned char c) {
      return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
  }
#endif
  return a == b;
}

// Tells the last configure of `build_dir`, mud's or one Ninja ran, from any other: by the time and
// the size of what each of them writes anew.
std::string configure_id(const fs::path& build_dir, const fs::path& hook_dir) {
  std::string id;
  for (const fs::path& file : {build_dir / "build.ninja", request_log(hook_dir)}) {
    std::error_code error;
    const auto time = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          fs::last_write_time(file, error).time_since_epoch())
                          .count();
    const auto size = error ? 0 : fs::file_size(file, error);
    id += error ? "- " : std::to_string(time) + "/" + std::to_string(size) + " ";
  }
  return id;
}

// True when CMakeCache.txt in `build_dir` was created for a different source or build folder,
// e.g. after the project folder was moved or renamed.
bool cache_moved(const fs::path& build_dir, const fs::path& source_dir) {
  const auto text = read_file(build_dir / "CMakeCache.txt");
  if (!text) {
    return false;
  }
  const std::string expected_source = normalized_path(source_dir);
  const std::string expected_build = normalized_path(build_dir);
  std::size_t start = 0;
  while (start < text->size()) {
    const std::size_t end = text->find('\n', start);
    std::string_view line =
        std::string_view(*text).substr(start, end == std::string::npos ? end : end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    constexpr std::string_view home = "CMAKE_HOME_DIRECTORY:INTERNAL=";
    constexpr std::string_view cache_dir = "CMAKE_CACHEFILE_DIR:INTERNAL=";
    if (line.starts_with(home) &&
        !same_path(normalized_path(fs::path(line.substr(home.size()))), expected_source)) {
      return true;
    }
    if (line.starts_with(cache_dir) &&
        !same_path(normalized_path(fs::path(line.substr(cache_dir.size()))), expected_build)) {
      return true;
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return false;
}

// The CMAKE_TOOLCHAIN_FILE that CMakeCache.txt in `build_dir` holds, when it is not `expected`.
// A project that sets the variable before project() makes newer CMake rewrite its cache around
// the project's file, without ever reaching the check in mud-targets.cmake.
std::optional<std::string> foreign_toolchain(const fs::path& build_dir, const fs::path& expected) {
  const auto text = read_file(build_dir / "CMakeCache.txt");
  if (!text) {
    return std::nullopt;
  }
  constexpr std::string_view name = "CMAKE_TOOLCHAIN_FILE:";
  std::size_t start = 0;
  while (start < text->size()) {
    const std::size_t end = text->find('\n', start);
    std::string_view line =
        std::string_view(*text).substr(start, end == std::string::npos ? end : end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (const std::size_t equals = line.find('='); line.starts_with(name) && equals != line.npos) {
      const std::string value(line.substr(equals + 1));
      std::error_code error;
      const fs::path actual = fs::weakly_canonical(fs::path(value), error);
      const fs::path wanted = fs::weakly_canonical(expected, error);
      return actual == wanted ? std::nullopt : std::optional<std::string>(value);
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return std::nullopt;
}

std::set<std::string> option_names(const std::map<std::string, OptionValue>& options) {
  std::set<std::string> names;
  for (const auto& [name, value] : options) {
    names.insert(name);
  }
  return names;
}

// The running program as a file: its path, size and modification time. What mud generates (the
// hook, the generated files, the toolchain file) is decided by the program, and a rebuilt mud
// keeps its version; a stat is what the fast path can afford on every build, and whether the
// output changed is then the configure stamp's to decide.
std::string program_identity() {
  auto program = current_executable();
  if (!program) {
    return "unknown program";
  }
  std::error_code error;
  const auto size = fs::file_size(*program, error);
  const auto time = fs::last_write_time(*program, error);
  if (error) {
    return "unknown program";
  }
  return program->string() + '\n' + std::to_string(size) + '\n' +
         std::to_string(
             std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
}

// The user's variables, a "NAME=value" line for each that is set, which CMake reads only when it
// makes a build folder's cache: an open build starts a folder afresh for them as for CC and CXX.
std::string first_configure_environment() {
  std::string text;
  for (const char* name :
       {"CC", "CXX", "CFLAGS", "CXXFLAGS", "OBJCFLAGS", "OBJCXXFLAGS", "ASMFLAGS", "FFLAGS",
        "CUDAFLAGS", "RCFLAGS", "LDFLAGS", "SDKROOT", "MACOSX_DEPLOYMENT_TARGET",
        "CMAKE_OSX_ARCHITECTURES", "CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER"}) {
    if (const auto value = get_env(name); value && !value->empty()) {
      text += std::string(name) + "=" + *value + "\n";
    }
  }
  return text;
}

// The same for the variables whose new value has the project configured again: those that say
// where the machine's packages are, when the build takes any from it, and those of [cmake]
// environment.
std::string configure_environment(const Manifest& manifest) {
  std::string text;
  const bool installed = std::ranges::any_of(
      manifest.unbuilt, [](const Unbuilt& library) { return library.path.empty(); });
  if (!manifest.from_machine.empty() || !manifest.variables_from_machine.empty() ||
      !manifest.pkg_config_from_machine.empty() || installed) {
    for (const std::string& name : machine_environment_names(inherited_environment())) {
      // Folders of the shell and of temporary files, which change from one terminal to the next
      // (TEMPDIR with each nix-shell).
      if (const auto value = get_env(name);
          value && name != "TMPDIR" && name != "TEMPDIR" && !name.ends_with("ZDOTDIR")) {
        text += name + "=" + *value + "\n";
      }
    }
  }
  for (const std::string& name : manifest.environment) {
    text += "environment " + name + "=" + get_env(name).value_or("") + "\n";
  }
  for (const Unbuilt& library : manifest.unbuilt) {
    if (library.path.starts_with("$env{")) {
      text += "folder of " + library.name + "=" + expand_env_path(library.path).text + "\n";
    }
  }
  return text;
}

// The hash of everything the generated files depend on (generated-cmake.md, "Regeneration").
// Beyond the contract's list: the discovered paths include the library's public include
// directories, so that a new include/ folder is noticed like a new source file, CC and CXX
// are in it, because they choose the compiler the toolchain file names, the project root
// is in it, so that moving or renaming the folder triggers a fresh configure, and so is mud's
// home folder, which holds the store the dependencies come from.
std::string input_hash(const BuildOptions& options, const Project& project, const Tools& tools) {
  const Package& package = project.package;
  std::string input;
  const auto add = [&](std::string_view field) {
    input += std::to_string(field.size()) + ':';
    input += field;
  };
  add(read_file(options.project_root / names::manifest).value_or(""));
  add(read_file(options.project_root / names::lockfile).value_or(""));
  add(read_file(options.project_root / names::project_dir / names::lockfile).value_or(""));
  if (options.pure) {
    add(read_file(options.project_root / names::pure_manifest).value_or(""));
    add(read_file(lockfile_of(options)).value_or(""));
  }
  const auto add_target = [&](const Target& target) {
    add(target.cmake_name);
    for (const auto* paths : {&target.sources, &target.public_includes}) {
      add(std::to_string(paths->size()));
      for (const std::string& path : *paths) {
        add(path);
      }
    }
  };
  const auto add_package = [&](const Package& one) {
    if (one.library) {
      add_target(*one.library);
    }
    std::for_each(one.executables.begin(), one.executables.end(), add_target);
    std::for_each(one.tests.begin(), one.tests.end(), add_target);
    add(one.script ? "script" : "");
    add(read_from_files(one));
  };
  if (project.workspace) {
    // Every member, whichever are selected: they are configured together.
    for (std::size_t i = 0; i < project.members.size(); ++i) {
      const std::string& dir = project.workspace->members[i].dir;
      add(dir);
      add(read_file(member_folder(options.project_root, dir) / names::manifest).value_or(""));
      add_package(project.members[i]);
      if (options.install) {
        add(install_inputs(project.members[i], member_folder(options.project_root, dir)));
      }
    }
  } else {
    add_package(package);
    if (options.install && !is_wrapped(package)) {
      add(install_inputs(package, options.project_root));
    }
  }
  add(to_string(options.profile));
  if (options.toolchain) {
    add(*options.toolchain);
  }
  add(MUD_VERSION);
  add(program_identity());
  add(get_env("CC").value_or(""));
  add(get_env("CXX").value_or(""));
  add(get_env("DEVELOPER_DIR").value_or("")); // whose compiler and SDK xcrun gives on macOS
  add(get_env(names::env_registry).value_or(""));
  // The index: a changed entry can change the graph or what is linked. A folder that cannot be
  // read gives a hash no build has, so the slow path runs and reports it.
  const auto index = load_index_digest();
  add(index ? *index : "unreadable index: " + index.error().message);
  add(tools.cmake.string());
  add(tools.cmake_version);
  add(tools.ninja.string());
  add(tools.python.string());
  // The store the dependencies come from.
  add(home_dir().value_or(fs::path()).string());
  add(normalized_path(options.project_root));
  // The machine, as far as the build may take something from it.
  if (is_open(package.manifest)) {
    add(first_configure_environment());
  }
  if (const std::string text = configure_environment(package.manifest); !text.empty()) {
    add(text);
  }
  // Wrapped mode: the checks of wrapped.md run again whenever the top-level CMakeLists.txt
  // changes. Native mode adds nothing, so its hash is what it was.
  if (is_wrapped(package)) {
    add("wrapped");
    add(read_file(options.project_root / *package.manifest.root).value_or(""));
  }
  return sha256_hex(input);
}

// What mud.toml leaves to the machine, a line for each entry of from-machine and its kin, and for
// each library that mud does not build, with all that says how it is found.
std::vector<std::string> left_to_machine(const Manifest& manifest,
                                         const std::vector<UnbuiltLink>& unbuilt) {
  std::vector<std::string> lines;
  for (const UnbuiltLink& library : unbuilt) {
    std::string line = "library " + library.name + " " + library.folder.generic_string();
    for (const auto* names : {&library.finds, &library.components, &library.targets, &library.modules,
                              &library.libraries, &library.include, &library.files}) {
      line += ";";
      for (const std::string& name : *names) {
        line += " " + name;
      }
    }
    for (const auto& [name, value] : library.find_variables) {
      line += "; " + name + "=" + value;
    }
    lines.push_back(std::move(line));
  }
  for (const auto& [kind, list] : {std::pair{"machine ", &manifest.from_machine},
                                   std::pair{"machine variable ", &manifest.variables_from_machine},
                                   std::pair{"machine module ", &manifest.pkg_config_from_machine}}) {
    for (const std::string& name : *list) {
      lines.push_back(kind + name);
    }
  }
  // Not what this build leaves out: that is found nowhere, so what a pattern let the machine answer
  // for it before is not to stay in the cache, nor the other way round.
  for (const Dependency& dep : manifest.left_out) {
    for (std::string& line : lines) {
      line += " but " + dep.name;
    }
  }
  return lines;
}

std::vector<std::string> path_texts(const std::vector<fs::path>& paths) {
  std::vector<std::string> texts;
  for (const fs::path& path : paths) {
    texts.push_back(path.string());
  }
  return texts;
}

// The DLLs of the graph's shared libraries.
std::vector<std::string> dlls_of(const Graph& graph) {
  std::vector<std::string> dlls;
  for (const ResolvedPackage& package : graph.packages) {
    for (const fs::path& library : package.shared) {
      if (same_path(library.extension().string(), ".dll")) {
        dlls.push_back(library.string());
      }
    }
  }
  for (const UnbuiltLink& library : graph.unbuilt) {
    for (const std::string& file : library.files) {
      if (same_path(fs::path(file).extension().string(), ".dll")) {
        dlls.push_back((library.folder / fs::path(file)).string());
      }
    }
  }
  return dlls;
}

// Copies `dlls` into each folder of `build_dir` that holds a program of the build: Windows looks for
// them there, also when the program is started by hand (interception.md, "Shared libraries"). All of
// them, since one may be loaded while the program runs, which nothing in the build says.
Result<void> place_dlls(const Package& package, const fs::path& build_dir,
                        const std::vector<std::string>& dlls) {
  if (dlls.empty()) {
    return {};
  }
  std::set<fs::path> folders = {build_dir / "bin"}; // where every program of a mud.toml is
  if (is_wrapped(package)) {
    auto programs = wrapped::executables(build_dir);
    if (!programs) {
      return std::unexpected(programs.error());
    }
    folders.clear();
    for (const wrapped::Executable& program : *programs) {
      folders.insert(program.file.parent_path());
    }
  }
  for (const fs::path& folder : folders) {
    std::error_code error;
    if (!fs::is_directory(folder, error)) {
      continue; // its programs are not built yet
    }
    for (const fs::path dll : dlls) {
      const fs::path copy = folder / dll.filename();
      const auto time = fs::last_write_time(dll, error);
      std::error_code none;
      if (!error && fs::file_size(copy, none) == fs::file_size(dll, error) && !none &&
          fs::last_write_time(copy, none) == time) {
        continue;
      }
      if (!error) {
        fs::copy_file(dll, copy, fs::copy_options::overwrite_existing, error);
      }
      if (!error) {
        fs::last_write_time(copy, time, error);
      }
      if (error) {
        return fail("cannot copy " + dll.string() + " to " + copy.string() + ": " +
                        os_message(error),
                    "a program that uses it may still be running");
      }
    }
  }
  return {};
}

// The packages of the build: the project, or every member of the workspace.
std::vector<PackageFolder> package_folders(const Project& project, const fs::path& root) {
  if (!project.workspace) return {{&project.package, root}};
  std::vector<PackageFolder> out;
  for (std::size_t i = 0; i < project.members.size(); ++i) {
    out.push_back({&project.members[i], member_folder(root, project.workspace->members[i].dir)});
  }
  return out;
}

// The whole environment of a CMake process for the project (toolchain.md, "Build
// environment"): the build environment, what a nested CMake needs to configure as the project's
// does, PKG_CONFIG_LIBDIR for the graph's .pc folders, and the offline variables that keep
// project configures and reconfigures off the network. Of an open build the user's, with the
// store's folders first: `prefixes`, those of the graph, on CMAKE_PREFIX_PATH, because in the
// cache they would take the place of the default a project gives that variable.
Result<std::map<std::string, std::string>>
cmake_environment(const Compiler& compiler, const std::vector<std::string>& pkgconfig_dirs,
                  const std::vector<std::string>& prefixes, const fs::path& toolchain,
                  const Tools& tools, const Manifest& manifest) {
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  auto hook_env = hook_environment(*home, {pkgconfig_dirs.begin(), pkgconfig_dirs.end()},
                                   !compiler.target || !compiler.target->foreign);
  if (!hook_env) {
    return std::unexpected(hook_env.error());
  }
  const auto search_path = [](const std::vector<std::string>& dirs) {
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::string path;
    for (const std::string& dir : dirs) {
      path += dir + separator;
    }
    return path;
  };
  if (is_open(manifest)) {
    // The user's own, with the store's .pc folders first where the build has some.
    std::map<std::string, std::string> open = open_environment(compiler, tools);
    const auto put_first = [&](const char* variable, const std::vector<std::string>& dirs) {
      open[variable] = search_path(dirs) + open[variable];
    };
    if (!prefixes.empty()) {
      put_first("CMAKE_PREFIX_PATH", prefixes);
    }
    if (!pkgconfig_dirs.empty()) {
      put_first("PKG_CONFIG_PATH", pkgconfig_dirs);
    }
    if (!pkgconfig_dirs.empty() ||
        std::ranges::any_of(manifest.unbuilt, [](const Unbuilt& library) {
          return !library.pkg_config.empty();
        })) {
      // A machine without a pkg-config: mud's reads those folders, and the user's PKG_CONFIG_PATH.
      if (open["PKG_CONFIG"].empty() && machine_pkg_config_program(open).empty()) {
        auto own = own_pkg_config(*home);
        if (!own) {
          return std::unexpected(own.error());
        }
        open["PKG_CONFIG"] = pkg_config_value(*own);
      }
    }
    return open;
  }
  std::map<std::string, std::string> env = build_environment(compiler);
  add_user_programs(env);
  for (const auto& [name, value] : nested_cmake_environment(toolchain, tools.ninja)) {
    env[name] = value;
  }
  for (const auto& [name, value] : *hook_env) {
    env[name] = value;
  }
  // FindPkgConfig puts the .pc folders of CMAKE_PREFIX_PATH, the store's own, before those of
  // PKG_CONFIG_LIBDIR, but after these: the files mud writes in their place come first.
  if (!pkgconfig_dirs.empty()) {
    env["PKG_CONFIG_PATH"] = search_path(pkgconfig_dirs);
  }
  // The same where the build environment reaches no pkg-config (on Windows it reaches those of
  // the user's program folders).
  if (!pkgconfig_dirs.empty() && !env.contains("PKG_CONFIG")) {
    const auto folders = env.find(std::string(names::env_program_path));
    if (machine_pkg_config_program(env).empty() &&
        (folders == env.end() || machine_pkg_config_program({{"PATH", folders->second}}).empty())) {
      auto own = own_pkg_config(*home);
      if (!own) {
        return std::unexpected(own.error());
      }
      env["PKG_CONFIG"] = pkg_config_value(*own);
    }
  }
  // A project that keeps its own toolchain file keeps the package manager behind it, which
  // fetches what it provides during the configure (vcpkg's manifest mode): no offline variables
  // for its configure and build (docs/adopting.md).
  if (!manifest.toolchain) {
    for (const auto& [name, value] : offline_environment(*home)) {
      env[name] = value;
    }
  }
  if (compiler.target) {
    for (const auto& [name, value] : compiler.target->environment) {
      env[name] = value;
    }
  }
  // What `[cmake] environment` names, as the user has it (wrapped.md, "Adoption").
  for (const std::string& name : manifest.environment) {
    if (const auto value = get_env(name)) {
      env[name] = *value;
    }
  }
  return env;
}

// In an open build of host programs, CMake must not read the toolchain file of the build that runs
// them, which the user's environment may name.
void leave_out_toolchain(std::map<std::string, std::string>& env, const BuildOptions& options,
                         const Manifest& manifest) {
  if (is_open(manifest) && !options.host_programs.empty()) {
    env.erase("CMAKE_TOOLCHAIN_FILE");
  }
}

// The project's configure under adoption (interception.md, "Left to the machine"): what the
// hook leaves to the machine, with the user's search variables for those lookups, and the
// pkg-config modules of `pkg-config-from-machine`, whose folder is appended to `pkgconfig_dirs`.
Result<void> add_machine(HookState& hook, std::vector<std::string>& pkgconfig_dirs,
                         const fs::path& project_root, const Manifest& manifest,
                         const Graph& graph) {
  // A prebuilt shared library is found where it is, as one of the store is.
  for (const UnbuiltLink& library : graph.unbuilt) {
    for (const std::string& file : library.files) {
      const std::string name = fs::path(file).filename().string();
      if (name.ends_with(".so") || name.find(".so.") != std::string::npos ||
          name.ends_with(".dylib") || name.ends_with(".framework")) {
        hook.run_paths.push_back((library.folder / fs::path(file)).parent_path());
      }
    }
  }
  if (is_open(manifest)) {
    // Nothing the project finds is refused, so nothing has to be put back. What the platform is
    // stays known: a store library made against it is no mixture (interception.md).
    hook.open = true;
    return {};
  }
  // The lookups that mud-deps.cmake makes are left to the machine as those are that the lists name.
  hook.machine = manifest.from_machine;
  hook.machine_variables = manifest.variables_from_machine;
  std::vector<std::string> modules_wanted = manifest.pkg_config_from_machine;
  for (const UnbuiltLink& library : graph.unbuilt) {
    hook.machine.insert(hook.machine.end(), library.finds.begin(), library.finds.end());
    modules_wanted.insert(modules_wanted.end(), library.modules.begin(), library.modules.end());
    if (!library.libraries.empty()) {
      hook.machine_variables.push_back(std::string(machine_library_prefix) + "*");
    }
  }
  if (hook.machine.empty() && modules_wanted.empty() && hook.machine_variables.empty()) {
    return {};
  }
  // A name a dependency answers is the dependency's: listing it too is an error, found here for
  // the CMake names the index gives a dependency (manifest.md checks those mud.toml gives).
  const auto lowered = [](std::string text) {
    for (char& c : text) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
  };
  for (const auto* deps : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (const Dependency& dep : *deps) {
      const auto resolved = std::ranges::find(graph.packages, dep.name, &ResolvedPackage::name);
      if (resolved == graph.packages.end()) {
        continue;
      }
      std::vector<std::string> claims = resolved->settings.find;
      claims.push_back(dep.name);
      for (const std::string& entry : manifest.from_machine) {
        if (std::ranges::any_of(claims, [&](const std::string& claim) {
              return lowered(claim) == lowered(entry);
            })) {
          return fail(ticked(entry) + " is in both [cmake] from-machine and [" +
                          (deps == &manifest.dependencies ? "dependencies" : "dev-dependencies") +
                          "] (as " + ticked(dep.name) + ")",
                      "remove it from `from-machine`: the dependency answers it now", exit_usage);
        }
      }
    }
  }
  const std::map<std::string, std::string> user = inherited_environment();
  set_machine_environment(hook, user);
  hook.machine_pkg_config = machine_pkg_config_program(user);
  if (modules_wanted.empty()) {
    return {};
  }
  auto modules = machine_pkg_config(project_root / names::project_dir / "machine-pc",
                                    modules_wanted, user);
  if (!modules) {
    return std::unexpected(modules.error());
  }
  pkgconfig_dirs.push_back(modules->folder.string());
  // On Linux what those modules link and include under /usr is not refused by the hook's
  // find_library and find_path either.
  if (!hook.platform_roots.empty()) {
    hook.platform_libraries.insert(hook.platform_libraries.end(), modules->libraries.begin(),
                                   modules->libraries.end());
    hook.platform_headers.insert(hook.platform_headers.end(), modules->headers.begin(),
                                 modules->headers.end());
  }
  return {};
}

// Which file `path` is, by where its links lead, its size and its time; empty when it is gone. Not its
// content, as machine_identity: some of these are large, each build asks, and no build key has it.
std::string file_stamp(const fs::path& path) {
  std::error_code error;
  const fs::path real = fs::canonical(path, error);
  if (error) {
    return {};
  }
  std::string stamp = real.generic_string();
  if (fs::is_regular_file(real, error)) {
    stamp += " " + std::to_string(fs::file_size(real, error)) + " " +
             std::to_string(static_cast<long long>(fs::last_write_time(real, error).time_since_epoch().count()));
  }
  return stamp;
}

// The same for every file below `folder`.
std::string folder_stamp(const fs::path& folder) {
  std::string stamps;
  for (const std::string& file : list_files(folder)) {
    stamps += file + " " + file_stamp(folder / fs::path(file)) + "\n";
  }
  return sha256_hex(stamps);
}

// Whether each library that mud does not build, and that the last configure of `profile` found, is
// still what it was. A name that ends in `/` is a folder of headers.
bool found_unchanged(const State& state, const std::string& profile) {
  const auto found = state.found_unbuilt.find(profile);
  return found == state.found_unbuilt.end() ||
         std::ranges::all_of(found->second, [](const auto& file) {
           return (file.first.ends_with('/') ? folder_stamp(file.first) : file_stamp(file.first)) ==
                  file.second;
         });
}

// Reads the error file written by mud-targets.cmake when the toolchain or hook check fails, and
// failing that, recognises a cache that CMake rebuilt around another toolchain file.
std::optional<Error> read_wrapped_error(const fs::path& build_dir) {
  const auto report = read_file(build_dir / wrapped_error_file).value_or("");
  if (report.empty()) {
    // <work folder>/build/<profile> and <work folder>/toolchain/<profile>.cmake.
    const fs::path toolchain = build_dir.parent_path().parent_path() / "toolchain" /
                               (build_dir.filename().string() + ".cmake");
    if (const auto replaced = foreign_toolchain(build_dir, toolchain)) {
      return Error{"the project replaced mud's toolchain file with " + ticked(*replaced),
                   std::string(wrapped_toolchain_help), exit_usage};
    }
    return std::nullopt;
  }
  const std::size_t newline = report.find('\n');
  std::string message = report.substr(0, newline);
  if (!message.empty() && message.back() == '\r') {
    message.pop_back();
  }
  std::string help = newline == std::string::npos ? "" : report.substr(newline + 1);
  while (!help.empty() && (help.back() == '\n' || help.back() == '\r')) {
    help.pop_back();
  }
  return Error{std::move(message), std::move(help), exit_usage};
}

// The compile_commands.json of a build folder, out of the way while CMake configures it: CMake
// writes the file only when something compiles, and leaves an earlier one, with files that are
// gone, when nothing does. It is put back unless the configure went through.
class OldCompileCommands {
public:
  explicit OldCompileCommands(const fs::path& build_dir)
      : file_(build_dir / compile_commands),
        aside_(build_dir / (std::string(compile_commands) + ".old")) {
    std::error_code ignored;
    fs::rename(file_, aside_, ignored);
  }
  ~OldCompileCommands() {
    std::error_code ignored;
    if (configured_ || fs::exists(file_, ignored)) {
      fs::remove(aside_, ignored);
    } else {
      fs::rename(aside_, file_, ignored);
    }
  }
  OldCompileCommands(const OldCompileCommands&) = delete;
  OldCompileCommands& operator=(const OldCompileCommands&) = delete;

  void configured() { configured_ = true; }

private:
  fs::path file_;
  fs::path aside_;
  bool configured_ = false;
};

// Copies compile_commands.json to the project root so editors follow the profile built last.
// Nothing is compiled when the build folder has none: a copy mud made earlier is then removed.
// Not without a mud.toml: a build writes nothing into someone's repository but .mud. Nor for a
// build of host programs: the file is that of the build that runs them.
Result<void> refresh_compile_commands(const BuildOptions& options, const fs::path& build_dir) {
  const fs::path& project_root = options.project_root;
  if (!has_manifest(project_root) || !options.host_programs.empty() || options.pure ||
      options.configure_only) {
    return {};
  }
  // The copy gets the time of the file it is of, and one with its size and time is not read again:
  // a large project's has megabytes, and every build comes here twice.
  std::error_code error;
  const fs::path from = build_dir / compile_commands;
  const fs::path to = project_root / compile_commands;
  const auto time = fs::last_write_time(from, error);
  if (!error && fs::last_write_time(to, error) == time && !error &&
      fs::file_size(from, error) == fs::file_size(to, error) && !error) {
    return {};
  }
  if (auto commands = read_file(from)) {
    auto copied = write_file_if_changed(to, *commands);
    if (!copied) {
      return std::unexpected(copied.error());
    }
    fs::last_write_time(to, time, error);
  } else if (const auto old = read_file(project_root / compile_commands);
             old && (old->find("/.mud/build/") != std::string::npos ||
                     old->find("/.mud/targets/") != std::string::npos)) { // each entry's `directory`
    std::error_code ignored;
    fs::remove(project_root / compile_commands, ignored);
  }
  return {};
}

// Adds the libraries that mud does not build to what is linked, after those of the store.
void link_unbuilt(std::vector<std::string>& targets, std::vector<std::string>& dev_targets,
                  const std::vector<UnbuiltLink>& libraries) {
  for (const UnbuiltLink& library : libraries) {
    (library.dev ? dev_targets : targets).push_back(machine_target(library.name));
  }
}

DependencyLinks dependency_links(const Graph& graph) {
  const LinkPlan plan = link_plan(graph);
  DependencyLinks links;
  for (const LinkPlan::Find& find : plan.finds) {
    links.finds.push_back(DependencyLinks::Find{find.name, find.module_mode, find.components});
  }
  links.targets = plan.targets;
  links.dev_targets = plan.dev_targets;
  links.unbuilt = graph.unbuilt;
  link_unbuilt(links.targets, links.dev_targets, graph.unbuilt);
  return links;
}

// What a member links of the members in `uses`: their libraries.
void link_members(std::vector<std::string>& targets, const std::vector<std::string>& uses) {
  for (const std::string& name : uses) {
    targets.push_back(name + "::" + name);
  }
}

std::vector<std::string> names_in(const std::vector<Dependency>& dependencies) {
  std::vector<std::string> names;
  for (const Dependency& dep : dependencies) {
    names.push_back(dep.name);
  }
  return names;
}

Generated generate_project(const Project& project, const Graph& graph,
                           const BuildOptions& options) {
  const std::string folder = work_folder(options);
  const ProfileName profile = options.profile;
  DependencyLinks links = dependency_links(graph);
  if (project.package.manifest.by_profile) {
    links.profile = to_string(profile);
  }
  const bool install = options.install && !is_wrapped(project.package);
  const std::string rules_dir = std::string(to_string(profile)) + "/"; // they name entries of the store
  if (!project.workspace) {
    Generated generated = generate(project.package, links, folder);
    if (install) {
      generated.files[rules_dir + install_file()] =
          install_text(project.package, install_data(project.package, options.project_root, graph,
                                                     nullptr, nullptr, {}, profile));
    }
    return generated;
  }
  std::vector<GeneratedMember> members;
  for (const std::size_t i : project.workspace->dependencies_first()) {
    const Member& member = project.workspace->members[i];
    GeneratedMember out{member.dir, project.members[i], {}, {}};
    link_members(out.targets, member.uses);
    link_members(out.dev_targets, member.dev_uses);
    const LinkPlan plan = link_plan(graph, names_in(member.manifest.dependencies),
                                    names_in(member.manifest.dev_dependencies));
    out.targets.insert(out.targets.end(), plan.targets.begin(), plan.targets.end());
    out.dev_targets.insert(out.dev_targets.end(), plan.dev_targets.begin(),
                           plan.dev_targets.end());
    std::vector<UnbuiltLink> own; // as this member's table says
    for (const Unbuilt& library : member.manifest.unbuilt) {
      if (library.used_here()) {
        own.push_back({library.name, library.dev});
      }
    }
    link_unbuilt(out.targets, out.dev_targets, own);
    members.push_back(std::move(out));
  }
  Generated generated = generate_workspace(members, links, folder);
  for (std::size_t i = 0; install && i < project.members.size(); ++i) {
    const Member& member = project.workspace->members[i];
    generated.files[rules_dir + install_file(member.manifest.name)] = install_text(
        project.members[i],
        install_data(project.members[i], member_folder(options.project_root, member.dir), graph,
                     &*project.workspace, &member, project.members, profile));
  }
  return generated;
}

// A member's library and a package of the store with one name would be one target.
Result<void> check_member_names(const Project& project, const Graph& graph) {
  for (const Package& member : project.members) {
    const std::string& name = member.manifest.name;
    if (!member.library || graph.find(name) == nullptr) {
      continue;
    }
    std::string by;
    for (const ResolvedPackage& package : graph.packages) {
      if (std::ranges::find(package.deps, name) != package.deps.end()) {
        by = package.name;
        break;
      }
    }
    return fail((by.empty() ? "the dependency graph" : ticked(by)) + " needs a package called " +
                    ticked(name) + ", which is also a member of this workspace",
                "the two would be one CMake target: rename the member");
  }
  return {};
}

// Wrapped mode: the folder of the project's own top-level CMakeLists.txt.
fs::path source_folder(const fs::path& project_root, const Package& package) {
  return (project_root / *package.manifest.root).parent_path();
}

// The system this program runs on.
constexpr Os this_os() {
#if defined(__APPLE__)
  return Os::macos;
#elif defined(_WIN32)
  return Os::windows;
#else
  return Os::linux_os;
#endif
}

// The names of the packages the lockfile pins for the project's FetchContent declarations.
std::set<std::string> declared_names(const fs::path& file) {
  std::set<std::string> names;
  if (const auto lockfile = load_lockfile_at(file)) {
    for (const LockedPackage& package : lockfile->packages) {
      if (package.declared) {
        names.insert(package.name);
      }
    }
  }
  return names;
}

// The names of the packages of the build.
std::set<std::string> dependency_names(const Graph& graph) {
  std::set<std::string> names;
  for (const ResolvedPackage& dep : graph.packages) {
    names.insert(dep.name);
  }
  return names;
}

// Explains a failed configure of a wrapped project from the hook's request log, when a required
// lookup caused it. With `plain_fetch`, FetchContent fetched what the project declares itself,
// and CMake's own output says how that failed. `errors` is what CMake printed.
std::optional<Error> diagnose_wrapped_configure(const Package& package, const Graph& graph,
                                                const fs::path& hook_dir, bool plain_fetch,
                                                std::string_view errors) {
  std::vector<Request> requests = configured_requests(hook_dir.parent_path());
  if (plain_fetch) {
    std::erase_if(requests, [](const Request& request) {
      return request.kind == Request::Kind::fetch_content;
    });
  }
  if (requests.empty()) {
    return std::nullopt;
  }
  add_reasons(requests, errors);
  auto index = load_index();
  if (!index) {
    return std::nullopt;
  }
  std::vector<NameSource> sources;
  for (const ResolvedPackage& dep : graph.packages) {
    NameSource source{dep.name, dep.settings.find, {}, dep.meta.version};
    if (!dep.pin.url.empty()) {
      source.urls.push_back(dep.pin.url);
    }
    sources.push_back(std::move(source));
  }
  std::map<std::string, Limits> left_out;
  for (const LeftOut& dep : graph.left_out) {
    NameSource source{dep.name, dep.find, {}};
    if (!dep.url.empty()) {
      source.urls.push_back(dep.url);
    }
    sources.push_back(std::move(source));
    left_out[dep.name] = dep.only;
  }
  auto names = make_name_map(*index, sources);
  if (!names) {
    names = make_name_map(*index, {});
  }
  if (!names) {
    return std::nullopt;
  }
  return wrapped::diagnose_configure_failure(package.manifest.name, requests, *names, this_os(),
                                             host_os_release(), left_out);
}

// What to say of a configure that failed after an optional lookup asked for a version that the store's
// copy does not satisfy: the project then went another way, and CMake's error is about that one.
std::string refused_version_help(const std::vector<Request>& requests, const Graph& graph) {
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::find_package || request.found || request.version.empty() ||
        request.answer != Request::Answer::store_rejected) {
      continue;
    }
    for (const ResolvedPackage& dep : graph.packages) {
      if (!dep.meta.version.empty() &&
          (dep.name == request.name ||
           std::ranges::find(dep.settings.find, request.name) != dep.settings.find.end())) {
        return "the project asks for " + ticked(request.name) + " " + request.version +
               ", which mud's " + dep.meta.version + " does not satisfy";
      }
    }
  }
  return {};
}

// The FetchContent declarations of the project that the last configure stopped at: requests
// with a declared source that no store entry answered (wrapped.md, "FetchContent
// declarations"). The hook let the configure go on past each of them, so all are here.
std::vector<Request> pending_declarations(const fs::path& hook_dir) {
  std::vector<Request> pending;
  auto requests = read_requests(hook_dir);
  if (!requests) {
    return pending;
  }
  for (Request& request : *requests) {
    if (request.kind == Request::Kind::fetch_content &&
        request.answer == Request::Answer::not_found && !request.url.empty()) {
      pending.push_back(std::move(request));
    }
  }
  return pending;
}

// "<file>:<line>" of the FetchContent_Declare of `request`, the file relative to the project
// root: looked for in the CMakeLists.txt of the directory that made the request, then in the
// project's other CMake files outside .mud/, .git/ and CMake build folders. Empty when none
// is found.
// Every FetchContent_Declare the project's own CMake files write, as written.
std::vector<Declaration> written_declarations_of(const fs::path& project_root) {
  std::vector<Declaration> out;
  for (const fs::path& file : project_cmake_files(project_root)) {
    if (auto text = read_file(file)) {
      for (Declaration& declaration : wrapped::written_declarations(*text)) {
        out.push_back(std::move(declaration));
      }
    }
  }
  return out;
}

std::string declaration_place(const fs::path& project_root, const Request& request) {
  const auto place = [&](const fs::path& file) -> std::optional<std::string> {
    auto text = read_file(file);
    if (!text) {
      return std::nullopt;
    }
    const auto line = wrapped::declaration_line(*text, request.name);
    if (!line) {
      return std::nullopt;
    }
    return file.lexically_relative(project_root).generic_string() + ":" +
           std::to_string(*line);
  };
  if (auto found = place(fs::path(request.from))) {
    return *found;
  }
  for (const fs::path& file : project_cmake_files(project_root)) {
    if (auto found = place(file)) {
      return *found;
    }
  }
  return {};
}

std::vector<Declaration> declarations_of(const fs::path& project_root,
                                         const std::vector<Request>& pending) {
  std::vector<Declaration> out;
  for (const Request& request : pending) {
    out.push_back(Declaration{request.name, request.url, request.git, request.ref, request.hash,
                              declaration_place(project_root, request), request.patch});
    out.back().subdir = request.subdir;
    out.back().submodules = request.submodules;
  }
  return out;
}

// The help for a declaration the project's configure asked for again after mud built it: a
// project that builds the declared source on its own (userver runs OpenSSL's `./config` in the
// fetched folder) takes an installed copy instead when its own lookup finds one, and the index's
// package is that copy.
std::string declined_declaration_help(const Declaration& declaration) {
  std::optional<std::string> package;
  if (auto index = load_index()) {
    if (auto names = make_name_map(*index, {})) {
      package = names->package_for_url(normalize_url(declaration.url), declaration.ref,
                                       declaration.name);
      if (!package) {
        std::string lower = declaration.name;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (const auto it = names->by_find.find(lower); it != names->by_find.end()) {
          package = it->second;
        }
      }
    }
  }
  if (package) {
    return "the index's " + ticked(*package) +
           " answers the project's own lookup of it instead: mud add " + *package;
  }
  return "add it to mud.toml with the settings it needs, which takes the place of the "
         "declaration";
}

// The packages of the store that a project of one package names, or that `selected`, members of a
// workspace, name and those of the members they use.
std::set<std::string> linked_names(const Project& project,
                                   const std::vector<std::string>& selected) {
  std::set<std::string> names;
  const auto add = [&](const std::vector<Dependency>& deps) {
    for (const Dependency& dep : deps) {
      names.insert(dep.name);
    }
  };
  if (selected.empty()) {
    add(project.package.manifest.dependencies);
    add(project.package.manifest.dev_dependencies);
    return names;
  }
  std::set<std::string> seen;
  std::vector<std::string> todo = selected;
  while (!todo.empty()) {
    const std::string name = std::move(todo.back());
    todo.pop_back();
    if (!seen.insert(name).second) {
      continue;
    }
    const Member& member = *project.workspace->find(name);
    add(member.manifest.dependencies);
    todo.insert(todo.end(), member.uses.begin(), member.uses.end());
    // The tests of a member that is only used are not built.
    if (std::ranges::find(selected, name) != selected.end()) {
      add(member.manifest.dev_dependencies);
      todo.insert(todo.end(), member.dev_uses.begin(), member.dev_uses.end());
    }
  }
  return names;
}

// The one of `left_out`, dependencies the build does not have, that a header or library is of: by
// the package the index has for it, by its own name, or by what the last build of another profile
// had in the store (`others`). Null when none is.
const Dependency* left_out_with(const std::vector<Dependency>& left_out, const MissingFile& file,
                                const std::optional<std::string>& package,
                                const std::vector<StoreLibrary>& others) {
  std::vector<std::string> names = candidates(file.name);
  if (const std::size_t slash = file.name.find_first_of("/\\"); slash != std::string::npos) {
    std::ranges::copy(candidates(file.name.substr(0, slash)), std::back_inserter(names));
  }
  const auto installed = [&](const Dependency& dep) {
    return std::ranges::any_of(others, [&](const StoreLibrary& library) {
      std::error_code error;
      return library.meta.name == dep.name &&
             (file.library ? library.stems.contains(file.name)
                           : fs::is_regular_file(library.prefix / "include" / file.name, error));
    });
  };
  // A header writes `_` where its library's name has a `-`.
  const auto dashed = [](std::string name) {
    std::ranges::replace(name, '_', '-');
    return name;
  };
  const auto named = [&](const Dependency& dep) {
    return std::ranges::any_of(
        names, [&](const std::string& name) { return dashed(name) == dashed(dep.name); });
  };
  for (const auto& test : {std::function<bool(const Dependency&)>(installed),
                           std::function<bool(const Dependency&)>(
                               [&](const Dependency& dep) { return package == dep.name; }),
                           std::function<bool(const Dependency&)>(named)}) {
    if (const auto found = std::ranges::find_if(left_out, test); found != left_out.end()) {
      return &*found;
    }
  }
  return nullptr;
}

// The prebuilt library the profile does not have whose folder holds the header `file`; else null.
const Unbuilt* prebuilt_left_out_with(const Manifest& manifest, const fs::path& project_root,
                                      const MissingFile& file) {
  for (const Unbuilt& library : manifest.unbuilt) {
    if (!library.left_out || library.path.empty() || file.library) {
      continue;
    }
    const fs::path folder = project_root / fs::path(expand_env_path(library.path).text);
    for (const std::string& include : library.include.value_or(std::vector<std::string>{"include"})) {
      std::error_code error;
      if (fs::is_regular_file(folder / fs::path(include) / file.name, error)) {
        return &library;
      }
    }
  }
  return nullptr;
}

// The help for a configure that failed with `output` where a dependency the build does not have
// is missed: `output` names a target of it, or the package an optional lookup did not find. Else
// empty.
std::string left_out_configure_help(const std::string& output, const std::vector<Request>& requests,
                                    const std::vector<LeftOut>& left_out) {
  const auto lowered = [](std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
  };
  const std::string said = lowered(output);
  const bool target = said.find("target was not found") != std::string::npos ||
                      said.find("no target \"") != std::string::npos;
  for (const LeftOut& dep : left_out) {
    std::vector<std::string> names = dep.find;
    names.push_back(dep.name);
    for (const std::string& name : names) {
      const std::string lower = lowered(name);
      const std::string limited = std::string(names::manifest) + " has " + ticked(dep.name) +
                                  " " + only_text(dep.only) + ": ";
      const std::string remove = "remove " + ticked(limiting_key(dep.only)) + " from its entry";
      if (target && said.find(lower + "::") != std::string::npos) {
        return limited + "use its targets inside `if(TARGET <name>)`, or " + remove;
      }
      if (said.find(lower) != std::string::npos &&
          std::ranges::any_of(requests, [&](const Request& request) {
            return request.kind == Request::Kind::find_package && !request.found &&
                   lowered(request.name) == lower;
          })) {
        return limited + "find_package(" + name + ") finds nothing here. Use it only when it is "
                         "found, or " + remove;
      }
    }
  }
  return {};
}

// For a source of another system: its first header that is missing is that system's. Else empty.
std::string other_system_help(std::string_view output) {
  constexpr std::array<std::string_view, 4> windows = {"windows.h", "winsock2.h", "ws2tcpip.h", "windowsx.h"};
  constexpr std::array<std::string_view, 6> unix = {"unistd.h", "sys/socket.h", "sys/utsname.h",
                                                    "pthread.h", "dlfcn.h",      "sys/mman.h"};
  const bool here = this_os() == Os::windows;
  for (const MissingFile& file : missing_files(output)) {
    const bool found = !file.library && (here ? std::ranges::find(unix, file.name) != unix.end()
                                              : std::ranges::any_of(windows, [&](std::string_view name) {
                                                  return std::ranges::equal(name, file.name, {}, {}, [](unsigned char c) {
                                                    return static_cast<char>(std::tolower(c));
                                                  });
                                                }));
    if (found) {
      return ticked(file.name) + " is a header of " + (here ? "other systems than Windows" : "Windows") +
             ": name a source file that is for " + (here ? "those" : "Windows") +
             " only in " + std::string(names::manifest) + ", as in `sources = [\"src/*_" +
             (here ? "posix" : "win32") + ".cpp\"]` under [lib." + (here ? "unix" : "windows") + "]";
    }
  }
  return {};
}

// The target whose source did not compile in `step`, by the object file that its first line names, with
// its package. No target when the line names none.
struct CompiledIn {
  PackageFolder package = {};
  const Target* target = nullptr;
};
CompiledIn compiled_in(const std::string& step, const Project& project, const fs::path& project_root) {
  const std::string line = " " + step.substr(0, step.find('\n'));
  for (const PackageFolder& one : package_folders(project, project_root)) {
    const std::string inside = one.folder.lexically_relative(project_root).generic_string();
    const std::string start = " " + (inside.empty() || inside == "." ? std::string() : inside + "/");
    std::vector<const Target*> targets;
    if (one.package->library) targets.push_back(&*one.package->library);
    for (const auto* list : {&one.package->executables, &one.package->tests}) {
      for (const Target& target : *list) targets.push_back(&target);
    }
    for (const Target* target : targets) {
      for (const std::string& source : target->sources) {
        if (line.find(start + source + ".o") != std::string::npos) return {one, target};
      }
    }
  }
  return {};
}

// For a header that a file of a native package includes and the project has: how it is written, or the
// folder to name in mud.toml. The same for one that a template would make, and for one of another
// member. Else empty.
std::string own_header_help(const std::string& output, const Project& project,
                            const fs::path& project_root) {
  for (const std::string& step : failed_steps(output)) {
    const CompiledIn from = compiled_in(step, project, project_root);
    if (from.target == nullptr) continue;
    for (const MissingFile& missing : missing_files(step)) {
      if (missing.library) continue;
      const std::string& name = missing.name;
      for (const PackageFolder& other : package_folders(project, project_root)) {
        if (other.package == from.package.package || !other.package->library) continue;
        for (const std::string& folder : other.package->library->public_includes) {
          if (std::error_code none; !fs::exists(other.folder / fs::path(folder) / fs::path(name), none)) continue;
          return ticked(name) + " belongs to the member " + ticked(other.package->manifest.name) + ": " +
                 std::string(names::tool) + " add " + other.package->manifest.name + " -p " +
                 from.package.package->manifest.name;
        }
      }
      std::string found; // the nearest to the top
      for (const std::string& file : list_files(from.package.folder)) {
        const bool is_it = file == name || file.ends_with("/" + name) || file == name + ".in" ||
                           file.ends_with("/" + name + ".in");
        if (is_it && (found.empty() || file.size() < found.size())) found = file;
      }
      if (found.empty()) continue;
      if (found.ends_with(".in")) {
        return ticked(found) + " is filled in when it is in `src/`, in an `include` folder or beside a "
                               "source file: move it there";
      }
      const std::string folder = found == name ? "." : found.substr(0, found.size() - name.size() - 1);
      // `#include "greet.hpp"` for include/hello/greet.hpp.
      std::vector<std::string> looked_in = from.target->public_includes;
      looked_in.insert(looked_in.end(), from.target->private_includes.begin(), from.target->private_includes.end());
      if (from.package.package->library) {
        const std::vector<std::string>& shared = from.package.package->library->public_includes;
        looked_in.insert(looked_in.end(), shared.begin(), shared.end());
      }
      for (const std::string& start : looked_in) {
        if (found.starts_with(start + "/")) {
          return ticked(found) + " is included as `<" + found.substr(start.size() + 1) + ">`";
        }
      }
      if (found.starts_with("src/")) return ticked(found) + " is included as `\"" + found.substr(4) + "\"`";
      const std::string setting = "include = [\"" + folder + "\"]`";
      return ticked(found) + " is in a folder where nothing looks for headers: in " +
             std::string(names::manifest) + ", " +
             (from.target->kind == TargetKind::library
                  ? "`private-" + setting + " under [lib] names it for your library"
                  : "`" + setting + " under " +
                        (from.target->kind == TargetKind::test ? "the [[test]]" : "the [[bin]]") +
                        " of `main = \"" + from.target->main + "\"` names it for that " +
                        (from.target->kind == TargetKind::test ? "test" : "program"));
    }
  }
  return {};
}

// The help for a build that failed: which library has a header or a library that a step in Ninja's
// `output` did not find, when that is none of the dependencies of the package the step is of. One
// that mud.toml has in other builds only; for a native package, one of the index too. Else empty.
std::string missing_dependency_help(const std::string& output, const Project& project,
                                    const fs::path& project_root, ProfileName profile) {
  if (missing_files(output).empty()) {
    return {};
  }
  const PackageNamer namer;
  std::vector<StoreLibrary> others;
  for (const std::string_view other : names::profiles) {
    if (other != to_string(profile) && project.package.manifest.by_profile) {
      std::ranges::move(store_libraries(project_root, fs::path(other)), std::back_inserter(others));
    }
  }
  for (const std::string& step : failed_steps(output)) {
    // The step of a member names files in its folder of the build; of one that does not, the
    // selected members are all that is known.
    std::vector<std::string> members = project.selected;
    if (project.workspace) {
      std::size_t first = std::string::npos;
      for (const Member& member : project.workspace->members) {
        const std::size_t at = step.find(member_part(member.manifest.name) + "/");
        if (at < first) {
          first = at;
          members = {member.manifest.name};
        }
      }
    }
    const std::set<std::string> dependencies = linked_names(project, members);
    for (const MissingFile& file : missing_files(step)) {
      const auto package = namer.package_for(file.name, file.library
                                                            ? MissingLookup::Kind::library
                                                            : MissingLookup::Kind::include_file);
      std::vector<Dependency> left_out = project.package.manifest.left_out;
      if (project.workspace) {
        left_out.clear();
        for (const Member& member : project.workspace->members) {
          if (members.empty() || std::ranges::find(members, member.manifest.name) != members.end()) {
            std::ranges::copy(member.manifest.left_out, std::back_inserter(left_out));
          }
        }
      }
      const auto elsewhere = [&](const std::string& name, const Limits& only) {
        return ticked(file.name) + " belongs to " + ticked(name) + ", which " +
               std::string(names::manifest) + " has " + only_text(only) + ": " +
               (file.library ? "link it only when its target is there"
                             : "put the code that needs it inside `#if __has_include(<" + file.name +
                                   ">)`") +
               ", or remove " + ticked(limiting_key(only)) + " from its entry";
      };
      if (const Dependency* out = left_out_with(left_out, file, package, others)) {
        return elsewhere(out->name, out->only);
      }
      if (const Unbuilt* out = prebuilt_left_out_with(project.package.manifest, project_root, file)) {
        return elsewhere(out->name, out->only);
      }
      if (package && !dependencies.contains(*package) && !is_wrapped(project.package)) {
        const auto lacks_it = [&](const std::string& one) {
          return std::ranges::contains(missing_files(one), file.name, &MissingFile::name);
        };
        const auto by_a_test = [&](const std::string& one) {
          const Target* target = compiled_in(one, project, project_root).target;
          return !lacks_it(one) || (target != nullptr && target->kind == TargetKind::test);
        };
        return ticked(file.name) + " belongs to " + ticked(*package) + ": " +
               std::string(names::tool) + " add " + *package +
               (std::ranges::all_of(failed_steps(output), by_a_test) ? " --dev" : "") +
               (!project.workspace     ? std::string()
                : members.size() == 1 ? " -p " + members.front()
                                      : " -p <member>");
      }
    }
  }
  return is_wrapped(project.package) ? std::string() : other_system_help(output);
}

// Windows: an error when another program holds a file that Ninja or CMake has to replace. CMake says
// nothing when it cannot replace build.ninja, and Ninja then has it configure again and again; of its
// own files Ninja says only that permission was denied.
Result<void> check_build_files(const fs::path& build_dir) {
  for (const char* name : {"build.ninja", ".ninja_log", ".ninja_deps"}) {
    if (auto free = check_not_held(build_dir / name); !free) {
      return free;
    }
  }
  return {};
}

// Runs Ninja in `build_dir`, as `cmake --build` would, on `targets` or on all there is to build, and
// shows what the user is to see of it. `title` is announced once there is something to do. What it
// printed is returned, for what a failure says it could not find.
Result<Captured> run_ninja(const Tools& tools, const fs::path& build_dir,
                           std::map<std::string, std::string> environment,
                           const BuildOptions& options,
                           const std::vector<std::string>& targets, const std::string& title) {
  if (auto free = check_build_files(build_dir); !free) {
    return std::unexpected(free.error());
  }
  Command command;
  command.program = tools.ninja;
  command.cwd = build_dir; // with -C Ninja would say that it goes there
  command.base_env = std::move(environment);
  if (options.jobs) {
    command.args = {"-j", std::to_string(*options.jobs)};
  } else if (const auto level = command.base_env->find("CMAKE_BUILD_PARALLEL_LEVEL");
             level != command.base_env->end() && !level->second.empty() &&
             level->second.find_first_not_of("0123456789") == std::string::npos) {
    command.args = {"-j", level->second}; // an open build has the user's variables
  }
  const bool verbose = verbosity() == Verbosity::verbose;
  if (verbose) {
    command.args.push_back("-v");
  }
  command.args.insert(command.args.end(), targets.begin(), targets.end());
  command.env["NINJA_STATUS"] = "[%f/%t] "; // the form BuildOutput reads
  detail(display(command));
  if (verbosity() == Verbosity::quiet) {
    auto captured = capture(command);
    project_files_changed();
    if (!captured) {
      return std::unexpected(captured.error());
    }
    if (captured->exit_code != 0) {
      print_tool_output(*captured);
    }
    return captured;
  }
  const bool terminal = terminal_columns().has_value();
  if (terminal && colour_allowed()) {
    command.env["CLICOLOR_FORCE"] = "1"; // Ninja keeps the colours it would show on a terminal
  }
  const std::string term = get_env("TERM").value_or("");
  if (terminal && !term.empty() && term != "dumb") {
    command.terminal = true;
    command.env["TERM"] = term;
  }
  command.share_stdin = true;
  BuildOutput output({terminal, verbose, false, options.project_root.generic_string(),
                      [&] { status(options.configure_only ? "Configuring" : "Building", title); }});
  command.on_output = [&](std::string_view text) { output.write(text); };
  // A first step that takes long is announced before Ninja says anything of it.
  std::mutex mutex;
  std::condition_variable ended;
  bool done = false;
  std::thread announcer([&] {
    std::unique_lock lock(mutex);
    if (!ended.wait_for(lock, std::chrono::milliseconds(300), [&] { return done; })) {
      output.start();
    }
  });
  auto captured = capture(command);
  project_files_changed();
  {
    const std::lock_guard lock(mutex);
    done = true;
  }
  ended.notify_one();
  announcer.join();
  output.finish();
  end_if_interrupted();
  if (captured) {
    captured->out = without_colour(captured->out);
  }
  return captured;
}

// What CMake printed, without the lines about the flags that mud, and not the user, gave it.
std::string without_flag_talk(std::string_view output) {
  std::string kept;
  while (!output.empty()) {
    const std::string_view line = output.substr(0, output.find('\n'));
    if (!line.starts_with("The --no-warn-unused-cli option is deprecated") &&
        !line.starts_with("Put cmake in trace mode") && !line.starts_with("Trace will be written to ")) {
      kept += line;
      kept += line.size() < output.size() ? "\n" : "";
    }
    output.remove_prefix(std::min(line.size() + 1, output.size()));
  }
  return kept;
}

// The error for a configure that stopped because the compiler cannot build the standard that
// mud.toml asks for, which CMake reports as `Target "bin_app" requires the language dialect
// "CXX26" ...` amid the rest of its output. Nothing when the output says something else, or
// names a standard that is not mud.toml's (one a build.cmake asked for).
std::optional<Error> missing_standard(std::string_view output, const Manifest& manifest,
                                      const Compiler& compiler, const Tools& tools) {
  constexpr std::string_view marker = "requires the language dialect \"";
  const std::size_t at = output.find(marker);
  if (at == std::string_view::npos) {
    return std::nullopt;
  }
  std::string_view dialect = output.substr(at + marker.size());
  dialect = dialect.substr(0, dialect.find('"'));
  const bool cxx = dialect.starts_with("CXX");
  const std::string number(dialect.substr(cxx ? 3 : 1));
  const std::optional<int> wanted = cxx ? std::optional<int>(manifest.cpp) : manifest.c;
  if ((!cxx && !dialect.starts_with('C')) || !wanted || number != std::to_string(*wanted)) {
    return std::nullopt;
  }
  const std::string key = cxx ? "cpp" : "c";
  const std::string language = (cxx ? "C++" : "C") + number;
  const std::string identity = cxx ? compiler.id + " " + compiler.version
                                   : compiler.c_id + " " + compiler.c_version;
  return Error{"`" + key + " = " + number + "` in " + std::string(names::manifest) +
                   " asks for " + language + ", which " + identity +
                   " cannot build (or CMake " + tools.cmake_version + " does not know how)",
               "lower `" + key + "` in " + std::string(names::manifest) + ", or set " +
                   (cxx ? "CXX" : "CC") + " to a compiler that has " + language};
}

// What a configure of the project stopped at that mud answers before the next one.
struct Unanswered {
  std::vector<Request> pending;      // FetchContent_MakeAvailable of a declared source
  std::vector<Declaration> populate; // FetchContent_Populate of one
  // Declared packages to build in the project's tree, each with why.
  std::map<std::string, std::string> in_tree;
  // An open build whose configure failed with mud's copies of declared libraries in it: why.
  std::string plain_fetch;

  bool any() const {
    return !pending.empty() || !populate.empty() || !in_tree.empty() || !plain_fetch.empty();
  }
};

// The compiler of a configured build folder, when it is not mud's `compiler` by its identity and
// version (by path it may be: macOS's /usr/bin/c++ runs the one mud names); else empty.
std::string other_compiler(const fs::path& build_dir, const Compiler& compiler) {
  std::error_code error;
  for (const std::string language : {"CXX", "C"}) {
    for (fs::directory_iterator it(build_dir / "CMakeFiles", error), end; !error && it != end;
         it.increment(error)) {
      const auto text = read_file(it->path() / ("CMake" + language + "Compiler.cmake"));
      if (!text) {
        continue;
      }
      const auto value = [&](const std::string& name) {
        const std::string head = "set(CMAKE_" + language + "_COMPILER" + name + " \"";
        const std::size_t at = text->find(head);
        const std::size_t start = at == std::string::npos ? text->size() : at + head.size();
        return text->substr(start, text->find('"', start) - start);
      };
      const std::string id = value("_ID");
      const std::string version = value("_VERSION");
      const bool cxx = language == "CXX";
      const std::string& own = cxx ? compiler.version : compiler.c_version;
      // CMake's version may have parts mud's leaves out ("21.0.0.21000401").
      if (id.empty() || (id == (cxx ? compiler.id : compiler.c_id) &&
                         (version.starts_with(own) || own.starts_with(version)))) {
        return {};
      }
      return value("");
    }
  }
  return {};
}

// The declared packages, answered from the store, whose targets a failed configure, printing
// `output`, changed as the project's own (a PRIVATE setting on `gtest`, install(TARGETS fmt)),
// which imported targets cannot take, or used one of that the store's build of the library does
// not have and its CMake makes (mimalloc's shared library, which the project switched on); each
// with why. Those are built in the project's tree, as FetchContent builds them (wrapped.md, "Built
// with the project"). `source_dir` is the configure's top-level folder, against which CMake
// prints the files of its errors, and `sources` the source folders of the packages.
std::map<std::string, std::string>
changed_declared_targets(const std::vector<wrapped::ImportedTargetChange>& changes,
                         const fs::path& lockfile_file, const fs::path& source_dir,
                         const fs::path& hook_dir, const std::map<std::string, fs::path>& sources) {
  std::map<std::string, std::string> out;
  if (changes.empty()) {
    return out;
  }
  const auto lockfile = load_lockfile_at(lockfile_file);
  const auto requests = read_requests(hook_dir);
  if (!lockfile || !requests) {
    return out;
  }
  const auto index = load_index();
  std::map<std::string, std::vector<std::string>> declared;
  for (const LockedPackage& package : lockfile->packages) {
    if (!package.declared || package.in_tree || !package.populate.empty()) {
      continue;
    }
    std::vector<std::string>& aliases = declared[package.name];
    if (const IndexEntry* entry = index ? index->find(package.name) : nullptr) {
      for (const auto& [alias, target] : entry->settings.aliases) {
        aliases.push_back(alias);
      }
    }
  }
  for (const wrapped::ImportedTargetChange& change : changes) {
    std::string target = change.target;
    if (target.empty()) {
      const fs::path file(change.file);
      if (const auto text = read_file(file.is_relative() ? source_dir / file : file)) {
        target = wrapped::first_argument(*text, change.line);
      }
    }
    if (target.empty()) {
      continue;
    }
    if (const auto owner = wrapped::declared_owner(target, *requests, declared);
        owner && !out.contains(*owner)) {
      out[*owner] = change.file + ":" + std::to_string(change.line) + " changes its target " +
                    ticked(target);
    }
    if (!change.absent) {
      continue;
    }
    for (const Request& request : *requests) {
      const auto source = sources.find(request.package);
      if (request.kind != Request::Kind::fetch_content ||
          request.answer != Request::Answer::store || !declared.contains(request.package) ||
          out.contains(request.package) || source == sources.end()) {
        continue;
      }
      if (std::ranges::any_of(project_cmake_files(source->second), [&](const fs::path& file) {
            return wrapped::makes_target(read_file(file).value_or(""), target);
          })) {
        out[request.package] = (change.file.empty()
                                    ? "the project links"
                                    : change.file + ":" + std::to_string(change.line) + " uses") +
                               " its target " + ticked(target) +
                               ", which it has only with the project's settings";
        break;
      }
    }
  }
  return out;
}

// The path below `folder` of the first file there whose path ends with `name` ("qsu/qsu.h" for
// "qsu.h"); empty when there is none.
std::string file_ending_with(const fs::path& folder, const std::string& name) {
  std::error_code error;
  for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end;
       it.increment(error)) {
    if (it->path().filename() == ".git") {
      it.disable_recursion_pending();
      continue;
    }
    const std::string path = it->path().lexically_relative(folder).generic_string();
    if (path == name || path.ends_with("/" + name)) {
      return path;
    }
  }
  return {};
}

// The declared packages, answered from the store, that install one of the headers `files` a failed
// build did not find in another folder than their own build has it in (QSimpleUpdater's
// include/QSimpleUpdater.h goes to include/QSimpleUpdater/); each with why. In the project's tree
// the header is where the project looks for it (wrapped.md, "Built with the project"). Without
// `sources`, the source folders of the packages, those that may be such.
std::map<std::string, std::string>
moved_header_packages(const std::vector<MissingFile>& files, const fs::path& lockfile_file,
                      const std::vector<std::string>& prefixes,
                      const std::optional<std::map<std::string, fs::path>>& sources) {
  std::map<std::string, std::string> out;
  if (std::ranges::all_of(files, &MissingFile::library)) {
    return out;
  }
  const auto lockfile = load_lockfile_at(lockfile_file);
  if (!lockfile) {
    return out;
  }
  for (const std::string& prefix : prefixes) {
    const auto meta = parse_meta(read_file(fs::path(prefix) / names::entry_meta).value_or(""));
    if (!meta || std::ranges::none_of(lockfile->packages, [&](const LockedPackage& package) {
          return package.name == meta->name && package.declared && !package.in_tree &&
                 package.populate.empty();
        })) {
      continue;
    }
    for (const MissingFile& file : files) {
      const std::string installed =
          file.library ? std::string()
                       : file_ending_with(fs::path(prefix) / "include", file.name);
      if (installed.empty() || out.contains(meta->name)) {
        continue;
      }
      if (sources) {
        const auto source = sources->find(meta->name);
        if (source == sources->end() || !file_ending_with(source->second, installed).empty() ||
            file_ending_with(source->second, file.name).empty()) {
          continue;
        }
      }
      out[meta->name] = "it installs " + ticked(file.name) + " in another folder than its own "
                        "build has it in";
    }
  }
  return out;
}

std::map<std::string, fs::path> source_folders(const Graph& graph) {
  std::map<std::string, fs::path> out;
  for (const ResolvedPackage& package : graph.packages) {
    out.emplace(package.name, package.source_dir);
  }
  return out;
}

// The names of [dependencies] and [dev-dependencies].
std::set<std::string> dependency_names(const Manifest& manifest) {
  std::set<std::string> names;
  for (const auto* list : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (const Dependency& dep : *list) {
      names.insert(dep.name);
    }
  }
  return names;
}

// The packages of the store that `graph` holds, for `way_back`.
std::vector<StorePackage> store_packages(const Graph& graph) {
  std::vector<StorePackage> packages;
  for (const ResolvedPackage& dep : graph.packages) {
    if (dep.in_tree) {
      continue;
    }
    StorePackage package{dep.name, dep.prefix, {}, dep.meta.static_only};
    for (const auto& [name, key] : dep.meta.deps) {
      package.deps.push_back(name);
    }
    packages.push_back(std::move(package));
  }
  return packages;
}

// Whether `text`, what CMake wrote to stderr, has messages and none that is not in `shown`: no
// line of them is new. What it writes before the first is about its command line (a deprecated
// option), which only mud's own configure has.
bool says_only(std::string_view text, std::string_view shown) {
  if (!text.starts_with("CMake ")) {
    const std::size_t first = text.find("\nCMake ");
    text.remove_prefix(first == std::string_view::npos ? text.size() : first + 1);
  }
  const auto lines = [](std::string_view all) {
    std::set<std::string> out;
    std::istringstream in{std::string(all)};
    for (std::string line; std::getline(in, line);) {
      line.erase(line.find_last_not_of(" \t\r") + 1);
      if (!line.empty()) out.insert(std::move(line));
    }
    return out;
  };
  const std::set<std::string> said = lines(text);
  return !said.empty() && std::ranges::includes(lines(shown), said);
}

// What the steps of regenerate() share, for one configure: made once, and each step adds what it
// finds.
struct ConfigureJob {
  const BuildOptions& options;
  const Project& project;
  const Tools& tools;
  const Compiler& compiler;
  const Graph& graph;
  const std::string& hash;
  State state; // as it will be written
  Unanswered& unanswered;
  const std::string& shown;

  const std::string profile_name{to_string(options.profile)};
  const fs::path dir = work_dir(options);
  const fs::path build_dir = dir / "build" / profile_name;
  const fs::path toolchain_path = dir / "toolchain" / (profile_name + ".cmake");
  const fs::path state_path = dir / "state.json";
  const fs::path hook_dir = build_dir / names::project_hook_dir;

  Profile profile = {};
  bool wrapped = false;
  bool open = false;
  bool plain_fetch = false; // the declared libraries are left to FetchContent
  fs::path chained = {};    // the project's own toolchain file
  std::string toolchain = {};
  Generated generated = {};
  std::vector<fs::path> searched_first = {};
  fs::path home = {};
  fs::path hook_file = {};
  std::vector<std::string> graph_prefixes = {};
  std::vector<std::string> host_prefixes = {};
  std::vector<std::string> graph_pkgconfig = {};
  HookState hook = {};
  HookState platform = {};
  std::map<std::string, std::string> env = {};
  std::string modules_stamp = {};
  fs::path project_include = {};
  std::string first_text = {}; // of `project_include`, when that is a file of this profile's own
  std::vector<std::string> dlls = {};
  fs::path source_dir = {};
  Command configure = {};
  std::size_t unset_pos = 0; // in its arguments: where those go that unset an option
  std::vector<wrapped::BeforeProject> not_found = {};
  std::vector<std::string> not_found_names = {}; // those of `not_found` that were switched off
  std::set<std::string> current_options = {};
  std::set<std::string> populated = {}; // the names FetchContent_Populate is called with
  std::vector<std::string> populated_packages = {};
  std::string root_path = {};
  std::vector<std::string> machine_lists = {};
  std::string stamp = {};
  std::vector<std::string> removed_options = {};
  bool reset_build = false; // the build directory is started afresh
  bool stale_cache = false; // its cache is
  bool needs_configure = false;
  // For the runs of CMake.
  fs::path trace_file = {};
  std::vector<fs::path> traced = {};
  bool verbose = false;
  // Downloads the configure makes itself that mud gives it (interception.md, "Downloads
  // during a configure"): each one found makes one more configure.
  std::vector<Download> given = {};
};

// What one run of CMake gave.
struct ConfigureRun {
  Captured result;
  int exit_code = 0;
  std::optional<Captured> captured; // what is still to be shown of it
};

// The steps of regenerate(), in their order; what each does is said there. One that gives true has
// ended it: there is something to answer first.
Result<void> describe_build_dir(ConfigureJob& job);
Result<void> prepare_hook(ConfigureJob& job);
Result<void> write_pc_modules(ConfigureJob& job);
void choose_include(ConfigureJob& job);
void start_command(ConfigureJob& job);
Result<void> switch_off_lookups(ConfigureJob& job);
void finish_command(ConfigureJob& job);
void stamp_configure(ConfigureJob& job);
void judge_build_dir(ConfigureJob& job);
Result<void> forget_replaced(ConfigureJob& job);
Result<void> write_generated(ConfigureJob& job);
Result<bool> run_configure(ConfigureJob& job);
// Those of run_configure().
Result<void> start_configure(ConfigureJob& job);
void announce_configure(ConfigureJob& job);
Result<void> run_cmake(ConfigureJob& job, ConfigureRun& run);
std::vector<MissingLookup> show_missing(const ConfigureJob& job, const ConfigureRun& run,
                                        const Error* error);
Result<bool> answer_failed_configure(ConfigureJob& job, ConfigureRun& run);
Result<DownloadOutcome> give_downloads(ConfigureJob& job, ConfigureRun& run);
std::unexpected<Error> explain_failed_configure(ConfigureJob& job, ConfigureRun& run,
                                                DownloadOutcome& downloads);
// The last ones of regenerate().
bool lacks_plain_links(ConfigureJob& job);
Result<bool> check_compiler(ConfigureJob& job);
Result<void> record_configure(ConfigureJob& job);

// Writes the generated files and the toolchain file, and configures the build directory: each only
// when what is there differs from what is wanted. In these steps, each a function of its own, below
// in this order.
//
//  1. describe_build_dir: what it is configured for: the profile, the text of the toolchain file,
//     the generated files, the libraries whose folders are searched first.
//  2. prepare_hook: what the hook is told of the graph and of this machine, and the environment
//     of CMake.
//  3. write_pc_modules: the .pc files of the graph as CMake packages, for a project that asks
//     pkg-config.
//  4. choose_include: what CMake includes after the project's project().
//  5. start_command, switch_off_lookups, finish_command: the command, with the options it sets.
//  6. stamp_configure, judge_build_dir: whether the build directory was configured from these bytes
//     by this command; if not, whether its cache or all of it has to go.
//  7. forget_replaced: takes what is about to be replaced out of the state file, and removes it.
//  8. write_generated: the files of steps 1 and 4, and the hook's.
//  9. run_configure, when it has to be configured: start_configure, announce_configure, then
//     CMake until there is nothing more to give it. One run: run_cmake, answer_failed_configure
//     (stops for what the caller can answer, or at an error that says itself what is wrong),
//     give_downloads (runs it again when there are any), explain_failed_configure.
// 10. lacks_plain_links: whether the project links a declared library by a name it lacks.
// 11. check_compiler: whether it compiles with the compiler that its libraries were built with.
// 12. record_configure: the state file.
//
// Any step can end it with an error, which 7 leaves nothing behind for. Steps 9 to 11 can end it
// with success when they have put something in `unanswered`: FetchContent declarations of the
// project that the store does not answer yet, the FetchContent_Populate calls of declared content
// that no source was given to yet, the packages to build in the project's tree, or why it is to be
// tried without mud's copies. The caller answers them and comes back. `shown` is what a configure
// that Ninja ran just now, and that failed, has said already: one that fails for the same is not
// shown again.
Result<void> regenerate(const BuildOptions& options, const Project& project, const Tools& tools,
                        const Compiler& compiler, const Graph& graph, const std::string& hash,
                        State state, Unanswered& unanswered, const std::string& shown) {
  ConfigureJob job{options, project,          tools,      compiler, graph,
                   hash,    std::move(state), unanswered, shown};
  if (auto done = describe_build_dir(job); !done) {
    return done;
  }
  if (auto done = prepare_hook(job); !done) {
    return done;
  }
  if (auto done = write_pc_modules(job); !done) {
    return done;
  }
  choose_include(job);
  start_command(job);
  if (auto done = switch_off_lookups(job); !done) {
    return done;
  }
  finish_command(job);
  stamp_configure(job);
  judge_build_dir(job);
  if (auto done = forget_replaced(job); !done) {
    return done;
  }
  if (auto done = write_generated(job); !done) {
    return done;
  }
  if (job.needs_configure) {
    if (auto stopped = run_configure(job); !stopped) {
      return std::unexpected(stopped.error());
    } else if (*stopped) {
      return {};
    }
  }
  if (lacks_plain_links(job)) {
    return {};
  }
  if (auto stopped = check_compiler(job); !stopped) {
    return std::unexpected(stopped.error());
  } else if (*stopped) {
    return {};
  }
  return record_configure(job);
}

Result<void> describe_build_dir(ConfigureJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  const Compiler& compiler = job.compiler;
  const Graph& graph = job.graph;
  // The runtime mud.toml names, which a wrapped project may change for its own targets.
  job.profile = make_profile(compiler, job.tools, options.profile, package.manifest.cpp,
                             false, MsvcRuntime{package.manifest.msvc_static_runtime});
  // A wrapped project keeps the standard its own CMake chooses unless mud.toml names one.
  job.wrapped = is_wrapped(package);
  if (package.manifest.toolchain) {
    auto resolved = resolve_toolchain(options.project_root, *package.manifest.toolchain);
    if (!resolved) {
      return std::unexpected(resolved.error());
    }
    job.chained = std::move(*resolved);
  }
  // An open build has no toolchain file of mud's: the text only records what the build directory
  // is for, so that a change starts it afresh.
  job.open = is_open(package.manifest);
  job.plain_fetch = job.open && job.state.plain_fetch.contains(job.profile_name);
  const std::string first_environment = job.open ? first_configure_environment() : std::string();
  job.toolchain =
      job.open ? "# An open build uses no toolchain file of mud's.\n# " +
                     compiler.cxx.generic_string() + "\n# " + job.chained.generic_string() + "\n" +
                     (first_environment.empty() ? ""
                                                : "# " + sha256_hex(first_environment) + "\n") +
                     (compiler.target ? "# " + profile_key(job.profile) + "\n" : "")
               : toolchain_file(job.profile, !job.wrapped || package.manifest.cpp_set, job.chained,
                                wrapped_error_file);
  job.generated = generate_project(job.project, graph, options);
  // Whose folders the compiler and the linker search before the machine's: an isolated build has
  // the platform's (zlib in the macOS SDK), whose header would not be that of the library.
  if (job.wrapped) {
    for (const auto* deps : {&package.manifest.dependencies, &package.manifest.dev_dependencies}) {
      for (const Dependency& dep : *deps) {
        const ResolvedPackage* resolved = graph.find(dep.name);
        if (resolved != nullptr && !resolved->in_tree) {
          job.searched_first.push_back(resolved->prefix);
        }
      }
    }
  }
  return {};
}

Result<void> prepare_hook(ConfigureJob& job) {
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  const Compiler& compiler = job.compiler;
  const Graph& graph = job.graph;
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  job.home = std::move(*home);
  auto hook_file = install_hook(job.home);
  if (!hook_file) {
    return std::unexpected(hook_file.error());
  }
  job.hook_file = std::move(*hook_file);
  job.graph_prefixes = path_texts(prefixes(graph));
  for (const ResolvedPackage& dep : graph.packages) {
    if (!dep.host_prefix.empty()) {
      job.host_prefixes.push_back(dep.host_prefix.string());
    }
  }
  job.graph_pkgconfig = path_texts(pkgconfig_dirs(graph));
  auto hook = hook_state(graph, tools, compiler);
  if (!hook) {
    return std::unexpected(hook.error());
  }
  job.hook = std::move(*hook);
  job.platform = job.hook; // what an isolated build would judge finds by
  job.hook.observe = job.plain_fetch;
  if (auto machine = add_machine(job.hook, job.graph_pkgconfig, job.options.project_root,
                                 package.manifest, graph);
      !machine) {
    return machine;
  }
  auto env = cmake_environment(compiler, job.graph_pkgconfig, job.graph_prefixes,
                               job.toolchain_path, tools, package.manifest);
  if (!env) {
    return std::unexpected(env.error());
  }
  job.env = std::move(*env);
  return {};
}

Result<void> write_pc_modules(ConfigureJob& job) {
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  const Compiler& compiler = job.compiler;
  const Graph& graph = job.graph;
  const std::string& profile_name = job.profile_name;
  if (job.wrapped && !graph.packages.empty() &&
      std::ranges::any_of(project_cmake_files(job.options.project_root), [](const fs::path& file) {
        return asks_pkg_config(read_file(file).value_or(""));
      })) {
    const fs::path modules = job.dir / "pc" / profile_name;
    ModuleRequest request{modules,      tools.cmake, tools.ninja, job.hook_file,
                          job.platform, job.env,     {},          {},
                          {}};
    request.arguments = {"-DCMAKE_BUILD_TYPE=" + job.profile.build_type};
    request.inputs = compiler.cxx.generic_string() + '\n' + tools.cmake_version;
    if (job.open) {
      request.searched = job.searched_first;
    } else {
      const fs::path file = job.dir / "toolchain" / (profile_name + "-modules.cmake");
      const std::string text = toolchain_file(job.profile, false, {}, wrapped_error_file);
      if (auto written = write_file_if_changed(file, text); !written) {
        return std::unexpected(written.error());
      }
      request.arguments.push_back("-DCMAKE_TOOLCHAIN_FILE=" + file.generic_string());
      // The environment names the project's, which is not written yet: newer CMakes (4.5) take
      // that one for the compiler check inside this configure.
      for (const auto& [name, value] : nested_cmake_environment(file, tools.ninja)) {
        request.environment[name] = value;
      }
      request.inputs += '\n' + text;
    }
    auto made = write_modules(graph, request);
    if (!made) {
      return std::unexpected(made.error());
    }
    if (*made) {
      job.graph_pkgconfig.insert(job.graph_pkgconfig.begin(), modules.string());
      if (job.open) job.searched_first.push_back(modules); // its `lib`, for the names its files use
      job.modules_stamp = read_file(modules / "stamp.txt").value_or("");
      auto env = cmake_environment(compiler, job.graph_pkgconfig, job.graph_prefixes,
                                   job.toolchain_path, tools, package.manifest);
      if (!env) {
        return std::unexpected(env.error());
      }
      job.env = std::move(*env);
    }
  }
  return {};
}

void choose_include(ConfigureJob& job) {
  // What CMake includes after the project's project(): the generated file, or one of this profile's
  // own that includes it. Each profile has other builds of the libraries, and a shared file that
  // names them would configure the project again at every step from one profile to the other.
  job.project_include = job.dir / "gen" / wrapped_file;
  std::vector<fs::path> needed;
  for (const ResolvedPackage& dep : job.graph.packages) {
    if (!dep.in_tree &&
        std::ranges::find(job.searched_first, dep.prefix) == job.searched_first.end()) {
      needed.push_back(dep.prefix);
    }
  }
  job.first_text = job.wrapped ? search_first_text(job.searched_first, needed) : std::string();
  if (!job.first_text.empty()) {
    job.first_text += "\ninclude(\"${CMAKE_CURRENT_LIST_DIR}/../gen/" +
                      std::string(wrapped_file) + "\")\n";
    job.project_include = job.dir / "toolchain" / (job.profile_name + "-first.cmake");
  }
}

void start_command(ConfigureJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  const Graph& graph = job.graph;
  Command& configure = job.configure;
  configure.program = tools.cmake;
  job.dlls = dlls_of(graph);
  add_dll_folders(job.env, {job.dlls.begin(), job.dlls.end()}); // for what it tries to run
  leave_out_toolchain(job.env, options, package.manifest);
  configure.base_env = job.env;
  job.source_dir = job.wrapped ? source_folder(options.project_root, package) : job.dir / "gen";
  configure.args = {"-S", job.source_dir.generic_string(), "-B", job.build_dir.generic_string(),
                    "-G", "Ninja"};
  job.unset_pos = configure.args.size();
  // User options come first so mud's own arguments always take precedence as a second defence.
  for (const auto& [name, value] : package.manifest.cmake_options) {
    configure.args.push_back("-D" + name + "=" + option_text(value));
  }
  configure.args.push_back("-DCMAKE_MAKE_PROGRAM=" + tools.ninja.generic_string());
  if (!job.open || !job.chained.empty()) {
    configure.args.push_back("-DCMAKE_TOOLCHAIN_FILE=" +
                             (job.open ? job.chained : job.toolchain_path).generic_string());
  }
  configure.args.insert(configure.args.end(),
                        {"-DCMAKE_BUILD_TYPE=" + job.profile.build_type,
                         "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                         "-DMUD_PROFILE=" + job.profile_name});
  if (!job.wrapped) {
    configure.args.push_back(std::string("-DMUD_INSTALL=") + (options.install ? "ON" : "OFF"));
  }
  for (std::string& argument : hook_arguments(
           job.hook_file, job.hook_dir, job.open ? std::vector<fs::path>() : prefixes(graph))) {
    configure.args.push_back(std::move(argument));
  }
  if (!job.open && !tools.python.empty()) {
    // With '/': a project may write the path into CMake code it reads again, where a
    // backslash (C:\Users) starts an escape sequence.
    for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
      configure.args.push_back("-D" + std::string(name) + "=" + tools.python.generic_string());
    }
  }
  if (!job.open) {
    configure.args.push_back("-DCPM_USE_LOCAL_PACKAGES=ON");
    configure.args.push_back("-DFETCHCONTENT_FULLY_DISCONNECTED=ON");
  }
}

Result<void> switch_off_lookups(ConfigureJob& job) {
  const Package& package = job.project.package;
  // Optional lookups before project(), where nothing of mud's is loaded yet, are not found
  // (wrapped.md, "Checks before configuring"); the hook switches the variable off once it loads.
  if (job.wrapped && !job.open) {
    auto root_text = read_file(job.options.project_root / *package.manifest.root);
    if (!root_text) {
      return std::unexpected(root_text.error());
    }
    job.not_found = wrapped::not_found_before_project(wrapped::scan(*root_text),
                                                      tool_allowlist(!job.tools.python.empty()));
  }
  job.current_options = option_names(package.manifest.cmake_options);
  for (const wrapped::BeforeProject& lookup : job.not_found) {
    const std::string variable = "CMAKE_DISABLE_FIND_PACKAGE_" + lookup.package;
    // An option of mud.toml that sets the variable is the user's to keep, and a package the
    // project leaves to the machine is found there, as without mud (adopting.md).
    if (job.current_options.contains(variable) ||
        std::ranges::any_of(package.manifest.from_machine, [&](const std::string& pattern) {
          return machine_pattern_matches(pattern, lookup.package);
        })) {
      continue;
    }
    job.configure.args.push_back("-D" + variable + "=ON");
    job.current_options.insert(variable);
    job.not_found_names.push_back(lookup.package);
  }
  return {};
}

void finish_command(ConfigureJob& job) {
  const BuildOptions& options = job.options;
  const Graph& graph = job.graph;
  Command& configure = job.configure;
  for (const UnbuiltLink& library : graph.unbuilt) {
    if (!library.folder.empty()) {
      const std::string variable = prebuilt_variable(library.name);
      configure.args.push_back("-D" + variable + "=" + library.folder.generic_string());
      job.current_options.insert(variable);
    }
  }
  // Declared content the project populates gets the source mud fetched and pinned for it, as
  // CMake's own FETCHCONTENT_SOURCE_DIR_<NAME> (wrapped.md, "FetchContent declarations").
  for (const ResolvedPackage& dep : graph.packages) {
    const std::string variable = source_dir_variable(dep.populate);
    if (!dep.declared || dep.populate.empty() || job.current_options.contains(variable)) {
      continue;
    }
    configure.args.push_back("-D" + variable + "=" + dep.source_dir.generic_string());
    job.current_options.insert(variable);
    // And CPM.cmake's, which takes the folder where it populates without a declaration.
    const std::string cpm_variable = cpm_source_variable(dep.populate);
    if (!job.current_options.contains(cpm_variable)) {
      configure.args.push_back("-D" + cpm_variable + "=" + dep.source_dir.generic_string());
      job.current_options.insert(cpm_variable);
    }
    std::string name = dep.populate;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    job.populated.insert(std::move(name));
    job.populated_packages.push_back(dep.name);
  }
  if (job.wrapped && has_manifest(options.project_root)) {
    configure.args.push_back("-DCMAKE_PROJECT_INCLUDE=" + job.project_include.generic_string());
  }
  if (job.wrapped) {
    configure.args.push_back("-DCMAKE_POLICY_VERSION_MINIMUM=3.5");
  }
  job.root_path = normalized_path(options.project_root);
  // CMake puts the path of a source into the name of its object file, and on Windows links through
  // cmd.exe, which reads these two characters as its own: the names go into a file instead.
  if (this_os() == Os::windows && job.root_path.find_first_of("&^") != std::string::npos) {
    configure.args.push_back("-DCMAKE_NINJA_FORCE_RESPONSE_FILE=ON");
  }
  configure.args.push_back("--no-warn-unused-cli");
}

void stamp_configure(ConfigureJob& job) {
  const Package& package = job.project.package;
  // A build directory is up to date when it was configured from these bytes by this command.
  std::string configure_input =
      display(job.configure) + '\n' + job.tools.cmake_version + '\n' + job.toolchain;
  job.machine_lists = left_to_machine(package.manifest, job.graph.unbuilt);
  for (const std::string& line : job.machine_lists) {
    configure_input += line + '\n';
  }
  configure_input += configure_environment(package.manifest);
  for (const std::string& folder : job.graph_pkgconfig) {
    configure_input += "modules " + folder + '\n';
  }
  configure_input += job.modules_stamp + '\n' + job.first_text;
  for (const std::string& prefix : job.host_prefixes) {
    configure_input += "programs of " + prefix + '\n';
  }
  if (job.plain_fetch) {
    configure_input += "plain FetchContent\n";
  }
  for (const auto& [name, content] : job.generated.files) {
    configure_input += name + '\n' + content;
  }
  job.stamp = sha256_hex(configure_input);
}

void judge_build_dir(ConfigureJob& job) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  // CMake keeps the compiler a build directory was first configured with, whatever the
  // toolchain file says later. One made with another toolchain is therefore started afresh.
  const bool new_toolchain = read_file(job.toolchain_path).value_or(job.toolchain) != job.toolchain;
  std::error_code error;
  const bool build_exists = fs::exists(build_dir, error);
  const auto previous_root = state.roots.find(profile_name);
  // CMake refuses a cache made for a different source or build folder; start afresh after a move.
  const bool moved =
      build_exists &&
      ((previous_root != state.roots.end() && previous_root->second != job.root_path) ||
       cache_moved(build_dir, job.source_dir));
  // Options removed from mud.toml stay in CMake's cache unless unset with -U. If the build
  // directory has no recorded options (e.g. a missing state file) or a removed name has glob
  // characters that -U would expand, start the build directory afresh instead.
  bool reset_for_options = false;
  if (build_exists && !new_toolchain && !moved) {
    const auto previous = state.options.find(profile_name);
    if (previous == state.options.end()) {
      reset_for_options = true;
    } else {
      for (const std::string& name : previous->second) {
        if (!job.current_options.contains(name)) {
          if (name.find_first_of("*?[") != std::string::npos) {
            reset_for_options = true;
            job.removed_options.clear();
            break;
          }
          job.removed_options.push_back(name);
        }
      }
    }
  }
  // A cache that names another toolchain file is no longer one mud made.
  const bool replaced_toolchain =
      !job.open && build_exists && foreign_toolchain(build_dir, job.toolchain_path).has_value();
  // Another version of a library that mud does not build, in the place of the last: its files have the
  // times their maker gave them, which may be before the last build. Ninja would compile nothing.
  const bool replaced_library = build_exists && !found_unchanged(state, profile_name);
  job.reset_build =
      new_toolchain || moved || reset_for_options || replaced_toolchain || replaced_library;
  // CMake caches what it found (ZLIB_INCLUDE_DIR and the like). When the store entries behind
  // the dependencies change, or there is no completed configure on record, those cached paths
  // may still name old entries and would be used again; so may what pkg-config said, when the
  // .pc files mud writes change; and what an entry no longer in from-machine or its kin found on
  // the machine would still be there. Dropping the cache makes
  // CMake look afresh; the object files stay, so only what really changed is rebuilt.
  const auto configured = state.configured.find(profile_name);
  const auto old_prefixes = state.prefixes.find(profile_name);
  const auto old_host = state.host_prefixes.find(profile_name);
  const bool cache_exists = fs::exists(build_dir / "CMakeCache.txt", error);
  const auto old_lists = state.machine_lists.find(profile_name);
  const bool machine_entry_gone =
      old_lists == state.machine_lists.end() ||
      std::ranges::any_of(old_lists->second, [&](const std::string& line) {
        return std::ranges::find(job.machine_lists, line) == job.machine_lists.end();
      });
  job.stale_cache =
      !job.reset_build && cache_exists &&
      (configured == state.configured.end() || old_prefixes == state.prefixes.end() ||
       old_prefixes->second != job.graph_prefixes ||
       recorded_for(state.modules, profile_name) != job.modules_stamp ||
       (old_host == state.host_prefixes.end() ? !job.host_prefixes.empty()
                                              : old_host->second != job.host_prefixes) ||
       machine_entry_gone);
  job.needs_configure = job.reset_build || job.stale_cache || !job.removed_options.empty() ||
                        !fs::is_regular_file(build_dir / "build.ninja", error) ||
                        configured == state.configured.end() ||
                        configured->second != job.stamp || !wrapped::has_reply(build_dir);
}

Result<void> forget_replaced(ConfigureJob& job) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  // What is about to be replaced is forgotten first, so that a run that fails or is
  // interrupted half-way leaves nothing behind that a later run would trust.
  state.hash.clear();
  if (job.needs_configure) {
    state.configured.erase(profile_name);
    state.prefixes.erase(profile_name);
    if (!job.reset_build) {
      // Keep every option that may already be or become cached until configure succeeds.
      state.options[profile_name].insert(job.current_options.begin(), job.current_options.end());
    }
  }
  if (auto written = write_state(job.state_path, state); !written) {
    return written;
  }

  if (job.stale_cache) {
    if (auto removed = remove_folder(job.build_dir / "CMakeCache.txt"); !removed) {
      return std::unexpected(removed.error());
    }
  }
  if (job.reset_build) {
    if (auto removed = remove_folder(job.build_dir); !removed) {
      return std::unexpected(removed.error());
    }
    state.options[profile_name] = job.current_options;
    state.roots[profile_name] = job.root_path;
    if (auto written = write_state(job.state_path, state); !written) {
      return written;
    }
  }
  return {};
}

Result<void> write_generated(ConfigureJob& job) {
  for (const auto& [name, content] : job.generated.files) {
    if (auto written = write_file_if_changed(job.dir / "gen" / name, content); !written) {
      return std::unexpected(written.error());
    }
  }
  if (!job.first_text.empty()) {
    if (auto written = write_file_if_changed(job.project_include, job.first_text); !written) {
      return std::unexpected(written.error());
    }
  }
  if (auto written = write_file_if_changed(job.toolchain_path, job.toolchain); !written) {
    return std::unexpected(written.error());
  }
  job.hook.not_found_before_project = job.not_found_names;
  if (auto written = write_hook_state(job.hook_dir, job.hook, job.needs_configure); !written) {
    return written;
  }
  return {};
}

Result<bool> run_configure(ConfigureJob& job) {
  const Package& package = job.project.package;
  if (auto done = start_configure(job); !done) {
    return std::unexpected(done.error());
  }
  announce_configure(job);
  // CMake's own output is noise unless something is wrong or it was asked for.
  job.verbose = verbosity() == Verbosity::verbose && job.shown.empty();
  OldCompileCommands old_commands(job.build_dir);
  for (;;) {
    ConfigureRun run;
    if (auto done = run_cmake(job, run); !done) {
      return std::unexpected(done.error());
    }
    const bool unsatisfied =
        !job.open && run.exit_code == 0 && populate_unsatisfied(run.result.out + run.result.err);
    if (run.exit_code == 0 && !unsatisfied) {
      break;
    }
    if (run.exit_code != 0) {
      if (auto stopped = answer_failed_configure(job, run); !stopped || *stopped) {
        return stopped;
      }
    }
    auto downloads = give_downloads(job, run);
    if (!downloads) {
      return std::unexpected(downloads.error());
    }
    if (downloads->retry) {
      continue;
    }
    if (!downloads->populate.empty()) {
      for (const Download& download : downloads->populate) {
        Declaration declaration{download.populate, download.url, download.git, download.ref,
                                download.hash, download_place(download, job.options.project_root)};
        declaration.populate = true;
        declaration.subdir = download.subdir;
        job.unanswered.populate.push_back(std::move(declaration));
      }
      return true;
    }
    if (run.exit_code == 0) {
      // Nothing mud can give: configured as it is, which CMake says only in its own output.
      if (downloads->error) {
        warning(ticked(package.manifest.name) + " is configured without a download mud stopped: " +
                downloads->stopped + ": " + downloads->error->help);
      }
      break;
    }
    return explain_failed_configure(job, run, *downloads);
  }
  old_commands.configured();
  return false;
}

Result<void> start_configure(ConfigureJob& job) {
  const fs::path& build_dir = job.build_dir;
  Command& configure = job.configure;
  std::error_code error;
  if (auto free = check_build_files(build_dir); !free) {
    return free;
  }
  // Unset removed entries before our own and the manifest's -D flags, so removing an entry
  // that shadowed a mud-controlled variable restores mud's value.
  std::vector<std::string> unsets;
  unsets.reserve(job.removed_options.size());
  for (const std::string& name : job.removed_options) {
    unsets.push_back("-U" + name);
  }
  configure.args.insert(configure.args.begin() + static_cast<std::ptrdiff_t>(job.unset_pos),
                        unsets.begin(), unsets.end());

  const fs::path error_file = build_dir / wrapped_error_file;
  if (job.wrapped) {
    fs::remove(error_file, error);
  }
  // Where the programs are is for CMake to say.
  if (auto written = write_file_if_changed(wrapped::query_file(build_dir), ""); !written) {
    return std::unexpected(written.error());
  }
  return {};
}

void announce_configure(ConfigureJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  const Compiler& compiler = job.compiler;
  Command& configure = job.configure;
  status("Configuring", job.project.configured + " (" + job.profile_name + ")" +
                            (!options.host_programs.empty() ? " for this machine"
                             : options.pure ? " from " + std::string(names::pure_manifest)
                             : job.open ? " as CMake does on this machine" : ""));
  if (compiler.target) {
    status("Using", "the toolchain file " + ticked(*package.manifest.toolchain) + ", for " +
                        compiler.target->name);
  } else if (job.open && !job.chained.empty()) {
    status("Using", "the toolchain file " + ticked(*package.manifest.toolchain));
  }
  // The downloads an open configure makes are its own to make; which they were is said after.
  job.trace_file = job.build_dir / names::project_hook_dir / "trace.json";
  if (job.open) {
    job.traced = download_sources(project_cmake_files(options.project_root));
    if (!job.traced.empty()) {
      for (std::string& argument : trace_arguments(job.trace_file)) {
        configure.args.push_back(std::move(argument));
      }
      for (const fs::path& file : job.traced) {
        configure.args.push_back("--trace-source=" + file.generic_string());
      }
    }
  }
  for (const wrapped::BeforeProject& lookup : job.not_found) {
    if (std::find(job.not_found_names.begin(), job.not_found_names.end(), lookup.package) !=
        job.not_found_names.end()) {
      warning("`" + *package.manifest.root + ":" + std::to_string(lookup.line) + "` looks " +
              ticked(lookup.package) + " up before project(), where mud cannot answer it: " +
              "there it is not found");
    }
  }
}

Result<void> run_cmake(ConfigureJob& job, ConfigureRun& run) {
  const BuildOptions& options = job.options;
  Command& configure = job.configure;
  std::error_code error;
  detail(display(configure));
  // Captured in every case, and shown as it comes with -v: a configure that succeeds may
  // still say that a FetchContent_Populate found no source.
  auto result = job.verbose ? capture_and_print(configure) : capture(configure);
  project_files_changed();
  if (!result) {
    return std::unexpected(result.error());
  }
  run.result = std::move(*result);
  run.exit_code = run.result.exit_code;
  if (!job.verbose) {
    run.captured = run.result;
  }
  // Kept for what mud says about lookups it answered "not found" (wrapped.md).
  (void)write_file(configure_output_file(job.hook_dir), run.result.out + run.result.err);
  if (job.open) {
    if (auto recorded = record_open_finds(job.build_dir, options.project_root, job.platform,
                                          job.compiler);
        !recorded) {
      return recorded;
    }
    if (auto recorded = record_downloads(job.hook_dir, read_file(job.trace_file).value_or(""),
                                         options.project_root, job.traced);
        !recorded) {
      return recorded;
    }
    fs::remove(job.trace_file, error);
  }
  return {};
}

// Lookups mud answered "not found" that something could answer, the likely cause first
// (wrapped.md, "Lookups answered not found"), whatever the error is: shown before it, less
// the one an error found otherwise already names. Nothing is added to the build by itself.
std::vector<MissingLookup> show_missing(const ConfigureJob& job, const ConfigureRun& run,
                                        const Error* error) {
  const Package& package = job.project.package;
  const Graph& graph = job.graph;
  std::set<std::string> known = dependency_names(graph);
  for (const LeftOut& dep : graph.left_out) {
    known.insert(dep.name); // has a help of its own
  }
  std::vector<MissingLookup> missing = missing_lookups(job.build_dir, known);
  std::erase_if(missing, [&](const MissingLookup& lookup) {
    return error != nullptr && names_missing(error->message, lookup, this_os());
  });
  // An open build refused nothing. With an earlier build that worked, or an error about a
  // library that was moved, an optional lookup that finds nothing on this machine is no
  // news: it is left out unless CMake's error names it.
  const bool moved =
      job.open && (job.state.built_with.contains(job.profile_name) ||
                   !pointed_at(dependency_names(package.manifest), Error{},
                               {run.result.out + run.result.err, store_packages(graph)})
                        .empty());
  std::erase_if(missing, [&](const MissingLookup& lookup) {
    return moved && !lookup.required && !lookup.mentioned;
  });
  for (const MissingLookup& lookup : missing) {
    status("Missing", missing_text(lookup));
  }
  return missing;
}

Result<bool> answer_failed_configure(ConfigureJob& job, ConfigureRun& run) {
  const Package& package = job.project.package;
  const Graph& graph = job.graph;
  State& state = job.state;
  const fs::path& hook_dir = job.hook_dir;
  if (auto unbuilt = read_unbuilt_error(hook_dir, package.manifest, this_os(),
                                        host_os_release())) {
    return std::unexpected(std::move(*unbuilt));
  }
  // The toolchain and hook checks of wrapped.md say what went wrong themselves.
  if (job.wrapped && !job.open) {
    if (auto wrapped_error = read_wrapped_error(job.build_dir)) {
      return std::unexpected(std::move(*wrapped_error));
    }
  }
  // Before the lookups: the checks that a library's own configuration runs fail for it too.
  if (!job.wrapped) {
    if (auto standard = missing_standard(run.result.out + run.result.err, package.manifest,
                                         job.compiler, job.tools)) {
      return std::unexpected(std::move(*standard));
    }
  }
  // Before anything the failure is explained by: a library built in the project's tree, or
  // built at all, can make a missing lookup or a stopped download of this pass moot.
  if (!job.plain_fetch) { // else FetchContent itself was asked, and is what failed
    job.unanswered.pending = pending_declarations(hook_dir);
  }
  job.unanswered.in_tree = changed_declared_targets(
      wrapped::imported_target_changes(run.result.out + run.result.err), lockfile_of(job.options),
      job.source_dir, hook_dir, source_folders(graph));
  if (job.unanswered.any()) {
    return true;
  }
  // Not after a build that went through with the same libraries: then it is what was edited
  // since that fails.
  const auto built = state.built.find(job.profile_name);
  if (job.open && (built == state.built.end() || built->second != job.stamp) &&
      std::ranges::any_of(graph.packages, &ResolvedPackage::declared)) {
    job.unanswered.plain_fetch = "the configure failed with them";
    return true;
  }
  if (auto diagnosed = diagnose_wrapped_configure(package, graph, hook_dir, job.plain_fetch,
                                                 run.result.err)) {
    show_missing(job, run, &*diagnosed);
    return std::unexpected(std::move(*diagnosed));
  }
  return false;
}

Result<DownloadOutcome> give_downloads(ConfigureJob& job, ConfigureRun& run) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  // What is built or populated in the project's tree is configured with it: the downloads of
  // its CMake files are the project's. FetchContent has the source of each already; before
  // CMake 3.30 its FetchContent_MakeAvailable goes through FetchContent_Populate, which the
  // trace shows.
  std::vector<fs::path> source_roots = {options.project_root};
  std::set<std::string> handed = job.populated;
  std::set<std::string> in_tree;
  for (const ResolvedPackage& dep : job.graph.packages) {
    if (dep.in_tree) {
      source_roots.push_back(dep.source_dir);
      in_tree.insert(dep.name);
    }
  }
  if (const auto requests = read_requests(job.hook_dir)) {
    for (const Request& request : *requests) {
      if (request.kind == Request::Kind::fetch_content && in_tree.contains(request.package)) {
        std::string name = request.name;
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        handed.insert(std::move(name));
      }
    }
  }
  auto downloads = job.open ? Result<DownloadOutcome>(DownloadOutcome{}) : handle_downloads(
      package.manifest.name, source_roots, job.build_dir, options.project_root, false,
      run.result.out + run.result.err, job.given, handed,
      [&](const std::vector<std::string>& trace) -> Result<int> {
        Command traced = job.configure;
        traced.args.insert(traced.args.end(), trace.begin(), trace.end());
        detail(display(traced));
        auto ran = capture(traced);
        project_files_changed();
        if (!ran) {
          return std::unexpected(ran.error());
        }
        return ran->exit_code;
      },
      job.home, job.tools.cmake);
  if (!downloads) {
    show_missing(job, run, &downloads.error());
    return std::unexpected(downloads.error());
  }
  return downloads;
}

std::unexpected<Error> explain_failed_configure(ConfigureJob& job, ConfigureRun& run,
                                                DownloadOutcome& downloads) {
  const Package& package = job.project.package;
  const Graph& graph = job.graph;
  const fs::path& build_dir = job.build_dir;
  if (run.captured && !says_only(run.captured->err, job.shown)) {
    run.captured->err = without_flag_talk(run.captured->err);
    print_tool_output(*run.captured);
  }
  if (downloads.error) {
    show_missing(job, run, &*downloads.error);
    return std::unexpected(std::move(*downloads.error));
  }
  const std::vector<MissingLookup> missing = show_missing(job, run, nullptr);
  // In an open build mud refused nothing: an optional lookup CMake's error does not name is
  // not why it stopped.
  const bool cause = !missing.empty() && (!missing.front().open || missing.front().mentioned ||
                                          missing.front().required);
  std::string help = left_out_configure_help(run.result.out + run.result.err,
                                             configured_requests(build_dir), graph.left_out);
  if (help.empty() && cause) {
    help = missing_help(missing.front());
  }
  if (help.empty() && job.open && !graph.packages.empty()) {
    help = mixed_copies_help(run.result.out + run.result.err, PackageNamer{});
  }
  if (help.empty() && !graph.packages.empty()) {
    help = missing_target_help(run.result.out + run.result.err, PackageNamer{},
                               dependency_names(package.manifest));
  }
  if (help.empty()) {
    help = refused_version_help(configured_requests(build_dir), graph);
  }
  if (help.empty()) {
    // CMake tries the compiler on files whose paths are about 95 characters longer.
    help = long_path_help(build_dir, 160);
  }
  return fail("configuring " + ticked(package.manifest.name) + " failed", help);
}

bool lacks_plain_links(ConfigureJob& job) {
  const Graph& graph = job.graph;
  // A target linked by its plain name that does not exist is no error to CMake, which leaves it
  // to the linker, and what the target would have given (its include folders) is missing first.
  if (std::ranges::any_of(graph.packages, [](const ResolvedPackage& dep) {
        return dep.declared && !dep.in_tree && dep.populate.empty();
      })) {
    std::vector<wrapped::ImportedTargetChange> linked;
    for (std::string& name :
         linked_by_name(read_file(job.build_dir / "build.ninja").value_or(""))) {
      linked.push_back({{}, 0, std::move(name), true});
    }
    job.unanswered.in_tree = changed_declared_targets(linked, lockfile_of(job.options), {},
                                                      job.hook_dir, source_folders(graph));
    if (job.unanswered.any()) {
      return true;
    }
  }
  return false;
}

Result<bool> check_compiler(ConfigureJob& job) {
  const Package& package = job.project.package;
  const Compiler& compiler = job.compiler;
  const Graph& graph = job.graph;
  // The store's libraries are built with mud's compiler. A project that chose another one, in its
  // toolchain file or its own CMake, cannot link them.
  if (job.open && !graph.packages.empty()) {
    if (const std::string used = other_compiler(job.build_dir, compiler); !used.empty()) {
      if (std::ranges::any_of(graph.packages, &ResolvedPackage::declared) &&
          package.manifest.dependencies.empty() && package.manifest.dev_dependencies.empty()) {
        job.unanswered.plain_fetch = "the project compiles with " + ticked(used);
        return true;
      }
      return fail(ticked(package.manifest.name) + " compiles with " + ticked(used) +
                      ", and mud builds its dependencies with " +
                      ticked(compiler.cxx.generic_string()),
                  "set CC and CXX to the compiler the project uses", exit_usage);
    }
  }
  return false;
}

Result<void> record_configure(ConfigureJob& job) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  state.hash = job.hash;
  state.configured[profile_name] = job.stamp;
  state.options[profile_name] = job.current_options;
  state.roots[profile_name] = job.root_path;
  state.prefixes[profile_name] = job.graph_prefixes;
  state.pkgconfig[profile_name] = job.graph_pkgconfig;
  state.dlls.erase(profile_name);
  if (!job.dlls.empty()) {
    state.dlls[profile_name] = job.dlls;
  }
  state.populated[profile_name] = job.populated_packages;
  state.machine_lists[profile_name] = job.machine_lists;
  state.found_unbuilt.erase(profile_name);
  for (const FoundUnbuilt& found : read_found_unbuilt(job.hook_dir)) {
    for (const std::string& file : found.files) {
      state.found_unbuilt[profile_name][file] = file_stamp(file);
    }
  }
  for (const UnbuiltLink& library : job.graph.unbuilt) {
    // Not where the project itself is in that folder (`path = "."`): its headers are edited here.
    if (library.folder.empty() || resolves_inside(job.options.project_root, library.folder)) {
      continue;
    }
    for (const std::string& include : library.include) {
      const std::string folder = (library.folder / fs::path(include)).generic_string() + "/";
      state.found_unbuilt[profile_name][folder] = folder_stamp(folder);
    }
  }
  state.modules[profile_name] = job.modules_stamp;
  if (!job.host_prefixes.empty()) {
    state.host_prefixes[profile_name] = job.host_prefixes;
  } else {
    state.host_prefixes.erase(profile_name);
  }
  return write_state(job.state_path, state);
}

// The compiler for a CMake run: detected when `needed`. A build folder that is configured has its
// compiler, and on Windows needs only the environment that one runs in: the one `state` says
// `profile` was configured in, or, when mud has no copy of it, that of the compiler found now. In
// an `open` build CC and CXX may hold arguments.
Result<Compiler> compiler_for(bool needed, bool open, const State& state,
                              const std::string& profile) {
  if (!needed) {
#ifdef _WIN32
    // The build runs in the environment it was configured in.
    if (const auto id = state.msvc_environment.find(profile); id != state.msvc_environment.end()) {
      if (auto known = compiler_in_environment(id->second)) {
        return std::move(*known);
      }
    }
#else
    return Compiler{};
#endif
  }
  (void)state;
  (void)profile;
  return detect_compiler(open);
}

// compiler_for, for a project whose toolchain file may name a target (toolchain.md, "A toolchain
// file that names a target"): then the target's compilers. An open build without dependencies has
// CMake read the file alone, so nothing asks what it names, but for one given with --toolchain, one
// that State::asks_target is about,
// and on Windows, where that decides the environment. `host` gets this machine's own compiler when the target's programs do not run
// here, for what has to.
Result<Compiler> project_compiler_for(bool needed, const BuildOptions& options,
                                      const Manifest& manifest, const State& state,
                                      const Tools& tools,
                                      std::optional<Compiler>* host = nullptr) {
  const std::string profile(to_string(options.profile));
  const bool open = is_open(manifest);
  const auto known = state.built_for.find(profile);
  const bool known_target = !needed && known != state.built_for.end();
  Result<Compiler> own = Compiler{};
  if (known_target && !known->second.compilers.empty()) {
    own->environment = target_environment(
        {known->second.compilers.begin(), known->second.compilers.end()});
  } else {
    own = compiler_for(needed, open, state, profile);
  }
  if (!needed) {
    if (own && known_target) {
      ToolchainTarget target;
      target.user_path = !known->second.compilers.empty();
      target.name = known->second.name;
      target.emulator = known->second.emulator;
      for (const std::string& name : known->second.environment) {
        target.environment[name] = get_env(name).value_or("");
      }
      own->target = std::move(target);
    }
    return own;
  }
  if (!manifest.toolchain ||
      (this_os() != Os::windows && !options.toolchain && open && manifest.dependencies.empty() &&
       manifest.dev_dependencies.empty() && !state.asks_target.contains(profile))) {
    return own;
  }
  auto file = resolve_toolchain(options.project_root, *manifest.toolchain);
  if (!file) {
    return std::unexpected(file.error());
  }
  std::map<std::string, std::string> texts;
  for (const auto& [name, value] : manifest.cmake_options) {
    texts[name] = option_text(value);
  }
  auto target = target_compiler(*file, texts, own ? &*own : nullptr, tools);
  if (!target) {
    return std::unexpected(target.error());
  }
  if (host != nullptr && *target && (*target)->target->foreign && own) {
    *host = *own;
  }
  // A machine that only has the target's compiler needs no other.
  return *target ? Result<Compiler>(std::move(**target)) : std::move(own);
}

// What the last configure read of the project's toolchain file, for State::machine: an edit of it
// can change what the libraries are built for, which is not CMake's to notice.
void record_toolchain(State& state, const BuildOptions& options, const Manifest& manifest,
                      const Compiler& compiler, bool host, const fs::path& home) {
  const std::string profile(to_string(options.profile));
  state.built_for.erase(profile);
  if (!manifest.toolchain) {
    return;
  }
  std::set<std::string> read;
  if (const auto file = resolve_toolchain(options.project_root, *manifest.toolchain)) {
    read.insert(file->generic_string());
  }
  if (compiler.target) {
    BuiltFor& built_for = state.built_for[profile];
    built_for = {compiler.target->name, *manifest.toolchain, {}, compiler.target->emulator,
                 compiler.target->suffix, {}, compiler.target->foreign, host};
    if (compiler.target->user_path) {
      built_for.compilers = {compiler.cc.generic_string(), compiler.cxx.generic_string()};
    }
    for (const auto& [file, hash] : compiler.target->files) {
      read.insert(file);
    }
    for (const auto& [name, value] : compiler.target->environment) {
      built_for.environment.push_back(name);
      read.insert("$" + name);
    }
  }
  for (const std::string& what : read) {
    state.machine[what] = machine_identity(what, home);
  }
}

// The path sources of the graph, as the build used them. One built with the project is not among
// them: its files are the project's, and Ninja sees them change.
std::map<std::string, std::string> path_sources(const Graph& graph) {
  std::map<std::string, std::string> out;
  for (const ResolvedPackage& package : graph.packages) {
    if (package.pin.kind == Pin::Kind::path && !package.in_tree) {
      out[package.pin.dir] = package.pin.fingerprint;
    }
  }
  return out;
}

// Whether every path source the last build used still has the fingerprint it had.
bool paths_unchanged(const State& state) {
  return std::all_of(state.paths.begin(), state.paths.end(), [](const auto& recorded) {
    const auto now = path_fingerprint(recorded.first);
    return now && *now == recorded.second;
  });
}

// Whether all that the last build's dependencies took from this machine is still what it was
// (store.md, "Libraries of the machine").
bool machine_unchanged(const State& state, const fs::path& home) {
  // A package of the platform is known by the links to its .pc files under the home, which are
  // made anew first: one installed since the last build has none yet.
  if (std::ranges::any_of(state.machine, [](const auto& recorded) {
        return recorded.first.starts_with("package ");
      }) &&
      !hook_environment(home, {})) {
    return false;
  }
  return std::all_of(state.machine.begin(), state.machine.end(), [&](const auto& recorded) {
    return machine_identity(recorded.first, home) == recorded.second;
  });
}

// Whether every store entry the last build of `profile` used is still there. An entry exists
// only while its metadata file does (store.md).
bool prefixes_exist(const State& state, const std::string& profile) {
  const auto recorded = state.prefixes.find(profile);
  if (recorded == state.prefixes.end()) {
    return true;
  }
  std::vector<std::string> all = recorded->second;
  if (const auto host = state.host_prefixes.find(profile); host != state.host_prefixes.end()) {
    all.insert(all.end(), host->second.begin(), host->second.end());
  }
  std::error_code error;
  return std::all_of(all.begin(), all.end(), [&](const std::string& prefix) {
    const fs::path meta = fs::path(prefix) / names::entry_meta;
    return fs::is_regular_file(meta, error) && fs::file_size(meta, error) > 0;
  });
}

// Whether each store entry the last build used still has all its files: more work than
// prefixes_exist, so asked only when a build failed.
bool entries_whole(const State& state, const std::string& profile) {
  const auto recorded = state.prefixes.find(profile);
  return recorded == state.prefixes.end() ||
         std::ranges::all_of(recorded->second,
                             [](const std::string& prefix) { return entry_whole(prefix); });
}

// Whether the last build in `build_dir` was made at a time that is still to come: the clock was set
// back since. An edit made now looks older than what was built from the file before, and Ninja would
// leave that alone.
bool built_in_the_future(const fs::path& build_dir) {
  std::error_code error;
  const auto last = fs::last_write_time(build_dir / ".ninja_log", error);
  if (error || last <= fs::file_time_type::clock::now()) {
    return false;
  }
  // By the clock that gives the files their times, which for a folder of another machine is not ours.
  const fs::path probe = build_dir / "clock";
  if (!write_file(probe, "")) {
    return false;
  }
  const auto now = fs::last_write_time(probe, error);
  const bool future = !error && last > now + std::chrono::seconds(2);
  fs::remove(probe, error);
  return future;
}

// Whether a CMake file of the project that says DOWNLOAD, or made a recorded download, was edited
// after the last configure whose downloads mud recorded: only a traced one shows them, and Ninja's
// is not.
bool downloads_outdated(const fs::path& project_root, const fs::path& hook_dir) {
  std::error_code error;
  const auto recorded_at = fs::last_write_time(hook_dir / downloads_file, error);
  if (error) {
    return false;
  }
  std::set<std::string> made;
  for (const auto& [url, place] : recorded_downloads(hook_dir)) {
    made.insert(place.substr(0, place.rfind(':')));
  }
  std::vector<fs::path> edited;
  for (const fs::path& file : project_cmake_files(project_root)) {
    if (fs::last_write_time(file, error) <= recorded_at || error) {
      continue;
    }
    if (made.contains(file.lexically_relative(project_root).generic_string())) {
      return true;
    }
    edited.push_back(file);
  }
  return !download_sources(edited).empty();
}

// "AppleClang 21.0.0 with the macOS SDK 27.3".
std::string toolchain_text(const Compiler& compiler) {
  // CMake, which looks with a toolchain file, adds Apple's build number: 21.0.0.21000401 is 21.0.0.
  std::string version = compiler.version;
  if (compiler.id == "AppleClang" && std::ranges::count(version, '.') > 2) {
    version.resize(version.rfind('.'));
  }
  return compiler.id + " " + version +
         (this_os() == Os::macos && !compiler.sdk_version.empty()
              ? " with the macOS SDK " + compiler.sdk_version
              : "");
}

// "macOS 13.0", "arm64 and x86_64", "macOS 13.0 on arm64 and x86_64".
std::string macos_target_text(const MacosTarget& target) {
  if (target == MacosTarget{}) {
    return "this machine's macOS and processor";
  }
  std::string text =
      target.deployment_target.empty() ? std::string() : "macOS " + target.deployment_target;
  for (std::size_t i = 0; i < target.architectures.size(); ++i) {
    text += (i > 0 ? " and " : text.empty() ? "" : " on ") + target.architectures[i];
  }
  return text;
}

// Whether Ninja configured `build_dir` by itself since mud last did or recorded such a configure.
bool ninja_configured(const fs::path& build_dir) {
  std::error_code error;
  const auto recorded_at =
      fs::last_write_time(configure_output_file(build_dir / names::project_hook_dir), error);
  return !error && fs::last_write_time(build_dir / "build.ninja", error) > recorded_at && !error;
}

// What a project hears of itself, once for each configure: headers of its own that it includes as the
// system's, and the sources that build.cmake adds although a target has them, which the last
// configure compiles once (gen.hpp, twice_file).
void warn_sources_twice(const Project& project, const fs::path& build_dir) {
  std::vector<std::pair<std::string, const Package*>> packages;
  for (std::size_t i = 0; project.workspace && i < project.members.size(); ++i) {
    packages.emplace_back(project.workspace->members[i].dir, &project.members[i]);
  }
  if (packages.empty()) packages.emplace_back(".", &project.package);
  if (const std::string text = own_includes_warning(packages); !text.empty()) warning(text);

  const auto warn = [](const fs::path& dir, const std::string& member, const std::string& script) {
    std::string files;
    const std::string text = read_file(dir / twice_file).value_or("");
    for (std::size_t at = 0; at < text.size();) {
      const std::size_t end = std::min(text.find('\n', at), text.size());
      std::string name = text.substr(at, end - at);
      if (name.ends_with('\r')) name.pop_back();
      if (!name.empty()) files += (files.empty() ? "" : ", ") + ticked(name);
      at = end + 1;
    }
    if (!files.empty()) {
      warning(member + script + " adds " + files + ", which " + std::string(names::tool) +
              " compiles without it: remove that from " + script);
    }
  };
  if (project.package.script) warn(build_dir, "", *project.package.script);
  for (const Package& member : project.members) {
    if (member.script) {
      warn(build_dir / member_part(member.manifest.name), member.manifest.name + ": ", *member.script);
    }
  }
}

// For a link of a project with Objective-C that fails: a framework that is not linked, or a file
// under src/ that no target has and the script does not name. Else empty.
std::string left_out_source_help(std::string_view output, const fs::path& project_root,
                                 const Package& package) {
  if (output.find("Undefined symbols") == std::string_view::npos &&
      output.find("undefined reference") == std::string_view::npos &&
      output.find("undefined symbol") == std::string_view::npos) {
    return {};
  }
  if (output.find("_OBJC_CLASS_$_") != std::string_view::npos) {
    return "the Objective-C classes are those of a framework that is not linked: name it in " +
           std::string(names::manifest) + ", as in `links = [\"-framework Cocoa\"]` under [build.macos]";
  }
  std::set<std::string> compiled;
  for (const std::vector<Target>* targets : {&package.executables, &package.tests}) {
    for (const Target& target : *targets) {
      compiled.insert(target.sources.begin(), target.sources.end());
    }
  }
  if (package.library) {
    compiled.insert(package.library->sources.begin(), package.library->sources.end());
  }
  const std::string script =
      package.script ? read_file(project_root / *package.script).value_or("") : std::string();
  for (const std::string& file : list_files(project_root)) {
    const SourceKind kind = source_kind(file);
    if (!file.starts_with("src/") || (kind != SourceKind::objc && kind != SourceKind::objcxx)) {
      continue;
    }
    if (!compiled.contains(file) &&
        script.find(fs::path(file).filename().string()) == std::string::npos) {
      return ticked(file) + " is not compiled" +
             (compiled_on(kind, target_system())
                  ? ": add it to `sources` in " + std::string(names::manifest)
                  : ", because Objective-C is for macOS only: what it defines needs another "
                    "source file here");
    }
  }
  return {};
}

// For a program or a test of a native package that does not link because nothing in it has a `main`:
// what a program needs, and where the test library that the project uses keeps one. Else empty.
std::string missing_main_help(const std::string& output, const Project& project,
                              const fs::path& project_root) {
  std::string target;
  for (const std::string& step : failed_steps(output)) {
    const bool lacks_main = step.find("undefined reference to `main'") != std::string::npos || // GNU
                            step.find("undefined symbol: main\n") != std::string::npos ||      // LLVM
                            step.find("unresolved external symbol main ") != std::string::npos ||
                            (step.find("Undefined symbols") != std::string::npos &&            // Apple
                             step.find("\"_main\", referenced from:") != std::string::npos);
    if (lacks_main) {
      const std::string_view line = std::string_view(step).substr(0, step.find_first_of("\r\n"));
      target = fs::path(line.substr(0, line.find_last_not_of(' ') + 1)).stem().string();
      break;
    }
  }
  if (target.empty()) {
    return {};
  }
  const std::string help = ticked(target) + " has no main()";
  std::string main;    // its file
  std::string text;    // of that
  std::string pattern; // in mud.toml, which the file is one of
  for (const PackageFolder& one : package_folders(project, project_root)) {
    for (const auto* list : {&one.package->executables, &one.package->tests}) {
      const auto found = std::ranges::find_if(*list, [&](const Target& each) {
        return each.name == target || each.cmake_name == target;
      });
      if (found == list->end() || !main.empty()) continue;
      main = found->main;
      text = read_file(one.folder / fs::path(main)).value_or("");
      for (const ExeSpec& table : found->kind == TargetKind::test ? one.package->manifest.tests
                                                                  : one.package->manifest.bins) {
        if (is_pattern(table.main) && deps::glob_match(table.main, main)) pattern = table.main;
      }
    }
  }
  const std::set<std::string> dependencies = linked_names(project, project.selected);
  if (target.starts_with("test_") && dependencies.contains("doctest") &&
      (pattern.empty() || text.find("doctest") != std::string::npos)) {
    return help + ": doctest writes one where DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN is defined before "
                  "its header is included";
  }
  if (!pattern.empty()) {
    return help + ": every file that " + ticked(pattern) + " matches is a program of its own; move " +
           ticked(main) + " to a folder that it does not match, if several of them share it";
  }
  return help + ": every file directly in src/bin/ and in tests/ is a program of its own; one that "
                "several of them share belongs elsewhere under src/";
}

// Windows, whose compilers look in src/ for <x.h> too: for a name that is not declared, the headers of
// the project that are there in the place of the system's. Else empty.
std::string hidden_header_help(const std::string& output, const Project& project,
                               const fs::path& project_root) {
  const bool undeclared = output.find("error C2065") != std::string::npos ||
                          output.find("error C3861") != std::string::npos ||
                          output.find("undeclared identifier") != std::string::npos;
  if (this_os() != Os::windows || !undeclared) return {};
  std::string names;
  for (const PackageFolder& one : package_folders(project, project_root)) {
    const std::string inside = one.folder.lexically_relative(project_root).generic_string();
    for (const std::string& file : named_as_the_systems(list_files(one.folder))) {
      names += (names.empty() ? "" : ", ") +
               ticked(inside.empty() || inside == "." ? file : inside + "/" + file);
    }
  }
  return names.empty() ? std::string()
                       : "this compiler may take " + names + " for the system's header of that name, also "
                         "in `#include <...>`: give it another name";
}

// What `text`, a source, includes as `#include <x.h>`.
std::vector<std::string> angled_includes(std::string_view text) {
  std::vector<std::string> out;
  for (std::string_view line : lines_of(text)) {
    const std::size_t hash = line.find_first_not_of(" \t");
    const std::size_t open = line.find('<');
    const std::size_t close = line.find('>', open == std::string_view::npos ? 0 : open);
    if (close != std::string_view::npos && line[hash] == '#' &&
        line.substr(0, open).find("include") != std::string_view::npos) {
      out.emplace_back(line.substr(open + 1, close - open - 1));
    }
  }
  return out;
}

// For a link of a native package that lacks symbols: a header of a library of the index that the
// source in the error includes, when nothing in mud.toml brings that library. The header is then this
// machine's own, which has no library beside it that the build would take. Else empty.
std::string unlinked_library_help(const std::string& output, const Project& project,
                                  const fs::path& project_root) {
  const PackageNamer namer;
  if (!namer.index) {
    return {};
  }
  const bool several = project.workspace.has_value();
  for (const std::string& step : failed_steps(output)) {
    if (step.find("undefined reference") == std::string::npos &&
        step.find("undefined symbol") == std::string::npos &&
        step.find("Undefined symbols") == std::string::npos &&
        step.find("unresolved external symbol") == std::string::npos) {
      continue;
    }
    for (std::size_t i = 0; i < (several ? project.members.size() : 1); ++i) {
      const Package& package = several ? project.members[i] : project.package;
      const std::string& name = package.manifest.name;
      const fs::path folder =
          several ? member_folder(project_root, project.workspace->members[i].dir) : project_root;
      const std::set<std::string> dependencies =
          linked_names(project, several ? std::vector<std::string>{name} : std::vector<std::string>());
      std::vector<const Target*> targets;
      if (package.library) targets.push_back(&*package.library);
      for (const auto* list : {&package.executables, &package.tests}) {
        for (const Target& target : *list) targets.push_back(&target);
      }
      for (const Target* target : targets) {
        for (const std::string& source : target->sources) {
          if (step.find(fs::path(source).filename().string()) == std::string::npos) {
            continue;
          }
          for (const std::string& header : angled_includes(read_file(folder / source).value_or(""))) {
            if (header.find('.') == std::string::npos && header.find('/') == std::string::npos) {
              continue; // of the C++ library
            }
            const auto owner = namer.package_for(header, MissingLookup::Kind::include_file);
            if (owner && !dependencies.contains(*owner) &&
                !version_to_build(*namer.index, *owner, target_system()).empty()) {
              return ticked(header) + ", which " + ticked(source) + " includes, belongs to " +
                     ticked(*owner) + ", and the build does not link that: " + std::string(names::tool) +
                     " add " + *owner + (several ? " -p " + name : "");
            }
          }
        }
      }
    }
  }
  return {};
}

// Says whose the folder `dir` of the build is, and that it is the one built last.
Result<void> record_work_dir(const BuildOptions& options, const fs::path& dir) {
  if (!options.host_programs.empty() || options.pure) {
    return {};
  }
  const fs::path last = options.project_root / names::project_dir / names::last_target;
  if (!options.toolchain) {
    std::error_code error;
    fs::remove(last, error);
    return {};
  }
  for (const auto& [file, text] : {std::pair{dir / "toolchain.txt", *options.toolchain},
                                   std::pair{last, dir.filename().string()}}) {
    if (auto written = write_file_if_changed(file, text); !written) {
      return std::unexpected(written.error());
    }
  }
  return {};
}

// Notes the packages of `graph` whose programs the project's build runs as built for the target:
// they are built for this machine, and the project is configured again to find those. False when
// there is none.
bool take_host_programs(State& state, const std::string& profile, const Graph& graph,
                        const Tools& tools, const fs::path& build_dir) {
  std::vector<const ResolvedPackage*> packages;
  for (const ResolvedPackage& package : graph.packages) {
    packages.push_back(&package);
  }
  const std::set<std::string> used = programs_run(tools, build_dir, packages);
  if (used.empty()) {
    return false;
  }
  std::vector<std::string>& known = state.host_programs[profile];
  known.insert(known.end(), used.begin(), used.end());
  return true;
}

// Whether CMake says that it configured `build_dir` for another system.
bool is_cross_build(const fs::path& build_dir) {
  std::error_code error;
  for (fs::directory_iterator it(build_dir / "CMakeFiles", error), end; !error && it != end;
       it.increment(error)) {
    if (read_file(it->path() / "CMakeSystem.cmake")
            .value_or("")
            .find("set(CMAKE_CROSSCOMPILING \"TRUE\")") != std::string::npos) {
      return true;
    }
  }
  return false;
}

Result<BuildResult> build_package(const BuildOptions& options, Project project,
                                  const Tools& tools,
                                  std::chrono::steady_clock::time_point started, Failure& failure);

// Builds the project's own `programs` for this machine, which its build for `target` runs, and
// gives the file of each (toolchain.md, "Programs that run on this machine").
Result<std::map<std::string, std::string>>
build_host_programs(const BuildOptions& options, const std::set<std::string>& programs,
                    const std::string& project, const std::string& target, const Tools& tools) {
  const OnThisMachine settings;
  BuildOptions here = options;
  here.toolchain.reset();
  here.members.clear();
  here.host_programs = programs;
  here.install = false;
  auto loaded = load(here);
  if (!loaded) {
    return std::unexpected(loaded.error());
  }
  Failure failure;
  auto built =
      build_package(here, std::move(*loaded), tools, std::chrono::steady_clock::now(), failure);
  if (!built) {
    Error error = std::move(built.error());
    error.message += "; it is built for this machine because the build of " + ticked(project) +
                     " for " + target + " runs " + listed({programs.begin(), programs.end()});
    return std::unexpected(std::move(error));
  }
  std::map<std::string, std::string> made = own_program_files(built->build_dir);
  std::erase_if(made, [&](const auto& one) { return !programs.contains(one.first); });
  return made;
}

// What the steps of build_package() share, for one build: made once, and each step adds what it
// finds.
struct BuildJob {
  const BuildOptions& options;
  Project project;
  const Tools& tools;
  const std::chrono::steady_clock::time_point started;
  Failure& failure; // filled as far as the build gets

  const std::string profile_name{to_string(options.profile)};
  const fs::path dir = work_dir(options);
  const fs::path build_dir = dir / "build" / profile_name;
  const fs::path hook_dir = build_dir / names::project_hook_dir;
  // Built as CMake builds it on this machine, less what [dependencies] answers.
  const bool open = is_open(project.package.manifest);

  std::string hash = {}; // of the input as it is now
  State state = {};
  bool current = false; // nothing has changed since the last configure: straight to the build
  // For what has to run on this machine in a build for another: its compiler, and the manifest as
  // it reads there.
  std::optional<Compiler> host = {};
  Manifest host_manifest = {};
  Compiler compiler = {};
  bool have_compiler = false; // else `compiler` has only the environment it runs in
  // What the dependencies are built for.
  MsvcRuntime runtime = {};
  bool runtime_followed = false;
  MacosTarget macos_target = {};
  bool macos_followed = false;
  // FetchContent declarations of the project that a configure stopped at are built, and the
  // project is configured again, as long as configures find new ones (wrapped.md,
  // "FetchContent declarations").
  std::vector<Declaration> declared = {};
  // Declared packages a configure showed the store cannot stand in for, each with why.
  std::map<std::string, std::string> in_tree = {};
  // The source folder of each package, once this build has resolved them.
  std::optional<std::map<std::string, fs::path>> source_dirs = {};
  std::optional<std::vector<Declaration>> written_declarations = {};
  std::set<std::string> handled = {};
  bool configured_for_ninja = false; // mud's own configure followed one of Ninja's: once a build
  std::string shown_for_ninja = {};  // what that one said, when it failed
  std::set<std::string> pinned_before = {};
  // Why the configure is tried without mud's copies, until it is known that they were to blame.
  std::string suspected = {};
  bool toolchain_said = false;
};

// What the steps of one round of build_rounds() share: at most one configure, and one run of Ninja.
struct BuildRound {
  std::map<std::string, std::string> env;
  std::vector<std::string> dlls;
  std::string configured_first; // what the configure printed that Ninja was asked for before
  std::vector<std::string> wanted;
  Captured ran;
  bool by_ninja = false;          // Ninja ran the configure again
  std::vector<MissingFile> files; // that a failed build did not find
};

// What is found out after the build, for what is said of it.
struct BuildEnd {
  std::string configure; // configure_id
  bool unseen = false;   // that one was not looked at to its end yet
  bool fetched_by_cmake = false; // a library the project declares, by FetchContent itself
  std::string kind;
  std::size_t from_machine = 0;
  std::size_t downloaded = 0;
  std::size_t prebuilt = 0;  // libraries that mud does not build, that come with the project
  std::size_t not_built = 0; // and of this machine
};

// The steps of build_package(), in their order; what each does is said there.
Result<void> read_last_build(BuildJob& job);
Result<void> check_cmake_files(BuildJob& job);
Result<void> find_compiler(BuildJob& job);
Result<void> need_compiler(BuildJob& job);
void read_targets(BuildJob& job);
// What the rounds may find out, and do about it.
Result<bool> follow_runtime(BuildJob& job);
Result<bool> follow_macos_target(BuildJob& job);
Result<bool> follow_project(BuildJob& job);
Result<void> take_declarations(BuildJob& job, const std::vector<Request>& pending,
                               const std::vector<Declaration>& populate);
void say_left(const std::string& why);
Result<bool> leave_declared(BuildJob& job, const std::string& why, bool say = true);
// The next two of build_package().
void start_declared(BuildJob& job);
Result<void> build_rounds(BuildJob& job);
// Those of a round. One that gives true, or no graph, has ended it: there is another one.
Result<bool> configure_project(BuildJob& job);
Result<void> prepare_libraries(BuildJob& job);
Result<std::optional<Graph>> build_libraries(BuildJob& job);
Result<void> record_libraries(BuildJob& job, const Graph& graph);
Result<bool> configure_with(BuildJob& job, const Graph& graph);
Result<bool> follow_configure(BuildJob& job, const Graph& graph);
void warn_of_libraries(BuildJob& job, const Graph& graph);
Result<void> prepare_round(BuildJob& job, BuildRound& round);
Result<bool> build_own_programs(BuildJob& job, BuildRound& round);
Result<bool> choose_targets(BuildJob& job, BuildRound& round);
Result<void> run_build(BuildJob& job, BuildRound& round);
Result<bool> record_by_ninja(BuildJob& job, BuildRound& round);
Result<bool> answer_for_libraries(BuildJob& job, BuildRound& round);
Result<bool> answer_for_project(BuildJob& job, BuildRound& round);
std::unexpected<Error> explain_failed_build(BuildJob& job, BuildRound& round);
Result<bool> follow_built(BuildJob& job, BuildRound& round);
Result<void> record_built(BuildJob& job, BuildRound& round);
// The last ones of build_package().
Result<void> keep_made_declarations(BuildJob& job, BuildEnd& end);
void say_taken(BuildJob& job, BuildEnd& end);
void say_unbuilt(BuildJob& job, BuildEnd& end);
void say_from_machine(BuildJob& job, BuildEnd& end);
Result<void> finish_build(BuildJob& job, BuildEnd& end);

// One build of a project, in these steps. Each is a function of its own, below in this order.
//
//  1. read_last_build: what the last build left (state.json), and whether anything has changed
//     since the last configure.
//  2. check_cmake_files: refuses what a project's own CMakeLists.txt may not do, when it is to be
//     configured.
//  3. find_compiler: the compiler; or only its environment, when nothing has changed.
//  4. read_targets: the MSVC runtime, the macOS release and the architectures that the libraries
//     are built for, as the last configure had them.
//  5. start_declared: what is known of the libraries the project declares with FetchContent.
//  6. build_rounds: configures when something has changed, and builds; again for as long as that
//     shows something that the libraries or the configure have to be made anew for. One round:
//     - configure_project, when something has changed: prepare_libraries (what is said before, and
//       mud.toml as it reads for the target), build_libraries, record_libraries, configure_with
//       (regenerate(), and what it left unanswered), follow_configure (what the project turned out
//       to be built for), warn_of_libraries.
//     - prepare_round, build_own_programs (for a build for another system that runs them),
//       choose_targets, run_build: Ninja.
//     - record_by_ninja: what a configure that Ninja ran found.
//     - when it failed: answer_for_libraries (one is gone, or the project needs it in another way),
//       answer_for_project (it is built for something else, or has to be configured by mud, or
//       without its copies), and if nothing is to be tried again, explain_failed_build.
//     - follow_built, record_built (and the DLLs, beside the programs).
//  7. keep_made_declarations: takes the declarations that are gone out of mud.lock.
//  8. say_taken, say_unbuilt, say_from_machine: whether the project took the libraries mud.toml
//     gives it, and what it took from this machine.
//  9. finish_build: records that this configure was looked at, and says the last line.
//
// A build that only configures, or is for the programs that another build runs, ends after 6. The
// steps share one BuildJob, and any can end the build with an error.
Result<BuildResult> build_package(const BuildOptions& options, Project project,
                                  const Tools& tools,
                                  std::chrono::steady_clock::time_point started,
                                  Failure& failure) {
  const HeldWarnings held; // a long build would scroll them away
  BuildJob job{options, std::move(project), tools, started, failure};
  if (auto recorded = record_work_dir(options, job.dir); !recorded) {
    return std::unexpected(recorded.error());
  }
  if (auto done = read_last_build(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = check_cmake_files(job); !done) {
    return std::unexpected(done.error());
  }
  if (auto done = find_compiler(job); !done) {
    return std::unexpected(done.error());
  }
  read_targets(job);
  start_declared(job);
  if (auto done = build_rounds(job); !done) {
    return std::unexpected(done.error());
  }
  // The rest is about the build that runs them.
  if (options.configure_only || !options.host_programs.empty()) {
    return BuildResult{std::move(job.project.package), job.build_dir};
  }
  BuildEnd end;
  if (auto done = keep_made_declarations(job, end); !done) {
    return std::unexpected(done.error());
  }
  say_taken(job, end);
  say_unbuilt(job, end);
  say_from_machine(job, end);
  if (auto done = finish_build(job, end); !done) {
    return std::unexpected(done.error());
  }
  return BuildResult{std::move(job.project.package), job.build_dir};
}

Result<void> read_last_build(BuildJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  // Unchanged input, a configured build directory and every store entry it used: straight to
  // the build. Otherwise the dependencies are made to exist first, which may rewrite mud.lock.
  job.hash = input_hash(options, job.project, job.tools);
  state = read_state(job.dir / "state.json");
  std::error_code ignored;
  if (built_in_the_future(build_dir)) {
    warning("the clock was set back since the last build, so what was built looks newer than what "
            "is edited now: everything is built again");
    if (auto removed = remove_folder(build_dir); !removed) {
      return std::unexpected(removed.error());
    }
  }
  job.current = state.hash == job.hash &&
                      fs::is_regular_file(build_dir / "build.ninja", ignored) &&
                      prefixes_exist(state, profile_name) && paths_unchanged(state) &&
                      toolchain_unchanged(state.toolchain) &&
                      machine_unchanged(state, home_dir().value_or(fs::path())) &&
                      found_unchanged(state, profile_name) &&
                      wrapped::has_reply(build_dir) &&
                      (!is_wrapped(package) || job.open ||
                       !foreign_toolchain(build_dir,
                                          job.dir / "toolchain" / (profile_name + ".cmake")));
  return {};
}

Result<void> check_cmake_files(BuildJob& job) {
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  if (!job.current && is_wrapped(package)) {
    const std::string& root = *package.manifest.root;
    auto text = read_file(job.options.project_root / root);
    if (!text) {
      return std::unexpected(text.error());
    }
    // What the other checks refuse would escape an isolated build; an open one withholds nothing.
    auto checked = job.open ? wrapped::check_cmake_version(wrapped::scan(*text), root,
                                                           tools.cmake_version)
                            : wrapped::check(*text, root, tools.cmake_version,
                                             tool_allowlist(!tools.python.empty()));
    if (!checked) {
      return std::unexpected(checked.error());
    }
  }
  return {};
}

Result<void> find_compiler(BuildJob& job) {
  const Package& package = job.project.package;
  // For what has to run on this machine in a build for another: its compiler, and the manifest as
  // it reads there.
  job.host_manifest = package.manifest;
  auto detected = project_compiler_for(!job.current, job.options, package.manifest, job.state,
                                       job.tools, &job.host);
  if (!detected) {
    return std::unexpected(detected.error());
  }
  job.compiler = std::move(*detected);
  job.have_compiler = !job.current;
  return {};
}

// The compiler itself, for a step that needs it where find_compiler gave only its environment.
Result<void> need_compiler(BuildJob& job) {
  if (job.have_compiler) {
    return {};
  }
  auto found = project_compiler_for(true, job.options, job.project.package.manifest, job.state,
                                    job.tools, &job.host);
  if (!found) {
    return std::unexpected(found.error());
  }
  job.compiler = std::move(*found);
  job.have_compiler = true;
  return {};
}

void read_targets(BuildJob& job) {
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  // The MSVC runtime library the dependencies are built for (toolchain.md, "MSVC runtime
  // library"): the one the project's last configure used, else mud.toml's. A configure that
  // turns out to use another has them built again for it, once per run.
  job.runtime = MsvcRuntime{package.manifest.msvc_static_runtime};
  if (const auto recorded = state.msvc_runtime.find(profile_name);
      recorded != state.msvc_runtime.end()) {
    job.runtime = parse_msvc_runtime(recorded->second).value_or(job.runtime);
  }
  // The same for the macOS release and the architectures the project is built for.
  if (const auto recorded = state.macos_target.find(profile_name);
      recorded != state.macos_target.end()) {
    job.macos_target = recorded->second;
  }
}

// True when the project's build directory compiles with another runtime than `job.runtime`, which
// then becomes that one, recorded in the state.
Result<bool> follow_runtime(BuildJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  State& state = job.state;
  if (job.compiler.stdlib != "msvc" || job.runtime_followed) {
    return false;
  }
  if (auto done = need_compiler(job); !done) {
    return std::unexpected(done.error());
  }
  const auto text = read_file(job.build_dir / "compile_commands.json");
  if (!text) {
    return false;
  }
  const std::map<std::string, std::size_t> used = msvc_runtimes_used(*text);
  if (used.empty()) {
    return false;
  }
  // The runtime most sources use; the first in name order of those used equally often.
  const auto most = std::max_element(used.begin(), used.end(), [](const auto& a, const auto& b) {
    return a.second < b.second;
  });
  const std::string& wanted = most->first;
  const std::string had =
      make_profile(job.compiler, tools, options.profile, package.manifest.cpp, true, job.runtime)
          .msvc_runtime.value_or("");
  if (wanted == had) {
    return false;
  }
  job.runtime_followed = true;
  if (used.size() > 1) {
    std::string counts;
    for (const auto& [flag, count] : used) {
      counts += (counts.empty() ? "" : ", ") + ("/" + flag) + " in " + std::to_string(count);
    }
    warning(ticked(package.manifest.name) + " compiles with more than one MSVC runtime "
            "library (" + counts + " compile commands): its dependencies are built for /" +
            wanted + ", and a target that uses another cannot link them");
  }
  job.runtime = *parse_msvc_runtime(wanted);
  state.msvc_runtime[job.profile_name] = wanted;
  if (auto written = write_state(job.dir / "state.json", state); !written) {
    return std::unexpected(written.error());
  }
  status("Using", "the MSVC runtime library /" + wanted + " of " +
                      ticked(package.manifest.name) + " for its dependencies");
  return true;
}

// The same for the macOS release and the architectures the project is built for.
Result<bool> follow_macos_target(BuildJob& job) {
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (this_os() != Os::macos || job.macos_followed ||
      recorded_for(state.prefixes, profile_name).empty()) {
    return false;
  }
  const auto text = read_file(job.build_dir / compile_commands);
  if (!text) {
    return false;
  }
  MacosTarget wanted = macos_target_used(*text);
  if (wanted == job.macos_target) {
    return false;
  }
  if (auto done = need_compiler(job); !done) {
    return std::unexpected(done.error());
  }
  if (!follows_macos_target(job.compiler)) {
    return false; // the toolchain file says it
  }
  job.macos_followed = true;
  job.macos_target = std::move(wanted);
  if (job.macos_target == MacosTarget{}) {
    state.macos_target.erase(profile_name);
  } else {
    state.macos_target[profile_name] = job.macos_target;
  }
  if (auto written = write_state(job.dir / "state.json", state); !written) {
    return std::unexpected(written.error());
  }
  status("Using", macos_target_text(job.macos_target) + " for the dependencies of " +
                      ticked(package.manifest.name) + ", as for itself");
  return true;
}

Result<bool> follow_project(BuildJob& job) {
  auto followed = follow_runtime(job);
  return followed && !*followed ? follow_macos_target(job) : followed;
}

// Every declaration taken so far in this build, not only the last configure's: what a project
// declares from a function of its own (CPM.cmake's), no file of it spells out, so the lockfile's
// record of one is used only once a configure has made it, and the next configure may not make
// it again before the store answers it.
Result<void> take_declarations(BuildJob& job, const std::vector<Request>& pending,
                               const std::vector<Declaration>& populate) {
  const Package& package = job.project.package;
  std::vector<Declaration> made = declarations_of(job.options.project_root, pending);
  made.insert(made.end(), populate.begin(), populate.end());
  for (std::size_t i = 0; i < made.size(); ++i) {
    const Declaration& declaration = made[i];
    const std::string id = declaration.name + '\n' + declaration.url + '\n' +
                           declaration.ref + '\n' + declaration.hash;
    if (!job.handled.insert(id).second) {
      const std::string reason = i < pending.size() ? pending[i].reason : std::string();
      return fail(ticked(package.manifest.name) + " declares " + ticked(declaration.name) +
                      (declaration.where.empty() ? "" : " at " + declaration.where) +
                      " with FetchContent, and its configure did not take what mud built" +
                      (reason.empty() ? "" : ": " + reason),
                  declined_declaration_help(declaration));
    }
    job.declared.push_back(declaration);
  }
  return {};
}

void say_left(const std::string& why) {
  status("Using", "FetchContent for the libraries the project declares, as CMake does: mud's "
                  "copies do not fit (" + why + ")");
}

// An open build takes the libraries the project declares from mud's store where that works, and
// leaves all of them to FetchContent where it does not, from then on: one that mud cannot
// build, or whose copy the project does not configure or build with. All of them, because what
// one fetched library links, another one brings. False when they were left already.
Result<bool> leave_declared(BuildJob& job, const std::string& why, bool say) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (!job.open || state.plain_fetch.contains(profile_name)) {
    return false;
  }
  state.plain_fetch.insert(profile_name);
  state.configured.erase(profile_name);
  state.hash.clear();
  if (auto written = write_state(job.dir / "state.json", state); !written) {
    return std::unexpected(written.error());
  }
  job.declared.clear();
  job.in_tree.clear();
  if (auto kept = keep_declared(lockfile_of(job.options), job.pinned_before, {}); !kept) {
    return std::unexpected(kept.error());
  }
  if (say) {
    say_left(why);
  }
  return true;
}

void start_declared(BuildJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  // What the lockfile pins before this build, which giving up on mud's copies leaves there: another
  // profile may use it, and a committed mud.lock is the project's.
  job.pinned_before = declared_names(lockfile_of(options));
  // A library a toolchain file's package manager provides goes with that file's settings, which
  // mud's store knows nothing of. Its programs for this machine are built from the same.
  if (job.open && (package.manifest.toolchain || !options.host_programs.empty())) {
    state.plain_fetch.insert(profile_name);
  }
  if (job.open && traced_file_edited(job.hook_dir)) {
    state.configured[profile_name].clear();
    state.hash.clear();
    job.current = false;
  }
}

Result<void> build_rounds(BuildJob& job) {
  for (;;) {
    BuildRound round;
    if (!job.current) {
      if (auto again = configure_project(job); !again) {
        return std::unexpected(again.error());
      } else if (*again) {
        continue;
      }
    }
    if (auto done = prepare_round(job, round); !done) {
      return std::unexpected(done.error());
    }
    if (auto again = build_own_programs(job, round); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (auto again = choose_targets(job, round); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (auto done = run_build(job, round); !done) {
      return std::unexpected(done.error());
    }
    if (auto again = record_by_ninja(job, round); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (round.ran.exit_code != 0) {
      if (auto again = answer_for_libraries(job, round); !again) {
        return std::unexpected(again.error());
      } else if (*again) {
        continue;
      }
      if (auto again = answer_for_project(job, round); !again) {
        return std::unexpected(again.error());
      } else if (*again) {
        continue;
      }
      return explain_failed_build(job, round);
    }
    if (auto again = follow_built(job, round); !again) {
      return std::unexpected(again.error());
    } else if (*again) {
      continue;
    }
    if (job.options.configure_only) {
      return {};
    }
    return record_built(job, round);
  }
}

Result<bool> configure_project(BuildJob& job) {
  if (auto done = prepare_libraries(job); !done) {
    return std::unexpected(done.error());
  }
  auto graph = build_libraries(job);
  if (!graph) {
    return std::unexpected(graph.error());
  } else if (!*graph) {
    return true;
  }
  if (auto done = record_libraries(job, **graph); !done) {
    return std::unexpected(done.error());
  }
  if (auto again = configure_with(job, **graph); !again || *again) {
    return again;
  }
  if (auto again = follow_configure(job, **graph); !again || *again) {
    return again;
  }
  warn_of_libraries(job, **graph);
  return false;
}

Result<void> prepare_libraries(BuildJob& job) {
  const BuildOptions& options = job.options;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (auto done = need_compiler(job); !done) {
    return std::unexpected(done.error());
  }
  if (!job.written_declarations) {
    job.written_declarations = written_declarations_of(options.project_root);
    // And those of the profile's last configure, which no file may spell out (CPM.cmake's):
    // without them it would be told of none, stop at each, and run a second time.
    if (has_requests(job.hook_dir)) {
      if (auto requests = read_requests(job.hook_dir)) {
        std::erase_if(*requests, [](const Request& request) {
          return request.kind != Request::Kind::fetch_content || request.url.empty();
        });
        for (Declaration& made : declarations_of(options.project_root, *requests)) {
          job.written_declarations->push_back(std::move(made));
        }
      }
    }
  }
  // Why libraries that nobody touched are built again.
  const int built_with = state.store_abi.try_emplace(profile_name, 13).first->second;
  if (built_with != mud_abi && !recorded_for(state.prefixes, profile_name).empty()) {
    status("Using", std::string(names::tool) + " " MUD_VERSION
                    ", which builds libraries in another way than the version before: "
                    "each is built once more, unless it has been already");
  }
  state.store_abi[profile_name] = mud_abi;
  if (const std::string name = toolchain_text(job.compiler);
      !job.toolchain_said && !state.toolchain_name.empty() && state.toolchain_name != name) {
    status("Using", name + " in place of " + state.toolchain_name);
    job.toolchain_said = true;
  }
  if (job.compiler.target && system_of(*job.compiler.target) != target_system()) {
    // mud.toml's settings by system are the target's.
    set_target_system(system_of(*job.compiler.target));
    auto again = load(options);
    if (!again) {
      return std::unexpected(again.error());
    }
    job.project = std::move(*again);
  }
  return {};
}

Result<std::optional<Graph>> build_libraries(BuildJob& job) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const bool plain_fetch = state.plain_fetch.contains(profile_name);
  const auto runs = state.host_programs.find(profile_name);
  auto graph = ensure_dependencies(
      package.manifest,
      DepsRequest{options.project_root, options.profile, options.jobs, job.declared,
                  plain_fetch ? std::vector<Declaration>{} : *job.written_declarations, job.runtime,
                  follows_macos_target(job.compiler) ? job.macos_target : MacosTarget{},
                  package.manifest.debug_dependencies, job.in_tree, job.open,
                  job.host ? &*job.host : nullptr, &job.host_manifest,
                  runs == state.host_programs.end()
                      ? std::set<std::string>()
                      : std::set<std::string>(runs->second.begin(), runs->second.end()),
                  !options.host_programs.empty(), lockfile_of(options)},
      job.compiler, job.tools);
  if (!graph) {
    // The project may be edited to ask for another target, because of this very failure, and
    // only a configure tells: the next build starts from the default, not from this one.
    if (state.macos_target.erase(profile_name) > 0) {
      state.configured.erase(profile_name);
      state.hash.clear();
      if (auto written = write_state(job.dir / "state.json", state); !written) {
        return std::unexpected(written.error());
      }
    }
    if (!job.declared.empty()) {
      auto left = leave_declared(job, graph.error().message);
      if (!left) {
        return std::unexpected(left.error());
      }
      if (*left) {
        return std::nullopt;
      }
    }
    return std::unexpected(graph.error());
  }
  return std::move(*graph);
}

Result<void> record_libraries(BuildJob& job, const Graph& graph) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  job.failure.packages = store_packages(graph);
  if (auto checked = check_member_names(job.project, graph); !checked) {
    return std::unexpected(checked.error());
  }
  job.source_dirs = source_folders(graph);
  job.hash = input_hash(options, job.project, job.tools);
  state.paths = path_sources(graph);
  state.machine = graph.machine;
  state.toolchain = toolchain_files(job.compiler);
  if (job.host) {
    state.toolchain.merge(toolchain_files(*job.host)); // of the programs that run here
  }
  state.toolchain_name = toolchain_text(job.compiler);
  record_toolchain(state, options, package.manifest, job.compiler, job.host.has_value(),
                   home_dir().value_or(fs::path()));
  state.msvc_environment.erase(profile_name);
  if (!job.compiler.environment_id.empty()) {
    state.msvc_environment[profile_name] = job.compiler.environment_id;
  }
  return {};
}

Result<bool> configure_with(BuildJob& job, const Graph& graph) {
  State& state = job.state;
  std::error_code ignored;
  Unanswered unanswered;
  // What the last configure printed, which stays there when this one does not come to run.
  const fs::path printed = configure_output_file(job.hook_dir);
  const auto before = fs::last_write_time(printed, ignored);
  auto done = regenerate(job.options, job.project, job.tools, job.compiler, graph, job.hash, state,
                         unanswered, job.shown_for_ninja);
  if (!done) {
    if (std::error_code none; fs::last_write_time(printed, none) != before && !none) {
      job.failure.output = read_file(printed).value_or("");
    }
    if (!job.suspected.empty()) { // it fails without them too: they are tried again next time
      state = read_state(job.dir / "state.json");
      state.plain_fetch.erase(job.profile_name);
      if (auto written = write_state(job.dir / "state.json", state); !written) {
        return std::unexpected(written.error());
      }
    }
    return std::unexpected(done.error());
  }
  state = read_state(job.dir / "state.json");
  if (!unanswered.plain_fetch.empty()) {
    auto left = leave_declared(job, unanswered.plain_fetch, false);
    if (!left) {
      return std::unexpected(left.error());
    }
    job.suspected = *left ? unanswered.plain_fetch : std::string();
    return true;
  }
  if (!job.suspected.empty() && !unanswered.any()) {
    say_left(std::exchange(job.suspected, {}));
  }
  if (unanswered.any()) {
    if (auto taken = take_declarations(job, unanswered.pending, unanswered.populate); !taken) {
      auto left = leave_declared(job, "the configure did not take one");
      if (left && *left) {
        return true;
      }
      Error error = std::move(taken.error());
      if (!left) {
        error.message += "; " + left.error().message;
        if (!left.error().help.empty()) {
          error.help += "; " + left.error().help;
        }
      }
      return std::unexpected(std::move(error));
    }
    job.in_tree.insert(unanswered.in_tree.begin(), unanswered.in_tree.end());
    return true;
  }
  return false;
}

Result<bool> follow_configure(BuildJob& job, const Graph& graph) {
  const Package& package = job.project.package;
  const Tools& tools = job.tools;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  auto followed = follow_project(job);
  if (!followed) {
    return std::unexpected(followed.error());
  }
  if (*followed) {
    return true;
  }
  if (job.open && package.manifest.toolchain && !job.compiler.target &&
      !state.asks_target.contains(profile_name) && is_cross_build(build_dir) &&
      !own_programs_run(tools, build_dir, {}).empty()) {
    State asking = state;
    asking.asks_target.insert(profile_name);
    // One that mud cannot read stays CMake's alone, as before.
    if (auto found = project_compiler_for(true, job.options, package.manifest, asking, tools,
                                          &job.host);
        found && found->target) {
      job.compiler = std::move(*found);
      state = std::move(asking);
      if (auto written = write_state(job.dir / "state.json", state); !written) {
        return std::unexpected(written.error());
      }
      return true;
    }
  }
  if (job.host && take_host_programs(state, profile_name, graph, tools, build_dir)) {
    return true;
  }
  return false;
}

void warn_of_libraries(BuildJob& job, const Graph& graph) {
  for (const std::string& message : graph.warnings) {
    warning(message);
  }
  if (job.project.workspace && !job.project.workspace->ignored_lockfiles.empty()) {
    warning(listed(job.project.workspace->ignored_lockfiles) +
            (job.project.workspace->ignored_lockfiles.size() == 1 ? " is" : " are") +
            " not used: the " + std::string(names::lockfile) +
            " of the workspace, at its root, pins every member's dependencies");
  }
}

Result<void> prepare_round(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  std::error_code ignored;
  // The root copy follows the profile that was built last.
  if (auto copied = refresh_compile_commands(options, build_dir); !copied) {
    return std::unexpected(copied.error());
  }

  // Remove any stale error file before building: Ninja may re-run CMake during the build step.
  if (is_wrapped(package) && !job.open) {
    fs::remove(build_dir / wrapped_error_file, ignored);
  }
  auto env = cmake_environment(job.compiler, state.pkgconfig[profile_name],
                               state.prefixes[profile_name],
                               job.dir / "toolchain" / (profile_name + ".cmake"), job.tools,
                               package.manifest);
  if (!env) {
    return std::unexpected(env.error());
  }
  round.env = std::move(*env);
  leave_out_toolchain(round.env, options, package.manifest);
  // Copied: `state` is read again after a configure.
  if (const auto recorded = state.dlls.find(profile_name); recorded != state.dlls.end()) {
    round.dlls = recorded->second;
  }
  add_dll_folders(round.env, {round.dlls.begin(), round.dlls.end()});
  if (auto free = check_build_files(build_dir); !free) {
    return std::unexpected(free.error());
  }
  return {};
}

Result<bool> build_own_programs(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  const Tools& tools = job.tools;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  // A build for another system: the programs of the project that it runs are built for this
  // machine first, and its commands name those (toolchain.md, "Programs that run on this
  // machine"). Where the target's own start here, they name those: CMake leaves them out for
  // every file that names a system. Ninja would go on with CMake's own commands after a configure that it runs, so it
  // is asked for that alone before.
  if (const auto target = state.built_for.find(profile_name);
      target != state.built_for.end() && (target->second.host || !target->second.foreign)) {
    const BuiltFor& built_for = target->second;
    if (job.current) {
      Command configure;
      configure.program = tools.ninja;
      configure.cwd = build_dir;
      configure.base_env = round.env;
      configure.args = {"build.ninja"};
      detail(display(configure));
      auto configured =
          verbosity() == Verbosity::verbose ? capture_and_print(configure) : capture(configure);
      project_files_changed();
      if (!configured) {
        return std::unexpected(configured.error());
      }
      if (configured->exit_code != 0) {
        // mud's own says why and what to do about it, or gives it what it lacks.
        job.configured_for_ninja = true;
        state.configured[profile_name].clear();
        job.current = false;
        return true;
      }
      round.configured_first = configured->out + configured->err;
    }
    const std::string emulator =
        built_for.emulator.empty() ? std::string() : built_for.emulator.front();
    const std::string configure = configure_id(build_dir, job.hook_dir);
    const bool given = recorded_for(state.own_programs_given, profile_name) == configure;
    std::set<std::string> programs(state.own_programs[profile_name].begin(),
                                   state.own_programs[profile_name].end());
    if (!given) {
      programs = own_programs_run(tools, build_dir, emulator);
    }
    if (!programs.empty()) {
      auto made = built_for.host ? build_host_programs(options, programs, job.project.name,
                                                       built_for.name, tools)
                                 : own_program_files(build_dir);
      if (!made) {
        return std::unexpected(made.error());
      }
      if (!given) {
        if (auto written = give_own_programs(build_dir, *made, emulator); !written) {
          return std::unexpected(written.error());
        }
      }
    }
    bool pinned = false; // by it, what only this machine's build needs
    if (!programs.empty() && state.hash == job.hash) {
      job.hash = input_hash(options, job.project, tools);
      pinned = std::exchange(state.hash, job.hash) != job.hash;
    }
    if (!given || pinned) {
      state.own_programs[profile_name] = {programs.begin(), programs.end()};
      state.own_programs_given[profile_name] = configure_id(build_dir, job.hook_dir);
      if (auto written = write_state(job.dir / "state.json", state); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  return false;
}

Result<bool> choose_targets(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  round.wanted.assign(options.host_programs.begin(), options.host_programs.end());
  bool missing_program = false;
  if (!round.wanted.empty()) {
    const auto programs = own_program_files(job.build_dir);
    for (const std::string& program : round.wanted) {
      if (!programs.contains(program) && job.current) {
        missing_program = true; // its CMake files may have been edited since
        break;
      }
      if (!programs.contains(program)) {
        return fail(ticked(job.project.name) + " has no program " + ticked(program) +
                        " in its build for this machine",
                    "its CMake files add it only where they build for the other system: add it "
                    "in every build");
      }
    }
  }
  if (missing_program) {
    job.state.configured[job.profile_name].clear();
    job.current = false;
    return true;
  }
  if (options.configure_only) {
    round.wanted = {"build.ninja"}; // again, when a CMake file was edited
  }
  for (const std::string& member : job.project.selected) {
    // Everything in its folder of the build, and through Ninja what that needs.
    round.wanted.push_back(member_part(member) + "/all");
  }
  return false;
}

Result<void> run_build(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  auto ran = run_ninja(job.tools, job.build_dir, std::move(round.env), options, round.wanted,
                       options.host_programs.empty()
                           ? job.project.built + " (" + job.profile_name + ")"
                           : listed(round.wanted) + " of " + job.project.built +
                                 " for this machine");
  if (!ran) {
    return std::unexpected(ran.error());
  }
  round.ran = std::move(*ran);
  round.ran.out.insert(0, round.configured_first);
  // A configure Ninja ran is recorded as mud's own is: what it printed, and what it found.
  round.by_ninja = ninja_configured(job.build_dir);
  return {};
}

Result<bool> record_by_ninja(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  const Tools& tools = job.tools;
  State& state = job.state;
  const Captured* const built = &round.ran;
  if (round.by_ninja) {
    (void)write_file(configure_output_file(job.hook_dir), built->out + built->err);
    if (job.open) {
      if (auto done = need_compiler(job); !done) {
        return std::unexpected(done.error());
      }
      const auto platform = hook_state(Graph{}, tools, job.compiler);
      if (!platform) {
        return std::unexpected(platform.error());
      }
      if (auto recorded =
              record_open_finds(job.build_dir, options.project_root, *platform, job.compiler);
          !recorded) {
        return std::unexpected(recorded.error());
      }
      if (downloads_outdated(options.project_root, job.hook_dir)) {
        state.configured[job.profile_name].clear();
        state.hash.clear();
        if (auto written = write_state(job.dir / "state.json", state); !written) {
          return std::unexpected(written.error());
        }
        if (built->exit_code == 0 && !job.configured_for_ninja) {
          job.configured_for_ninja = true;
          job.current = false;
          return true;
        }
      }
    }
  }
  return false;
}

Result<bool> answer_for_libraries(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const Captured* const built = &round.ran;
  // A file of a library is gone from the store: that library is built again.
  if (!entries_whole(state, profile_name)) {
    job.current = false;
    return true;
  }
  if (is_wrapped(package) && !job.open) {
    if (auto wrapped_error = read_wrapped_error(job.build_dir)) {
      return std::unexpected(std::move(*wrapped_error));
    }
  }
  // Ninja ran the configure again, and what it made may run a program that is for another
  // system: mud's own configure sees to those.
  if (round.by_ninja && job.compiler.target && !job.configured_for_ninja) {
    job.configured_for_ninja = true;
    state.configured[profile_name].clear();
    job.current = false;
    return true;
  }
  // Ninja ran the configure again, and it stopped at a new declaration.
  if (auto pending = pending_declarations(job.hook_dir);
      !pending.empty() && !state.plain_fetch.contains(profile_name)) {
    if (auto taken = take_declarations(job, pending, {}); !taken) {
      return std::unexpected(taken.error());
    }
    job.current = false;
    return true;
  }
  // Ninja ran the configure again, and it changed a declared library's targets.
  const auto changes = wrapped::imported_target_changes(built->out + built->err);
  if (!job.source_dirs && std::ranges::any_of(changes, &wrapped::ImportedTargetChange::absent)) {
    job.current = false; // which library makes the target, its source says
    return true;
  }
  if (auto changed = changed_declared_targets(
          changes, lockfile_of(options),
          is_wrapped(package) ? source_folder(options.project_root, package) : job.dir / "gen",
          job.hook_dir, job.source_dirs.value_or(std::map<std::string, fs::path>{}));
      !changed.empty()) {
    job.in_tree.insert(changed.begin(), changed.end());
    job.current = false;
    return true;
  }
  round.files = missing_files(built->out + built->err);
  if (const auto moved = moved_header_packages(round.files, lockfile_of(options),
                                               state.prefixes[profile_name], job.source_dirs);
      !moved.empty()) {
    if (job.source_dirs) {
      job.in_tree.insert(moved.begin(), moved.end());
    }
    job.current = false; // without the source folders: they are known then
    return true;
  }
  return false;
}

Result<bool> answer_for_project(BuildJob& job, BuildRound& round) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const Captured* const built = &round.ran;
  // Ninja ran the configure again, and it chose another runtime or macOS target.
  auto followed = follow_project(job);
  if (!followed) {
    return std::unexpected(followed.error());
  }
  if (*followed) {
    job.current = false;
    return true;
  }
  // Ninja ran the configure again, and it failed: mud's own says why and what to do about it,
  // or gives it what it lacks.
  if (!job.configured_for_ninja && (built->out + built->err)
                                           .find("rebuilding 'build.ninja': subcommand failed") !=
                                   std::string::npos) {
    job.configured_for_ninja = true;
    job.shown_for_ninja = without_colour(built->out + built->err);
    state.configured[profile_name].clear();
    job.current = false;
    return true;
  }
  // A first build that fails with mud's copies in it is tried with the project's own. Not
  // one after a build that went through: that one failed for what was edited since.
  if (!state.built.contains(profile_name) && !declared_names(lockfile_of(job.options)).empty()) {
    auto left = leave_declared(job, "the build failed with them");
    if (!left) {
      return std::unexpected(left.error());
    }
    if (*left) {
      job.current = false;
      return true;
    }
  }
  return false;
}

std::unexpected<Error> explain_failed_build(BuildJob& job, BuildRound& round) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& build_dir = job.build_dir;
  const Captured* const built = &round.ran;
  (void)refresh_compile_commands(options, build_dir);
  // Lookups the configure answered "not found" whose headers or libraries the failed
  // commands could not find (wrapped.md, "Lookups answered not found").
  std::set<std::string> known = dependency_names(package.manifest);
  for (const Dependency& dep : package.manifest.left_out) {
    known.insert(dep.name); // missing_dependency_help is about it
  }
  const std::vector<MissingLookup> explained =
      explaining_lookups(missing_lookups(build_dir, known), round.files);
  for (const MissingLookup& lookup : explained) {
    status("Missing", missing_text(lookup));
  }
  std::string help = explained.empty() ? std::string() : missing_help(explained.front());
  if (const std::string old_tool = old_tool_help(built->out + built->err, this_os());
      !old_tool.empty()) {
    help += (help.empty() ? "" : "; ") + old_tool;
  }
  if (const std::string lacking =
          lacking_help(round.files, state.prefixes[profile_name], host_os_release());
      !lacking.empty()) {
    help += (help.empty() ? "" : "; ") + lacking;
  }
  if (help.empty() && job.open) {
    std::set<std::string> added = dependency_names(package.manifest);
    if (const auto last = state.built_with.find(profile_name); last != state.built_with.end()) {
      for (const std::string& name : last->second) added.erase(name);
    }
    help = made_for_help(built->out + built->err, configured_requests(build_dir),
                         store_libraries(options.project_root, build_dir), added,
                         dependency_names(package.manifest), PackageNamer{});
  }
  if (help.empty()) {
    help = in_use_help(built->out + built->err);
  }
  if (help.empty()) {
    if (const auto home = home_dir()) {
      help = damaged_library_help(built->out + built->err, *home / "store");
    }
  }
  if (const auto target = state.built_for.find(profile_name);
      help.empty() && target != state.built_for.end() && target->second.foreign) {
    help = unstarted_program_help(built->out + built->err, build_dir, target->second.name,
                                  target->second.file, target->second.host);
  }
  if (help.empty() && (!is_wrapped(package) || !package.manifest.left_out.empty())) {
    if (!is_wrapped(package)) {
      help = own_header_help(built->out + built->err, job.project, options.project_root);
    }
    if (help.empty()) {
      help = missing_dependency_help(built->out + built->err, job.project, options.project_root,
                                     options.profile);
    }
    if (help.empty() && !job.project.workspace && !is_wrapped(package)) {
      help = left_out_source_help(built->out + built->err, options.project_root, package);
    }
    if (help.empty()) {
      help = missing_main_help(built->out + built->err, job.project, options.project_root);
    }
    if (help.empty() && !is_wrapped(package)) {
      help = unlinked_library_help(built->out + built->err, job.project, options.project_root);
    }
    if (help.empty() && !is_wrapped(package)) {
      help = hidden_header_help(built->out + built->err, job.project, options.project_root);
    }
  }
  job.failure.output = built->out + built->err;
  if (job.failure.packages.empty()) { // configured by an earlier run
    for (const StoreLibrary& library : store_libraries(options.project_root, build_dir)) {
      StorePackage used{library.meta.name, library.prefix, {}, library.meta.static_only};
      for (const auto& [name, key] : library.meta.deps) {
        used.deps.push_back(name);
      }
      job.failure.packages.push_back(std::move(used));
    }
  }
  return fail("building " + ticked(job.project.name) + " failed", help);
}

Result<bool> follow_built(BuildJob& job, BuildRound& round) {
  const Package& package = job.project.package;
  // A cache CMake rebuilt around the project's toolchain file can still build when the
  // compiler and Ninja are found without mud's (on Windows, from the MSVC environment).
  if (is_wrapped(package) && !job.open) {
    if (auto wrapped_error = read_wrapped_error(job.build_dir)) {
      return std::unexpected(std::move(*wrapped_error));
    }
  }
  // Ninja ran the configure again, and it chose another macOS: libraries for a newer one link
  // with no more than a warning.
  if (round.by_ninja) {
    auto followed = follow_macos_target(job);
    if (!followed) {
      return std::unexpected(followed.error());
    }
    if (*followed) {
      job.current = false;
      return true;
    }
  }
  return false;
}

Result<void> record_built(BuildJob& job, BuildRound& round) {
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (auto placed = place_dlls(package, job.build_dir, round.dlls); !placed) {
    return std::unexpected(placed.error());
  }
  if (auto placed = place_files(package_folders(job.project, job.options.project_root), job.build_dir);
      !placed) {
    return std::unexpected(placed.error());
  }
  const std::set<std::string> dependencies = dependency_names(package.manifest);
  std::vector<std::string> built_with(dependencies.begin(), dependencies.end());
  const auto last = state.built_with.find(profile_name);
  const bool other = is_wrapped(package) &&
                     (last == state.built_with.end() || last->second != built_with);
  if (other) {
    state.built_with[profile_name] = std::move(built_with);
  }
  const std::string& configured = recorded_for(state.configured, profile_name);
  const auto built = state.built.find(profile_name); // that there is one says that it was built
  const bool configured_anew =
      job.open && (built == state.built.end() || built->second != configured);
  if (configured_anew) {
    state.built[profile_name] = configured;
  }
  if (configured_anew || other) {
    if (auto written = write_state(job.dir / "state.json", state); !written) {
      return std::unexpected(written.error());
    }
  }
  if (auto copied = refresh_compile_commands(job.options, job.build_dir); !copied) {
    return std::unexpected(copied.error());
  }
  return {};
}

Result<void> keep_made_declarations(BuildJob& job, BuildEnd& end) {
  const BuildOptions& options = job.options;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  const fs::path& hook_dir = job.hook_dir;
  // The last configure, mud's or the one Ninja ran, went to the end: a recorded declaration is
  // gone when that configure did not make it and no FetchContent_Declare in the project's files
  // still names its source (a find_package the store answered can stand in for the
  // FetchContent call behind it). No log means no configure since the hook was last told
  // anything.
  end.configure = configure_id(job.build_dir, hook_dir);
  end.unseen = !job.current || recorded_for(state.seen, profile_name) != end.configure;
  if (end.unseen) {
    warn_sources_twice(job.project, job.build_dir);
  }
  if (end.unseen && has_requests(hook_dir)) {
    std::set<std::string> made;
    std::set<std::string> sources;
    for (const fs::path& file : project_cmake_files(options.project_root)) {
      if (auto text = read_file(file)) {
        for (std::string& source : wrapped::declared_sources(*text)) {
          sources.insert(without_credentials(source));
        }
      }
    }
    auto requests = read_requests(hook_dir);
    if (!requests) {
      return std::unexpected(requests.error());
    }
    for (const Request& request : *requests) {
      if (request.kind == Request::Kind::fetch_content &&
          request.answer == Request::Answer::store && !request.package.empty()) {
        made.insert(request.package);
      } else if (!request.url.empty()) {
        // Left to FetchContent in this profile: another one may take it from the store.
        sources.insert(without_credentials(request.url));
        end.fetched_by_cmake = end.fetched_by_cmake || state.plain_fetch.contains(profile_name);
      }
    }
    // FetchContent_Populate is not the hook's to see: its declarations were made when mud's
    // configure gave them their sources.
    for (const std::string& name : state.populated[std::string(to_string(options.profile))]) {
      made.insert(name);
    }
    auto kept = keep_declared(lockfile_of(options), made, sources);
    if (!kept) {
      return std::unexpected(kept.error());
    }
    if (*kept && state.hash == job.hash) {
      state.hash = input_hash(options, job.project, job.tools);
      if (auto written = write_state(job.dir / "state.json", state); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  return {};
}

void say_taken(BuildJob& job, BuildEnd& end) {
  const BuildOptions& options = job.options;
  const Package& package = job.project.package;
  // Which kind of build it was, after one line, never more, while a project's own CMake may take
  // anything from the machine (wrapped.md, "What is said").
  end.kind = ", isolated";
  const bool has_dependencies =
      !package.manifest.dependencies.empty() || !package.manifest.dev_dependencies.empty();
  if (end.unseen && (job.open || (is_wrapped(package) && has_dependencies))) {
    // Whether the project really took each library mud.toml gives it (wrapped.md, "Where a
    // package comes from").
    const PackageNamer namer;
    const Lookups lookups = configured_lookups(job.build_dir, namer);
    const std::vector<StoreLibrary> store =
        has_dependencies ? store_libraries(options.project_root, job.build_dir)
                         : std::vector<StoreLibrary>{};
    const std::vector<UsedPackage> used =
        used_packages(options.project_root, lookups, store, namer);
    end.from_machine = static_cast<std::size_t>(std::ranges::count_if(
        used, [](const UsedPackage& one) { return !one.machine.empty(); }));
    end.downloaded = lookups.downloads.size();
    for (const auto* deps : {&package.manifest.dependencies, &package.manifest.dev_dependencies}) {
      for (const Dependency& dep : *deps) {
        const auto result = taken(dep.name, store, used);
        if (!result) {
          continue;
        }
        // What only the tests use may wait for a build of them.
        if (!result->store && result->machine.empty() &&
            deps == &package.manifest.dev_dependencies) {
          continue;
        }
        if (const std::string text = taken_text(dep.name, *result); !text.empty()) {
          warning(text);
        }
      }
    }
  }
}

void say_unbuilt(BuildJob& job, BuildEnd& end) {
  const Package& package = job.project.package;
  // The libraries that mud does not build: named and counted, and for one that it could build, the
  // command that switches (manifest.md, "What is said").
  if (!package.manifest.unbuilt.empty()) {
    const auto index = end.unseen ? load_index() : Result<Index>(Index{});
    for (const FoundUnbuilt& found : read_found_unbuilt(job.hook_dir)) {
      if (found.origin == FoundUnbuilt::Origin::platform) {
        continue;
      }
      const bool own = found.origin == FoundUnbuilt::Origin::prebuilt &&
                       resolves_inside(fs::path(found.folder), job.options.project_root);
      ++(own ? end.prebuilt : end.not_built);
      if (end.unseen && index && !version_to_build(*index, found.name, target_system()).empty()) {
        status("Using", found.name +
                            (own ? ", prebuilt in this project: "
                             : found.origin == FoundUnbuilt::Origin::prebuilt
                                 ? ", prebuilt on this machine: "
                                 : " from this machine: ") +
                            build_instead(found.name) + " has mud build it instead");
      }
    }
  }
}

void say_from_machine(BuildJob& job, BuildEnd& end) {
  const Package& package = job.project.package;
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (job.open) {
    if (end.not_built > 0) {
      end.from_machine += end.unseen ? end.not_built : 0;
      state.machine_unused.erase(profile_name);
    }
    const std::string used = machine_use_text(end.from_machine, end.downloaded);
    if (end.unseen) {
      if (used.empty()) {
        state.machine_unused.insert(profile_name);
      } else {
        state.machine_unused.erase(profile_name);
      }
    }
    const bool one = end.from_machine + end.downloaded == 1;
    const std::string which = one ? "it" : "them";
    const std::string tool(names::tool);
    const bool manifest = has_manifest(job.options.project_root);
    if (!end.unseen) {
      // Said when it was configured.
    } else if (!used.empty()) {
      status("Using", used + ": " + tool + " status lists " + which +
                          (manifest ? "" : ", " + tool + " init records " + which));
    } else if (!end.fetched_by_cmake) { // else isolated it may not build
      status("Using", "no library from this machine: to keep it so, " +
                          (manifest ? "delete `from-machine = [\"*\"]` from " +
                                          std::string(names::manifest)
                                    : "run " + ticked(tool + " init --isolated")));
    }
    end.kind = state.machine_unused.contains(profile_name) ? ", no library from this machine"
                                                           : ", not isolated";
  } else if (const std::size_t listed = package.manifest.from_machine.size() +
                                        package.manifest.pkg_config_from_machine.size() +
                                        package.manifest.variables_from_machine.size();
             listed + end.not_built > 0) {
    const std::size_t machine = listed + end.not_built;
    if (end.unseen && listed > 0) {
      status("Using", std::to_string(machine) + (machine == 1 ? " package" : " packages") +
                          " from this machine, not isolated: see " + std::string(names::tool) +
                          " status");
    }
    end.kind = ", isolated but for " + std::to_string(machine);
  }
  if (end.prebuilt > 0) {
    end.kind += ", with " + std::to_string(end.prebuilt) + " prebuilt";
  }
}

Result<void> finish_build(BuildJob& job, BuildEnd& end) {
  State& state = job.state;
  const std::string& profile_name = job.profile_name;
  if (end.unseen) {
    state.seen[profile_name] = end.configure;
    if (auto written = write_state(job.dir / "state.json", state); !written) {
      return std::unexpected(written.error());
    }
  }
  say_held_warnings();
  char seconds[32] = {};
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - job.started;
  std::snprintf(seconds, sizeof seconds, "%.2fs", elapsed.count());
  status("Finished", profile_name +
                         (job.compiler.target ? " for " + job.compiler.target->name : "") +
                         " in " + seconds + end.kind);
  return {};
}

// A CTest regular expression that matches exactly the given test names.
std::string exact_names(const std::set<std::string>& names) {
  std::string pattern;
  for (const std::string& name : names) {
    pattern += pattern.empty() ? "^(" : "|";
    for (const char c : name) {
      // Native test names hold letters, digits and `_ . + -`; a wrapped project's may hold
      // anything, so every character a CMake regular expression gives a meaning is escaped.
      if (std::string_view("^$.[]|()*+?\\").find(c) != std::string_view::npos) {
        pattern += '\\';
      }
      pattern += c;
    }
  }
  return pattern + ")$";
}

// The tests CTest lists for a build directory.
Result<std::vector<wrapped::Test>> list_tests(const Tools& tools, const fs::path& build_dir) {
  Command ctest;
  ctest.program = tools.cmake.parent_path() / "ctest";
  ctest.args = {"--show-only=json-v1", "--test-dir", build_dir.generic_string()};
  detail(display(ctest));
  auto listed = capture(ctest);
  if (!listed) {
    return std::unexpected(listed.error());
  }
  if (listed->exit_code != 0) {
    return fail("cannot list the tests of " + build_dir.string() + ": " + listed->err);
  }
  return wrapped::parse_tests(listed->out);
}

// Whether `name` is the file name of `program`. On Windows it may leave out the .exe.
bool has_file_name(const fs::path& program, const std::string& name) {
  if (program.filename() == fs::path(name)) {
    return true;
  }
#ifdef _WIN32
  return same_path(program.extension().generic_string(), ".exe") &&
         program.stem() == fs::path(name);
#else
  return false;
#endif
}

// wrapped.md, "Commands": the executables to choose from are those of the File API reply
// that are not the command of a CTest test.
Result<wrapped::Executable> choose_executable(const BuildResult& built, const Tools& tools,
                                              const std::string& bin) {
  auto all = wrapped::executables(built.build_dir);
  if (!all) {
    return std::unexpected(all.error());
  }
  auto tests = list_tests(tools, built.build_dir);
  if (!tests) {
    return std::unexpected(tests.error());
  }
  std::set<std::string> test_programs;
  for (const wrapped::Test& test : *tests) {
    if (!test.command.empty()) {
      test_programs.insert(normalized_path(test.command));
    }
  }
  std::vector<wrapped::Executable> candidates;
  std::vector<std::string> names;
  for (const wrapped::Executable& executable : *all) {
    if (!test_programs.contains(normalized_path(executable.file))) {
      names.push_back(executable.name);
      candidates.push_back(executable);
    }
  }
  // When every executable is a test's program, any of them may be meant.
  if (candidates.empty()) {
    candidates = *all;
    for (const wrapped::Executable& executable : candidates) {
      names.push_back(executable.name);
    }
  }
  const std::string package_name = ticked(built.package.manifest.name);
  if (candidates.empty()) {
    return fail("package " + package_name + " has no executable to run",
                "its CMake defines no executable", exit_usage);
  }
  if (bin.empty()) {
    if (candidates.size() > 1) {
      return fail("package " + package_name + " has several executables",
                  "choose one with `--bin <name>`: " + listed(names), exit_usage);
    }
    return candidates.front();
  }
  // `--bin` may name any executable, a test's program included.
  for (const wrapped::Executable& executable : *all) {
    if (executable.name == bin) {
      return executable;
    }
  }
  for (const wrapped::Executable& executable : *all) {
    if (has_file_name(executable.file, bin)) {
      return executable;
    }
  }
  std::vector<std::string> all_names;
  for (const wrapped::Executable& executable : *all) {
    all_names.push_back(executable.name);
  }
  return fail("package " + package_name + " has no executable named " + ticked(bin),
              "its executables: " + listed(all_names), exit_usage);
}

// Builds one target, so an executable excluded from `all` is always up to date before running.
Result<void> build_target(const BuildResult& built, const Tools& tools, const std::string& target,
                          const BuildOptions& options) {
  const State state = read_state(work_dir(options) / "state.json");
  const auto pkgconfig = state.pkgconfig.find(std::string(to_string(options.profile)));
  const auto store = state.prefixes.find(std::string(to_string(options.profile)));
  auto compiler =
      project_compiler_for(false, options, built.package.manifest, state, tools);
  if (!compiler) {
    return std::unexpected(compiler.error());
  }
  auto env = cmake_environment(
      *compiler,
      pkgconfig == state.pkgconfig.end() ? std::vector<std::string>() : pkgconfig->second,
      store == state.prefixes.end() ? std::vector<std::string>() : store->second,
      work_dir(options) / "toolchain" /
          (std::string(to_string(options.profile)) + ".cmake"),
      tools, built.package.manifest);
  if (!env) {
    return std::unexpected(env.error());
  }
  const auto recorded_dlls = state.dlls.find(std::string(to_string(options.profile)));
  const std::vector<std::string> dlls =
      recorded_dlls == state.dlls.end() ? std::vector<std::string>() : recorded_dlls->second;
  add_dll_folders(*env, {dlls.begin(), dlls.end()});
  std::error_code ignored;
  fs::remove(built.build_dir / wrapped_error_file, ignored);
  auto ran = run_ninja(tools, built.build_dir, std::move(*env), options, {target},
                       versioned(built.package.manifest) + " (" +
                           std::string(to_string(options.profile)) + ")");
  if (!ran) {
    return std::unexpected(ran.error());
  }
  // An open build keeps the project's own toolchain file.
  auto wrapped_error = is_open(built.package.manifest) ? std::nullopt
                                                       : read_wrapped_error(built.build_dir);
  if (ran->exit_code != 0) {
    if (wrapped_error) return std::unexpected(std::move(*wrapped_error));
    (void)refresh_compile_commands(options, built.build_dir);
    return fail("building " + ticked(target) + " failed");
  }
  if (wrapped_error) return std::unexpected(std::move(*wrapped_error));
  if (auto placed = place_dlls(built.package, built.build_dir, dlls); !placed) {
    return std::unexpected(placed.error());
  }
  if (auto copied = refresh_compile_commands(options, built.build_dir); !copied) {
    return std::unexpected(copied.error());
  }
  return {};
}

// Windows: `command` starts a program of `build_dir`, which finds the DLLs of this machine's libraries
// along PATH alone: they are not copied beside it.
void reach_machine_dlls([[maybe_unused]] Command& command, [[maybe_unused]] const fs::path& build_dir) {
#ifdef _WIN32
  const auto dlls = machine_dlls(read_found_unbuilt(build_dir / names::project_hook_dir));
  if (!dlls.empty()) {
    std::map<std::string, std::string> env = {{"PATH", get_env("PATH").value_or("")}};
    add_dll_folders(env, dlls);
    command.env["PATH"] = env["PATH"];
  }
#endif
}

// Says what runs, and runs it: a program of the build, for a target through the emulator its toolchain file names, as
// CTest does.
Result<int> run_built(Command program, const BuildOptions& options) {
  const State state = read_state(work_dir(options) / "state.json");
  const auto known = state.built_for.find(std::string(to_string(options.profile)));
  fs::path file = program.program;
  std::error_code error;
  if (known != state.built_for.end() && !known->second.suffix.empty() &&
      !fs::exists(file, error)) {
    file += known->second.suffix;
    program.program = file;
  }
  const std::string name = generic_relative(file, options.project_root);
  status("Running", name);
  reach_machine_dlls(program, work_dir(options) / "build" / to_string(options.profile));
  // The shell says what ended a program that it starts itself, and nobody that of one mud starts.
  const auto run_and_say = [&]() -> Result<int> {
    Ended ended;
    auto ran = run(program, &ended);
    if (!ended.by.empty()) {
      print_error(Error{ticked(name) + " was ended by " + ended.by, {}, exit_failure});
    }
    return ran;
  };
  if (known == state.built_for.end()) {
    detail(display(program));
    return run_and_say();
  }
  const std::vector<std::string>& emulator = known->second.emulator;
  if (!emulator.empty()) {
    program.args.insert(program.args.begin(), file.string());
    program.args.insert(program.args.begin(), emulator.begin() + 1, emulator.end());
    program.program = emulator.front();
  }
  detail(display(program));
  auto ran = run_and_say();
  if (!ran && emulator.empty()) {
    return fail(ticked(generic_relative(file, options.project_root)) + " is for " +
                    known->second.name + ", and this machine cannot start it",
                "copy it to such a system, or set CMAKE_CROSSCOMPILING_EMULATOR in " +
                    ticked(known->second.file) + " to a program that runs it here");
  }
  return ran;
}

// "`src/Main.cpp` is not found by that name, which is in lower case: ", when `src` has such a file.
std::string main_in_other_case(const fs::path& src) {
  std::error_code error;
  for (const fs::directory_entry& entry : fs::directory_iterator(src, error)) {
    const std::string name = entry.path().filename().string();
    std::string lower = name;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return std::tolower(c); });
    if (name != lower && (lower == "main.cpp" || lower == "main.cc" || lower == "main.cxx" ||
                          lower == "main.c")) {
      return "rename " + ticked("src/" + name) + " to " + ticked("src/" + lower) + ", or ";
    }
  }
  return {};
}

// build_package, whose error also says how to go back when a library that mud.toml moved to mud
// may be why.
Result<BuildResult> build_project(const BuildOptions& options, Project project,
                                  const Tools& tools,
                                  std::chrono::steady_clock::time_point started) {
  const Manifest manifest = project.package.manifest;
  const bool wrapped = is_wrapped(project.package);
  Failure failure;
  auto built = build_package(options, std::move(project), tools, started, failure);
  if (built || !wrapped) {
    return built;
  }
  // Whatever stopped it, a project that a library was just moved into has a way back.
  std::optional<std::set<std::string>> before;
  const State state = read_state(work_dir(options) / "state.json");
  if (const auto last = state.built_with.find(std::string(to_string(options.profile)));
      last != state.built_with.end()) {
    before.emplace(last->second.begin(), last->second.end());
  }
  if (!before && !is_open(manifest)) {
    return built; // nothing says that it ever built without
  }
  Error error = std::move(built.error());
  if (const std::string back = way_back(dependency_names(manifest), before, error, failure,
                                        added_along(options.project_root));
      !back.empty()) {
    error.help += (error.help.empty() ? "" : "; ") + back;
  }
  return std::unexpected(std::move(error));
}

} // namespace

fs::path last_work_dir(const fs::path& project_root) {
  const fs::path own = project_root / names::project_dir;
  const auto name = read_file(own / names::last_target);
  // One part of a path, whatever the file says.
  return !name || fs::path(*name).filename() != fs::path(*name) || *name == ".."
             ? own
             : own / names::targets_dir / *name;
}

std::optional<std::string> recorded_target(const fs::path& project_root) {
  if (!own_project_dir(project_root).value_or(false)) {
    return std::nullopt;
  }
  const State state = read_state(last_work_dir(project_root) / "state.json");
  for (const char* profile : {"dev", "release"}) {
    if (const auto known = state.built_for.find(profile); known != state.built_for.end()) {
      return "the toolchain file " + ticked(known->second.file) + ", for " + known->second.name;
    }
  }
  return std::nullopt;
}

Result<BuildResult> build(const BuildOptions& options, FileLock* keep) {
  auto lock = lock_project(options.project_root);
  if (!lock) {
    return std::unexpected(lock.error());
  }
  auto project = load(options);
  if (!project) {
    return std::unexpected(project.error());
  }
  const auto started = std::chrono::steady_clock::now();
  auto tools = ensure_tools();
  if (!tools) {
    return std::unexpected(tools.error());
  }
  auto built = build_project(options, std::move(*project), *tools, started);
  if (keep != nullptr) {
    *keep = std::move(*lock);
  }
  return built;
}

Result<int> run(const BuildOptions& options, const std::string& bin,
                const std::vector<std::string>& args, const std::filesystem::path& cwd) {
  auto lock = lock_project(options.project_root);
  if (!lock) {
    return std::unexpected(lock.error());
  }
  auto project = load(options);
  if (!project) {
    return std::unexpected(project.error());
  }
  if (is_wrapped(project->package)) {
    const auto started = std::chrono::steady_clock::now();
    auto tools = ensure_tools();
    if (!tools) {
      return std::unexpected(tools.error());
    }
    auto built = build_project(options, std::move(*project), *tools, started);
    if (!built) {
      return std::unexpected(built.error());
    }
    auto chosen = choose_executable(*built, *tools, bin);
    if (!chosen) {
      return std::unexpected(chosen.error());
    }
    if (auto made = build_target(*built, *tools, chosen->name, options); !made) {
      return std::unexpected(made.error());
    }
    lock->release();
    Command program;
    program.program = chosen->file;
    program.args = args;
    program.cwd = cwd;
    return run_built(std::move(program), options);
  }

  // The choice is checked before anything is built.
  const std::vector<Target>& executables = project->package.executables;
  const std::string package_name = ticked(project->name);
  std::string name = bin;
  if (executables.empty()) {
    return fail("package " + package_name + " has no executable to run",
                main_in_other_case(options.project_root / "src") + "add src/main.cpp, or a [[bin]] table in " + std::string(names::manifest),
                exit_usage);
  }
  if (name.empty() && executables.size() > 1) {
    return fail("package " + package_name + " has several executables",
                "choose one with `--bin <name>`: " + names_of(executables), exit_usage);
  }
  if (name.empty()) {
    name = executables.front().name;
  } else if (!has_target(executables, name)) {
    return fail("package " + package_name + " has no executable named " + ticked(name),
                "its executables: " + names_of(executables), exit_usage);
  }

  const auto started = std::chrono::steady_clock::now();
  auto tools = ensure_tools();
  if (!tools) {
    return std::unexpected(tools.error());
  }
  auto built = build_project(options, std::move(*project), *tools, started);
  if (!built) {
    return std::unexpected(built.error());
  }
  // The program may run for as long as it likes; the project is free again.
  lock->release();

  Command program;
  // build.cmake may have given it another name or folder, and one with windows is in a bundle on macOS.
  auto all = wrapped::executables(built->build_dir);
  if (!all) {
    return std::unexpected(all.error());
  }
  const auto known = std::ranges::find(*all, "bin_" + name, &wrapped::Executable::name);
  program.program = known != all->end() ? known->file : built->build_dir / "bin" / name;
  // It is started, and shown, by its name alone.
  if (program.program.extension() == ".exe" && !program.program.stem().has_extension()) {
    program.program.replace_extension();
  }
  program.args = args;
  program.cwd = cwd;
  return run_built(std::move(program), options);
}

Result<int> test(const BuildOptions& options, const std::vector<std::string>& names) {
  auto lock = lock_project(options.project_root);
  if (!lock) {
    return std::unexpected(lock.error());
  }
  auto project = load(options);
  if (!project) {
    return std::unexpected(project.error());
  }
  const Package& package = project->package;
  const std::set<std::string> chosen(names.begin(), names.end());
  // CTest reads the tests of a folder of the build and those below it: the whole build's, or each
  // selected member's.
  struct TestFolder {
    std::string dir;                // relative to the build folder; empty for that itself
    std::vector<std::string> tests; // their names
  };
  std::vector<TestFolder> folders;
  // The tests of a project's own CMake, or that a script adds, are what CTest lists, known only
  // once they are built (wrapped.md, "Commands").
  bool listed_by_ctest = is_wrapped(package) || package.script;
  const auto names_in = [](const Package& one) {
    std::vector<std::string> out;
    std::ranges::transform(one.tests, std::back_inserter(out), &Target::name);
    std::ranges::transform(one.script_tests, std::back_inserter(out), &ScriptTest::name);
    return out;
  };
  if (project->selected.empty()) {
    folders.push_back({"", names_in(package)});
  }
  for (const Package& member : project->members) {
    const std::string& name = member.manifest.name;
    if (!project->selected.empty()) {
      if (std::ranges::find(project->selected, name) == project->selected.end()) {
        continue;
      }
      folders.push_back({member_part(name), names_in(member)});
    }
    listed_by_ctest = listed_by_ctest || member.script;
  }
  // Of each test that is a script, what starts it, when that is a program of this machine by its name.
  std::map<std::string, std::string> started_by;
  for (const PackageFolder& one : package_folders(*project, options.project_root)) {
    for (const ScriptTest& test : one.package->script_tests) {
      const std::string& word = test.command.front();
      if (word.find_first_of("/{") == std::string::npos) started_by.emplace(test.name, word);
    }
  }
  const std::string subject = project->workspace && project->selected.size() != 1
                                  ? project->name
                                  : "package " + ticked(project->name);
  const auto check_chosen = [&]() -> Result<void> {
    std::set<std::string> known;
    for (const TestFolder& folder : folders) {
      known.insert(folder.tests.begin(), folder.tests.end());
    }
    for (const std::string& name : chosen) {
      if (!known.contains(name)) {
        return fail(subject + " has no test named " + ticked(name),
                    known.empty() ? "it has no tests"
                                  : "its tests: " + listed({known.begin(), known.end()}),
                    exit_usage);
      }
    }
    return {};
  };
  if (!listed_by_ctest) {
    if (auto checked = check_chosen(); !checked) {
      return std::unexpected(checked.error());
    }
  }

  const auto started = std::chrono::steady_clock::now();
  auto tools = ensure_tools();
  if (!tools) {
    return std::unexpected(tools.error());
  }
  auto built = build_project(options, std::move(*project), *tools, started);
  if (!built) {
    return std::unexpected(built.error());
  }
  const auto path_of = [&](const TestFolder& folder) {
    return folder.dir.empty() ? built->build_dir : built->build_dir / folder.dir;
  };
  if (listed_by_ctest) {
    for (TestFolder& folder : folders) {
      auto tests = list_tests(*tools, path_of(folder));
      if (!tests) {
        return std::unexpected(tests.error());
      }
      folder.tests.clear();
      for (const wrapped::Test& test : *tests) {
        folder.tests.push_back(test.name);
      }
    }
    if (auto checked = check_chosen(); !checked) {
      return std::unexpected(checked.error());
    }
  }
  std::size_t count = 0;
  for (TestFolder& folder : folders) {
    if (!chosen.empty()) {
      std::erase_if(folder.tests, [&](const std::string& name) { return !chosen.contains(name); });
    }
    count += folder.tests.size();
  }
  if (count == 0) {
    status("Testing", "no tests");
    return 0;
  }
  status("Testing", count == 1 ? "1 test" : std::to_string(count) + " tests");

  bool passed = true;
  for (const TestFolder& folder : folders) {
    if (folder.tests.empty()) {
      continue;
    }
    Command ctest;
    // CTest is installed beside CMake.
    ctest.program = tools->cmake.parent_path() / "ctest";
    ctest.args = {"--test-dir", path_of(folder).generic_string(),
                  verbosity() == Verbosity::verbose ? "--verbose" : "--output-on-failure"};
    reach_machine_dlls(ctest, work_dir(options) / "build" / to_string(options.profile));
    // Its results once more, for what mud says of them on Windows.
    const fs::path results = path_of(folder) / "mud-tests.xml";
    if (this_os() == Os::windows) {
      std::error_code error;
      fs::remove(results, error);
      ctest.args.insert(ctest.args.end(), {"--output-junit", results.generic_string()});
      // Else CTest lets Windows open its error window for a test that crashes or does not find a
      // DLL, and waits until somebody closes it.
      ctest.args.insert(ctest.args.end(), {"--interactive-debug-mode", "0"});
    }
    if (!chosen.empty()) {
      ctest.args.insert(ctest.args.end(), {"-R", exact_names(chosen)});
    }
    detail(display(ctest));
    // The results are what the user asked for, so they go to stdout untouched; when quiet,
    // only those of a failing run.
    Result<int> code = 0;
    if (verbosity() == Verbosity::quiet) {
      auto captured = capture(ctest);
      if (!captured) {
        return std::unexpected(captured.error());
      }
      code = captured->exit_code;
      if (*code != 0) {
        print_tool_output(*captured, stdout);
      }
    } else {
      code = run(ctest);
    }
    if (!code) {
      return std::unexpected(code.error());
    }
    passed = passed && *code == 0;
    for (const std::string& test : *code != 0 ? folder.tests : std::vector<std::string>()) {
      const auto by = started_by.find(test);
      if (by == started_by.end() || find_program(by->second)) continue;
      print_error(Error{"test " + ticked(test) + " starts with " + ticked(by->second) +
                            ", and there is no such program on your PATH",
                        "install it, or write a file of the project with its folder, as in `script = "
                        "[\"./" + by->second + "\"]`",
                        exit_failure});
    }
    if (*code != 0 && this_os() == Os::windows) {
      for (const std::string& test : ended_tests(read_file(results).value_or(""))) {
        print_error(Error{test, {}, exit_failure});
      }
    }
  }
  if (const State state = read_state(work_dir(options) / "state.json");
      !passed) {
    const auto known = state.built_for.find(std::string(to_string(options.profile)));
    if (known != state.built_for.end() && known->second.emulator.empty()) {
      warning("the tests are for " + known->second.name + ": where this machine cannot start "
              "them, set CMAKE_CROSSCOMPILING_EMULATOR in " + ticked(known->second.file) +
              " to a program that does");
    }
  }
  return passed ? 0 : 1;
}

std::string isolation_obstacle(const fs::path& project_root) {
  if (!own_project_dir(project_root).value_or(false)) {
    return {};
  }
  const fs::path dir = project_root / names::project_dir;
  const State state = read_state(dir / "state.json");
  for (const char* profile : {"dev", "release"}) {
    const fs::path hook_dir = dir / "build" / profile / names::project_hook_dir;
    if (const auto downloads = recorded_downloads(hook_dir); !downloads.empty()) {
      return "its configure downloads files with no hash (" + downloads.front().second + ")";
    }
    if (state.plain_fetch.contains(profile) && !find_project_toolchain(project_root, true)) {
      return "mud's copies of the libraries it declares with FetchContent do not fit it";
    }
  }
  return {};
}

std::optional<std::vector<std::filesystem::path>>
recorded_prefixes(const std::filesystem::path& project_root, ProfileName profile) {
  if (!own_project_dir(project_root).value_or(false)) {
    return std::nullopt;
  }
  const State state = read_state(last_work_dir(project_root) / "state.json");
  const auto recorded = state.prefixes.find(std::string(to_string(profile)));
  if (recorded == state.prefixes.end()) {
    return std::nullopt;
  }
  return std::vector<fs::path>(recorded->second.begin(), recorded->second.end());
}

BuiltPackages built_packages(const std::filesystem::path& project_root) {
  BuiltPackages built;
  for (const ProfileName profile : {ProfileName::release, ProfileName::dev}) {
    for (const fs::path& prefix :
         recorded_prefixes(project_root, profile).value_or(std::vector<fs::path>())) {
      const auto text = read_file(prefix / names::entry_meta);
      const auto meta = text ? parse_meta(*text) : Result<EntryMeta>(std::unexpected(text.error()));
      if (!meta) {
        continue;
      }
      BuiltPackage& package = built[meta->name];
      if (package.version != meta->version || package.source != meta->source) {
        package = BuiltPackage{meta->version, meta->source, {}};
      }
      for (const auto& [dep, key] : meta->deps) {
        package.deps.insert(dep);
      }
    }
  }
  return built;
}

bool leaves_declared(const std::filesystem::path& project_root, ProfileName profile) {
  return own_project_dir(project_root).value_or(false) &&
         read_state(last_work_dir(project_root) / "state.json")
             .plain_fetch.contains(std::string(to_string(profile)));
}

Result<void> clean(const std::filesystem::path& project_root) {
  // Taken only when .mud/ exists, so that cleaning an unbuilt project creates nothing.
  // The lock file itself is never deleted (store.md, "Locks"), so .mud/ and .mud/lock remain.
  // Links in .mud are removed, never followed, and never kept: cleaning is how a project gets
  // rid of those lock_project refuses.
  const fs::path mud_dir = project_root / names::project_dir;
  const fs::path cc_path = project_root / compile_commands;
  std::error_code cc_error;
  const bool has_cc = fs::exists(fs::symlink_status(cc_path, cc_error));
  std::string removed_dir;
  bool removed_link = false; // .mud/lock, which was one
  const auto say_removed = [&] {
    if (!removed_dir.empty() || has_cc) {
      status("Removing", removed_dir + (removed_dir.empty() || !has_cc ? "" : " and ") +
                             std::string(has_cc ? compile_commands : ""));
    }
  };
  FileLock lock;
  std::error_code status_error;
  const fs::file_status mud_status = fs::symlink_status(mud_dir, status_error);
  if (fs::is_directory(mud_status)) {
    const fs::path lock_path = mud_dir / names::project_lock;
    if (fs::is_symlink(fs::symlink_status(lock_path, status_error))) {
      status("Removing", std::string(names::project_dir) + "/" + std::string(names::project_lock));
      std::error_code remove_error;
      fs::remove(lock_path, remove_error);
      if (remove_error) {
        return fail("cannot remove " + lock_path.string() + ": " + os_message(remove_error));
      }
      removed_link = true;
    }
    auto locked = lock_file(lock_path, [] {
      status("Waiting", "for another mud process to finish with this project");
    });
    if (!locked) {
      return std::unexpected(locked.error());
    }
    lock = std::move(*locked);

    // Cleaning is what makes everything of the project anew, and a library that is a folder on
    // this machine is part of what the user works on (store.md, "Path sources").
    std::vector<fs::path> states = {mud_dir / "state.json",
                                    mud_dir / names::host_dir / "state.json"};
    const fs::path targets = mud_dir / names::targets_dir;
    if (fs::is_directory(fs::symlink_status(targets, status_error))) {
      for (fs::directory_iterator it(targets, status_error), end; !status_error && it != end;
           it.increment(status_error)) {
        if (std::error_code error; fs::is_directory(it->symlink_status(error))) {
          states.push_back(it->path() / "state.json");
        }
      }
    }
    std::erase_if(states, [](const fs::path& path) {
      std::error_code error;
      return !fs::is_regular_file(fs::symlink_status(path, error));
    });
    const auto home = home_dir();
    if (home && !states.empty()) {
      std::set<std::string> prefixes;
      for (const fs::path& path : states) {
        for (const auto& [profile, used] : read_state(path).prefixes) {
          prefixes.insert(used.begin(), used.end());
        }
      }
      const auto removed = remove_path_entries(Layout{*home}, prefixes, [] {
        status("Waiting", "for another mud process that builds a dependency");
      });
      if (!removed) {
        return std::unexpected(removed.error());
      }
      for (const std::string& name : *removed) {
        status("Removing", "the store's build of `" + name + "`");
      }
    }

    std::vector<fs::path> entries;
    std::error_code iter_error;
    for (fs::directory_iterator it(mud_dir, iter_error), end; !iter_error && it != end;
         it.increment(iter_error)) {
      // Without mud.toml, .mud/mud.lock is the project's lockfile, and is kept like mud.lock.
      std::error_code type_error;
      const bool kept = (it->path().filename() == names::project_lock ||
                         it->path().filename() == names::lockfile ||
                         it->path().filename() == ".gitignore") &&
                        it->symlink_status(type_error).type() == fs::file_type::regular;
      if (!kept) {
        entries.push_back(it->path());
      }
    }
    if (iter_error) {
      return fail("cannot read " + mud_dir.string() + ": " + os_message(iter_error));
    }
    if (!entries.empty()) {
      removed_dir = std::string(names::project_dir) + "/";
      say_removed();
    }
    // What says that a build folder is whole goes first: a program that has a file of it open
    // stops the removal half-way on Windows, and the next build then starts from nothing.
    // That holds for the folder of each toolchain file as well.
    std::ranges::sort(entries);
    std::erase_if(entries, [&](const fs::path& entry) {
      return std::ranges::find(states, entry) != states.end();
    });
    entries.insert(entries.begin(), states.begin(), states.end());
    for (const fs::path& entry : entries) {
      if (auto removed = remove_folder(entry); !removed) {
        return removed;
      }
    }
  } else if (fs::exists(mud_status)) {
    removed_dir = names::project_dir;
    say_removed();
    if (auto removed = remove_folder(mud_dir); !removed) {
      return removed;
    }
  }

  if (has_cc) {
    if (removed_dir.empty()) {
      say_removed();
    }
    fs::remove_all(cc_path, cc_error);
    if (cc_error) {
      return fail("cannot remove " + cc_path.string() + ": " + os_message(cc_error));
    }
  } else if (removed_dir.empty() && !removed_link) {
    status("Removing", "nothing: there are no build files here");
  }
  return {};
}

} // namespace mud

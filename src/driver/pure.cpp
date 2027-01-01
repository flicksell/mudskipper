#include "driver/pure.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "deps/unbuilt.hpp"
#include "driver/cmake_files.hpp"
#include "driver/description.hpp"
#include "driver/uses.hpp"
#include "index/index.hpp"
#include "manifest/manifest.hpp"
#include "model/package.hpp"
#include "spec/spec.hpp"
#include "util/fs.hpp"
#include "util/library_names.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string toml_list(const std::vector<std::string>& items) {
  std::string out = "[";
  for (std::size_t i = 0; i < items.size(); ++i) out += (i == 0 ? "" : ", ") + toml_text(items[i]);
  return out + "]";
}

bool is_below(const std::string& path, const std::string& folder) {
  return path == folder || path.starts_with(folder + "/");
}

// The libraries that the project has in its own tree, by their project() names: in a folder that is
// called so, or a git submodule. Others with a project() are parts of it.
std::vector<std::pair<std::string, std::string>> libraries_in_tree(const BuildDescription& build) {
  static const std::set<std::string_view> names = {
      "third_party", "third-party", "thirdparty", "3rdparty", "3rd_party", "external", "externals",
      "extern", "deps", "dependencies", "vendor", "vendored", "submodules", "contrib", "subprojects"};
  const std::string modules = read_file(build.root / ".gitmodules").value_or("");
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& [name, folder] : build.subprojects) {
    bool foreign = false;
    for (const fs::path& part : fs::path(folder)) foreign = foreign || names.contains(part.string());
    for (const std::string_view line : lines_of(modules)) {
      const std::size_t equals = line.find('=');
      if (equals == std::string_view::npos || line.find("path") > equals) continue;
      const std::size_t start = line.find_first_not_of(" \t", equals + 1);
      foreign = foreign || (start != std::string_view::npos && is_below(folder, std::string(line.substr(start))));
    }
    // One inside another comes with that.
    const bool inside = std::ranges::any_of(out, [&](const auto& other) { return is_below(folder, other.second); });
    if (foreign && !inside) out.emplace_back(name, folder);
  }
  return out;
}

// The CMake files that the last configure read, of the project's own, and their commands.
std::vector<ScriptCommand> commands_of(const BuildDescription& build) {
  std::set<std::string> read;
  const std::string ninja = read_file(build.build_dir / "build.ninja").value_or("");
  for (const std::string_view line : lines_of(ninja)) {
    if (!line.starts_with("build ") || line.find(": RERUN_CMAKE") == std::string_view::npos) continue;
    std::string word;
    for (std::size_t i = 0; i <= line.size(); ++i) {
      if (i == line.size() || line[i] == ' ') {
        if (!word.empty()) read.insert(fs::path(word).lexically_normal().generic_string());
        word.clear();
      } else if (line[i] == '$' && i + 1 < line.size()) {
        word += line[++i];
      } else {
        word += line[i];
      }
    }
  }
  // An option has the value of this configure; what a check or a lookup found is no option.
  KnownOptions options;
  for (const auto& [name, type] : build.cache_types) {
    if (type != "BOOL" || name.starts_with("CMAKE_")) continue;
    std::string value = build.cache.at(name);
    for (char& c : value) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    options[name] = value == "ON" || value == "TRUE" || value == "YES" || value == "Y" || value == "1";
  }
  std::vector<ScriptCommand> out;
  std::error_code error;
  const fs::path real = fs::weakly_canonical(build.root, error);
  for (const fs::path& file : project_cmake_files(build.root)) {
    const std::string relative = generic_relative(file, build.root);
    if (relative == names::pure_script || !is_inside(relative, ".")) continue;
    const bool used = read.contains(file.lexically_normal().generic_string()) ||
                      read.contains((real / relative).lexically_normal().generic_string()) ||
                      read.contains((build.root / relative).lexically_normal().generic_string());
    if (!used && !read.empty()) continue;
    if (const auto text = read_file(file)) {
      for (ScriptCommand& command : read_script(*text, relative, options)) out.push_back(std::move(command));
    }
  }
  return out;
}

// What the project uses and its mud.toml does not name.
class Libraries {
public:
  Libraries(const BuildDescription& build, std::set<std::string> known)
      : build_(build), known_(std::move(known)) {
    for (const BuildTest& test : build.tests) tests_.insert(test.target);
  }

  void find() {
    for (const auto& [name, folder] : libraries_in_tree(build_)) add_tree(name, folder);
    const Lookups lookups = configured_lookups(build_.build_dir, namer_);
    for (const Request& request : lookups.requests) {
      if (request.kind == Request::Kind::fetch_content && !request.url.empty() && own_lookup(request)) {
        add_declared(request);
      }
    }
    // A find_package() that mud answers with a declared library stands in for the declaration.
    if (const auto lockfile = load_project_lockfile(build_.root)) {
      for (const LockedPackage& locked : lockfile->packages) {
        if (locked.declared) add_locked(locked);
      }
    }
    const std::vector<StoreLibrary> store = store_libraries(build_.root, build_.build_dir);
    std::error_code error;
    for (const UsedPackage& used :
         used_packages(fs::weakly_canonical(build_.root, error), lookups, store, namer_)) {
      add_used(used);
    }
    std::ranges::sort(out, {}, &PureLibrary::name);
  }

  // Whether what the project links by `name` is a library that is, or is going to be, a dependency.
  bool is_dependency(const std::string& name) const {
    if (names_.contains(key_name(name))) return true;
    if (std::ranges::find(build_.imported, name, &ImportedTarget::name) != build_.imported.end()) return true;
    const auto package = namer_.package_for(name, MissingLookup::Kind::library);
    return package && (known_.contains(*package) || names_.contains(*package));
  }

  std::vector<PureLibrary> out;
  std::set<std::string> vendored;

private:
  // Whether only tests use the package: nothing is known of one that no target links.
  bool only_tests(const std::string& package, const std::string& called) const {
    bool any = false;
    for (const BuildTarget& target : build_.targets) {
      if (std::ranges::any_of(vendored, [&](const std::string& folder) { return is_below(target.folder, folder); })) {
        continue;
      }
      const bool uses = std::ranges::any_of(target.links, [&](const BuildItem& item) {
        return means(item.text, package, called);
      });
      if (!uses) continue;
      if (target.is_library() || !tests_.contains(target.name)) return false;
      any = true;
    }
    return any;
  }

  // Whether what a target links, an imported target or a name, is of the package.
  bool means(const std::string& item, const std::string& package, const std::string& called) const {
    const std::string name = item.substr(0, item.find("::"));
    if (key_name(name) == key_name(called) || key_name(name) == package) return true;
    return namer_.map && namer_.map->package_for_find(name) == package;
  }

  bool take(const std::string& name) {
    return is_package_name(name) && !known_.contains(name) && names_.insert(name).second;
  }

  void add_tree(const std::string& called, const std::string& folder) {
    vendored.insert(folder);
    std::set<std::string> ids;
    for (const BuildTarget& target : build_.targets) {
      if (is_below(target.folder, folder)) ids.insert(target.id);
    }
    bool used = false;
    bool dev = true;
    for (const BuildTarget& target : build_.targets) {
      if (is_below(target.folder, folder) ||
          std::ranges::none_of(target.uses, [&](const std::string& id) { return ids.contains(id); })) {
        continue;
      }
      used = true;
      dev = dev && !target.is_library() && tests_.contains(target.name);
    }
    std::string name = namer_.map ? namer_.map->package_for_find(called).value_or("") : std::string();
    if (name.empty()) name = key_name(called);
    if (used && take(name)) out.push_back({name, "{ path = " + toml_text(folder) + " }", dev});
  }

  void add_declared(const Request& request) {
    std::string name = request.package;
    if (name.empty() && namer_.map) {
      name = namer_.map->package_for_url(request.url, request.ref, request.name).value_or("");
    }
    if (name.empty()) name = key_name(request.name);
    if (!take(name)) return;
    std::string entry = "{ " + std::string(request.git ? "git" : "url") + " = " + toml_text(request.url);
    if (request.git && !request.ref.empty()) {
      const bool commit = request.ref.size() == 40 &&
                          request.ref.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
      entry += std::string(", ") + (commit ? "rev" : "tag") + " = " + toml_text(request.ref);
    }
    if (!request.git) {
      std::string hash = request.hash;
      hash = hash.starts_with("SHA256=") || hash.starts_with("sha256=") ? hash.substr(7) : std::string();
      if (hash.empty()) { // what mud worked out when it fetched the archive
        if (const auto lockfile = load_project_lockfile(build_.root)) {
          if (const LockedPackage* locked = lockfile->find(name)) hash = locked->source.sha256;
        }
      }
      entry += ", sha256 = " + toml_text(hash);
    }
    if (!request.subdir.empty()) entry += ", subdir = " + toml_text(request.subdir);
    out.push_back({name, entry + " }", only_tests(name, request.name)});
  }

  void add_locked(const LockedPackage& locked) {
    if (locked.source.kind == Pin::Kind::path || !take(locked.name)) return;
    const bool git = locked.source.kind == Pin::Kind::git;
    std::string entry = "{ " + std::string(git ? "git" : "url") + " = " + toml_text(locked.source.url);
    if (git) {
      const bool named = !locked.source.ref_kind.empty();
      entry += ", " + (named ? locked.source.ref_kind : std::string("rev")) + " = " +
               toml_text(named ? locked.source.ref : locked.source.commit);
    } else {
      entry += ", sha256 = " + toml_text(locked.source.sha256);
    }
    out.push_back({locked.name, entry + " }", only_tests(locked.name, locked.name)});
  }

  void add_used(const UsedPackage& used) {
    if (used.machine.empty()) return; // the store's: mud.toml or a declaration has it
    const std::string& package = used.package;
    if (!package.empty() && namer_.index) {
      if (const std::string version = version_to_build(*namer_.index, package, target_system()); !version.empty()) {
        if (take(package)) out.push_back({package, toml_text(version), only_tests(package, used.name)});
        return;
      }
    }
    const Way& way = used.machine.front();
    const std::string name = package.empty() ? key_name(used.name) : package;
    std::string entry = "{ from-machine = true";
    if (way.kind == Way::Kind::find_package) {
      entry += ", find = " + toml_list({way.name});
      std::vector<std::string> targets;
      for (const BuildTarget& target : build_.targets) {
        for (const BuildItem& item : target.links) {
          if (item.text.find("::") != std::string::npos && means(item.text, name, way.name) &&
              std::ranges::find(targets, item.text) == targets.end()) {
            targets.push_back(item.text);
          }
        }
      }
      if (targets.empty()) return; // a tool, or something that no target links
      entry += ", targets = " + toml_list(targets);
    } else if (way.kind == Way::Kind::pkg_config) {
      entry += ", pkg-config = " + toml_list({way.name});
    } else if (way.kind == Way::Kind::variable) {
      const auto value = build_.cache.find(way.name);
      if (value == build_.cache.end()) return;
      auto library = link_name(value->second); // of that very file when there is one
      if (!library) library = library_name(value->second);
      if (!library) return; // a program, or a folder of headers alone
      entry += ", libs = " + toml_list({*library});
    } else {
      return;
    }
    if (take(name)) out.push_back({name, entry + " }", only_tests(name, used.name)});
  }

  const BuildDescription& build_;
  std::set<std::string> known_;
  std::set<std::string> names_; // of `out`
  std::set<std::string> tests_; // the programs that CTest runs
  PackageNamer namer_;
};

Result<BuildDescription> configured(const fs::path& root, ProfileName profile, std::optional<int> jobs,
                                    bool pure) {
  BuildOptions options;
  options.project_root = root;
  options.profile = profile;
  options.jobs = jobs;
  options.pure = pure;
  options.configure_only = true;
  auto built = build(options);
  if (!built) return std::unexpected(built.error());
  return describe_build(root, built->build_dir);
}

Result<void> check_cmake_project(const fs::path& root) {
  std::error_code error;
  if (fs::is_regular_file(root / "CMakeLists.txt", error)) return {};
  if (const auto manifest = load_manifest(root / names::manifest); manifest && manifest->root) return {};
  return fail("there is no CMakeLists.txt in `" + root.string() + "`",
              "this is for a project that has CMake files and is to do without them", exit_usage);
}

} // namespace

void complete_description(BuildDescription& build, const std::vector<ScriptCommand>& commands) {
  static const std::set<std::string_view> scopes = {"PUBLIC", "PRIVATE", "INTERFACE", "LINK_PUBLIC",
                                                    "LINK_PRIVATE", "debug", "optimized", "general",
                                                    "SYSTEM", "BEFORE", "AFTER"};
  const auto named = [&](std::string name) -> BuildTarget* {
    if (name == "${PROJECT_NAME}" && build.cache.contains("CMAKE_PROJECT_NAME")) {
      name = build.cache.at("CMAKE_PROJECT_NAME");
    }
    const auto found = std::ranges::find(build.targets, name, &BuildTarget::name);
    return found == build.targets.end() ? nullptr : &*found;
  };
  for (const ScriptCommand& command : commands) {
    if (command.args.size() < 2 || command.systems.holds(target_system()) == Systems::Holds::no) continue;
    BuildTarget* target = named(command.args[0]);
    if (target == nullptr) continue;
    const std::vector<CMakePlace> from = {{command.file, command.line, command.name}};
    bool open = false; // to the users of the target
    for (std::size_t i = 1; i < command.args.size(); ++i) {
      std::string word = command.args[i];
      if (scopes.contains(word)) {
        if (word == "PUBLIC" || word == "INTERFACE") open = true;
        if (word == "PRIVATE") open = false;
        continue;
      }
      if (command.name == "target_link_libraries" && !build.has_links) {
        constexpr std::string_view framework = "$<LINK_LIBRARY:FRAMEWORK,";
        if (word.starts_with(framework) && word.ends_with(">") && word.find(',', framework.size()) == std::string::npos) {
          word = "-framework " + word.substr(framework.size(), word.size() - framework.size() - 1);
        }
        if (word.find('$') != std::string::npos || named(word) != nullptr ||
            std::ranges::find(target->links, word, &BuildItem::text) != target->links.end()) {
          continue;
        }
        if (word.find("::") != std::string::npos &&
            std::ranges::find(build.imported, word, &ImportedTarget::name) == build.imported.end()) {
          build.imported.push_back({word, from});
        }
        target->links.push_back({word, from});
      } else if (command.name == "target_include_directories" && !build.has_interfaces && open) {
        constexpr std::string_view while_built = "$<BUILD_INTERFACE:";
        if (word.starts_with(while_built) && word.ends_with(">")) {
          word = word.substr(while_built.size(), word.size() - while_built.size() - 1);
        }
        const fs::path here = fs::path(command.file).parent_path();
        fs::path folder;
        for (const auto& [variable, base] :
             {std::pair{std::string_view("${CMAKE_CURRENT_SOURCE_DIR}"), here},
              std::pair{std::string_view("${CMAKE_CURRENT_LIST_DIR}"), here},
              std::pair{std::string_view("${PROJECT_SOURCE_DIR}"), fs::path()},
              std::pair{std::string_view("${CMAKE_SOURCE_DIR}"), fs::path()},
              std::pair{std::string_view("${CMAKE_CURRENT_BINARY_DIR}"), fs::path("<build>") / here},
              std::pair{std::string_view("${CMAKE_BINARY_DIR}"), fs::path("<build>")}}) {
          if (word != variable && !word.starts_with(std::string(variable) + "/")) continue;
          folder = base / fs::path(word.substr(std::min(variable.size() + 1, word.size())));
        }
        if (folder.empty() && word.find('$') == std::string::npos && !fs::path(word).is_absolute()) folder = here / word;
        std::string text = folder.lexically_normal().generic_string();
        while (text.ends_with('/')) text.pop_back();
        if (folder.empty() && word.find("SOURCE_DIR}") == std::string::npos) continue;
        if (text.empty()) text = ".";
        if (!is_inside(text, ".")) continue;
        if (std::ranges::find(target->interface_includes, text) == target->interface_includes.end()) {
          target->interface_includes.push_back(text);
        }
      }
    }
  }
}

std::string dependency_tables(std::string_view manifest) {
  std::string out;
  bool inside = false;
  for (const std::string_view line : lines_of(manifest)) {
    const std::size_t start = line.find_first_not_of(" \t");
    if (start != std::string_view::npos && line[start] == '[') {
      const std::size_t name = line.find_first_not_of("[ \t\"'", start);
      const std::string_view rest = name == std::string_view::npos ? std::string_view() : line.substr(name);
      const std::string_view table = rest.substr(0, rest.find_first_of(".]\"' \t"));
      // A line of a list (`["a"],`) is no table.
      if (line.find('=') == std::string_view::npos && rest.find(']') != std::string_view::npos &&
          !line.substr(line.find_last_of(']')).starts_with("],")) {
        inside = table == "dependencies" || table == "dev-dependencies" || table == "overrides";
      }
    }
    if (inside) out += std::string(line) + "\n";
  }
  while (out.ends_with("\n\n")) out.pop_back();
  return out;
}

std::string package_version(std::string_view version) {
  std::string out;
  std::size_t parts = 0;
  while (parts < 3) {
    const std::size_t dot = version.find('.');
    std::string_view part = version.substr(0, dot);
    if (part.empty() || part.find_first_not_of("0123456789") != std::string_view::npos) {
      if (parts == 0) return {};
      part = "0";
    }
    while (part.size() > 1 && part.front() == '0') part.remove_prefix(1);
    out += (parts == 0 ? "" : ".") + std::string(part);
    ++parts;
    version = dot == std::string_view::npos ? std::string_view() : version.substr(dot + 1);
  }
  return out;
}

Result<PureFiles> draft_pure(const fs::path& root, const std::string& name) {
  if (auto checked = check_cmake_project(root); !checked) return std::unexpected(checked.error());
  for (const std::string_view file : {names::pure_manifest, names::pure_script}) {
    std::error_code error;
    if (fs::exists(fs::symlink_status(root / file, error))) {
      return fail("there is a " + std::string(file) + " already",
                  "`mud compare` says what differs from your CMake files; to have it written again, "
                  "delete it first",
                  exit_usage);
    }
  }
  PureInput input;
  std::set<std::string> known;
  input.name = name;
  std::error_code error;
  if (fs::exists(root / names::manifest, error)) {
    auto text = read_file(root / names::manifest);
    if (!text) return std::unexpected(text.error());
    auto manifest = parse_manifest(*text, names::manifest);
    if (!manifest) return std::unexpected(manifest.error());
    if (manifest->workspace) {
      return fail("`mud init --pure` does not work in a workspace yet", {}, exit_usage);
    }
    input.name = manifest->name;
    input.version = manifest->version;
    input.dependencies = dependency_tables(*text);
    for (const auto* list : {&manifest->dependencies, &manifest->dev_dependencies}) {
      for (const Dependency& dependency : *list) known.insert(dependency.name);
    }
    for (const Unbuilt& library : manifest->unbuilt) known.insert(library.name);
  }
  auto build = configured(root, ProfileName::dev, {}, false);
  if (!build) return std::unexpected(build.error());
  input.commands = commands_of(*build);
  complete_description(*build, input.commands);
  const auto version = build->cache.find("CMAKE_PROJECT_VERSION");
  if (const std::string own = version == build->cache.end() ? "" : package_version(version->second); !own.empty()) {
    input.version = own;
  }
  if (input.version.empty()) input.version = "0.1.0";

  Libraries libraries(*build, std::move(known));
  libraries.find();
  input.build = &*build;
  input.system = target_system();
  input.files = list_files(root);
  input.libraries = libraries.out;
  input.vendored = libraries.vendored;
  input.is_dependency = [&](const std::string& linked) { return libraries.is_dependency(linked); };
  input.read = [&](const std::string& file) { return read_file(root / file).value_or(""); };
  input.read_built = [&](const std::string& file) { return read_file(build->build_dir / file).value_or(""); };
  PureFiles files = write_pure(input);
  if (!files.script.empty()) {
    if (auto written = write_file(root / names::pure_script, files.script); !written) {
      return std::unexpected(written.error());
    }
  }
  if (auto written = write_file(root / names::pure_manifest, files.manifest); !written) {
    return std::unexpected(written.error());
  }
  return files;
}

Result<Comparison> compare_pure(const fs::path& root, ProfileName profile, std::optional<int> jobs) {
  if (auto checked = check_cmake_project(root); !checked) return std::unexpected(checked.error());
  const auto package = load_pure_package(root); // what is wrong with it, before anything is built
  if (!package) return std::unexpected(package.error());
  auto cmake = configured(root, profile, jobs, false);
  if (!cmake) return std::unexpected(cmake.error());
  auto pure = configured(root, profile, jobs, true);
  if (!pure) return std::unexpected(pure.error());

  CompareHelp help;
  // Libraries in the tree: taken by path, by the index, or not used at all.
  std::set<std::string> answered;
  const PackageNamer namer;
  for (const auto* list : {&package->manifest.dependencies, &package->manifest.dev_dependencies}) {
    for (const Dependency& dependency : *list) answered.insert(dependency.name);
  }
  for (const Unbuilt& library : package->manifest.unbuilt) answered.insert(library.name);
  for (const auto& [name, folder] : libraries_in_tree(*cmake)) {
    std::set<std::string> ids;
    for (const BuildTarget& target : cmake->targets) {
      if (is_below(target.folder, folder)) ids.insert(target.id);
    }
    const bool used = std::ranges::any_of(cmake->targets, [&](const BuildTarget& target) {
      return !is_below(target.folder, folder) &&
             std::ranges::any_of(target.uses, [&](const std::string& id) { return ids.contains(id); });
    });
    const std::string indexed = namer.map ? namer.map->package_for_find(name).value_or("") : "";
    if (used && !answered.contains(key_name(name)) && !answered.contains(indexed)) continue;
    std::erase_if(cmake->targets, [&](const BuildTarget& target) { return is_below(target.folder, folder); });
    std::erase_if(cmake->tests, [&](const BuildTest& test) { return is_below(test.from.file, folder); });
  }
  // The store entry that a library file is in says whose it is.
  help.package = [](const std::string& linked) -> std::string {
    const fs::path file(linked);
    if (!file.is_absolute()) return {};
    std::error_code error;
    for (fs::path folder = file.parent_path(); folder.has_relative_path(); folder = folder.parent_path()) {
      if (!fs::is_regular_file(folder / names::entry_meta, error)) continue;
      const auto meta = parse_meta(read_file(folder / names::entry_meta).value_or(""));
      return meta ? meta->name : std::string();
    }
    return {};
  };
  const std::vector<std::string> files = list_files(root);
  help.system_header = [&](const std::string& folder) -> std::string {
    for (auto at = std::ranges::lower_bound(files, folder + "/");
         at != files.end() && at->starts_with(folder + "/"); ++at) {
      const std::string name = at->substr(folder.size() + 1);
      if (is_system_header(name)) return *at;
    }
    return {};
  };
  return compare_builds(*cmake, *pure, help);
}

} // namespace mud

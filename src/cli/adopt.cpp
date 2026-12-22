// The adoption commands: `mud init` in a CMake project that does not use mud yet, and
// `mud status`. Rules: docs/contracts/cli.md (`init`, `status`) and docs/adopting.md.
#include "cli/adopt.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "driver/driver.hpp"
#include "index/index.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"

namespace mud::adopt {
namespace {

namespace fs = std::filesystem;

const std::string tool(names::tool);

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string lowered(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

fs::path real_path(const fs::path& path) {
  std::error_code error;
  fs::path result = fs::weakly_canonical(path, error);
  return (error ? path : result).lexically_normal();
}

// `path` relative to `root` when inside it, with '/'; else nothing.
std::optional<std::string> inside(const fs::path& root, const fs::path& path) {
  const fs::path relative = path.lexically_relative(root);
  const std::string text = relative.generic_string();
  if (text.empty() || text == "." || text.starts_with("..")) return std::nullopt;
  return text;
}

bool has_component(const fs::path& path, std::string_view name) {
  return std::ranges::any_of(path, [&](const fs::path& part) { return part == name; });
}

// The install prefix of a found file or folder: what comes before its lib, include or share.
std::string prefix_of(const fs::path& path) {
  fs::path prefix;
  for (const fs::path& part : path) {
    for (const char* stop : {"lib", "lib64", "include", "share", "Frameworks", "bin", "cmake"}) {
      if (part == stop && !prefix.empty() && prefix != prefix.root_path()) {
        return prefix.generic_string();
      }
    }
    prefix /= part;
  }
  return path.generic_string();
}

// Where a package a lookup found came from, and whether mud's build must leave it to the
// machine: everything outside the project, and what a package manager or another build put in
// a build folder inside it. Something else inside the project is the project's own, which the
// hook lets its own Find module or config file find.
struct Place {
  bool machine = true;
  std::string source;
};

Place place_of(const fs::path& root, const std::string& where) {
  const fs::path path = real_path(where);
  const std::string text = path.generic_string();
  const auto relative = inside(root, path);
  if (text.find("/vcpkg_installed/") != std::string::npos ||
      text.find("/vcpkg/installed/") != std::string::npos) {
    return {true, "vcpkg"};
  }
  if (text.find("/.conan2/") != std::string::npos ||
      (relative && has_component(path, "generators"))) {
    return {true, "Conan"};
  }
  if (!relative) return {true, "this machine: " + prefix_of(path)};
  bool built = has_component(fs::path(*relative), names::project_dir);
  std::error_code error;
  for (fs::path folder = path; !built && folder != root && folder.has_relative_path();
       folder = folder.parent_path()) {
    if (fs::is_regular_file(folder / "conan_toolchain.cmake", error)) {
      return {true, "Conan: " + *relative};
    }
    built = fs::is_regular_file(folder / "CMakeCache.txt", error);
    if (folder == folder.parent_path()) break;
  }
  if (built) return {true, "a build folder: " + *relative};
  return {false, "the project: " + *relative};
}

// A lookup of the project's own CMake: not one nested in another lookup, nor one of a
// FetchContent source's (in a `_deps` folder of the build folder), which mud builds apart. A
// lookup may come from a file outside the project: vcpkg's find_package runs the
// vcpkg-cmake-wrapper.cmake a package installs, which makes the lookup.
bool own_lookup(const Request& request) {
  return request.depth == 0 && !has_component(fs::path(request.from), "_deps");
}

// A build tool of the allowlist that mud's build finds as well: one in a folder find_program
// searches there (toolchain.md, "Search restrictions"), or pkg-config, whose modules
// `pkg-config-from-machine` lists instead. Only a tool the user's PATH finds elsewhere
// (Homebrew's bison) is left to the machine.
bool tool_from_platform(const Request& request) {
  const std::vector<std::string> tools = tool_allowlist(true);
  if (std::ranges::find(tools, request.name) == tools.end()) return false;
  if (request.name == "PkgConfig") return true;
  // A component of Python's besides the interpreter is a library (Development.Embed): the build
  // judges it as any library, so it is left to the machine.
  if (request.name.starts_with("Python") &&
      std::ranges::any_of(request.components,
                          [](const std::string& component) { return component != "Interpreter"; })) {
    return false;
  }
  if (request.where.empty()) return true;
  const fs::path folder = fs::path(request.where).parent_path();
#ifdef _WIN32
  // There it searches the user's PATH too, without the folders of MSYS2 and Cygwin. The Python
  // interpreter is mud's own choice.
  return request.name.starts_with("Python") || !unix_layer_folder(folder);
#else
  const std::string text = folder.generic_string();
  return text == "/usr/bin" || text == "/bin" || text == "/usr/sbin" || text == "/sbin";
#endif
}

// A folder with a project() call of the build folder's own, not the project's: FetchContent's and
// CPM's sources there.
bool built_subproject(const wrapped::Subproject& subproject) {
  return subproject.folder.starts_with(std::string(names::project_dir) + "/") ||
         has_component(fs::path(subproject.folder), "_deps");
}

// A lookup mud answered "not found" that something could answer (wrapped.md, "Lookups answered
// not found"). Nothing is added for it: turning an optional feature on changes what is built.
Row missing_row(const MissingLookup& missing) {
  return {missing.name, "not found: " + missing_what(missing), missing_hint(missing)};
}

std::optional<NameMap> index_names() {
  auto index = load_index();
  if (!index) return std::nullopt;
  auto map = make_name_map(*index, {});
  if (!map) return std::nullopt;
  return std::move(*map);
}

std::string move_hint(const std::optional<NameMap>& map, const std::string& name) {
  if (const std::vector<std::string> tools = tool_allowlist(true);
      std::ranges::find(tools, name) != tools.end()) {
    return "a build tool: it stays on this machine";
  }
  if (map) {
    if (const auto package = map->package_for_find(name)) return tool + " add " + *package;
  }
  return "not in the index: " + tool + " add <name> --git <url>";
}

std::string toml_string(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

std::string toml_list(const std::vector<std::string>& names) {
  std::string out = "[";
  for (std::size_t i = 0; i < names.size(); ++i) {
    out += (i == 0 ? "" : ", ") + toml_string(names[i]);
  }
  return out + "]";
}

void add_row(std::vector<Row>& rows, std::set<std::string>& seen, Row row) {
  if (seen.insert(lowered(row.name) + '\n' + row.source).second) rows.push_back(std::move(row));
}

std::string answer_source(const Request& request) {
  switch (request.answer) {
  case Request::Answer::system:
  case Request::Answer::tool:
    return request.found ? "the platform" : "the platform: not found";
  default:
    return {};
  }
}

} // namespace

Result<Adoption> observe_project(const fs::path& folder, const std::string& name,
                                 std::string manifest) {
  const std::optional<ProjectToolchain> toolchain = find_project_toolchain(folder);
  if (toolchain) {
    mud::status("Using", "the toolchain file " + ticked(toolchain->entry) + " (from " +
                        toolchain->from + ")");
  }
  mud::status("Observing", "the configure of " + ticked(name) + " on this machine");
  auto observed = observe(folder, toolchain ? std::optional(toolchain->entry) : std::nullopt);
  if (!observed) return std::unexpected(observed.error());
  if (!observed->configured) {
    std::fwrite(observed->output.data(), 1, observed->output.size(), stderr);
    std::fflush(stderr);
    if (observed->plain_configured) {
      return fail("CMake alone configures " + ticked(name) +
                      " on this machine, and mud's observing configure does not",
                  "that is a fault of mud's: the end of its output is above", exit_failure);
    }
    return fail(ticked(name) + " does not configure on this machine, with mud or without",
                "the end of CMake's output is above: install what it is missing, then run " +
                    ticked(tool + " init") + " again",
                exit_failure);
  }

  const fs::path root = real_path(folder);
  const std::optional<NameMap> map = index_names();
  Adoption adoption;
  std::set<std::string> seen;
  std::vector<std::string> machine;
  for (const Request& request : observed->lookups.requests) {
    if (!own_lookup(request)) continue;
    if (request.kind == Request::Kind::fetch_content) {
      std::optional<std::string> package;
      if (map) package = map->package_for_url(request.url, request.ref, request.name);
      add_row(adoption.rows, seen,
              {request.name, "FetchContent: " + request.url,
               "mud builds it" + (package ? " as " + ticked(*package) : std::string())});
      continue;
    }
    if (const std::string platform = answer_source(request); !platform.empty()) {
      add_row(adoption.rows, seen, {request.name, platform, ""});
      continue;
    }
    if (request.answer != Request::Answer::machine) continue;
    if (!request.found) {
      // Listed below with what would answer it, when something would.
      if (std::ranges::none_of(observed->lookups.missing, [&](const MissingLookup& missing) {
            return missing.name == request.name;
          })) {
        add_row(adoption.rows, seen, {request.name, "not found here, and not required", ""});
      }
      continue;
    }
    if (tool_from_platform(request)) {
      add_row(adoption.rows, seen, {request.name, "the platform", ""});
      continue;
    }
    const Place place = request.where.empty() ? Place{true, "this machine"}
                                              : place_of(root, request.where);
    if (!place.machine) {
      add_row(adoption.rows, seen, {request.name, place.source, ""});
      continue;
    }
    if (std::ranges::none_of(machine, [&](const std::string& listed) {
          return lowered(listed) == lowered(request.name);
        })) {
      machine.push_back(request.name);
    }
    add_row(adoption.rows, seen, {request.name, place.source, move_hint(map, request.name)});
  }
  std::vector<std::string> modules;
  for (const FoundModule& module : observed->lookups.modules) {
    modules.push_back(module.name);
    std::string source = "pkg-config";
    if (!module.prefix.empty()) source += ": " + module.prefix;
    add_row(adoption.rows, seen, {module.name, source, move_hint(map, module.name)});
  }
  for (const MissingLookup& missing : observed->lookups.missing) {
    add_row(adoption.rows, seen, missing_row(missing));
  }
  std::vector<std::string> variables;
  for (const auto& [variable, value] : observed->lookups.variables) {
    // Only a name mud.toml can hold: letters, digits and `_`.
    if (variable.empty() || std::isdigit(static_cast<unsigned char>(variable[0])) ||
        !std::ranges::all_of(variable, [](unsigned char c) { return std::isalnum(c) || c == '_'; })) {
      continue;
    }
    variables.push_back(variable);
    add_row(adoption.rows, seen,
            {variable, "this machine: " + fs::path(value).generic_string(),
             "a program, library or header the project finds itself"});
  }
  for (const wrapped::Subproject& subproject : observed->lookups.subprojects) {
    if (built_subproject(subproject)) continue;
    add_row(adoption.rows, seen,
            {subproject.name, "vendored: " + subproject.folder,
             map && map->package_for_find(subproject.name)
                 ? "the index has it as " + ticked(*map->package_for_find(subproject.name))
                 : ""});
  }
  std::ranges::sort(machine);
  if (toolchain) manifest += "toolchain = " + toml_string(toolchain->entry) + "\n";
  std::ranges::sort(variables);
  if (!machine.empty() || !modules.empty() || !variables.empty()) {
    manifest += "# Found on this machine by `mud init`, which builds them as before. `mud status`\n"
                "# lists them; `mud add <name>` moves one to mud.\n";
  }
  if (!machine.empty()) manifest += "from-machine = " + toml_list(machine) + "\n";
  if (!modules.empty()) manifest += "pkg-config-from-machine = " + toml_list(modules) + "\n";
  if (!variables.empty()) manifest += "variables-from-machine = " + toml_list(variables) + "\n";
  // The catalog variables docbook's tools read (xsltproc's man pages), when the user has them:
  // written down, so that the build stays what mud.toml says.
  std::vector<std::string> environment;
  for (const char* variable : {"XML_CATALOG_FILES", "SGML_CATALOG_FILES"}) {
    if (get_env(variable)) environment.emplace_back(variable);
  }
  if (!environment.empty()) {
    manifest += "# Passed from this machine to the build's own programs.\n"
                "environment = " + toml_list(environment) + "\n";
  }
  if (auto parsed = parse_manifest(manifest, names::manifest); !parsed) {
    return std::unexpected(parsed.error());
  }
  adoption.manifest = std::move(manifest);
  return adoption;
}

void print_rows(const std::vector<Row>& rows) {
  if (rows.empty()) return;
  const std::vector<std::string> headings = {"Package", "From", "To move it to mud"};
  std::size_t widths[2] = {headings[0].size(), headings[1].size()};
  for (const Row& row : rows) {
    widths[0] = std::max(widths[0], row.name.size());
    widths[1] = std::max(widths[1], row.source.size());
  }
  std::string out;
  const auto line = [&](const std::string& a, const std::string& b, const std::string& c) {
    std::string text = a + std::string(widths[0] - a.size() + 2, ' ') + b;
    if (!c.empty()) text += std::string(widths[1] - b.size() + 2, ' ') + c;
    out += text + "\n";
  };
  line(headings[0], headings[1], headings[2]);
  for (const Row& row : rows) line(row.name, row.source, row.next);
  std::fwrite(out.data(), 1, out.size(), stdout);
  std::fflush(stdout);
}

Result<int> status(const fs::path& project_root) {
  Manifest manifest;
  std::error_code error;
  // Reads only, and so creates no `.mud`; one that is there must not be a link.
  if (fs::exists(fs::symlink_status(project_root / names::project_dir, error))) {
    if (auto prepared = prepare_project_dir(project_root); !prepared) {
      return std::unexpected(prepared.error());
    }
  }
  if (fs::is_regular_file(project_root / names::manifest, error)) {
    auto package = load_package(project_root);
    if (!package) return std::unexpected(package.error());
    manifest = std::move(package->manifest);
  }
  Lockfile lockfile;
  if (fs::is_regular_file(lockfile_path(project_root), error)) {
    auto loaded = load_lockfile_at(lockfile_path(project_root));
    if (!loaded) return std::unexpected(loaded.error());
    lockfile = std::move(*loaded);
  }
  const auto version_of = [&](const std::string& name) {
    const auto locked = std::ranges::find(lockfile.packages, name, &LockedPackage::name);
    return locked == lockfile.packages.end() || locked->version.empty() ? std::string()
                                                                        : " " + locked->version;
  };
  const fs::path root = real_path(project_root);
  const std::optional<NameMap> map = index_names();
  const std::optional<Lookups> last = last_configure(project_root);

  std::vector<Row> rows;
  std::set<std::string> seen;
  for (const auto* deps : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (const Dependency& dep : *deps) {
      add_row(rows, seen, {dep.name, "mud store" + version_of(dep.name) + ", isolated", ""});
    }
  }
  for (const LockedPackage& locked : lockfile.packages) {
    if (locked.declared) {
      add_row(rows, seen,
              {locked.name,
               locked.in_tree || !locked.populate.empty()
                   ? "FetchContent, built with the project" + version_of(locked.name)
                              : "FetchContent, built by mud" + version_of(locked.name) + ", isolated",
               ""});
    }
  }
  std::set<std::string> matched;
  if (last) {
    for (const Request& request : last->requests) {
      if (!own_lookup(request)) continue;
      if (const std::string platform = answer_source(request); !platform.empty()) {
        add_row(rows, seen, {request.name, platform, ""});
        continue;
      }
      if (request.answer != Request::Answer::machine) continue;
      for (const std::string& pattern : manifest.from_machine) {
        if (machine_pattern_matches(pattern, request.name)) matched.insert(pattern);
      }
      std::string source = "this machine, not isolated";
      if (!request.found) {
        source = "this machine: not found";
      } else if (!request.where.empty()) {
        source = place_of(root, request.where).source + ", not isolated";
      }
      add_row(rows, seen, {request.name, source, move_hint(map, request.name)});
    }
    for (const MissingLookup& missing : last->missing) {
      add_row(rows, seen, missing_row(missing));
    }
    for (const wrapped::Subproject& subproject : last->subprojects) {
      if (built_subproject(subproject)) continue;
      add_row(rows, seen,
              {subproject.name, "vendored: " + subproject.folder,
               map && map->package_for_find(subproject.name)
                   ? "the index has it as " + ticked(*map->package_for_find(subproject.name))
                   : ""});
    }
  }
  for (const std::string& pattern : manifest.from_machine) {
    if (!matched.contains(pattern)) {
      add_row(rows, seen,
              {pattern, last ? "this machine: not looked up" : "this machine, not isolated",
               pattern.ends_with('*') ? "" : move_hint(map, pattern)});
    }
  }
  for (const std::string& module : manifest.pkg_config_from_machine) {
    std::string source = "pkg-config on this machine, not isolated";
    if (last) {
      const auto found = std::ranges::find(last->modules, module, &FoundModule::name);
      if (found != last->modules.end() && !found->prefix.empty()) {
        source = "pkg-config: " + found->prefix + ", not isolated";
      }
    }
    add_row(rows, seen, {module, source, module.ends_with('*') ? "" : move_hint(map, module)});
  }
  for (const std::string& variable : manifest.variables_from_machine) {
    add_row(rows, seen, {variable, "this machine (the project's own find), not isolated",
                         "a program, library or header the project finds itself"});
  }
  if (rows.empty()) {
    mud::status("Nothing", last ? "the project uses no dependency"
                           : "is known yet: " + ticked(tool + " build") +
                                 " shows what the project's CMake looks up");
    return 0;
  }
  print_rows(rows);
  if (!last) {
    mud::status("Note", ticked(tool + " build") + " shows what the project's CMake looks up as well");
  }
  return 0;
}

} // namespace mud::adopt

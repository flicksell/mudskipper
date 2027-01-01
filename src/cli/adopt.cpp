// The adoption commands: `mud init` in a CMake project that does not use mud yet, and
// `mud status`. Rules: docs/contracts/cli.md (`init`, `status`) and docs/adopting.md.
#include "cli/adopt.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "deps/unbuilt.hpp"
#include "driver/driver.hpp"
#include "driver/uses.hpp"
#include "index/index.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "util/credentials.hpp"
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

bool has_component(const fs::path& path, std::string_view name) {
  return std::ranges::any_of(path, [&](const fs::path& part) { return part == name; });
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

std::string toml_string(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

Result<Adoption> observe_project(const fs::path& folder, const std::string& name,
                                 std::string manifest,
                                 const std::map<std::string, OptionValue>& options) {
  const std::optional<ProjectToolchain> toolchain = find_project_toolchain(folder);
  if (toolchain) {
    mud::status("Using", "the toolchain file " + ticked(toolchain->entry) + " (from " +
                        toolchain->from + ")");
  }
  mud::status("Observing", "the configure of " + ticked(name) + " on this machine");
  auto observed = observe(folder, toolchain ? std::optional(toolchain->entry) : std::nullopt, options);
  if (!observed) return std::unexpected(observed.error());
  // What an isolated build with a list cannot do for this project, as far as mud knows.
  std::string obstacle = isolation_obstacle(folder);
  if (!observed->configured && observed->plain_configured) {
    obstacle = "it configures with CMake alone, and not with the names mud would list";
  }
  if (obstacle.empty()) obstacle = observed->obstacle;
  if (!obstacle.empty()) {
    mud::status("Note", "everything stays this machine's: " + obstacle);
    Adoption open;
    open.manifest = open_manifest(folder, std::move(manifest));
    return open;
  }
  if (!observed->configured) {
    print_tool_output(Captured{0, observed->output, ""});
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
    if (request.kind == Request::Kind::fetch_content && request.url.empty()) {
      // Nothing for mud to fetch and build: a folder that is there, or a command of its own.
      const bool local = request.answer == Request::Answer::library;
      add_row(adoption.rows, seen,
              {request.name, local ? "a folder of the project's, through FetchContent"
                                   : "FetchContent, with no URL",
               local ? "" : "an isolated build stops at it"});
      continue;
    }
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
    manifest += "# What the project found on this machine at `mud init`, and takes from it still. All\n"
                "# else is isolated. `mud status` lists them; `mud add <name>` moves one to mud.\n";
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

std::string open_manifest(const fs::path& folder, std::string manifest) {
  if (const auto toolchain = find_project_toolchain(folder)) {
    manifest += "toolchain = " + toml_string(toolchain->entry) + "\n";
  }
  return manifest +
         "# What [dependencies] does not name still comes from this machine, as CMake finds it:\n"
         "# `mud status` lists it. Names in place of \"*\" isolate the build from all others.\n"
         "from-machine = [\"*\"]\n";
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
  print(out);
}

Result<int> status(const fs::path& project_root, const Workspace* workspace,
                   const std::vector<std::string>& members) {
  Manifest manifest;
  std::error_code error;
  bool open = false;
  // Reads only, and so creates no `.mud`, and reads nothing in one that is not mud's own.
  const auto own = own_project_dir(project_root);
  if (!own) return std::unexpected(own.error());
  std::vector<const Member*> shown; // of a workspace
  if (workspace != nullptr) {
    if (members.empty()) {
      manifest = workspace->manifest;
      for (const Member& member : workspace->members) shown.push_back(&member);
    } else {
      for (const std::string& name : members) {
        shown.push_back(workspace->find(name));
        const Manifest& theirs = shown.back()->manifest;
        manifest.dependencies.insert(manifest.dependencies.end(), theirs.dependencies.begin(),
                                     theirs.dependencies.end());
        manifest.dev_dependencies.insert(manifest.dev_dependencies.end(),
                                         theirs.dev_dependencies.begin(),
                                         theirs.dev_dependencies.end());
        manifest.unbuilt.insert(manifest.unbuilt.end(), theirs.unbuilt.begin(), theirs.unbuilt.end());
      }
    }
  } else if (fs::is_regular_file(project_root / names::manifest, error)) {
    auto package = load_package(project_root);
    if (!package) return std::unexpected(package.error());
    manifest = std::move(package->manifest);
    open = is_open(manifest);
  } else {
    open = true;
  }
  if (const auto target = recorded_target(project_root)) {
    mud::status("Using", *target);
  }
  const auto loaded = load_project_lockfile(project_root);
  if (!loaded) return std::unexpected(loaded.error());
  const Lockfile& lockfile = *loaded;
  const auto version_of = [&](const std::string& name) {
    const auto locked = std::ranges::find(lockfile.packages, name, &LockedPackage::name);
    return locked == lockfile.packages.end() || locked->version.empty() ? std::string()
                                                                        : " " + locked->version;
  };
  const fs::path root = real_path(project_root);
  const PackageNamer namer;
  const std::optional<NameMap>& map = namer.map;
  const std::optional<Lookups> last = *own ? last_configure(project_root, namer) : std::nullopt;

  std::vector<Row> rows;
  std::set<std::string> seen;
  // The configure is the whole workspace's: of its lookups, a member's own are those its folder's
  // files made.
  const bool one_member = workspace != nullptr && !members.empty();
  const auto of_the_member = [&](const Request& request) {
    return !one_member || std::ranges::any_of(shown, [&](const Member* member) {
      return resolves_inside(fs::path(request.from), member_folder(project_root, member->dir));
    });
  };
  for (const Member* member : shown) {
    for (const auto* uses : {&member->uses, &member->dev_uses}) {
      for (const std::string& name : *uses) {
        const std::string& dir = workspace->find(name)->dir;
        add_row(rows, seen,
                {name, "this workspace: " + (dir == "." ? "its root" : dir), ""});
      }
    }
  }
  // Where each package really comes from (wrapped.md, "Where a package comes from").
  std::vector<StoreLibrary> store;
  std::vector<UsedPackage> used;
  if (last) {
    store = store_libraries(project_root, last->build_dir);
    used = used_packages(root, *last, store, namer);
  }
  // In either profile: the last configure is one of them.
  std::set<std::string> built;
  for (const char* profile : {"dev", "release"}) {
    for (const StoreLibrary& library : store_libraries(project_root, fs::path(profile))) {
      built.insert(library.meta.name);
    }
  }
  for (const auto* deps : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (const Dependency& dep : *deps) {
      const LockedPackage* locked = lockfile.find(dep.name);
      if (locked != nullptr && has_system(dep.only)) {
        if (const std::string systems = built_elsewhere(*locked); !systems.empty()) {
          add_row(rows, seen,
                  {dep.name, "not built here: the index builds it on " + systems + " only", ""});
          continue;
        }
      }
      const std::string version =
          "mud store" + version_of(dep.name) +
          (dep.only.empty() ? "" : ", " + only_mark(dep.only));
      const bool in_project = locked != nullptr && (locked->in_tree || !locked->populate.empty());
      if (!in_project && !built.contains(dep.name)) {
        add_row(rows, seen, {dep.name, version + ", not built", ""});
        continue;
      }
      std::string source = version + ", isolated";
      if (const auto result = taken(dep.name, store, used)) {
        if (!result->machine.empty()) {
          const auto row = std::ranges::find(used, dep.name, &UsedPackage::package);
          source = (result->store ? version + ", and " : std::string()) + machine_places(*row) +
                   ", not isolated: through " + way_text(result->machine.front());
        } else if (!result->store) {
          source = version + ": nothing in the project's build uses it";
        } else if (result->unlinked) {
          source += result->headers ? ": its headers, the build links no library of it"
                                    : ": found, the build uses no header or library of it";
        }
      }
      add_row(rows, seen, {dep.name, source, ""});
    }
  }
  // Those that mud does not build (manifest.md, "What is said").
  const std::vector<FoundUnbuilt> located =
      last ? read_found_unbuilt(last->build_dir / names::project_hook_dir)
           : std::vector<FoundUnbuilt>();
  for (const Unbuilt& library : manifest.unbuilt) {
    if (!library.only_on.empty()) {
      std::string systems;
      for (const std::string& system : library.only_on) {
        systems += (systems.empty() ? "" : " and ") + system;
      }
      add_row(rows, seen, {library.name, "not used here: mud.toml says how for " + systems + " only", ""});
      continue;
    }
    if (!has_system(library.only)) {
      add_row(rows, seen, {library.name, "not used here: mud.toml has it " + only_text(library.only), ""});
      continue;
    }
    const auto at = std::ranges::find(located, library.name, &FoundUnbuilt::name);
    std::string source = library.path.empty() ? "this machine" : "prebuilt: " + library.path;
    bool outside = library.path.empty() || library.path.starts_with("$env{");
    if (at != located.end()) {
      if (at->origin == FoundUnbuilt::Origin::platform) {
        add_row(rows, seen, {library.name, "the platform", ""});
        continue;
      }
      if (at->origin == FoundUnbuilt::Origin::prebuilt) {
        outside = !resolves_inside(fs::path(at->folder), project_root);
      } else if (!at->folder.empty()) {
        source = place_of(root, at->folder).source;
      }
      if (!at->version.empty()) source += " (" + at->version + ")";
    }
    if (!library.only.empty()) source += ", " + only_mark(library.only);
    if (outside) source += ", not isolated";
    add_row(rows, seen,
            {library.name, source,
             namer.index && !version_to_build(*namer.index, library.name, target_system()).empty()
                 ? tool + " add " + library.name
                 : ""});
  }
  // The system libraries that `links` names, in any of its tables for this system.
  std::vector<const Manifest*> own_manifests;
  if (workspace == nullptr) own_manifests.push_back(&manifest);
  for (const Member* member : shown) own_manifests.push_back(&member->manifest);
  for (const Manifest* one : own_manifests) {
    std::vector<std::string> links = one->links;
    if (one->lib) links.insert(links.end(), one->lib->links.begin(), one->lib->links.end());
    for (const auto* programs : {&one->bins, &one->tests}) {
      for (const ExeSpec& program : *programs) {
        links.insert(links.end(), program.links.begin(), program.links.end());
      }
    }
    for (const std::string& link : links) {
      add_row(rows, seen, {link.substr(link.find(' ') + 1), "the platform", ""}); // `-framework Cocoa`
    }
  }
  // Whether the last configure left the declaration a package is pinned for to FetchContent: the
  // pin is another profile's then, and the declaration has a row of its own below.
  const auto left = [&](const LockedPackage& locked) {
    return last && open &&
           std::ranges::any_of(last->requests, [&](const Request& request) {
             return request.kind == Request::Kind::fetch_content &&
                    request.answer == Request::Answer::not_found &&
                    without_credentials(request.url) == locked.source.url;
           });
  };
  for (const LockedPackage& locked : lockfile.packages) {
    if (locked.declared && !left(locked)) {
      add_row(rows, seen,
              {locked.name,
               locked.in_tree || !locked.populate.empty()
                   ? "FetchContent, built with the project" + version_of(locked.name)
                              : "FetchContent, built by mud" + version_of(locked.name) + ", isolated",
               ""});
    }
  }
  const auto declared = [&](const std::string& package) {
    return !package.empty() &&
           (std::ranges::find(manifest.dependencies, package, &Dependency::name) !=
                manifest.dependencies.end() ||
            std::ranges::find(manifest.dev_dependencies, package, &Dependency::name) !=
                manifest.dev_dependencies.end() ||
            std::ranges::find(manifest.unbuilt, package, &Unbuilt::name) != manifest.unbuilt.end());
  };
  std::set<std::string> matched;
  if (last && open) {
    for (const Request& request : last->requests) {
      if (request.kind == Request::Kind::fetch_content &&
          request.answer == Request::Answer::not_found && own_lookup(request)) {
        add_row(rows, seen, {request.name, "FetchContent: " + request.url, ""});
      }
    }
  }
  if (last) {
    for (const Request& request : last->requests) {
      if (!own_lookup(request) || !of_the_member(request)) continue;
      if (const std::string platform = answer_source(request); !platform.empty()) {
        add_row(rows, seen, {request.name, platform, ""});
        continue;
      }
      if (request.answer != Request::Answer::machine) continue;
      for (const std::string& pattern : manifest.from_machine) {
        if (machine_pattern_matches(pattern, request.name)) matched.insert(pattern);
      }
      if (open && (tool_from_platform(request) ||
                   (request.found && !request.where.empty() &&
                    !place_of(root, request.where).machine))) {
        add_row(rows, seen,
                {request.name,
                 tool_from_platform(request) ? "the platform" : place_of(root, request.where).source,
                 ""});
        continue;
      }
      if (open) {
        continue; // below, one row for each package; or among the missing ones
      }
      std::string source = "this machine, not isolated";
      if (!request.found) {
        source = "this machine: not found";
      } else if (!request.where.empty()) {
        source = place_of(root, request.where).source + ", not isolated";
      }
      add_row(rows, seen, {request.name, source, move_hint(map, request.name)});
    }
    for (const MissingLookup& missing :
         one_member ? std::vector<MissingLookup>() : last->missing) {
      Row row = missing_row(missing);
      if (!missing.package.empty() && declared(missing.package)) {
        row.next = ticked(missing.package) + " is in mud.toml, and gives nothing by that name";
      }
      add_row(rows, seen, std::move(row));
    }
    for (const wrapped::Subproject& subproject :
         one_member ? std::vector<wrapped::Subproject>() : last->subprojects) {
      if (built_subproject(subproject)) continue;
      add_row(rows, seen,
              {subproject.name, "vendored: " + subproject.folder,
               map && map->package_for_find(subproject.name)
                   ? "the index has it as " + ticked(*map->package_for_find(subproject.name))
                   : ""});
    }
  }
  if (last && open) {
    for (const UsedPackage& package : used) {
      if (package.machine.empty() || declared(package.package)) continue;
      std::string next;
      if (!package.package.empty()) {
        next = tool + " add " + package.package;
      } else if (package.machine.front().kind == Way::Kind::variable) {
        next = "a program, library or header the project finds itself";
      } else {
        next = move_hint(map, package.name);
      }
      add_row(rows, seen, {package.name, machine_places(package) + ", not isolated", next});
    }
    for (const auto& [url, place] : last->downloads) {
      add_row(rows, seen,
              {url.substr(url.find_last_of('/') + 1),
               "downloaded at " + place + ", with no hash: " + url, ""});
    }
  }
  for (const std::string& pattern : manifest.from_machine) {
    if (!matched.contains(pattern) && pattern != "*") {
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
    mud::status("Nothing", last ? "is used: the project has no dependency"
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

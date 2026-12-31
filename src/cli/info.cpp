// `mud info <name>`: one library of the index, and what the current project pins for it.
// Rules: docs/contracts/cli.md, `mud search` and `mud info`.
#include "cli/commands.hpp"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "index/index.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "manifest/workspace.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"

namespace mud::cli {
namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string joined(const std::vector<std::string>& items, std::string_view separator = ", ") {
  std::string text;
  for (const std::string& item : items) {
    text += (text.empty() ? "" : std::string(separator)) + item;
  }
  return text;
}

std::string joined(const std::map<std::string, std::string>& items, std::string_view between) {
  std::vector<std::string> pairs;
  for (const auto& [key, value] : items) {
    pairs.push_back(key + std::string(between) + value);
  }
  return joined(pairs);
}

// "  <label>  <value>": the label padded to one width, which `module-only` alone is too long for.
void line(std::string& out, std::string_view label, std::string_view value) {
  std::string text = "  " + std::string(label);
  text.resize(text.size() < 12 ? 12 : text.size() + 2, ' ');
  out += text + std::string(value) + "\n";
}

// What a pin is: "git <url>, tag <tag>" and its commit, "url <url>" and its hash, or
// "folder <path>", which is used as it is.
void source_lines(std::string& out, const Pin& pin) {
  if (pin.kind == Pin::Kind::url) {
    line(out, "source", "url " + pin.url);
    line(out, "sha256", pin.sha256);
    return;
  }
  if (pin.kind == Pin::Kind::path) {
    line(out, "source", "folder " + pin.url);
    return;
  }
  line(out, "source", "git " + pin.url + (pin.ref_kind.empty() || pin.ref_kind == "rev"
                                              ? ""
                                              : ", " + pin.ref_kind + " " + pin.ref));
  line(out, "commit", pin.commit);
}

// Whether a package manager that `install-first` names is one of this system's.
bool installs_here(std::string_view manager) {
  const std::string_view system = manager == "brew"     ? "macos"
                                  : manager == "winget" ? "windows"
                                                        : "linux";
  return manager == "pip" || system == host_system();
}

void settings_lines(std::string& out, const Settings& settings) {
  line(out, "build", build_kind(settings));
  if (!settings.subdir.empty()) {
    line(out, "subdir", settings.subdir);
  }
  if (!settings.options.empty()) {
    line(out, "options", joined(settings.options, "="));
  }
  if (!settings.module_only.empty()) {
    line(out, "module-only", joined(settings.module_only));
  }
  if (!settings.components.empty()) {
    line(out, "components", joined(settings.components));
  }
  if (!settings.aliases.empty()) {
    line(out, "aliases", joined(settings.aliases, " -> "));
  }
  if (!settings.find_variables.empty()) {
    line(out, "find-vars", joined(settings.find_variables, "="));
  }
  if (!settings.vendor.empty()) {
    std::vector<std::string> names;
    for (const auto& [name, pin] : settings.vendor) {
      names.push_back(name + " (" + pin.url + ")");
    }
    line(out, "vendor", joined(names));
  }
  if (settings.submodules.all) {
    line(out, "submodules", "all");
  } else if (!settings.submodules.paths.empty()) {
    line(out, "submodules", joined(settings.submodules.paths));
  }
  if (!settings.deps.empty()) {
    line(out, "deps", joined(settings.deps));
  }
  if (settings.sources) {
    line(out, "files", settings.sources->all.files.empty() ? "none: headers only"
                                                            : joined(settings.sources->all.files));
    line(out, "include", joined(settings.sources->include));
    if (!settings.sources->deps.empty()) {
      line(out, "deps", joined(settings.sources->deps));
    }
  }
  if (settings.commands) {
    line(out, "tools", joined(settings.commands->tools));
    if (!settings.commands->deps.empty()) {
      line(out, "deps", joined(settings.commands->deps));
    }
  }
}

// What the project in or above `cwd` says about `name`: its table in mud.toml and its entry in
// the lockfile. Empty outside a project, and when neither mentions it. A project whose files do
// not load says nothing: this is information, not a build.
std::string project_lines(const std::filesystem::path& cwd, std::string_view name) {
  std::optional<std::filesystem::path> root = find_project_root(cwd);
  if (!root && std::filesystem::exists(cwd / "CMakeLists.txt")) {
    root = cwd;
  }
  if (!root) {
    return {};
  }
  std::string table;
  std::string profiles;
  if (auto manifest = load_manifest(*root / names::manifest)) {
    for (const auto& [list, label] :
         {std::pair{&manifest->dependencies, "dependencies"},
          std::pair{&manifest->dev_dependencies, "dev-dependencies"},
          std::pair{&manifest->overrides, "overrides"}}) {
      for (const Dependency& dep : *list) {
        if (dep.name == name) {
          table = label;
          profiles = profiles_text(dep.profiles);
        }
      }
    }
  }
  // A member of a workspace is pinned in the workspace's lockfile.
  std::filesystem::path pinned_in = *root;
  if (const auto workspace = workspace_root(*root); workspace && *workspace) {
    pinned_in = **workspace;
  }
  const auto lockfile = load_project_lockfile(pinned_in);
  const LockedPackage* locked = lockfile ? lockfile->find(name) : nullptr;
  if (table.empty() && locked == nullptr) {
    return {};
  }
  std::string out = "\nIn this project (" + root->string() + "):\n";
  if (!table.empty()) {
    line(out, "table", "[" + table + "] of " + std::string(names::manifest) +
                           (profiles.empty() ? "" : ", in the " + profiles + " profile only"));
  }
  if (locked == nullptr) {
    line(out, "pinned", "not yet: the next build pins it");
    return out;
  }
  line(out, "pinned", (locked->version.empty() ? "" : locked->version + ", ") + "in " +
                          generic_relative(lockfile_path(pinned_in), *root) +
                          (locked->declared ? ", for a FetchContent declaration" : "") +
                          (locked->in_tree ? ", built with the project" : ""));
  source_lines(out, locked->source);
  return out;
}

} // namespace

Result<int> info_command(std::string_view asked, const std::filesystem::path& cwd) {
  auto index = load_index();
  if (!index) {
    return std::unexpected(index.error());
  }
  // `<name>@<version>` is that version, a name alone the newest.
  const std::string_view name = asked.substr(0, asked.find('@'));
  const IndexEntry* entry = index->find(name);
  if (entry != nullptr && name.size() < asked.size()) {
    const std::string_view version = asked.substr(name.size() + 1);
    entry = is_library_version(version) ? index->find(name, version) : nullptr;
    if (entry == nullptr) {
      return fail_index_lacks("the index has no version " + std::string(version) + " of " + ticked(name),
                  "`" + std::string(names::tool) + " info " + std::string(name) + "` lists those it has",
                  exit_usage);
    }
  }
  const std::string project = project_lines(cwd, name);
  if (entry == nullptr && project.empty()) {
    std::string help = "look for it with `" + std::string(names::tool) + " search <text>`";
    if (const std::optional<PackageGuess> guess = guess_package(*index, name)) {
      help = guess->by_find ? "the package is called " + ticked(guess->name) + ": " +
                                  std::string(names::tool) + " info " + guess->name
                            : "did you mean " + ticked(guess->name) + "?";
    }
    return fail_index_lacks(ticked(name) + " is not in the index", help);
  }

  std::string out;
  if (entry == nullptr) {
    out = std::string(name) + "\n";
    line(out, "from", "not in the index");
  } else {
    const IndexOrigin origin = index_origin(*index);
    const About& about = entry->about;
    out = entry->name + " " + entry->version +
          (about.title.empty() || about.title == entry->name ? "" : " (" + about.title + ")") + "\n";
    for (const auto& [label, text] : {std::pair{"about", &about.description},
                                      std::pair{"licence", &about.licence},
                                      std::pair{"homepage", &about.homepage},
                                      std::pair{"docs", &about.documentation}}) {
      if (!text->empty()) {
        line(out, label, *text);
      }
    }
    for (const auto& [manager, packages] : about.install_first) {
      if (installs_here(manager)) {
        line(out, "needs", packages + " (" + manager + ")");
      }
    }
    if (const auto versions = index->versions(name); versions.size() > 1) {
      std::vector<std::string> numbers;
      for (auto it = versions.rbegin(); it != versions.rend(); ++it) {
        numbers.push_back((*it)->version + ((*it)->withdrawn.empty() ? "" : " (withdrawn)"));
      }
      line(out, "versions", joined(numbers));
    }
    if (!entry->withdrawn.empty()) {
      line(out, "withdrawn", entry->withdrawn);
    }
    line(out, "from",
         origin.kind == IndexOrigin::Kind::registry
             ? "the index in " + origin.where + " (" + std::string(names::env_registry) + ")"
         : origin.kind == IndexOrigin::Kind::fetched
             ? "the index fetched from " + origin.where + " at " + origin.commit.substr(0, 10)
             : "the index built into " + std::string(names::tool));
    source_lines(out, entry->source);
    for (const std::string& url : entry->repositories) {
      line(out, "also", url);
    }
    if (!entry->systems.empty()) {
      line(out, "systems", joined(entry->systems) + " only");
    }
    std::vector<std::string> finds = {entry->name};
    finds.insert(finds.end(), entry->settings.find.begin(), entry->settings.find.end());
    line(out, "find", joined(finds));
    line(out, "targets", entry->settings.targets.empty()
                             ? "chosen from what its build exports (the default-target rule)"
                             : joined(entry->settings.targets));
    settings_lines(out, entry->settings);
  }
  out += project;
  print(out);
  return 0;
}

} // namespace mud::cli

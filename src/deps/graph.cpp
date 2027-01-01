// The dependency graph once it is built: its orders, what the project links, and what the
// hook is told about each package (interception.md, "Default targets", "What the project
// links"; generated-cmake.md, "mud-deps.cmake").
#include "deps/plan.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "util/names.hpp"
#include "util/signs.hpp"

namespace mud {

const ResolvedPackage* Graph::find(std::string_view name) const {
  const auto it = std::find_if(packages.begin(), packages.end(),
                               [&](const ResolvedPackage& package) { return package.name == name; });
  return it == packages.end() ? nullptr : &*it;
}

namespace deps {
namespace {

using Edges = std::map<std::string, std::vector<std::string>>;

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

std::set<std::string> closure(const Edges& deps_of, const std::vector<std::string>& start) {
  std::set<std::string> seen;
  std::vector<std::string> todo(start.begin(), start.end());
  while (!todo.empty()) {
    std::string name = std::move(todo.back());
    todo.pop_back();
    if (!seen.insert(name).second) {
      continue;
    }
    if (const auto it = deps_of.find(name); it != deps_of.end()) {
      todo.insert(todo.end(), it->second.begin(), it->second.end());
    }
  }
  return seen;
}

// Kahn's algorithm over the closure, the smallest ready name first. `dependencies_first`
// chooses which end of each edge has to come out first.
std::vector<std::string> ordered(const Edges& deps_of, const std::vector<std::string>& start,
                                 bool dependencies_first) {
  const std::set<std::string> nodes = closure(deps_of, start);
  std::map<std::string, std::vector<std::string>> before_me; // what must come out first
  std::map<std::string, std::vector<std::string>> after_me;
  for (const std::string& node : nodes) {
    before_me[node];
    after_me[node];
  }
  for (const std::string& node : nodes) {
    const auto it = deps_of.find(node);
    if (it == deps_of.end()) {
      continue;
    }
    for (const std::string& dep : it->second) {
      if (!nodes.contains(dep) || dep == node) {
        continue;
      }
      const std::string& first = dependencies_first ? dep : node;
      const std::string& second = dependencies_first ? node : dep;
      before_me[second].push_back(first);
      after_me[first].push_back(second);
    }
  }
  std::map<std::string, std::size_t> waiting;
  std::set<std::string> ready;
  for (const auto& [node, firsts] : before_me) {
    waiting[node] = firsts.size();
    if (firsts.empty()) {
      ready.insert(node);
    }
  }
  std::vector<std::string> out;
  while (!ready.empty()) {
    const std::string node = *ready.begin();
    ready.erase(ready.begin());
    out.push_back(node);
    for (const std::string& next : after_me[node]) {
      if (--waiting[next] == 0) {
        ready.insert(next);
      }
    }
  }
  // A cycle cannot reach here (the loop refuses one); keep every node all the same.
  for (const std::string& node : nodes) {
    if (std::find(out.begin(), out.end(), node) == out.end()) {
      out.push_back(node);
    }
  }
  return out;
}

bool is_library(const ExportedTarget& target) {
  return target.type.ends_with("_LIBRARY");
}

} // namespace

std::vector<std::string> build_order(const Edges& deps_of, const std::vector<std::string>& start) {
  return ordered(deps_of, start, true);
}

std::vector<std::string> link_order(const Edges& deps_of, const std::vector<std::string>& start) {
  return ordered(deps_of, start, false);
}

BrokenConfig named_config(const std::vector<BrokenConfig>& configs, std::string_view name,
                          const std::vector<std::string>& find) {
  std::vector<std::string> wanted = {lower(name)};
  for (const std::string& item : find) {
    wanted.push_back(lower(item));
  }
  const auto it = std::find_if(configs.begin(), configs.end(), [&](const BrokenConfig& config) {
    return std::find(wanted.begin(), wanted.end(), lower(config.find)) != wanted.end();
  });
  return it == configs.end() ? configs.front() : *it;
}

std::string config_error(const BrokenConfig& config) {
  std::string_view text = config.error;
  if (text.starts_with(signs::cmake_error)) {
    const std::size_t end = text.find('\n');
    if (end != std::string_view::npos && text.find_first_not_of(" \r\n", end) !=
                                             std::string_view::npos) {
      text.remove_prefix(end);
    }
  }
  // The first paragraph, which CMake wraps.
  std::string out;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    const std::size_t first = line.find_first_not_of(" \t\r");
    if (first == std::string_view::npos || line.starts_with("Call Stack")) {
      if (out.empty()) {
        continue;
      }
      break;
    }
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    out += (out.empty() ? "" : " ") + std::string(line);
  }
  return out;
}

Result<std::vector<std::string>> link_targets(std::string_view name, const Settings& settings,
                                              const EntryMeta& meta, bool root) {
  std::vector<std::string> exported;
  std::vector<std::string> libraries;
  for (const ExportedPackage& package : meta.packages) {
    for (const ExportedTarget& target : package.targets) {
      exported.push_back(target.name);
      if (is_library(target) &&
          std::find(libraries.begin(), libraries.end(), target.name) == libraries.end()) {
        libraries.push_back(target.name);
      }
    }
  }
  std::string listed;
  for (std::size_t i = 0; i < libraries.size() && i < 20; ++i) {
    listed += (i == 0 ? "" : ", ") + libraries[i];
  }
  if (libraries.size() > 20) {
    listed += " and " + std::to_string(libraries.size() - 20) + " more";
  }
  if (libraries.empty()) {
    listed = "no library target";
  }
  const std::string example = libraries.empty() ? "<target>" : libraries.front();
  const std::string help = "choose in mud.toml: " + std::string(name) + " = { ..., targets = [\"" +
                           example + "\"] }, or, as the library's author, in its own " +
                           std::string(names::package_file) + ": targets = [\"" + example +
                           "\"]";

  // A chosen target that the probe found unusable: the reason, and what would address it.
  const std::vector<std::string>& chosen =
      settings.targets.empty() ? meta.default_targets : settings.targets;
  for (const std::string& target : chosen) {
    for (const BrokenConfig& broken : meta.broken_configs) {
      if (std::none_of(broken.targets.begin(), broken.targets.end(),
                       [&](const ExportedTarget& t) { return t.name == target; })) {
        continue;
      }
      std::string fix;
      if (!libraries.empty()) {
        fix = help;
      } else if (broken.error.find("a platform package") != std::string::npos) {
        fix = "install that package on this machine";
      } else if (broken.error.find("which does not exist") != std::string::npos) {
        fix = "set the library's own option that leaves that part out, in `options`";
      } else {
        fix = "add the package that defines it to [dependencies]";
      }
      return fail("`" + std::string(name) + "` cannot link " + target + ": its CMake package " +
                      broken.find + " is broken: " + broken.error,
                  fix);
    }
  }

  // A package of its own that does not load, with why: that of `target` (Qt6Widgets for
  // Qt6::Widgets) when it names one, else the first.
  const auto not_loaded = [&](const std::string& target) -> std::string {
    std::vector<BrokenConfig> unloaded;
    for (const BrokenConfig& broken : meta.broken_configs) {
      if (broken.targets.empty()) {
        unloaded.push_back(broken);
      }
    }
    if (unloaded.empty()) {
      return {};
    }
    std::string joined = target;
    const std::size_t colons = target.find("::");
    if (colons != std::string::npos) {
      joined.erase(colons, 2);
    }
    const BrokenConfig broken = named_config(unloaded, joined, {target.substr(0, colons)});
    return ". Its CMake package " + broken.find + " does not load: " + config_error(broken);
  };
  if (!settings.targets.empty()) {
    for (const std::string& target : settings.targets) {
      if (std::find(exported.begin(), exported.end(), target) == exported.end()) {
        return fail("`" + std::string(name) + "` does not export the target `" + target +
                        "`; it exports " + listed + not_loaded(target),
                    help);
      }
    }
    return settings.targets;
  }
  // A package of CMake modules or of programs has nothing to link, which is no mistake.
  const bool no_library = exported.empty() && meta.broken_configs.empty();
  if (!meta.default_targets.empty() || !root || no_library) {
    return meta.default_targets;
  }
  return fail("`" + std::string(name) + "` has no default target to link; it exports " + listed +
                  not_loaded(std::string(name)),
              help);
}

std::vector<std::string> components_of(const ExportedPackage& exported,
                                       const std::set<std::string>& targets) {
  std::set<std::string> components;
  for (const ExportedTarget& target : exported.targets) {
    if (!target.component.empty() && (targets.empty() || targets.contains(target.name))) {
      components.insert(target.component);
    }
  }
  return std::vector<std::string>(components.begin(), components.end());
}

std::vector<KnownName> known_names(const ResolvedPackage& package) {
  std::set<std::string> module_only;
  for (const std::string& name : package.settings.module_only) {
    module_only.insert(lower(name));
  }
  std::vector<KnownName> names;
  std::set<std::string> seen;
  for (const ExportedPackage& exported : package.meta.packages) {
    if (!seen.insert(lower(exported.find)).second) {
      continue;
    }
    KnownName name;
    name.find = exported.find;
    if (!exported.module_mode && !exported.config_dir.empty()) {
      name.config_dir = package.prefix / exported.config_dir;
    }
    name.module_only = module_only.contains(lower(exported.find));
    if (name.module_only) {
      name.config_dir.clear();
    }
    name.components = components_of(exported, {});
    names.push_back(std::move(name));
  }
  // `find` names before the package's own: when the two differ only in case, the spelling in
  // `find` is the one CMake's file names use (FindZLIB.cmake, not Findzlib.cmake).
  std::vector<std::string> own = package.settings.find;
  own.push_back(package.name);
  for (const std::string& find : own) {
    if (!seen.insert(lower(find)).second) {
      continue;
    }
    KnownName name;
    name.find = find;
    name.module_only = module_only.contains(lower(find));
    names.push_back(std::move(name));
  }
  return names;
}

std::string given_json(const ResolvedPackage& package) {
  // By all of its fields, as key.cpp does: one added to it is put in or left out with a reason.
  const auto& [name, label, pin, settings, key, prefix, source_dir, urls, meta, deps, link_targets,
               declared, url_hash, in_tree, populate, vulkan_sdk, host_prefix, shared] = package;
  std::vector<std::string> meant; // the FetchContent requests it answers
  for (const KnownUrl& url : urls) {
    const auto& [url_key, ref_prefix] = url;
    meant.push_back(ref_prefix.empty() ? url_key : url_key + " " + ref_prefix);
  }
  std::sort(meant.begin(), meant.end());
  (void)name;  // the member this text goes under
  (void)label; // for messages
  // Its key says these: what was built, with which settings (its names, aliases and find
  // variables), and so where it is and what it holds.
  (void)pin;
  (void)settings;
  (void)key;
  (void)prefix;
  (void)source_dir;
  (void)meta;
  (void)deps;
  (void)vulkan_sdk; // for the leak checks
  (void)host_prefix; // the project's; a library's are KeyInput::host_programs
  (void)shared;     // what its key says it is built as, by the files it installed
  // Told to the project's own configure only.
  (void)declared;
  (void)url_hash;
  return nlohmann::json{{"targets", link_targets},
                        {"urls", meant},
                        {"in_tree", in_tree},
                        {"populate", populate}}
      .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

KnownPackage known_package(const ResolvedPackage& package,
                           const std::vector<const ResolvedPackage*>& closure) {
  KnownPackage known;
  known.name = package.name;
  known.prefix = package.prefix;
  known.host_prefix = package.host_prefix;
  known.source_dir = package.source_dir;
  known.names = known_names(package);
  for (const ResolvedPackage* dep : closure) {
    for (const ExportedPackage& exported : dep->meta.packages) {
      known.built_against.push_back(exported.find);
    }
  }
  known.own_lookups = package.meta.own_lookups;
  known.urls = package.urls;
  known.link_targets = package.link_targets;
  known.aliases = package.settings.aliases;
  // A library that names its static target apart from its shared one (SDL2_mixer) exports only that
  // here, and a project written for either links the plain name.
  std::set<std::string> exported;
  for (const ExportedPackage& of : package.meta.packages) {
    for (const ExportedTarget& target : of.targets) {
      exported.insert(target.name);
    }
  }
  for (const std::string& target : exported) {
    if (target.find("::") != std::string::npos &&
        (target.ends_with("-static") || target.ends_with("_static"))) {
      const std::string plain = target.substr(0, target.size() - 7);
      if (!exported.contains(plain)) {
        known.aliases.emplace(plain, target);
      }
    }
  }
  known.find_variables = package.settings.find_variables;
  known.in_tree = package.in_tree;
  if (package.declared) {
    const Pin& pin = package.pin;
    std::string hash;
    if (pin.kind == Pin::Kind::url) {
      hash = package.url_hash.empty() ? "sha256=" + pin.sha256 : package.url_hash;
    }
    known.declared = KnownPackage::Declared{
        pin.url, pin.kind == Pin::Kind::git ? pin.ref : std::string(), std::move(hash)};
  }
  return known;
}

std::vector<KnownPackage> known_packages(const std::vector<const ResolvedPackage*>& packages,
                                         const std::map<std::string, const ResolvedPackage*>& all) {
  std::map<std::string, std::vector<std::string>> edges;
  for (const auto& [name, package] : all) {
    edges[name] = package->deps;
  }
  // Who owns each name: the package it is the name of, or in whose `find` it is. The name map
  // admits no two owners.
  std::map<std::string, std::string> owner;
  for (const ResolvedPackage* package : packages) {
    owner.emplace(lower(package->name), package->name);
    for (const std::string& find : package->settings.find) {
      owner.emplace(lower(find), package->name);
    }
  }
  std::vector<KnownPackage> known;
  for (const ResolvedPackage* package : packages) {
    std::vector<const ResolvedPackage*> closure;
    for (const std::string& name : build_order(edges, package->deps)) {
      closure.push_back(all.at(name));
    }
    KnownPackage entry = known_package(*package, closure);
    // A second config file a package installs does not take the name from its owner.
    std::erase_if(entry.names, [&](const KnownName& name) {
      const auto it = owner.find(lower(name.find));
      return it != owner.end() && it->second != package->name;
    });
    known.push_back(std::move(entry));
  }
  return known;
}

} // namespace deps

LinkPlan link_plan(const Graph& graph) { return link_plan(graph, graph.roots, graph.dev_roots); }

LinkPlan link_plan(const Graph& graph, const std::vector<std::string>& roots,
                   const std::vector<std::string>& dev_roots) {
  std::map<std::string, std::vector<std::string>> deps_of;
  for (const ResolvedPackage& package : graph.packages) {
    deps_of[package.name] = package.deps;
  }
  LinkPlan plan;
  std::set<std::string> linked;
  for (const std::string& name : deps::link_order(deps_of, roots)) {
    if (const ResolvedPackage* package = graph.find(name)) {
      for (const std::string& target : package->link_targets) {
        if (linked.insert(target).second) {
          plan.targets.push_back(target);
        }
      }
    }
  }
  for (const std::string& name : deps::link_order(deps_of, dev_roots)) {
    if (const ResolvedPackage* package = graph.find(name)) {
      for (const std::string& target : package->link_targets) {
        if (linked.insert(target).second) {
          plan.dev_targets.push_back(target);
        }
      }
    }
  }
  std::set<std::string> found;
  for (const ResolvedPackage& package : graph.packages) {
    for (const std::string& target : package.link_targets) {
      if (!linked.contains(target)) {
        continue;
      }
      for (const ExportedPackage& exported : package.meta.packages) {
        const bool owns =
            std::any_of(exported.targets.begin(), exported.targets.end(),
                        [&](const ExportedTarget& t) { return t.name == target; });
        if (owns && found.insert(exported.find).second) {
          plan.finds.push_back(LinkPlan::Find{exported.find, exported.module_mode,
                                              deps::components_of(exported, linked)});
        }
      }
    }
  }
  return plan;
}

std::vector<std::filesystem::path> prefixes(const Graph& graph) {
  std::vector<std::filesystem::path> out;
  for (const ResolvedPackage& package : graph.packages) {
    if (!package.in_tree) {
      out.push_back(package.prefix);
    }
  }
  return out;
}

std::vector<std::filesystem::path> pkgconfig_dirs(const Graph& graph) {
  std::vector<std::filesystem::path> out;
  for (const ResolvedPackage& package : graph.packages) {
    for (const std::string& dir : package.meta.pkgconfig_dirs) {
      out.push_back(package.prefix / dir);
    }
  }
  return out;
}

} // namespace mud

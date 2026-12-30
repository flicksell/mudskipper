// Applies the layout conventions: manifest + file list -> targets.
// Rules: docs/contracts/manifest.md, "Layout conventions" and "Target model".
#include "model/package.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/glob.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

std::vector<std::string_view> segments(std::string_view path) {
  std::vector<std::string_view> parts;
  while (true) {
    const std::size_t end = path.find('/');
    parts.push_back(path.substr(0, end));
    if (end == std::string_view::npos) return parts;
    path.remove_prefix(end + 1);
  }
}

// "src/bin" for "src/bin/tool.cpp"; empty for a file at the project root.
std::string_view directory(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

std::string_view file_name(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// "tool" for "src/bin/tool.cpp".
std::string_view stem(std::string_view path) {
  const std::string_view name = file_name(path);
  return name.substr(0, name.rfind('.'));
}

bool is_source(std::string_view path) {
  const std::string_view name = file_name(path);
  const std::size_t dot = name.rfind('.');
  if (dot == std::string_view::npos) return false;
  const std::string_view extension = name.substr(dot + 1);
  for (std::string_view known : {"cpp", "cc", "cxx", "c++", "c"}) {
    if (extension == known) return true;
  }
  return false;
}

bool is_hidden(std::string_view path) {
  const auto parts = segments(path);
  return std::any_of(parts.begin(), parts.end(),
                     [](std::string_view part) { return part.starts_with('.'); });
}

// A `**` segment stands for any number of segments, none included. One pass over the pattern
// that tracks every path position reachable so far: time is pattern length times path length,
// however many `**` there are (consecutive ones collapse, as they change nothing).
bool glob_matches(const std::vector<std::string_view>& pattern,
                  const std::vector<std::string_view>& path) {
  // reached[s]: the pattern so far matches the first `s` segments of the path.
  std::vector<bool> reached(path.size() + 1, false);
  reached[0] = true;
  for (std::size_t p = 0; p < pattern.size(); ++p) {
    if (pattern[p] == "**") {
      if (p > 0 && pattern[p - 1] == "**") continue;
      // Any number of further segments: every position at or after a reached one.
      for (std::size_t s = 1; s <= path.size(); ++s) reached[s] = reached[s] || reached[s - 1];
    } else {
      // Exactly one further segment, which must match.
      for (std::size_t s = path.size(); s > 0; --s) {
        reached[s] = reached[s - 1] && segment_matches(pattern[p], path[s - 1]);
      }
      reached[0] = false;
    }
  }
  return reached[path.size()];
}

// The source files that match the glob.
std::vector<std::string> matching(std::string_view glob, const std::vector<std::string>& files) {
  const auto pattern = segments(glob);
  std::vector<std::string> found;
  for (const std::string& file : files) {
    if (is_source(file) && glob_matches(pattern, segments(file))) found.push_back(file);
  }
  return found;
}

std::string lowered(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

constexpr std::string_view source_extensions = "source files end in .cpp, .cc, .cxx, .c++ or .c";

// What `glob`, which matches no source file, may have been meant to be. Empty: nothing is near.
std::string near_miss(const std::string& glob, const std::vector<std::string>& files) {
  const auto pattern = segments(glob);
  const auto lower_pattern = lowered(glob);
  for (const std::string& file : files) {
    if (glob_matches(pattern, segments(file))) {
      return "`" + file + "` is not one: " + std::string(source_extensions);
    }
    if (file.starts_with(glob + "/")) {
      return "`" + glob + "` is a folder: write `" + glob + "/**` for every source file in it";
    }
    if (is_source(file) && glob_matches(segments(lower_pattern), segments(lowered(file)))) {
      return "`" + file + "` differs from it in upper and lower case";
    }
  }
  return {};
}

// The source files that match at least one of the globs that mud.toml gives as the `sources` of
// `owner`, each once. A glob that matches none is an error: what it was meant to add, or to leave
// out, would be missing without a word.
Result<std::vector<std::string>> sources_of(const std::string& owner,
                                            const std::vector<std::string>& globs,
                                            const std::vector<std::string>& files) {
  constexpr std::string_view forms =
      "a pattern is a path in which `*` stands for any characters of a name, `?` for one, and the "
      "part `**` for any number of folders, as in `src/**/*.cpp`; there is no `!`, `{}` or `[]`";
  std::set<std::string> found;
  for (const std::string& glob : globs) {
    const auto pattern = segments(glob);
    if (std::any_of(pattern.begin(), pattern.end(), [](std::string_view part) {
          return part != "**" && part.find("**") != std::string_view::npos;
        })) {
      return fail("`sources` of " + owner + " has `**` beside other characters: `" + glob + "`",
                  std::string(forms), exit_usage);
    }
    std::vector<std::string> matched = matching(glob, files);
    if (matched.empty()) {
      const std::string near = near_miss(glob, files);
      return fail("`sources` of " + owner + " matches no source file: `" + glob + "`",
                  near.empty() ? std::string(forms) : near + "; " + std::string(forms), exit_usage);
    }
    found.insert(std::make_move_iterator(matched.begin()), std::make_move_iterator(matched.end()));
  }
  return std::vector<std::string>(found.begin(), found.end());
}

// src/main.<ext>: by convention, the executable named after the package.
bool is_package_main(std::string_view file) {
  return directory(file) == "src" && stem(file) == "main";
}

// What differs between executables and tests.
struct Kind {
  TargetKind kind;
  std::string_view noun;
  std::string_view table;
  std::string_view prefix;
};
constexpr Kind executable_kind{TargetKind::executable, "executable", "[[bin]]", "bin_"};
constexpr Kind test_kind{TargetKind::test, "test", "[[test]]", "test_"};

// The executables or tests found on disk, as if each had been written as a table.
std::vector<ExeSpec> discover(const Kind& kind, const Manifest& manifest,
                              const std::vector<std::string>& files) {
  std::vector<ExeSpec> found;
  for (const std::string& file : files) {
    if (!is_source(file)) continue;
    const std::string_view dir = directory(file);
    if (kind.kind == TargetKind::test) {
      if (dir == "tests") found.push_back({std::string(stem(file)), file, {}});
    } else if (is_package_main(file)) {
      found.push_back({manifest.name, file, {}});
    } else if (dir == "src/bin") {
      found.push_back({std::string(stem(file)), file, {}});
    }
  }
  return found;
}

std::string described(const Target& target) {
  return target.kind == TargetKind::library      ? "library `" + target.name + "`"
         : target.kind == TargetKind::executable ? "executable `" + target.name + "`"
                                                 : "test `" + target.name + "`";
}

// Names become part of CMake target names, which allow only these characters.
bool valid_target_name(std::string_view name) {
  const auto allowed = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.' || c == '+' || c == '-';
  };
  return !name.empty() && std::all_of(name.begin(), name.end(), allowed);
}

// `files` is sorted. The result is sorted by name.
Result<std::vector<Target>> resolve_targets(const Kind& kind, std::vector<ExeSpec> specs,
                                            const std::vector<std::string>& files) {
  const std::string noun(kind.noun);
  const std::string table(kind.table);
  std::stable_sort(specs.begin(), specs.end(),
                   [](const ExeSpec& a, const ExeSpec& b) { return a.name < b.name; });

  std::vector<Target> targets;
  for (const ExeSpec& spec : specs) {
    if (!valid_target_name(spec.name)) {
      return fail("`" + spec.name + "` from `" + spec.main + "` is not a valid " + noun + " name",
                  "use only letters, digits, `_`, `.`, `+` and `-`: rename the file, or give the " +
                      noun + " a name in a " + table + " table",
                  exit_usage);
    }
    if (!std::binary_search(files.begin(), files.end(), spec.main)) {
      return fail("`main` of " + noun + " `" + spec.name + "` does not exist: `" + spec.main + "`",
                  "check the " + table + " table in " + std::string(names::manifest), exit_usage);
    }
    if (!is_source(spec.main)) {
      return fail("`main` of " + noun + " `" + spec.name + "` is not a C or C++ source file: `" +
                      spec.main + "`",
                  std::string(source_extensions), exit_usage);
    }

    Target target;
    target.kind = kind.kind;
    target.name = spec.name;
    target.cmake_name = std::string(kind.prefix) + spec.name;
    target.main = spec.main;
    auto sources = sources_of(described(target), spec.sources, files);
    if (!sources) return std::unexpected(sources.error());
    target.sources = std::move(*sources);
    target.sources.push_back(spec.main);
    std::sort(target.sources.begin(), target.sources.end());
    target.sources.erase(std::unique(target.sources.begin(), target.sources.end()),
                         target.sources.end());
    target.private_includes = {"src"};
    if (kind.kind == TargetKind::test) target.private_includes.push_back("tests");
    targets.push_back(std::move(target));
  }
  return targets;
}

// `claimed` holds the sources of the executables and tests: a file that belongs to one of
// them is never also compiled into the library.
// `conventions` off (wrapped mode without them): no default sources and no default include
// folder, and no library without a [lib] table.
Result<std::optional<Target>> resolve_library(const Manifest& manifest,
                                              const std::vector<std::string>& files,
                                              const std::set<std::string>& claimed,
                                              bool conventions) {
  const LibSpec spec = manifest.lib.value_or(LibSpec{});

  Target library;
  library.kind = TargetKind::library;
  library.name = manifest.name;
  library.cmake_name = manifest.name;
  library.public_defines = spec.defines;

  // By convention: every source file under src/ except src/main.<ext> and all of src/bin/,
  // whether or not those are executables.
  std::vector<std::string> found;
  if (spec.sources) {
    auto sources = sources_of(described(library), *spec.sources, files);
    if (!sources) return std::unexpected(sources.error());
    found = std::move(*sources);
  } else if (conventions) {
    found = matching("src/**", files);
  }
  for (const std::string& file : found) {
    const bool executable_place = is_package_main(file) || file.starts_with("src/bin/");
    const bool excluded = claimed.contains(file) || (!spec.sources && executable_place);
    if (!excluded) library.sources.push_back(file);
  }

  const bool include_dir_exists =
      conventions &&
      std::any_of(files.begin(), files.end(),
                  [](const std::string& file) { return file.starts_with("include/"); });
  if (spec.include) {
    library.public_includes = *spec.include;
    std::sort(library.public_includes.begin(), library.public_includes.end());
    library.public_includes.erase(
        std::unique(library.public_includes.begin(), library.public_includes.end()),
        library.public_includes.end());
  } else if (include_dir_exists) {
    library.public_includes = {"include"};
  }

  if (!manifest.lib && library.sources.empty() && !include_dir_exists) return std::nullopt;

  const bool header_only = library.sources.empty();
  library.lib_type = spec.type.value_or(header_only ? LibType::header_only : LibType::static_lib);
  if (header_only && library.lib_type != LibType::header_only) {
    return fail("library `" + library.name + "` has no source files",
                "add sources under src/, or set type = \"header-only\" in [lib]", exit_usage);
  }
  if (!header_only && library.lib_type == LibType::header_only) {
    return fail("library `" + library.name + "` is header-only but has source files, such as `" +
                    library.sources.front() + "`",
                "set sources = [] in [lib], or remove type = \"header-only\"", exit_usage);
  }
  // A header-only library compiles nothing, so it has nothing private.
  if (!header_only) library.private_includes = {"src"};
  return library;
}

std::vector<const Target*> all_targets(const Package& package) {
  std::vector<const Target*> targets;
  if (package.library) targets.push_back(&*package.library);
  for (const Target& target : package.executables) targets.push_back(&target);
  for (const Target& target : package.tests) targets.push_back(&target);
  return targets;
}

// The first file of a target whose path contains `$<`. CMake reads that as the start of a
// generator expression even where the `$` is escaped, so such a path cannot be passed to it.
std::optional<std::string> file_with_generator_expression(const Package& package) {
  for (const Target* target : all_targets(package)) {
    for (const std::string& file : target->sources) {
      if (file.find("$<") != std::string::npos) return file;
    }
  }
  return std::nullopt;
}

// Two of the `targets` of one build, by index, that would be one CMake target or one program file.
// Without regard to case on every system: `Tool` and `tool` are one file on macOS and Windows, and
// a project is right or wrong everywhere alike.
std::optional<std::pair<std::size_t, std::size_t>>
targets_of_one_name(const std::vector<const Target*>& targets) {
  std::map<std::string, std::size_t> owners;
  for (std::size_t i = 0; i < targets.size(); ++i) {
    const Target& target = *targets[i];
    std::vector<std::string> names = {"target " + target.cmake_name};
    if (target.kind == TargetKind::executable) names.push_back("program " + target.name);
    if (target.kind == TargetKind::test) names.push_back("program " + target.cmake_name);
    for (std::string& name : names) {
      const auto [it, added] = owners.emplace(lowered(std::move(name)), i);
      if (!added) return std::pair{it->second, i};
    }
  }
  return std::nullopt;
}

// A file of a member, from the workspace's root.
std::string in_member(const Member& member, const std::string& file) {
  return member.dir == "." ? file : member.dir + "/" + file;
}

// Every target of a package has a name of its own, and the library none of CMake's or of a
// dependency's.
Result<void> check_names(const Package& package) {
  if (package.library) {
    const std::string& name = package.library->name;
    if (is_reserved_library_name(name)) {
      return fail("a library cannot be named `" + name +
                      "`: CMake has a target of that name in every build",
                  "give the package another name", exit_usage);
    }
    for (const std::vector<Dependency>* dependencies :
         {&package.manifest.dependencies, &package.manifest.dev_dependencies}) {
      for (const Dependency& dependency : *dependencies) {
        if (dependency.name != name) continue;
        return fail("the library `" + name + "` has the name of its dependency `" + name + "`",
                    "one build cannot hold two libraries of one name: give the package another "
                    "name",
                    exit_usage);
      }
    }
  }
  const std::vector<const Target*> targets = all_targets(package);
  const auto same = targets_of_one_name(targets);
  if (!same) return {};
  const Target& a = *targets[same->first];
  const Target& b = *targets[same->second];
  if (a.kind == TargetKind::library) {
    // The only library, so `b` is a program whose target is called what the package is.
    return fail(described(a) + " and " + described(b) + " are both the CMake target `" +
                    b.cmake_name + "`",
                "give `" + b.main + "` another name, or the package", exit_usage);
  }
  const std::string help = "`" + a.main + "` and `" + b.main + "` need different names";
  if (a.kind == b.kind && a.name == b.name) {
    const std::string noun = a.kind == TargetKind::test ? "tests" : "executables";
    return fail("two " + noun + " are named `" + a.name + "`", help, exit_usage);
  }
  return fail(described(a) + " and " + described(b) + " have the same program file",
              help + ": " +
                  (a.kind == b.kind ? "" : "the program of the test is `" + b.cmake_name + "`, and ") +
                  "macOS and Windows take names that differ only in case for one file",
              exit_usage);
}

} // namespace

bool is_reserved_library_name(std::string_view name) {
  for (const std::string_view own : {"all", "clean", "edit_cache", "help", "install",
                                     "preinstall", "rebuild_cache", "test"}) {
    if (name == own) return true;
  }
  return false;
}

Result<void> check_source_case(const Package& package) {
  for (const Target* target : all_targets(package)) {
    std::map<std::string, std::string> seen;
    for (const std::string& source : target->sources) {
      const auto [first, added] = seen.emplace(lowered(source), source);
      if (added) continue;
      return fail("the sources `" + first->second + "` and `" + source + "` of " +
                      described(*target) + " differ only in case",
                  "rename one: CMake on macOS and Windows takes them for one file, and compiles "
                  "only one",
                  exit_usage);
    }
  }
  return {};
}

Result<Package> resolve_package(const Manifest& manifest, const std::vector<std::string>& files) {
  std::vector<std::string> visible;
  for (const std::string& file : files) {
    if (!is_hidden(file)) visible.push_back(file);
  }
  std::sort(visible.begin(), visible.end());
  visible.erase(std::unique(visible.begin(), visible.end()), visible.end());

  // Wrapped mode (docs/contracts/wrapped.md, "Choosing the mode" and "Targets").
  const bool wrapped = manifest.root.has_value();
  const auto exists = [&](std::string_view file) {
    return std::binary_search(visible.begin(), visible.end(), file);
  };
  if (wrapped && !exists(*manifest.root)) {
    return fail("the file named by `cmake.root` does not exist: `" + *manifest.root + "`", {},
                exit_usage);
  }
  if (!wrapped && exists("CMakeLists.txt")) {
    return fail("`CMakeLists.txt` is beside " + std::string(names::manifest) +
                    ", which has no `cmake.root`",
                "add `root = \"CMakeLists.txt\"` under [cmake] to build it in wrapped mode, or "
                "remove CMakeLists.txt to build from " +
                    std::string(names::manifest) + " alone",
                exit_usage);
  }
  const bool conventions = !wrapped || manifest.conventions;

  Package package;
  package.manifest = manifest;

  // Explicit tables switch off discovery for their kind only.
  const auto specs = [&](const Kind& kind, const std::vector<ExeSpec>& tables) {
    return tables.empty() && conventions ? discover(kind, manifest, visible) : tables;
  };
  auto executables = resolve_targets(executable_kind, specs(executable_kind, manifest.bins), visible);
  if (!executables) return std::unexpected(executables.error());
  package.executables = std::move(*executables);

  auto tests = resolve_targets(test_kind, specs(test_kind, manifest.tests), visible);
  if (!tests) return std::unexpected(tests.error());
  package.tests = std::move(*tests);

  std::set<std::string> claimed;
  for (const std::vector<Target>* targets : {&package.executables, &package.tests}) {
    for (const Target& target : *targets) {
      claimed.insert(target.sources.begin(), target.sources.end());
    }
  }
  auto library = resolve_library(manifest, visible, claimed, conventions);
  if (!library) return std::unexpected(library.error());
  package.library = std::move(*library);
  if (auto checked = check_names(package); !checked) return std::unexpected(checked.error());

  if (!wrapped && !package.library && package.executables.empty() && package.tests.empty()) {
    return fail("package `" + manifest.name + "` has nothing to build",
                "add src/main.cpp for an executable, other files under src/ or an include/ folder "
                "for a library, or tests/<name>.cpp for a test",
                exit_usage);
  }

  if (const auto file = file_with_generator_expression(package)) {
    return fail("`" + *file +
                    "` cannot be built: CMake would read the `$<` in its path as a generator "
                    "expression",
                "rename the file", exit_usage);
  }

  if (manifest.script) {
    if (!std::binary_search(visible.begin(), visible.end(), *manifest.script)) {
      return fail("the script named by `cmake.script` does not exist: `" + *manifest.script + "`",
                  {}, exit_usage);
    }
    package.script = manifest.script;
  } else if (std::binary_search(visible.begin(), visible.end(), names::default_script)) {
    package.script = std::string(names::default_script);
  }
  return package;
}

Result<void> check_members(const Workspace& workspace, const std::vector<Package>& packages) {
  std::vector<const Target*> targets;
  std::vector<const Member*> owners; // of each
  for (std::size_t i = 0; i < packages.size(); ++i) {
    for (const Target* target : all_targets(packages[i])) {
      targets.push_back(target);
      owners.push_back(&workspace.members[i]);
    }
  }
  // Those of one member have names of their own already: resolve_package saw to it.
  if (const auto same = targets_of_one_name(targets)) {
    const auto named = [&](std::size_t i) {
      const std::string file =
          targets[i]->main.empty() ? "" : " (`" + in_member(*owners[i], targets[i]->main) + "`)";
      return described(*targets[i]) + file;
    };
    return fail("members `" + owners[same->first]->manifest.name + "` and `" +
                    owners[same->second]->manifest.name + "` have targets of the same name: " +
                    named(same->first) + " and " + named(same->second),
                "the members are one build, where each name means one target, whatever the case of "
                "its letters: rename one of them",
                exit_usage);
  }
  for (const Member& member : workspace.members) {
    for (const std::vector<std::string>* uses : {&member.uses, &member.dev_uses}) {
      for (const std::string& name : *uses) {
        const auto index = static_cast<std::size_t>(workspace.find(name) - workspace.members.data());
        if (packages[index].library) continue;
        return fail("`" + member.manifest.name + "` depends on `" + name +
                        "`, a member without a library",
                    "only a library can be a dependency; give it one (`include/`, sources under "
                    "`src/`, or a [lib] table)",
                    exit_usage);
      }
    }
  }
  return {};
}

} // namespace mud

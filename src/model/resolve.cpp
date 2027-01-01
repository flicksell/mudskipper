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

#include "model/source_kind.hpp"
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

bool is_source(std::string_view path) { return source_kind(path) != SourceKind::none; }

// The files of a project, sorted, and those that a build for the system passes over: they mean
// nothing to its compilers, or a table for another system names them.
struct Files {
  const std::vector<std::string>& all;
  std::set<std::string> passed_over;

  bool is_compiled(const std::string& file) const {
    return is_source(file) && !passed_over.contains(file);
  }
};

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

constexpr std::string_view source_extensions =
    "source files end in .cpp, .cc, .cxx, .c++ or .c, those of some systems in .m, .mm, .S, .asm, .rc "
    "or .manifest";

bool leaves_out(std::string_view glob) { return glob.starts_with('!'); }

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

struct Chosen {
  std::set<std::string> files;
  std::set<std::string> left_out;
};

// The source files, those of other systems too, that match at least one of the globs that mud.toml
// gives as the `key` of `owner`, less those that one with a `!` matches, wherever it stands. A glob
// that matches none is an error: what it was meant to add, or to leave out, would be missing without
// a word.
Result<Chosen> choose(const std::string& key, const std::string& owner,
                      const std::vector<std::string>& globs, const std::vector<std::string>& files) {
  constexpr std::string_view forms =
      "a pattern is a path in which `*` stands for any characters of a name, `?` for one, and the "
      "part `**` for any number of folders, as in `src/**/*.cpp`; `!` before it leaves files out, and "
      "there is no `{}` or `[]`";
  Chosen chosen;
  for (const std::string& written : globs) {
    const bool out = leaves_out(written);
    const std::string glob = written.substr(out ? 1 : 0);
    const auto pattern = segments(glob);
    if (std::any_of(pattern.begin(), pattern.end(), [](std::string_view part) {
          return part != "**" && part.find("**") != std::string_view::npos;
        })) {
      return fail("`" + key + "` of " + owner + " has `**` beside other characters: `" + written + "`",
                  std::string(forms), exit_usage);
    }
    std::vector<std::string> matched = matching(glob, files);
    // A template may be left out as well.
    if (matched.empty() && !(out && std::ranges::any_of(files, [&](const std::string& file) {
          return is_template_name(file) && glob_matches(pattern, segments(file));
        }))) {
      const std::string near = near_miss(glob, files);
      return fail("`" + key + "` of " + owner + " matches no source file: `" + written + "`",
                  near.empty() ? std::string(forms) : near + "; " + std::string(forms), exit_usage);
    }
    (out ? chosen.left_out : chosen.files)
        .insert(std::make_move_iterator(matched.begin()), std::make_move_iterator(matched.end()));
  }
  std::erase_if(chosen.files,
                [&](const std::string& file) { return chosen.left_out.contains(file); });
  return chosen;
}

// Whether `globs` only leave files out, of what the folders or `main` give.
bool only_leave_out(const std::vector<std::string>& globs) {
  return !globs.empty() && std::ranges::all_of(globs, leaves_out);
}

// The same where there is nothing else to take them from.
Result<std::vector<std::string>> sources_of(const std::string& owner,
                                            const std::vector<std::string>& globs,
                                            const std::vector<std::string>& files) {
  if (only_leave_out(globs)) {
    return fail("`sources` of " + owner + " only leaves files out: `" + globs.front() + "`",
                "name the files it has as well, or leave these out in `sources` of [lib], which then "
                "has all others of src/",
                exit_usage);
  }
  auto chosen = choose("sources", owner, globs, files);
  if (!chosen) return std::unexpected(chosen.error());
  return std::vector<std::string>(chosen->files.begin(), chosen->files.end());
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
std::vector<ExeSpec> discover(const Kind& kind, const Manifest& manifest, const Files& files) {
  std::vector<ExeSpec> found;
  for (const std::string& file : files.all) {
    if (!files.is_compiled(file) || !can_be_program(source_kind(file))) continue;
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

// What the tables for one system name (manifest.md, "Tables for one system"), and what is passed
// over: files named for other systems only, and kinds of source that `system` has no compiler for.
Result<Files> files_of(const Manifest& manifest, const std::vector<std::string>& all,
                       std::string_view system) {
  Files files{all, {}};
  std::set<std::string> here;
  const auto add = [&](const std::string& table,
                       const std::vector<SystemSources>& tables) -> Result<void> {
    for (const SystemSources& each : tables) {
      auto found = sources_of("[" + table + "." + each.system + "]", each.sources, all);
      if (!found) return std::unexpected(found.error());
      (means_system(each.system, system) ? here : files.passed_over)
          .insert(found->begin(), found->end());
    }
    return {};
  };
  if (manifest.lib) {
    if (auto added = add("lib", manifest.lib->system_sources); !added) {
      return std::unexpected(added.error());
    }
  }
  for (const auto& [table, specs] :
       {std::pair{"bin", &manifest.bins}, std::pair{"test", &manifest.tests}}) {
    for (const ExeSpec& spec : *specs) {
      if (auto added = add(table, spec.system_sources); !added) {
        return std::unexpected(added.error());
      }
    }
  }
  std::erase_if(files.passed_over, [&](const std::string& file) { return here.contains(file); });
  for (const std::string& file : all) {
    if (is_source(file) && !compiled_on(source_kind(file), system)) files.passed_over.insert(file);
  }
  return files;
}

// The sources that the tables for `system` name. Each list stands for itself: what the table without
// a system leaves out, one of these may add.
Result<std::vector<std::string>> sources_on(std::string_view system, const std::string& owner,
                                            const std::vector<SystemSources>& tables,
                                            const std::vector<std::string>& files) {
  std::vector<std::string> out;
  for (const SystemSources& each : tables) {
    if (!means_system(each.system, system)) continue;
    auto found = sources_of(owner, each.sources, files);
    if (!found) return found;
    out.insert(out.end(), found->begin(), found->end());
  }
  return out;
}

// The tables of one kind, with one for each file where `main` is a pattern. `named`: the files that
// are the `main` of a table of their own, here or among the other kind.
Result<std::vector<ExeSpec>> each_program(const Kind& kind, const std::vector<ExeSpec>& tables,
                                          const Files& files, const std::set<std::string>& named) {
  std::vector<ExeSpec> out;
  for (const ExeSpec& table : tables) {
    if (!table.script.empty()) continue;
    if (!is_pattern(table.main)) {
      out.push_back(table);
      continue;
    }
    const std::string owner = std::string(kind.table) + " `" + table.main + "`";
    auto mains = choose("main", std::string(kind.table), {table.main}, files.all);
    if (!mains) return std::unexpected(mains.error());
    auto shared = choose("sources", owner, table.sources, files.all);
    if (!shared) return std::unexpected(shared.error());
    ExeSpec one = table;
    std::erase_if(one.sources, leaves_out);
    for (const std::string& file : mains->files) {
      if (named.contains(file) || shared->files.contains(file) || shared->left_out.contains(file) ||
          !files.is_compiled(file) || !can_be_program(source_kind(file))) {
        continue;
      }
      one.name = stem(file);
      one.main = file;
      out.push_back(one);
    }
  }
  return out;
}

// The result is sorted by name.
Result<std::vector<Target>> resolve_targets(const Kind& kind, std::vector<ExeSpec> specs,
                                            const Files& files, std::string_view system) {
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
    if (!std::binary_search(files.all.begin(), files.all.end(), spec.main)) {
      return fail("`main` of " + noun + " `" + spec.name + "` does not exist: `" + spec.main + "`",
                  "check the " + table + " table in " + std::string(names::manifest), exit_usage);
    }
    const SourceKind main_kind = source_kind(spec.main);
    if (!can_be_program(main_kind)) {
      return fail("`main` of " + noun + " `" + spec.name + "` is not a C or C++ source file: `" +
                      spec.main + "`",
                  std::string(source_extensions), exit_usage);
    }
    if (!compiled_on(main_kind, system)) {
      return fail("`main` of " + noun + " `" + spec.name + "` is Objective-C, which is compiled on "
                      "macOS only: `" + spec.main + "`",
                  "a program that one system has cannot have a table: put its file in `src/bin/` "
                  "or `tests/`, where the other systems pass it over",
                  exit_usage);
    }

    Target target;
    target.kind = kind.kind;
    target.name = spec.name;
    target.cmake_name = std::string(kind.prefix) + spec.name;
    target.main = spec.main;
    target.private_defines = spec.defines;
    target.links = spec.links;
    target.args = spec.args;
    target.folder = spec.folder;
    target.files = spec.files;
    std::ranges::sort(target.files);
    target.files.erase(std::ranges::unique(target.files).begin(), target.files.end());
    target.gui = spec.gui;
    if (spec.gui) target.windows_entry = "mainCRTStartup";
    auto sources = sources_of(described(target), spec.sources, files.all);
    if (!sources) return std::unexpected(sources.error());
    auto here = sources_on(system, described(target), spec.system_sources, files.all);
    if (!here) return std::unexpected(here.error());
    target.sources = std::move(*sources);
    target.sources.insert(target.sources.end(), here->begin(), here->end());
    std::erase_if(target.sources,
                  [&](const std::string& file) { return files.passed_over.contains(file); });
    target.sources.push_back(spec.main);
    std::sort(target.sources.begin(), target.sources.end());
    target.sources.erase(std::unique(target.sources.begin(), target.sources.end()),
                         target.sources.end());
    target.private_includes = spec.include;
    target.quote_includes = {"src"};
    if (kind.kind == TargetKind::test) target.quote_includes.push_back("tests");
    targets.push_back(std::move(target));
  }
  return targets;
}

// `claimed` holds the sources of the executables and tests: a file that belongs to one of
// them is never also compiled into the library.
// `conventions` off (wrapped mode without them): no default sources and no default include
// folder, and no library without a [lib] table.
// `resources`: receives the resource files it finds unless they are the library's own, a DLL's. The
// linker takes none out of a static library: they are the programs'.
Result<std::optional<Target>> resolve_library(const Manifest& manifest, const Files& files,
                                              const std::set<std::string>& claimed,
                                              bool conventions, std::string_view system,
                                              std::vector<std::string>& resources) {
  const LibSpec spec = manifest.lib.value_or(LibSpec{});

  Target library;
  library.kind = TargetKind::library;
  library.name = manifest.name;
  library.cmake_name = manifest.name;
  library.public_defines = spec.defines;
  library.links = spec.links;

  // By convention: every source file under src/ except src/main.<ext> and all of src/bin/,
  // whether or not those are executables.
  std::vector<std::string> found;
  Chosen chosen;
  if (spec.sources && !conventions && only_leave_out(*spec.sources)) {
    return std::unexpected(sources_of(described(library), *spec.sources, files.all).error());
  }
  if (spec.sources) {
    auto sources = choose("sources", described(library), *spec.sources, files.all);
    if (!sources) return std::unexpected(sources.error());
    chosen = std::move(*sources);
    found.assign(chosen.files.begin(), chosen.files.end());
  }
  if (conventions && (!spec.sources || only_leave_out(*spec.sources))) {
    found = matching("src/**", files.all);
    std::erase_if(found, [&](const std::string& file) {
      return file.starts_with("src/bin/") || chosen.left_out.contains(file) ||
             (is_package_main(file) && can_be_program(source_kind(file)));
    });
  }
  auto here = sources_on(system, described(library), spec.system_sources, files.all);
  if (!here) return std::unexpected(here.error());
  found.insert(found.end(), here->begin(), here->end());
  std::sort(found.begin(), found.end());
  found.erase(std::unique(found.begin(), found.end()), found.end());
  for (const std::string& file : found) {
    if (claimed.contains(file) || files.passed_over.contains(file)) continue;
    const bool resource = source_kind(file) == SourceKind::resource;
    (resource && spec.type != LibType::shared_lib ? resources : library.sources).push_back(file);
  }

  const bool include_dir_exists =
      conventions &&
      std::any_of(files.all.begin(), files.all.end(),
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
  if (!header_only) {
    library.private_includes = spec.private_include;
    library.quote_includes = {"src"};
  }
  return library;
}

// Whether `sources` of [lib] leave the template out.
bool is_left_out(const Manifest& manifest, const std::string& file) {
  return manifest.lib && manifest.lib->sources &&
         std::ranges::any_of(*manifest.lib->sources, [&](const std::string& glob) {
           return leaves_out(glob) && glob_matches(segments(std::string_view(glob).substr(1)),
                                                   segments(file));
         });
}

std::vector<const Target*> all_targets(const Package& package) {
  std::vector<const Target*> targets;
  if (package.library) targets.push_back(&*package.library);
  for (const Target& target : package.executables) targets.push_back(&target);
  for (const Target& target : package.tests) targets.push_back(&target);
  return targets;
}

// Whether the file that the template gives is one of a target's: a source, or a header in one of its
// include folders or beside one of its sources. The project's own folder (`include = ["."]`) holds
// everything, so what is there counts only beside a source.
bool is_used(const Package& package, const Template& one) {
  const std::string output = one.output();
  for (const Target* target : all_targets(package)) {
    for (const auto* folders :
         {&target->public_includes, &target->private_includes, &target->quote_includes}) {
      for (const std::string& folder : *folders) {
        if (output.starts_with(folder + "/")) return true;
      }
    }
    for (const std::string& source : target->sources) {
      if (directory(source) == directory(output)) return true;
    }
  }
  return false;
}

// The programs that the commands of tests name, and the files that they start with. Two tests of one
// name are an error of CMake's.
Result<void> check_commands(const Package& package, const std::vector<std::string>& files) {
  const auto check = [&](const std::string& test,
                         const std::vector<std::string>& words) -> Result<void> {
    for (const std::string& word : words) {
      for (const CommandPiece& piece : command_pieces(word)) {
        if (!piece.is_program ||
            std::ranges::find(package.executables, piece.text, &Target::name) !=
                package.executables.end()) {
          continue;
        }
        std::string programs;
        for (const Target& program : package.executables) {
          programs += (programs.empty() ? "" : ", ") + program.name;
        }
        return fail("test `" + test + "` names a program that the project does not have: `{bin." +
                        piece.text + "}`",
                    programs.empty() ? "the project has no programs" : "its programs: " + programs,
                    exit_usage);
      }
    }
    return {};
  };
  std::set<std::string> names;
  for (const Target& test : package.tests) {
    names.insert(test.name);
    if (auto checked = check(test.name, test.args); !checked) return checked;
  }
  for (const ScriptTest& test : package.script_tests) {
    if (!names.insert(test.name).second) {
      return fail("two tests are called `" + test.name + "`",
                  "rename one in " + std::string(names::manifest), exit_usage);
    }
    if (auto checked = check(test.name, test.command); !checked) return checked;
    const std::string& program = test.command.front();
    if (program.find('/') != std::string::npos && !program.starts_with("{bin.") &&
        !std::ranges::binary_search(files, program)) {
      return fail("`script` of test `" + test.name + "` starts with a file that does not exist: `" +
                      program + "`",
                  "write its path from the folder of " + std::string(names::manifest) +
                      ", or a program of this machine by its name alone",
                  exit_usage);
    }
  }
  return {};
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

// The programs of a build share a folder, and so does what `files` puts beside them: two things of one
// name there would be one. Without regard to case, as for the programs. `places`: the folder of the
// package of each target, with a `/` behind it, or empty.
Result<void> check_beside(const std::vector<const Target*>& targets,
                          const std::vector<std::string>& places) {
  std::map<std::string, std::string> programs; // what the build writes there, and whose it is
  for (const Target* target : targets) {
    if (target->kind == TargetKind::library) continue;
    const std::string file =
        lowered(target->kind == TargetKind::test ? target->cmake_name : target->name);
    for (const char* end : {"", ".exe", ".app"}) programs.emplace(file + end, described(*target));
  }
  std::map<std::string, std::string> seen;
  for (std::size_t i = 0; i < targets.size(); ++i) {
    for (const std::string& file : targets[i]->files) {
      const std::string name = lowered(std::string(file_name(file)));
      const std::string path = places[i] + file;
      if (const auto program = programs.find(name); program != programs.end()) {
        return fail("`files` of " + described(*targets[i]) + " names `" + path + "`, which would go where " +
                        program->second + " is built",
                    "rename one of them: `files` go beside the program, and so need another name",
                    exit_usage);
      }
      const auto [first, added] = seen.emplace(name, path);
      if (added || first->second == path) continue;
      return fail("`files` names both `" + first->second + "` and `" + path +
                      "`, which would be one thing beside the programs",
                  "rename one of them: all programs of a build are in one folder", exit_usage);
    }
  }
  return {};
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
  if (!same) return check_beside(targets, std::vector<std::string>(targets.size()));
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

std::vector<CommandPiece> command_pieces(std::string_view word) {
  constexpr std::string_view open = "{bin.";
  std::vector<CommandPiece> out;
  while (!word.empty()) {
    const std::size_t at = word.find(open);
    const std::size_t end = at == std::string_view::npos ? at : word.find('}', at);
    if (end == std::string_view::npos) {
      out.push_back({std::string(word)});
      break;
    }
    if (at > 0) out.push_back({std::string(word.substr(0, at))});
    out.push_back({std::string(word.substr(at + open.size(), end - at - open.size())), true});
    word.remove_prefix(end + 1);
  }
  return out;
}

std::string read_from_files(const Package& package) {
  std::string out;
  for (const Template& one : package.templates) {
    out += one.file + (one.braces ? " {}" : "");
    for (const std::string& name : one.names) out += ' ' + name;
    out += '\n';
  }
  if (!package.angled.empty()) out += "<src>\n";
  for (const Target& test : package.tests) {
    if (!test.links_whole) out += test.cmake_name + '\n';
  }
  for (const Target& program : package.executables) {
    if (program.gui) out += program.cmake_name + ' ' + program.windows_entry + '\n';
  }
  return out;
}

Result<Package> resolve_package(const Manifest& manifest, const std::vector<std::string>& files,
                                std::string_view system, const std::vector<Template>& templates) {
  std::vector<std::string> visible;
  for (const std::string& file : files) {
    if (!is_hidden(file)) visible.push_back(file);
  }
  // What a template gives is a file like any other to the folders and the patterns.
  std::vector<Template> candidates;
  for (const Template& one : templates) {
    if (manifest.root || is_hidden(one.file) || is_left_out(manifest, one.file)) continue;
    candidates.push_back(one);
    visible.push_back(one.output());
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

  const auto sources = files_of(manifest, visible, system);
  if (!sources) return std::unexpected(sources.error());

  Package package;
  package.manifest = manifest;

  std::set<std::string> named;
  for (const std::vector<ExeSpec>* tables : {&manifest.bins, &manifest.tests}) {
    for (const ExeSpec& table : *tables) named.insert(table.main);
  }
  // Explicit tables switch off discovery for their kind only, and a script, which has no file, for
  // neither.
  const auto made_from = [&](const Kind& kind,
                             const std::vector<ExeSpec>& tables) -> Result<std::vector<Target>> {
    const bool listed = std::ranges::any_of(
        tables, [](const ExeSpec& table) { return table.script.empty(); });
    if (!listed && conventions) {
      return resolve_targets(kind, discover(kind, manifest, *sources), *sources, system);
    }
    auto specs = each_program(kind, tables, *sources, named);
    if (!specs) return std::unexpected(specs.error());
    return resolve_targets(kind, std::move(*specs), *sources, system);
  };
  auto executables = made_from(executable_kind, manifest.bins);
  if (!executables) return std::unexpected(executables.error());
  package.executables = std::move(*executables);

  auto tests = made_from(test_kind, manifest.tests);
  if (!tests) return std::unexpected(tests.error());
  package.tests = std::move(*tests);
  for (const ExeSpec& table : manifest.tests) {
    if (!table.script.empty()) {
      package.script_tests.push_back({table.name, table.script, table.folder});
    }
  }
  std::ranges::sort(package.script_tests, {}, &ScriptTest::name);
  if (auto checked = check_commands(package, visible); !checked) {
    return std::unexpected(checked.error());
  }

  std::set<std::string> claimed;
  for (const std::vector<Target>* targets : {&package.executables, &package.tests}) {
    for (const Target& target : *targets) {
      claimed.insert(target.sources.begin(), target.sources.end());
    }
  }
  std::vector<std::string> resources;
  auto library = resolve_library(manifest, *sources, claimed, conventions, system, resources);
  if (!library) return std::unexpected(library.error());
  package.library = std::move(*library);
  for (Target& program : package.executables) {
    program.sources.insert(program.sources.end(), resources.begin(), resources.end());
    std::sort(program.sources.begin(), program.sources.end());
  }
  if (auto checked = check_names(package); !checked) return std::unexpected(checked.error());
  for (Template& one : candidates) {
    if (!is_used(package, one)) continue;
    if (auto checked = check_template(one, manifest); !checked) {
      return std::unexpected(checked.error());
    }
    package.templates.push_back(std::move(one));
  }
  std::ranges::sort(package.templates, {}, &Template::file);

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

Result<void> check_has_library(const std::string& user, const std::string& name, const Package& used) {
  if (used.library) return {};
  std::string help = "only a library can be a dependency; give it one (`include/`, sources under "
                     "`src/`, or a [lib] table)";
  if (!used.executables.empty()) {
    help += ". To run its program during the build, name `" + used.executables.front().cmake_name +
            "` in the build.cmake of `" + user + "`: that needs no entry";
  }
  return fail("`" + user + "` depends on `" + name + "`, a member without a library", help, exit_usage);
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
  std::vector<std::string> places;
  for (const Member* owner : owners) places.push_back(in_member(*owner, ""));
  if (auto checked = check_beside(targets, places); !checked) return checked;
  for (const Member& member : workspace.members) {
    for (const std::vector<std::string>* uses : {&member.uses, &member.dev_uses}) {
      for (const std::string& name : *uses) {
        const auto index = static_cast<std::size_t>(workspace.find(name) - workspace.members.data());
        if (auto checked = check_has_library(member.manifest.name, name, packages[index]); !checked) {
          return checked;
        }
      }
    }
  }
  return {};
}

} // namespace mud

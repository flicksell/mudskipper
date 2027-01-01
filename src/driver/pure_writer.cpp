#include "driver/pure_writer.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

#include "driver/compare.hpp"
#include "model/source_kind.hpp"
#include "model/templates.hpp"
#include "spec/spec.hpp"
#include "util/cmake_text.hpp"
#include "util/glob.hpp"
#include "util/links.hpp"
#include "util/names.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

using Kind = BuildTarget::Kind;

std::string file_name(std::string_view path) {
  return std::string(path.substr(path.find_last_of('/') + 1));
}
// "src/" of src/a.cpp; empty at the top.
std::string folder_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash + 1));
}
std::string ending(std::string_view file) {
  const std::size_t dot = file.rfind('.');
  return dot == std::string_view::npos ? std::string() : std::string(file.substr(dot));
}

// `key = [...]`, on one line when it has no more than `width` characters.
std::string toml_list(const std::string& key, const std::vector<std::string>& items, std::size_t width = 100) {
  std::string line = key + " = [";
  for (std::size_t i = 0; i < items.size(); ++i) line += (i == 0 ? "" : ", ") + toml_text(items[i]);
  line += "]\n";
  if (line.size() <= width) return line;
  line = key + " = [\n";
  for (const std::string& item : items) line += "  " + toml_text(item) + ",\n";
  return line + "]\n";
}

void add_once(std::vector<std::string>& to, std::string item) {
  if (std::ranges::find(to, item) == to.end()) to.push_back(std::move(item));
}

std::string replaced(std::string text, std::string_view what, std::string_view by) {
  for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + by.size())) {
    text.replace(at, what.size(), by);
  }
  return text;
}

// A value of the build as an argument of build.pure.cmake: quoted, with the two folders as variables.
std::string cmake_value(const std::string& text) {
  std::string out = cmake_quoted_item(text);
  out = replaced(std::move(out), "<project>", "${MUD_PROJECT_DIR}");
  return replaced(std::move(out), "<build>", "${CMAKE_CURRENT_BINARY_DIR}");
}
std::string project_path(const std::string& path) {
  return path == "." ? "\"${MUD_PROJECT_DIR}\"" : "\"${MUD_PROJECT_DIR}/" + cmake_escaped_item(path) + "\"";
}
std::string build_path(const std::string& path) {
  return path.empty() ? "\"${CMAKE_CURRENT_BINARY_DIR}\""
                      : "\"${CMAKE_CURRENT_BINARY_DIR}/" + cmake_escaped_item(path) + "\"";
}

// What goes into one table of mud.toml, such as [lib.windows].
struct Table {
  std::vector<std::string> sources;
  std::vector<std::string> defines;
  std::vector<std::string> links;
  std::vector<std::string> flags;
  std::vector<std::string> unseen; // where what this system does not have was read
  std::vector<std::string> asked;  // where what depends on more than the system was read
  bool empty() const { return sources.empty() && defines.empty() && links.empty() && flags.empty(); }
};

// One target of mud.toml: the library, a program or a test.
struct Part {
  enum class Is { library, program, test };
  Is is = Is::library;
  std::string name;   // in mud.toml
  std::string target; // in build.pure.cmake
  std::vector<const BuildTarget*> of; // of the CMake build: one, or for the library all
  std::set<std::string> sources = {};  // of the project, the main file too
  std::string main = {};
  bool gui = false; // a bundle on macOS, and without a console on Windows
  std::map<std::string, Table> tables = {}; // by system; "" for every one
  // Of a test: how it is run.
  std::vector<std::string> args = {};
  std::string folder = {};
};

// A test that is a command: `script` of a [[test]].
struct Script {
  std::string name;
  std::vector<std::string> words;
  std::string folder;
};

constexpr std::string_view sections[] = {
    "Generated files", "Tests", "Settings of single targets and files", "Options", "Checks",
    "Files that no target has here", "Install rules", "Other commands"};
enum Section { generated, tests, settings, options, checks, left_files, installs, others };

class Writer {
public:
  explicit Writer(const PureInput& input) : in_(input), build_(*input.build) {
    for (const ScriptCommand& command : in_.commands) {
      if (!is_vendored(command.file)) by_place_[{command.file, command.line}] = &command;
    }
  }

  PureFiles write() {
    make_parts();
    read_templates();
    place_sources();
    place_definitions();
    place_includes();
    read_switches();
    place_flags();
    place_links();
    read_other_systems();
    place_standards();
    write_tests();
    write_generated();
    write_rest();
    PureFiles out;
    out.manifest = manifest();
    out.script = script();
    out.library = library() != nullptr;
    for (const Part& part : parts_) {
      out.programs += part.is == Part::Is::program ? 1 : 0;
      out.tests += part.is == Part::Is::test ? 1 : 0;
    }
    out.tests += scripts_.size();
    out.dependencies = in_.libraries.size();
    return out;
  }

private:
  // --- What there is -----------------------------------------------------------------------------

  bool is_vendored(const std::string& path) const {
    return std::ranges::any_of(in_.vendored, [&](const std::string& folder) {
      return path == folder || path.starts_with(folder + "/");
    });
  }

  Part* library() {
    return !parts_.empty() && parts_.front().is == Part::Is::library ? &parts_.front() : nullptr;
  }

  // A word of a command with the project's name in place of its variable.
  std::string part_name(const std::string& word) const {
    const auto known = build_.cache.find("CMAKE_PROJECT_NAME");
    if (known == build_.cache.end()) return word;
    return replaced(replaced(word, "${PROJECT_NAME}", known->second), "${CMAKE_PROJECT_NAME}", known->second);
  }

  Part* part_of(const std::string& cmake_target) {
    const std::string name = part_name(cmake_target);
    for (Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        if (target->name == name) return &part;
      }
    }
    return nullptr;
  }

  std::string free_name(std::string_view wanted, std::set<std::string>& taken) const {
    std::string name = key_name(wanted);
    while (!name.empty() && (name[0] < 'a' || name[0] > 'z')) name.erase(0, 1);
    if (name.empty()) name = "program";
    if (name.size() > 60) name.resize(60);
    std::string free = name;
    for (int i = 2; !taken.insert(free).second; ++i) free = name + "-" + std::to_string(i);
    return free;
  }

  // The same for a program, which may have capitals.
  std::string free_program_name(const std::string& wanted, std::set<std::string>& taken) const {
    const auto is_letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    const bool as_it_is = !wanted.empty() && wanted.size() <= 64 && is_letter(wanted[0]) &&
                          std::ranges::all_of(wanted, [&](char c) {
                            return is_letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-';
                          });
    if (as_it_is && taken.insert(lowered(wanted)).second) return wanted;
    return free_name(wanted, taken);
  }

  // Whether CTest runs the whole program without more words, or finds its cases in it.
  static bool runs_whole(const BuildTest& test) {
    return test.discovered || test.args.empty() || test.args[0].starts_with("--gtest_filter=") ||
           test.args[0].starts_with("--test-case=") ||
           (test.args.size() == 1 && test.args[0] == test.name);
  }

  void make_parts() {
    Part all{Part::Is::library, in_.name, in_.name, {}};
    for (const BuildTarget& target : build_.targets) {
      if (!target.is_library() || is_vendored(target.folder)) continue;
      if (target.kind == Kind::module) {
        add(left_files, comment_of(target.from, "builds the plugin " + target.name +
                                                    ", which is for add_library(" + target.name + " MODULE ...)"));
        continue;
      }
      // A second library of the same files: the shared one beside the static one.
      all.of.push_back(&target);
    }
    if (!all.of.empty()) parts_.push_back(std::move(all));
    std::set<std::string> program_names;
    std::vector<Part> programs;
    for (const BuildTarget& target : build_.targets) {
      if (target.is_library() || is_vendored(target.folder)) continue;
      const BuildTest* whole = nullptr;
      std::vector<const BuildTest*> runs;
      for (const BuildTest& test : build_.tests) {
        if (test.target != target.name) continue;
        runs.push_back(&test);
        if (runs_whole(test) && whole == nullptr) whole = &test;
      }
      // A program for testing that one test starts, with arguments.
      if (whole == nullptr && runs.size() == 1 && is_for_testing(target) &&
          words_of(runs.front()->args, folder_of_test(*runs.front()).value_or(""))) {
        whole = runs.front();
      }
      Part part;
      part.is = whole != nullptr ? Part::Is::test : Part::Is::program;
      if (whole != nullptr) {
        // As people call it: `mud test sky` goes on working. The cases in a program have names of
        // their own.
        const bool cases = runs_whole(*whole) && (whole->discovered || !whole->args.empty());
        part.name = free_name(cases ? target.output : whole->name, test_names_);
        part.target = "test_" + part.name;
        registered_.insert(whole);
      } else {
        part.name = free_program_name(target.output, program_names);
        part.target = "bin_" + part.name;
        if (part.name != target.output) {
          add(settings, "# The program `" + target.output + "` is `" + part.name +
                            "` here: mud.toml takes letters, digits, `_` and `-`.\n");
        }
      }
      part.of = {&target};
      programs.push_back(std::move(part));
    }
    std::ranges::stable_sort(programs, {}, [](const Part& part) { return std::pair(part.is, part.name); });
    parts_.insert(parts_.end(), std::make_move_iterator(programs.begin()),
                  std::make_move_iterator(programs.end()));
  }

  // Whether its name or the folder of a source of it says so.
  static bool is_for_testing(const BuildTarget& target) {
    return lowered(target.output).find("test") != std::string::npos ||
           std::ranges::any_of(target.sources, [](const BuildSource& source) {
             return lowered(folder_of(source.path)).find("test") != std::string::npos;
           });
  }

  // The folder of the project that the test starts in, empty for the top one, where mud starts those
  // that the CMake build starts in its own folder. Nothing for another folder.
  std::optional<std::string> folder_of_test(const BuildTest& test) const {
    const auto given = test.properties.find("WORKING_DIRECTORY");
    if (given == test.properties.end() || given->second.starts_with("<build>") || given->second == "<project>") {
      return std::string();
    }
    constexpr std::string_view own = "<project>/";
    if (!given->second.starts_with(own) || !has_folder(given->second.substr(own.size()))) return std::nullopt;
    return given->second.substr(own.size());
  }

  // Arguments of a test as mud.toml has them, for one that starts in `folder`: a program of the
  // project as {bin.<name>}, and its files from there. Nothing when one names something else of the
  // build, or a file by a path that only the folder of the CMake build gives a meaning.
  std::optional<std::vector<std::string>> words_of(const std::vector<std::string>& args,
                                                   const std::string& folder) const {
    std::vector<std::string> out;
    for (const std::string& argument : args) {
      const bool relative = argument.find('/') != std::string::npos && argument.find('<') == std::string::npos &&
                            !argument.starts_with("-") && !argument.starts_with("/") &&
                            argument.find("://") == std::string::npos;
      if (relative || argument.find("$<") != std::string::npos || argument.find("{bin.") != std::string::npos) {
        return std::nullopt;
      }
      std::string word = argument;
      for (std::size_t at = word.find("<build>/"); at != std::string::npos; at = word.find("<build>/", at)) {
        const std::size_t end = std::min(word.find_first_of(" \"'", at), word.size());
        std::string file = file_name(word.substr(at, end - at));
        if (file.ends_with(".exe")) file.resize(file.size() - 4);
        const auto program = std::ranges::find_if(parts_, [&](const Part& part) {
          return part.is == Part::Is::program && part.of.front()->output == file;
        });
        if (program == parts_.end()) return std::nullopt;
        word.replace(at, end - at, "{bin." + program->name + "}");
      }
      if (word.find("<build>") != std::string::npos) return std::nullopt;
      out.push_back(seen_from(std::move(word), folder));
    }
    return out;
  }

  // The command of a test that is no program of its own, as `script` of mud.toml, or nothing.
  std::optional<std::vector<std::string>> script_of(const BuildTest& test, const Part* part,
                                                    const std::string& folder) const {
    std::vector<std::string> args = test.args;
    std::string program;
    if (part != nullptr) {
      if (part->is != Part::Is::program) return std::nullopt;
      program = "{bin." + part->name + "}";
    } else {
      if (args.empty()) return std::nullopt;
      const std::string given = args.front();
      args.erase(args.begin());
      program = file_name(given);
      if (program.ends_with(".exe")) program.resize(program.size() - 4);
      if (given.starts_with("<project>/")) {
        program = given.substr(10);
        if (program.find('/') == std::string::npos || !std::ranges::binary_search(in_.files, program)) return std::nullopt;
      } else if (program.starts_with("python")) {
        // Only Windows has it by this name, and there often no other.
        program = in_.system == "windows" ? "python" : "python3";
      } else if (given.starts_with("<build>") || program.starts_with("cmake") || program.empty()) {
        return std::nullopt; // what the build makes, or a tool of mud's own, which no PATH has
      }
    }
    auto words = words_of(args, folder);
    if (words) words->insert(words->begin(), program);
    return words;
  }

  // --- Places, and what they say of systems ------------------------------------------------------

  const ScriptCommand* command_at(const std::vector<CMakePlace>& from) const {
    for (const CMakePlace& place : from) {
      const auto found = by_place_.find({place.file, place.line});
      if (found != by_place_.end()) return found->second;
    }
    return nullptr;
  }

  Systems systems_at(const std::vector<CMakePlace>& from) const {
    Systems out;
    for (const CMakePlace& place : from) {
      const auto found = by_place_.find({place.file, place.line});
      if (found != by_place_.end()) out = out & found->second->systems;
    }
    return out;
  }

  // The tables for what this system has: none but the plain one where the condition asks more.
  std::vector<std::string> tables_for(const Systems& systems) const {
    if (systems.everywhere() || systems.holds(in_.system) == Systems::Holds::no) return {""};
    if (!systems.certain()) {
      // An option, or the answer of a check: here it holds. Where another system is ruled out by the
      // same condition, no more than this one is known.
      const bool ruled_out = std::ranges::find(systems.on, Systems::Holds::no) != systems.on.end();
      return {ruled_out ? in_.system : ""};
    }
    std::vector<std::string> out = systems.tables();
    return out.empty() ? std::vector<std::string>{""} : out;
  }

  static std::string place_text(const ScriptCommand& command) {
    return command.file + ":" + std::to_string(command.line);
  }
  static std::string place_text(const std::vector<CMakePlace>& from) {
    return from.empty() ? std::string() : from.front().file + ":" + std::to_string(from.front().line);
  }

  // The lines of `text`, each as a comment.
  static std::string commented(std::string_view text) {
    std::string out;
    for (const std::string_view line : lines_of(text)) out += "# " + std::string(line) + "\n";
    return out;
  }
  static std::string comment_of(const std::vector<CMakePlace>& from, const std::string& what) {
    return commented(place_text(from) + " " + what);
  }

  void add(Section section, const std::string& text) {
    if (std::ranges::find(script_[section], text) == script_[section].end()) script_[section].push_back(text);
  }

  // A command of build.pure.cmake that only some systems run.
  static std::string guarded(const std::string& table, const std::string& line) {
    static const std::map<std::string, std::string, std::less<>> conditions = {
        {"windows", "WIN32"}, {"macos", "APPLE"}, {"unix", "UNIX"},
        {"linux", "CMAKE_SYSTEM_NAME STREQUAL \"Linux\""}, {"msvc", "MSVC"}, {"gnu", "NOT MSVC"}};
    const auto known = conditions.find(table);
    if (known == conditions.end()) return line;
    std::string inside;
    for (const std::string_view each : lines_of(line)) inside += "  " + std::string(each) + "\n";
    return "if(" + known->second + ")\n" + inside + "endif()\n";
  }

  // --- Templates ---------------------------------------------------------------------------------

  // Whether `made` is what mud makes of the template: its text with the values filled in, and
  // something for each name whose value only CMake or the build knows.
  static bool is_filled(const Template& one, std::string_view text, std::string_view made, const Manifest& manifest) {
    const std::map<std::string, std::string> values = template_values(one, manifest);
    bool open = false; // a name without a known value is read, up to the next text
    bool commit = false;
    const auto take = [&](std::string_view piece) {
      const std::size_t at = open ? made.find(piece) : made.starts_with(piece) ? 0 : std::string_view::npos;
      if (at == std::string_view::npos) return false;
      if (commit && made.substr(0, at) != "unknown" &&
          (at < 7 || made.substr(0, at).find_first_not_of("0123456789abcdef") != std::string_view::npos)) {
        return false;
      }
      made.remove_prefix(at + piece.size());
      open = commit = false;
      return true;
    };
    std::size_t start = 0;
    for (std::size_t at = 0; at < text.size();) {
      const bool braced = one.braces && text.substr(at).starts_with("${");
      if (text[at] != '@' && !braced) {
        ++at;
        continue;
      }
      const std::size_t name = at + (braced ? 2 : 1);
      const std::size_t end = text.find(braced ? '}' : '@', name);
      const std::string word(end == std::string_view::npos ? "" : text.substr(name, end - name));
      if (!std::ranges::binary_search(one.names, word)) {
        ++at;
        continue;
      }
      if (at > start && !take(text.substr(start, at - start))) return false;
      if (const auto value = values.find(word); value != values.end()) {
        if (!take(value->second)) return false;
      } else {
        open = true;
        commit = word == commit_name;
      }
      at = start = end + 1;
    }
    return start == text.size() ? open || made.empty() : take(text.substr(start)) && made.empty();
  }

  // The configure_file() calls that mud does by itself, with the same result: `src/version.h.in` is its
  // template of `version.h`, where the names in it are those that mud knows.
  void read_templates() {
    files_ = in_.files;
    Manifest manifest;
    manifest.name = in_.name;
    manifest.version = in_.version;
    for (const ScriptCommand& command : in_.commands) {
      if (command.name != "configure_file" || command.args.size() < 2 || is_vendored(command.file)) continue;
      if (command.systems.holds(in_.system) == Systems::Holds::no || !in_.read || !in_.read_built) continue;
      const std::string input = named_file(command.args[0], command.file, in_.files);
      const auto output = output_path(command, command.args[1]);
      const std::string made = file_name(command.args[1]);
      if (!output || !is_template_name(input) || file_name(input) != made + ".in" ||
          std::ranges::find(command.args, "COPYONLY") != command.args.end()) {
        continue;
      }
      const std::string filled = input.substr(0, input.size() - 3);
      if (std::ranges::binary_search(in_.files, filled) || filled_.contains(made)) continue;
      const std::string text = without_returns(in_.read(input));
      const Template one = read_template(input, text, manifest);
      if (one.names.empty() || !check_template(one, manifest) ||
          !is_filled(one, text, without_returns(in_.read_built(*output)), manifest)) {
        continue;
      }
      filled_[made] = filled;
      built_as_[made] = *output;
      files_.insert(std::ranges::lower_bound(files_, filled), filled);
    }
  }
  static std::string without_returns(std::string text) {
    std::erase(text, '\r');
    return text;
  }

  // Takes back the headers that some file would not find: mud gives a template's header to those that
  // have its folder among their include folders, or a source beside it.
  void leave_templates_out_of_reach() {
    std::erase_if(filled_, [&](const auto& one) {
      const auto& [made, filled] = one;
      if (source_kind(filled) != SourceKind::none) return false;
      bool any = false;
      for (const Part& part : parts_) {
        std::set<std::string> names; // by which `#include` finds the header in the CMake build
        for (const BuildTarget* target : part.of) {
          for (const CompileGroup& group : target->groups) {
            for (const BuildItem& include : group.includes) {
              if (!include.text.starts_with("<build>")) continue;
              const std::string folder = include.text == "<build>" ? "" : include.text.substr(8) + "/";
              if (built_as_.at(made).starts_with(folder)) names.insert(built_as_.at(made).substr(folder.size()));
            }
          }
        }
        if (names.empty()) continue;
        any = true;
        if (std::ranges::none_of(names, [&](const std::string& name) { return finds(part, name, filled); })) return true;
      }
      return !any;
    });
  }

  bool finds(const Part& part, const std::string& name, const std::string& filled) {
    const auto is_in = [&](const std::string& folder) {
      return filled == (folder == "." || folder.empty() ? "" : folder + "/") + name;
    };
    if (library() != nullptr && std::ranges::any_of(public_includes_, [&](const std::string& folder) {
          return folder != "." && is_in(folder);
        })) {
      return true;
    }
    if (const auto own = own_includes_.find(&part);
        own != own_includes_.end() && std::ranges::any_of(own->second, [&](const std::string& folder) {
          return folder != "." && is_in(folder);
        })) {
      return true;
    }
    // These are for `#include "x.h"` alone.
    if (in_.system != "windows" && angled().contains(name)) return false;
    return is_in("src") || (part.is == Part::Is::test && is_in("tests")) ||
           std::ranges::any_of(part.sources, [&](const std::string& source) {
             const std::string folder = folder_of(source);
             return is_in(folder.empty() ? folder : folder.substr(0, folder.size() - 1));
           });
  }

  // --- Sources -----------------------------------------------------------------------------------

  // The systems that the CMake files name the file for: in any one command that does.
  void read_mentions() {
    static const std::set<std::string_view> passed = {"message", "install", "configure_file", "include",
                                                      "add_subdirectory", "add_test", "project",
                                                      "add_custom_command", "add_custom_target",
                                                      "set_source_files_properties", "execute_process",
                                                      "set_property", "source_group"};
    for (const ScriptCommand& command : in_.commands) {
      if (passed.contains(command.name) || is_vendored(command.file)) continue;
      const bool glob = command.name == "file" && !command.args.empty() && command.args[0].starts_with("GLOB");
      if (command.name == "file" && !glob) continue;
      for (const std::string& argument : command.args) {
        std::vector<std::string> named;
        if (glob) {
          named = matched_files(argument, command.file, in_.files, command.args[0] == "GLOB_RECURSE");
        }
        if (std::string one = named_file(argument, command.file, in_.files); !one.empty()) {
          named.push_back(std::move(one));
        }
        for (const std::string& file : named) {
          if (source_kind(file) == SourceKind::none) continue;
          const auto [at, first] = mentions_.try_emplace(file, command.systems, std::vector<const ScriptCommand*>{});
          if (!first) at->second.first = at->second.first | command.systems;
          at->second.second.push_back(&command);
        }
      }
    }
  }

  void place_sources() {
    read_mentions();
    std::set<std::string> in_library;
    for (Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const BuildSource& source : target->sources) {
          const std::string& language = target->groups[source.group].language;
          if (source.generated) {
            const auto filled = filled_.find(file_name(source.path));
            if (filled != filled_.end()) {
              part.sources.insert(filled->second);
            } else {
              generated_[file_name(source.path)].insert(part.target);
            }
            continue;
          }
          compiled_.insert(source.path);
          const SourceKind kind = source_kind(source.path);
          if (kind == SourceKind::none) {
            add(settings, "target_sources(" + part.target + " PRIVATE " + project_path(source.path) +
                              ")  # " + language + "\n");
            continue;
          }
          const bool as_cxx = kind == SourceKind::c && language == "CXX";
          if (as_cxx) {
            add(settings, "set_source_files_properties(" + project_path(source.path) +
                              " PROPERTIES LANGUAGE CXX)\n");
          }
          // The library is linked whole: a program that compiles one of its files again would have
          // everything in it twice.
          if (part.is != Part::Is::library && in_library.contains(source.path)) continue;
          part.sources.insert(source.path);
          if (part.is == Part::Is::library) in_library.insert(source.path);
        }
      }
      if (part.is != Part::Is::library) part.main = main_of(part);
    }
    // Files of other systems go to the target that the command which names them is about.
    for (const auto& [file, mention] : mentions_) {
      const auto& [systems, commands] = mention;
      if (compiled_.contains(file) || systems.everywhere() || !systems.certain()) continue;
      if (systems.holds(in_.system) == Systems::Holds::yes) continue;
      for (const ScriptCommand* command : commands) {
        Part* owner = owner_of(*command, 0);
        if (owner == nullptr) continue;
        for (const std::string& table : command->systems.tables()) {
          foreign_[table][owner].insert(file);
          elsewhere_.insert(file);
          add_once(owner->tables[table].unseen, place_text(*command));
        }
      }
    }
    std::set<std::string> claimed; // by programs and tests
    for (const Part& part : parts_) {
      if (part.is != Part::Is::library) claimed.insert(part.sources.begin(), part.sources.end());
    }
    for (Part& part : parts_) {
      std::map<std::string, std::set<std::string>> by_table;
      for (const std::string& file : part.sources) {
        if (file == part.main) continue;
        const auto mention = mentions_.find(file);
        for (const std::string& table :
             tables_for(mention == mentions_.end() ? Systems{} : mention->second.first)) {
          by_table[table].insert(file);
          if (!table.empty()) elsewhere_.insert(file);
        }
      }
      for (const auto& [table, owners] : foreign_) {
        if (const auto mine = owners.find(&part); mine != owners.end()) {
          by_table[table].insert(mine->second.begin(), mine->second.end());
        }
      }
      by_table_[&part] = std::move(by_table);
    }
    for (Part& part : parts_) {
      for (const auto& [table, wanted] : by_table_[&part]) {
        // A pattern may match what belongs elsewhere: mud leaves a file that a table for a system
        // names to that table, and a program's out of the library.
        std::set<std::string> beside = table.empty() ? elsewhere_ : std::set<std::string>{};
        if (part.is == Part::Is::library && table.empty()) beside.insert(claimed.begin(), claimed.end());
        if (!part.main.empty()) beside.insert(part.main);
        part.tables[table].sources = source_patterns(wanted, beside, files_, table.empty());
      }
    }
  }

  // The file with main(): the only one, one that defines it, or the first.
  std::string main_of(const Part& part) const {
    std::vector<std::string> can;
    for (const std::string& file : part.sources) {
      if (can_be_program(source_kind(file))) can.push_back(file);
    }
    if (can.size() == 1) return can.front();
    std::string found;
    for (const std::string& file : can) {
      const std::string text = in_.read ? in_.read(file) : std::string();
      for (const std::string_view name : {"main", "wmain", "WinMain", "wWinMain", "SDL_main"}) {
        for (std::size_t at = text.find(name); at != std::string::npos; at = text.find(name, at + 1)) {
          const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
          if (at == 0 || word(text[at - 1]) || (text[at - 1] != ' ' && text[at - 1] != '\n')) continue;
          const std::size_t next = text.find_first_not_of(" \t", at + name.size());
          // At the start of its line there is no more than its type.
          const std::size_t line = text.rfind('\n', at) + 1;
          if (next == std::string::npos || text[next] != '(' || text[line] == ' ' || text[line] == '\t' ||
              text[line] == '/' || text[line] == '*' || text[line] == '#') {
            continue;
          }
          if (found.empty() || file_name(file).starts_with("main")) found = file;
          break;
        }
      }
    }
    return !found.empty() ? found : can.empty() ? std::string() : can.front();
  }

  // The part that a command which names files is about: its target, or that of a command which uses
  // the variable it sets.
  Part* owner_of(const ScriptCommand& command, int depth) {
    if (command.args.empty() || depth > 4) return nullptr;
    if (command.name.starts_with("target_") || command.name == "add_library" || command.name == "add_executable") {
      if (Part* part = part_of(command.args[0])) return part;
      return command.name == "add_library" ? library() : nullptr;
    }
    const std::size_t at = command.name == "set" ? 0 : 1;
    if ((command.name == "set" || command.name == "list" || command.name == "file") && command.args.size() > at) {
      const std::string use = "${" + command.args[at] + "}";
      for (const ScriptCommand& other : in_.commands) {
        if (&other == &command || std::ranges::find(other.args, use) == other.args.end()) continue;
        if (Part* part = owner_of(other, depth + 1)) return part;
      }
    }
    if (depth > 0) return nullptr;
    return library() != nullptr ? library() : parts_.size() == 1 ? &parts_.front() : nullptr;
  }

  // --- Definitions, include folders, flags -------------------------------------------------------

  // Where one setting holds: for a whole part, for its files of one language, or for some files.
  struct Use {
    bool whole = true;
    std::string language = {};
    std::set<std::string> files = {};
  };
  using Uses = std::map<const Part*, Use>;

  // What `has` says of each group of each part, gathered.
  template <class Has> Uses uses_of(const Has& has) const {
    Uses out;
    for (const Part& part : parts_) {
      std::set<std::string> with;
      std::map<std::string, std::pair<std::size_t, std::size_t>> languages; // with it, and all
      std::size_t count = 0;
      for (const BuildTarget* target : part.of) {
        for (const BuildSource& source : target->sources) {
          const CompileGroup& group = target->groups[source.group];
          if (group.language == "RC" || group.language == "MANIFEST") continue;
          auto& [some, all] = languages[group.language];
          ++all;
          ++count;
          if (!has(group)) continue;
          ++some;
          if (!source.generated) with.insert(source.path);
        }
      }
      std::size_t total = 0;
      for (const auto& [language, numbers] : languages) total += numbers.first;
      if (total == 0) continue;
      Use use;
      if (total < count) {
        use.whole = false;
        std::vector<std::string> full;
        bool partly = false;
        for (const auto& [language, numbers] : languages) {
          if (numbers.first == numbers.second) full.push_back(language);
          partly = partly || (numbers.first > 0 && numbers.first < numbers.second);
        }
        if (full.size() == 1 && !partly) {
          use.language = full.front();
        } else {
          use.files = std::move(with);
        }
      }
      out[&part] = std::move(use);
    }
    return out;
  }

  // The item where it was first given, not where it came along.
  template <class Items> const BuildItem* origin(const Items& items_of, const std::string& text) const {
    const BuildItem* any = nullptr;
    for (const BuildTarget& target : build_.targets) {
      for (const CompileGroup& group : target.groups) {
        for (const BuildItem& item : items_of(group)) {
          if (item.text != text) continue;
          if (!item.inherited()) return &item;
          any = &item;
        }
      }
    }
    return any;
  }

  // Whether the command that gives `name` gives it to the users of the target as well.
  static bool is_public(const ScriptCommand* command, std::string_view name) {
    if (command == nullptr) return false;
    bool open = false;
    for (const std::string& argument : command->args) {
      if (argument == "PUBLIC" || argument == "INTERFACE") open = true;
      if (argument == "PRIVATE") open = false;
      if (argument.find(name) != std::string::npos && open) return true;
    }
    return false;
  }

  // The command's argument with a generator expression about `name`, which one configure shows one
  // value of: as written, when it holds no variable.
  static std::string expression(const ScriptCommand* command, std::string_view name) {
    if (command == nullptr) return {};
    for (const std::string& argument : command->args) {
      if (argument.find(name) == std::string::npos || argument.find("$<") == std::string::npos) continue;
      if (argument.find("${") != std::string::npos || argument.find("BUILD_INTERFACE") != std::string::npos ||
          std::ranges::count(argument, '<') != std::ranges::count(argument, '>')) {
        continue;
      }
      return replaced(replaced(argument, ":-D", ":"), ":/D", ":");
    }
    return {};
  }

  // Calls add_setting for each part, or once for all of them.
  void add_settings(const Uses& uses, const std::string& kind, const std::string& property,
                    const std::string& value, const std::string& table, const std::string& from) {
    const bool all = uses.size() == parts_.size() && uses.size() > 1 &&
                     std::ranges::all_of(uses, [](const auto& each) { return each.second.whole; }) &&
                     (library() == nullptr || !library()->sources.empty());
    if (!all) {
      for (const auto& [part, use] : uses) add_setting(*part, use, kind, property, value, table, from);
      return;
    }
    add(settings, guarded(table, "foreach(target IN LISTS MUD_TARGETS)\n  target_" + kind +
                                     "(${target} PRIVATE " + value + ")" +
                                     (from.empty() ? "\n" : "  # " + from + "\n") + "endforeach()\n"));
  }

  // The lines of build.pure.cmake that give a part what mud.toml cannot.
  void add_setting(const Part& part, const Use& use, const std::string& kind, const std::string& property,
                   const std::string& value, const std::string& table, const std::string& from) {
    const std::string note = from.empty() ? "\n" : "  # " + from + "\n";
    if (use.files.empty()) {
      std::string given = value;
      if (!use.language.empty()) {
        given = "\"$<$<COMPILE_LANGUAGE:" + use.language + ">:" + value.substr(1, value.size() - 2) + ">\"";
      }
      add(settings, guarded(table, "target_" + kind + "(" + part.target + " PRIVATE " + given + ")" + note));
      return;
    }
    std::string files;
    for (const std::string& file : use.files) files += (files.empty() ? "" : " ") + project_path(file);
    const std::string line = "set_property(SOURCE " + files + "\n  APPEND PROPERTY " + property + " " +
                             value + ")" + note;
    add(settings, guarded(table, line));
  }

  void place_definitions() {
    const auto items = [](const CompileGroup& group) -> const std::vector<BuildItem>& { return group.defines; };
    std::vector<std::string> all;
    for (const Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const CompileGroup& group : target->groups) {
          for (const BuildItem& item : group.defines) {
            const std::string name = item.text.substr(0, item.text.find('='));
            const BuildItem* first = origin(items, item.text);
            // What comes with a library from outside comes with it again. What a library of the
            // project gives to its users alone shows with those only.
            if (first->inherited()) {
              give_to_users(item.text);
              continue;
            }
            if ( name.ends_with("_EXPORTS") || name == "_CRT_SECURE_NO_WARNINGS") continue;
            // CMake's own for every build, which the new one has as well.
            if (first->from.empty() && (name == "WIN32" || name == "_WINDOWS" || name == "NDEBUG")) continue;
            add_once(all, item.text);
          }
        }
      }
    }
    std::ranges::sort(all);
    for (const std::string& define : all) {
      const std::string name = define.substr(0, define.find('='));
      const BuildItem* first = origin(items, define);
      const ScriptCommand* command = command_at(first->from);
      const Uses uses = uses_of([&](const CompileGroup& group) {
        return std::ranges::find(group.defines, define, &BuildItem::text) != group.defines.end();
      });
      const std::string from = place_text(first->from);
      if (const std::string written = expression(command, name); !written.empty()) {
        add_settings(uses, "compile_definitions", "COMPILE_DEFINITIONS",
                     "\"" + cmake_escaped_expression(written) + "\"", "", from);
        continue;
      }
      const std::vector<std::string> tables = tables_for(systems_at(first->from));
      const bool in_toml = define_problem(define).empty() && define.find("<project>") == std::string::npos &&
                           define.find("<build>") == std::string::npos && !cmake_drops_definition(define);
      const bool everywhere = uses.size() == parts_.size() &&
                              std::ranges::all_of(uses, [](const auto& each) { return each.second.whole; });
      const auto lib = library() == nullptr ? uses.end() : uses.find(library());
      const bool for_users = lib != uses.end() && lib->second.whole && is_public(command, name);
      for (const std::string& table : tables) {
        if (in_toml && for_users) {
          library()->tables[table].defines.push_back(define);
        } else if (in_toml && everywhere) {
          build_tables_[table].defines.push_back(define);
          if (!table.empty() && command != nullptr && !command->systems.certain()) {
            add_once(build_tables_[table].asked, place_text(*command) + ", in " + command->condition);
          }
          continue;
        }
        for (const auto& [part, use] : uses) {
          if (in_toml && for_users && (part == &*library() || comes_along(*part, define))) continue;
          if (in_toml && use.whole && part->is != Part::Is::library) {
            const_cast<Part*>(part)->tables[table].defines.push_back(define);
          } else {
            add_setting(*part, use, "compile_definitions", "COMPILE_DEFINITIONS", cmake_value(define), table, from);
          }
        }
      }
    }
  }

  // Puts the definition into [lib] when a command gives it to the users of the project's library.
  void give_to_users(const std::string& define) {
    for (const ScriptCommand& command : in_.commands) {
      if (command.name != "target_compile_definitions" || command.args.empty() || library() == nullptr ||
          part_of(command.args[0]) != library() || !is_public(&command, define) ||
          std::ranges::find(command.args, define) == command.args.end() || !define_problem(define).empty()) {
        continue;
      }
      for (const std::string& table : tables_for(command.systems)) add_once(library()->tables[table].defines, define);
      return;
    }
  }

  static std::string cmake_escaped_expression(const std::string& text) {
    return replaced(replaced(text, "\\", "\\\\"), "\"", "\\\"");
  }

  // Whether every file of a program has the definition through what it links.
  static bool comes_along(const Part& part, const std::string& define) {
    for (const BuildTarget* target : part.of) {
      for (const CompileGroup& group : target->groups) {
        const auto item = std::ranges::find(group.defines, define, &BuildItem::text);
        if (item != group.defines.end() && !item->inherited()) return false;
      }
    }
    return true;
  }

  bool has_folder(const std::string& folder) const {
    if (folder == ".") return true;
    const auto at = std::ranges::lower_bound(in_.files, folder + "/");
    return at != in_.files.end() && at->starts_with(folder + "/");
  }

  bool has_header(const std::string& folder) const {
    return std::ranges::any_of(build_.headers, [&](const auto& header) {
      return header.second.path.starts_with(folder) && !filled_.contains(header.first);
    });
  }

  // The names that the project's files have in `#include <...>`.
  const std::set<std::string>& angled() {
    if (angled_) return *angled_;
    angled_.emplace();
    for (const std::string& file : in_.files) {
      if (is_vendored(file) || !in_.read || (source_kind(file) == SourceKind::none && !is_header(file))) continue;
      const std::string text = in_.read(file);
      for (std::string_view line : lines_of(text)) {
        const std::size_t open = line.find('<');
        const std::size_t close = line.find('>', open == std::string_view::npos ? 0 : open);
        if (close == std::string_view::npos || line.substr(0, open).find("include") == std::string_view::npos) continue;
        angled_->emplace(line.substr(open + 1, close - open - 1));
      }
    }
    return *angled_;
  }

  // Whether one of them is a header in src/, which mud gives its targets for `#include "x.h"` only. One
  // that is called as the system's is the system's.
  bool has_angled_src() {
    return std::ranges::any_of(angled(), [&](const std::string& name) {
      return !is_system_header(name) && std::ranges::binary_search(in_.files, "src/" + name);
    });
  }

  // With Visual C++ mud gives src/ to every target for both kinds of include. Where a header in it is
  // called as one of the system's, a target that has no such folder in the CMake build would take it
  // for that.
  void keep_system_headers(const Uses& uses) {
    if (in_.system != "windows") return;
    const bool everywhere = uses.size() == parts_.size() &&
                            std::ranges::all_of(uses, [](const auto& each) { return each.second.whole; });
    const auto header = std::ranges::find_if(in_.files, [](const std::string& file) {
      return file.starts_with("src/") && is_system_header(file.substr(4));
    });
    if (everywhere || header == in_.files.end() || for_users_.contains("src")) return;
    add(settings, "# " + *header + " would take the place of the system's <" + header->substr(4) +
                      ">: mud gives src/ to every target.\n"
                      "foreach(target IN LISTS MUD_TARGETS)\n"
                      "  get_target_property(folders ${target} INCLUDE_DIRECTORIES)\n"
                      "  list(REMOVE_ITEM folders \"${MUD_PROJECT_DIR}/src\")\n"
                      "  set_target_properties(${target} PROPERTIES INCLUDE_DIRECTORIES \"${folders}\")\n"
                      "endforeach()\n");
    for (const auto& [part, use] : uses) {
      if (use.whole) {
        add(settings, "target_include_directories(" + part->target + " PRIVATE " + project_path("src") + ")\n");
      } else {
        add_setting(*part, use, "include_directories", "INCLUDE_DIRECTORIES", project_path("src"), "", "");
      }
    }
  }

  void place_includes() {
    std::vector<std::string> all;
    for (const Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const std::string& folder : target->interface_includes) {
          if (part.is == Part::Is::library) for_users_.insert(folder);
          add_once(all, folder);
        }
        for (const CompileGroup& group : target->groups) {
          for (const BuildItem& item : group.includes) add_once(all, item.text);
        }
      }
    }
    if (library() == nullptr) for_users_.clear();
    keep_system_headers(uses_of([](const CompileGroup& group) {
      return std::ranges::find(group.includes, "src", &BuildItem::text) != group.includes.end();
    }));
    // The project's own first: they say which templates are found without a word more.
    std::ranges::stable_partition(all, [](const std::string& folder) { return !folder.starts_with("<build>"); });
    bool asked = false;
    for (const std::string& folder : all) {
      const bool built = folder.starts_with("<build>");
      if (built && !asked) leave_templates_out_of_reach();
      asked = asked || built;
      if (!built && !has_folder(folder)) continue;
      const Uses uses = uses_of([&](const CompileGroup& group) {
        return std::ranges::find(group.includes, folder, &BuildItem::text) != group.includes.end();
      });
      // A folder that the library and a program both have is the library's to give.
      if (library() != nullptr && uses.contains(library()) && uses.size() > 1) for_users_.insert(folder);
      const std::string path =
          built ? build_path(folder == "<build>" ? "" : folder.substr(8)) : project_path(folder);
      if (built && !has_header(folder == "<build>" ? "" : folder.substr(8) + "/")) continue;
      if (for_users_.contains(folder)) {
        if (built) {
          const bool interface = library()->sources.empty();
          add(generated, "target_include_directories(" + library()->target +
                             (interface ? " INTERFACE " : " PUBLIC ") + path + ")\n");
        } else {
          public_includes_.insert(folder);
        }
        continue;
      }
      const bool named = folder != "src" || has_angled_src();
      for (const auto& [part, use] : uses) {
        if (built) {
          add(generated, "target_include_directories(" + part->target + " PRIVATE " + path + ")\n");
        } else if (named && !(folder == "tests" && part->is == Part::Is::test)) {
          add_once(own_includes_[part], folder);
        }
      }
    }
  }

  // What the project sets for all its targets with a variable of CMake's, which [cmake] options of
  // mud.toml can hold as well.
  void read_switches() {
    static const std::set<std::string_view> names = {
        "CMAKE_INTERPROCEDURAL_OPTIMIZATION", "CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE",
        "CMAKE_C_VISIBILITY_PRESET", "CMAKE_CXX_VISIBILITY_PRESET", "CMAKE_VISIBILITY_INLINES_HIDDEN",
        "CMAKE_POSITION_INDEPENDENT_CODE", "CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS"};
    for (const ScriptCommand& command : in_.commands) {
      if (command.name != "set" || command.args.size() != 2 || is_vendored(command.file)) continue;
      const std::string& value = command.args[1];
      if (command.args[0] == "CMAKE_MSVC_RUNTIME_LIBRARY" &&
          command.systems.holds("windows") != Systems::Holds::no) {
        static_runtime_ = static_runtime_ || (value.starts_with("MultiThreaded") && !value.ends_with("DLL"));
      }
      if (!names.contains(command.args[0]) || value.find('$') != std::string::npos ||
          command.systems.holds(in_.system) == Systems::Holds::no) {
        continue;
      }
      switches_[command.args[0]] = value;
    }
  }
  // Whether one of those brings the flag.
  bool is_switched(const std::string& flag) const {
    const auto has = [&](const std::string& name) { return switches_.contains("CMAKE_" + name); };
    if (flag.starts_with("-fvisibility=")) return has("C_VISIBILITY_PRESET") || has("CXX_VISIBILITY_PRESET");
    if (flag == "-fvisibility-inlines-hidden") return has("VISIBILITY_INLINES_HIDDEN");
    return (flag.starts_with("-flto") || flag == "-fno-fat-lto-objects" || flag == "/GL" || flag == "-GL") &&
           has("INTERPROCEDURAL_OPTIMIZATION");
  }

  // The words of one flag in `flags` of mud.toml.
  static std::vector<std::string> flag_words(const std::string& flag) {
    const std::size_t space = flag.find(' ');
    if (space == std::string::npos) return {flag};
    return {flag.substr(0, space), flag.substr(space + 1)};
  }

  void place_flags() {
    const auto items = [](const CompileGroup& group) -> const std::vector<BuildItem>& { return group.flags; };
    std::vector<std::string> all;
    for (const Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const CompileGroup& group : target->groups) {
          if (group.language == "RC") continue;
          for (const BuildItem& item : group.flags) {
            if (item.text.starts_with("-MT") || item.text.starts_with("/MT")) static_runtime_ = true;
            const bool runtime = item.text.starts_with("-MT") || item.text.starts_with("/MT") ||
                                 item.text.starts_with("-MD") || item.text.starts_with("/MD");
            if (!runtime && !origin(items, item.text)->inherited()) add_once(all, item.text);
          }
        }
      }
    }
    for (const std::string& flag : all) {
      if (is_switched(flag)) continue;
      const BuildItem* first = origin(items, flag);
      const Uses uses = uses_of([&](const CompileGroup& group) {
        return std::ranges::find(group.flags, flag, &BuildItem::text) != group.flags.end();
      });
      std::vector<std::string> tables = tables_for(systems_at(first->from));
      const bool plain = flag.find("<project>") == std::string::npos && flag.find("<build>") == std::string::npos;
      const bool everywhere = uses.size() + (library() != nullptr && library()->sources.empty() ? 1 : 0) ==
                                  parts_.size() &&
                              std::ranges::all_of(uses, [](const auto& each) { return each.second.whole; });
      if (plain && everywhere) {
        // A flag is a compiler's: one that CMake passes everywhere is for those this system has.
        if (tables == std::vector<std::string>{""}) tables = {in_.system == "windows" ? "windows" : "unix"};
        for (const std::string& table : tables) {
          for (std::string& word : flag_words(flag)) build_tables_[table].flags.push_back(std::move(word));
        }
        continue;
      }
      if (tables == std::vector<std::string>{""}) tables = {in_.system == "windows" ? "msvc" : "gnu"};
      std::string value;
      for (const std::string& word : flag_words(flag)) value += (value.empty() ? "" : " ") + word;
      value = flag.find(' ') == std::string::npos ? cmake_value(flag) : cmake_value("SHELL:" + value);
      for (const std::string& table : tables) {
        add_settings(uses, "compile_options", "COMPILE_OPTIONS", value, table, place_text(first->from));
      }
    }
    // Who links with a flag, by its table and its line: what all programs and tests have is written once.
    std::vector<std::pair<std::pair<std::string, std::string>, std::set<std::string>>> linked;
    for (const Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const BuildItem& flag : target->link_flags) {
          if (flag.inherited() || is_switched(flag.text)) continue;
          for (const std::string& table : tables_for(systems_at(flag.from))) {
            const std::pair<std::string, std::string> line = {
                table.empty() ? in_.system == "windows" ? "msvc" : "gnu" : table,
                " PRIVATE " + cmake_value(flag.text) + ")" + (flag.from.empty() ? "" : "  # " + place_text(flag.from)) + "\n"};
            auto one = std::ranges::find(linked, line, [](const auto& each) { return each.first; });
            if (one == linked.end()) one = linked.insert(linked.end(), {line, {}});
            one->second.insert(part.target);
          }
        }
      }
    }
    const auto programs = std::ranges::count_if(parts_, [](const Part& part) { return part.is != Part::Is::library; });
    for (const auto& [line, targets] : linked) {
      const bool everyone = programs > 1 && std::cmp_equal(targets.size(), programs) &&
                       (library() == nullptr || !targets.contains(library()->target));
      if (everyone) {
        add(settings, guarded(line.first, "foreach(target IN LISTS MUD_BINS MUD_TESTS)\n  target_link_options(${target}" +
                                              line.second + "endforeach()\n"));
        continue;
      }
      for (const std::string& target : targets) {
        add(settings, guarded(line.first, "target_link_options(" + target + line.second));
      }
    }
  }

  // --- Links -------------------------------------------------------------------------------------

  // The word of `links` for what a target links, or empty: a library of the project, a dependency,
  // or nothing that mud.toml can name.
  std::string link_word(const std::string& item) const {
    const std::size_t colons = item.find("::");
    if (colons != std::string::npos) {
      const std::string package = item.substr(0, colons);
      for (const std::string_view known : {"Threads", "OpenGL", "OpenMP", "X11"}) {
        if (package == known) return package;
      }
      return {};
    }
    if (item == "-pthread" || item == "pthread" || item == "-lpthread") return "Threads";
    if (item.starts_with("-framework ")) return item;
    if (item.find('/') != std::string::npos || item.find('\\') != std::string::npos || item.find('$') != std::string::npos) {
      return {};
    }
    if (item.starts_with("-") && !item.starts_with("-l")) return {};
    std::string name = item.starts_with("-l") ? item.substr(2) : item;
    if (name.ends_with(".lib")) name.resize(name.size() - 4);
    if (!link_problem(name).empty() || (in_.is_dependency && in_.is_dependency(name))) return {};
    return name;
  }

  void place_links() {
    std::map<std::pair<std::string, std::string>, std::vector<Part*>> users; // word and table
    for (Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const BuildItem& item : target->links) {
          const std::string word = link_word(item.text);
          if (word.empty()) continue;
          for (const std::string& table : tables_for(systems_at(item.from))) {
            std::vector<Part*>& list = users[{word, table}];
            if (std::ranges::find(list, &part) == list.end()) list.push_back(&part);
          }
        }
      }
    }
    for (const auto& [use, list] : users) {
      const auto& [word, table] = use;
      if (list.size() == parts_.size() && library() == nullptr && parts_.size() > 1) {
        build_tables_[table].links.push_back(word);
        continue;
      }
      for (Part* part : list) {
        // Programs link the library, and with it what the library links.
        if (part->is != Part::Is::library && std::ranges::find(list, library()) != list.end()) continue;
        part->tables[table].links.push_back(word);
      }
    }
  }

  // --- What only other systems have --------------------------------------------------------------

  void read_other_systems() {
    static const std::set<std::string_view> words = {"PUBLIC", "PRIVATE", "INTERFACE", "BEFORE", "debug",
                                                     "optimized", "general", "LINK_PUBLIC", "LINK_PRIVATE"};
    for (const ScriptCommand& command : in_.commands) {
      if (is_vendored(command.file)) continue;
      if (command.name == "add_executable" && std::ranges::find(command.args, "WIN32") != command.args.end()) {
        Part* part = part_of(command.args[0]);
        if (part != nullptr && std::ranges::find(command.args, "MACOSX_BUNDLE") != command.args.end()) {
          part->gui = true;
        } else if (part != nullptr) {
          add(settings, guarded("windows", "set_target_properties(" + part->target +
                                               " PROPERTIES WIN32_EXECUTABLE ON)  # " + place_text(command) + "\n"));
        }
      }
      const bool defines = command.name == "target_compile_definitions" || command.name == "add_definitions" ||
                           command.name == "add_compile_definitions";
      const bool links = command.name == "target_link_libraries" || command.name == "link_libraries";
      const bool flags = command.name == "target_compile_options" || command.name == "add_compile_options";
      if (!defines && !links && !flags) continue;
      if (command.systems.everywhere() || command.systems.holds(in_.system) != Systems::Holds::no) continue;
      const std::vector<std::string> tables = command.systems.tables();
      if (tables.empty()) continue;
      const bool of_target = command.name.starts_with("target_");
      Part* part = of_target && !command.args.empty() ? part_of(command.args[0]) : nullptr;
      bool left = false;
      std::vector<std::string> taken;
      for (std::size_t i = of_target ? 1 : 0; i < command.args.size() && !left; ++i) {
        std::string word = command.args[i];
        if (words.contains(word)) continue;
        if (links) {
          const bool own = part_of(word) != nullptr;
          word = own ? "" : link_word(word);
          left = left || (word.empty() && !own);
        } else if (word.find('$') != std::string::npos) {
          left = true;
        } else if (defines) {
          if (word.starts_with("-D") || word.starts_with("/D")) word.erase(0, 2);
          if (word == "_CRT_SECURE_NO_WARNINGS") continue; // mud's own there
          left = left || !define_problem(word).empty();
        } else if (is_idle_flag(word)) {
          continue;
        }
        if (!word.empty()) taken.push_back(std::move(word));
      }
      if (!left && taken.empty()) continue;
      if (left || !command.systems.certain() || (of_target && part == nullptr)) {
        add(others, commented(place_text(command) + ", for " + listed(tables) + ":\n" + command.text));
        continue;
      }
      for (const std::string& table : tables) {
        if (flags && of_target) {
          for (const std::string& flag : taken) {
            add(settings, guarded(table, "target_compile_options(" + part->target + " PRIVATE " +
                                             cmake_value(flag) + ")  # " + place_text(command) + "\n"));
          }
          continue;
        }
        const bool closed = defines && of_target && part->is == Part::Is::library &&
                            !is_public(&command, taken.front()) && parts_.size() > 1;
        if (closed) {
          for (const std::string& define : taken) {
            add(settings, guarded(table, "target_compile_definitions(" + part->target + " PRIVATE " +
                                             cmake_value(define) + ")  # " + place_text(command) + "\n"));
          }
          continue;
        }
        const bool whole = !of_target || (defines && part->is == Part::Is::library && parts_.size() == 1 &&
                                          !is_public(&command, taken.front()));
        Table& to = whole ? build_tables_[table] : part->tables[table];
        std::vector<std::string>& list = defines ? to.defines : links ? to.links : to.flags;
        for (const std::string& word : taken) add_once(list, word);
        add_once(to.unseen, place_text(command));
      }
    }
  }

  static std::string listed(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) out += (i == 0 ? "" : " and ") + names[i];
    return out;
  }

  // --- Standards ---------------------------------------------------------------------------------

  void place_standards() {
    std::map<const Part*, std::map<std::string, std::string>> standards; // part -> language -> highest
    std::map<std::string, std::string> highest;
    bool cxx_named = false;
    bool c_named = false;
    bool c_extensions = false;
    for (const Part& part : parts_) {
      for (const BuildTarget* target : part.of) {
        for (const BuildSource& source : target->sources) {
          const CompileGroup& group = target->groups[source.group];
          if (group.language != "C" && group.language != "CXX") continue;
          cxx_named = cxx_named || (group.language == "CXX" && group.named_standard);
          if (group.language == "C" && group.named_standard) {
            c_named = true;
            c_extensions = c_extensions || group.extensions;
          }
          for (std::string* known : {&highest[group.language], &standards[&part][group.language]}) {
            if (standard_rank(group.standard) > standard_rank(*known)) *known = group.standard;
          }
        }
      }
    }
    static const std::set<std::string_view> cpp = {"11", "14", "17", "20", "23", "26"};
    static const std::set<std::string_view> c = {"99", "11", "17", "23"};
    if (const auto known = highest.find("CXX"); known != highest.end()) {
      cpp_ = cpp.contains(known->second) ? known->second : "11";
      // The default of this compiler says nothing of the project: 17 is what most have.
      if (!cxx_named && standard_rank(cpp_) < standard_rank("17")) cpp_ = "17";
    }
    if (const auto known = highest.find("C"); known != highest.end() && c_named && c.contains(known->second)) {
      c_ = known->second;
    }
    for (const auto& [part, languages] : standards) {
      for (const auto& [language, standard] : languages) {
        const std::string& whole = language == "C" ? c_ : cpp_;
        if (standard.empty() || standard == whole || (language == "C" ? !c_named : !cxx_named)) continue;
        add(settings, "set_target_properties(" + part->target + " PROPERTIES " + language + "_STANDARD " +
                          standard + ")\n");
      }
    }
    if (c_named && c_extensions) {
      add(settings, "set_target_properties(${MUD_TARGETS} PROPERTIES C_EXTENSIONS ON)\n");
    }
  }

  // --- Tests -------------------------------------------------------------------------------------

  // An argument of a test, in which the project's programs are their targets.
  std::string test_argument(const std::string& argument) const {
    std::string text = argument;
    for (const Part& part : parts_) {
      if (part.is == Part::Is::library) continue;
      const std::string& output = part.of.front()->output;
      for (std::size_t at = text.find("<build>/"); at != std::string::npos; at = text.find("<build>/", at + 1)) {
        std::size_t end = text.find_first_of(" \"'", at);
        end = end == std::string::npos ? text.size() : end;
        std::string file = file_name(text.substr(at, end - at));
        if (file.ends_with(".exe")) file.resize(file.size() - 4);
        if (file == output) text.replace(at, end - at, "<target " + part.target + ">");
      }
    }
    std::string value = cmake_value(text);
    for (const Part& part : parts_) {
      value = replaced(value, "<target " + part.target + ">", "$<TARGET_FILE:" + part.target + ">");
    }
    return value;
  }

  void write_tests() {
    bool python = false;
    for (const BuildTest& test : build_.tests) {
      const Part* part = nullptr;
      for (const Part& each : parts_) {
        if (each.is != Part::Is::library && each.of.front()->name == test.target) part = &each;
      }
      if (!test.target.empty() && part == nullptr) continue; // of a library in the tree
      if (is_vendored(test.from.file)) continue;
      std::string name = test.name;
      const bool registered = registered_.contains(&test);
      const std::optional<std::string> folder = folder_of_test(test);
      bool has_place = false; // mud.toml says where it starts
      if (registered) {
        name = part->name;
        Part& own = const_cast<Part&>(*part);
        own.folder = folder.value_or("");
        has_place = folder.has_value();
        if (!runs_whole(test)) own.args = words_of(test.args, own.folder).value_or(std::vector<std::string>{});
      } else if (auto script = folder ? script_of(test, part, *folder) : std::nullopt;
                 script && !(part != nullptr && part->is == Part::Is::test)) {
        name = free_name(test.name, test_names_);
        scripts_.push_back({name, std::move(*script), *folder});
        has_place = true;
      } else {
        // Another case of a program that is a test as a whole.
        if (part != nullptr && part->is == Part::Is::test && runs_whole(test)) continue;
        std::string line = "add_test(NAME " + (key_name(name) == lowered(name) ? name : cmake_quoted(name)) +
                           " COMMAND ";
        std::size_t first = 0;
        if (part != nullptr) {
          line += part->target;
        } else if (!test.args.empty()) {
          const std::string program = file_name(test.args[0]);
          if (program.starts_with("python")) {
            python = true;
            line += "Python3::Interpreter";
          } else if (key_name(program).starts_with("cmake")) {
            line += "\"${CMAKE_COMMAND}\"";
          } else {
            line += test.args[0].starts_with("<project>") ? test_argument(test.args[0]) : cmake_quoted(program);
          }
          first = 1;
        }
        std::string words;
        for (std::size_t i = first; i < test.args.size(); ++i) words += " " + test_argument(test.args[i]);
        line += (line.size() + words.size() > 100 ? "\n " : "") + words + ")";
        add(tests, line + (test.from.file.empty() ? "" : "  # " + test.from.file + ":" +
                                                             std::to_string(test.from.line)) + "\n");
      }
      std::string properties;
      for (const auto& [property, value] : test.properties) {
        if (property == "WORKING_DIRECTORY" && (has_place || value == "<build>")) continue;
        if (property.starts_with("ENVIRONMENT") && value.find("PATH=") != std::string::npos) {
          add(tests, "# " + name + " changes the PATH of its program" +
                         (test.from.file.empty() ? "" : ", near " + test.from.file + ":" + std::to_string(test.from.line)) +
                         ". mud puts the DLLs of libraries beside programs.\n");
          continue;
        }
        properties += " " + property + " " + list_value(value);
      }
      if (!properties.empty()) {
        add(tests, "set_tests_properties(" + (key_name(name) == lowered(name) ? name : cmake_quoted(name)) +
                       " PROPERTIES" + properties + ")\n");
      }
    }
    if (python) {
      script_[tests].insert(script_[tests].begin(), "find_package(Python3 REQUIRED COMPONENTS Interpreter)\n");
    }
  }

  static std::string lowered(std::string text) {
    for (char& c : text) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
  }

  // A property's value, which may be a list.
  static std::string list_value(const std::string& value) {
    std::string out = cmake_quoted(value);
    out = replaced(std::move(out), "<project>", "${MUD_PROJECT_DIR}");
    return replaced(std::move(out), "<build>", "${CMAKE_CURRENT_BINARY_DIR}");
  }

  // --- Generated files ---------------------------------------------------------------------------

  const ScriptCommand* named_command(std::string_view name, const std::string& first) const {
    for (const ScriptCommand& command : in_.commands) {
      if (command.name == name && !command.args.empty() && command.args[0] == first) return &command;
    }
    return nullptr;
  }

  // The lines that give the template's variable `name` its value, comments where it is not known.
  std::string value_of(const std::string& name) const {
    const auto cached = [&](const std::string& key) {
      const auto found = build_.cache.find(key);
      return found == build_.cache.end() ? std::string() : found->second;
    };
    // The version and the name of project(), by whose name mud's own build knows only its own.
    const std::string project = cached("CMAKE_PROJECT_NAME");
    for (const std::string& prefix : {std::string("PROJECT"), project, std::string("CMAKE_PROJECT")}) {
      if (prefix.empty() || !name.starts_with(prefix + "_")) continue;
      const std::string rest = name.substr(prefix.size());
      if (prefix == "PROJECT" && rest == "_NAME") {
        return project == in_.name ? "" : "set(" + name + " " + cmake_quoted(project) + ")\n";
      }
      const std::string key = "CMAKE_PROJECT" + rest;
      if (!build_.cache.contains(key)) continue;
      const std::string value = cached(key);
      std::vector<std::string> parts(4);
      std::size_t part = 0;
      for (const char c : in_.version) {
        if (c == '.' && part < 3) {
          ++part;
        } else {
          parts[part] += c;
        }
      }
      const std::string has = rest == "_VERSION"         ? in_.version
                              : rest == "_VERSION_MAJOR" ? parts[0]
                              : rest == "_VERSION_MINOR" ? parts[1]
                              : rest == "_VERSION_PATCH" ? parts[2]
                                                         : "";
      if (has == value && (prefix != project || project == in_.name)) return {};
      return "set(" + name + " " + cmake_quoted(value) + ")\n";
    }
    // mud has chosen it. The template asks what it is, and `set(CMAKE_BUILD_TYPE Release)` is for who chose none.
    if (name == "CMAKE_BUILD_TYPE") return {};
    static const std::map<std::string_view, std::string_view> modules = {
        {"check_symbol_exists", "CheckSymbolExists"}, {"check_cxx_symbol_exists", "CheckCXXSymbolExists"},
        {"check_include_file", "CheckIncludeFile"}, {"check_include_file_cxx", "CheckIncludeFileCXX"},
        {"check_include_files", "CheckIncludeFiles"}, {"check_function_exists", "CheckFunctionExists"},
        {"check_type_size", "CheckTypeSize"}, {"check_c_compiler_flag", "CheckCCompilerFlag"},
        {"check_cxx_compiler_flag", "CheckCXXCompilerFlag"}, {"check_library_exists", "CheckLibraryExists"},
        {"check_struct_has_member", "CheckStructHasMember"},
        {"check_c_source_compiles", "CheckCSourceCompiles"},
        {"check_cxx_source_compiles", "CheckCXXSourceCompiles"}};
    for (const ScriptCommand& command : in_.commands) {
      const auto module = modules.find(command.name);
      if (module == modules.end() || std::ranges::find(command.args, name) == command.args.end()) continue;
      if (command.text.find("${") != std::string::npos) break;
      return "include(" + std::string(module->second) + ")\n" + command.text + "\n";
    }
    if (const ScriptCommand* command = named_command("set", name);
        command != nullptr && command->args.size() == 2 && command->args[1].find('$') == std::string::npos) {
      return "set(" + name + " " + cmake_quoted(command->args[1]) + ")\n";
    }
    if (const auto type = build_.cache_types.find(name);
        type != build_.cache_types.end() && type->second != "INTERNAL" && type->second != "STATIC") {
      const std::string value = cached(name);
      if (value.find('/') == std::string::npos && value.find('\\') == std::string::npos) {
        return "set(" + name + " " + cmake_quoted(value) + ")\n";
      }
    }
    return "# set(" + name + " ...)  # your CMake files give it a value\n";
  }

  // The names that a template asks for.
  static std::vector<std::string> variables_in(const std::string& text, bool only_at) {
    std::vector<std::string> out;
    const auto is_name = [](std::string_view word) {
      return !word.empty() && word.size() < 100 && std::ranges::all_of(word, [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '_' || c == '-' || c == '.';
      });
    };
    for (const std::string_view line : lines_of(text)) {
      const std::size_t define = line.find("cmakedefine");
      if (line.find('#') < define && define != std::string_view::npos) {
        std::string_view rest = line.substr(line.find(' ', define) == std::string_view::npos ? line.size()
                                                                                          : line.find(' ', define));
        rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
        const std::string word(rest.substr(0, rest.find_first_of(" \t")));
        if (is_name(word)) add_once(out, word);
      }
      for (std::size_t at = line.find('@'); at != std::string_view::npos; at = line.find('@', at + 1)) {
        const std::size_t end = line.find('@', at + 1);
        if (end == std::string_view::npos) break;
        const std::string word(line.substr(at + 1, end - at - 1));
        if (!is_name(word)) continue;
        add_once(out, word);
        at = end;
      }
      for (std::size_t at = line.find("${"); !only_at && at != std::string_view::npos; at = line.find("${", at + 1)) {
        const std::size_t end = line.find('}', at);
        const std::string word(end == std::string_view::npos ? "" : line.substr(at + 2, end - at - 2));
        if (is_name(word)) add_once(out, word);
      }
    }
    return out;
  }

  // Where an output of configure_file() goes, relative to the build folder; nothing when its path
  // holds another variable.
  std::optional<std::string> output_path(const ScriptCommand& command, std::string path) const {
    const std::string here = folder_of(command.file);
    const std::string project = build_.cache.contains("CMAKE_PROJECT_NAME") ? build_.cache.at("CMAKE_PROJECT_NAME") : "";
    for (const auto& [variable, folder] :
         {std::pair{std::string("${CMAKE_CURRENT_BINARY_DIR}/"), here}, std::pair{std::string("${CMAKE_BINARY_DIR}/"), std::string()},
          std::pair{std::string("${PROJECT_BINARY_DIR}/"), std::string()},
          std::pair{"${" + project + "_BINARY_DIR}/", std::string()}}) {
      if (path.starts_with(variable)) {
        path = folder + path.substr(variable.size());
        return path.find('$') == std::string::npos ? std::optional(path) : std::nullopt;
      }
    }
    if (path.find('$') != std::string::npos || path.starts_with("/")) return std::nullopt;
    return here + path;
  }

  void write_generated() {
    std::vector<std::string> first; // before the include folders that are there already
    for (const ScriptCommand& command : in_.commands) {
      if (command.name != "configure_file" || command.args.size() < 2 || is_vendored(command.file)) continue;
      if (command.systems.holds(in_.system) == Systems::Holds::no) continue;
      const std::string input = named_file(command.args[0], command.file, in_.files);
      const auto output = output_path(command, command.args[1]);
      const std::string made = file_name(command.args[1]);
      if (const auto filled = filled_.find(made); filled != filled_.end() && filled->second + ".in" == input) {
        done_.insert(&command);
        written_.insert(made);
        continue;
      }
      // Others are for installing: a .pc file, a CMake package.
      if (!build_.headers.contains(made) && !generated_.contains(made)) continue;
      done_.insert(&command);
      if (input.empty() || !output) {
        first.push_back(commented(place_text(command) + " makes " + made + ":\n" + command.text));
        continue;
      }
      std::string text;
      const bool only_at = std::ranges::find(command.args, "@ONLY") != command.args.end();
      for (const std::string& name : variables_in(in_.read ? in_.read(input) : std::string(), only_at)) {
        text += value_of(name);
      }
      text += "configure_file(" + project_path(input) + " " + build_path(*output);
      for (std::size_t i = 2; i < command.args.size(); ++i) text += " " + command.args[i];
      first.push_back(text + ")  # " + place_text(command) + "\n");
      for (const std::string& target : generated_.contains(made) ? generated_.at(made) : std::set<std::string>{}) {
        first.push_back("target_sources(" + target + " PRIVATE " + build_path(*output) + ")\n");
      }
      generated_.erase(made);
      written_.insert(made);
    }
    for (const ScriptCommand& command : in_.commands) {
      if (command.name != "generate_export_header" || command.args.empty() || is_vendored(command.file)) continue;
      const Part* part = part_of(command.args[0]);
      if (part == nullptr || part->is != Part::Is::library) continue;
      std::string base = part_name(command.args[0]);
      std::string rest;
      bool plain = true;
      std::string file;
      for (std::size_t i = 1; i + 1 < command.args.size(); i += 2) {
        const std::string value = part_name(command.args[i + 1]);
        if (command.args[i] == "BASE_NAME") {
          base = value;
        } else if (command.args[i] == "EXPORT_FILE_NAME") {
          file = file_name(value);
        } else {
          plain = plain && value.find('$') == std::string::npos;
          rest += " " + command.args[i] + " " + cmake_quoted(value);
        }
      }
      if (file.empty()) file = lowered(base) + "_export.h";
      const auto header = build_.headers.find(file);
      if (!plain || base.find('$') != std::string::npos || header == build_.headers.end()) continue;
      done_.insert(&command);
      written_.insert(file);
      first.push_back("include(GenerateExportHeader)\ngenerate_export_header(" + part->target + " BASE_NAME " +
                      cmake_quoted(base) + "\n  EXPORT_FILE_NAME " + build_path(header->second.path) + rest +
                      ")  # " + place_text(command) + "\n");
    }
    for (const auto& [file, targets] : generated_) {
      std::string users;
      for (const std::string& target : targets) users += (users.empty() ? "" : ", ") + target;
      first.push_back("# " + file + ", compiled into " + users + ": make it here, and add it with\n" +
                      "# target_sources(" + *targets.begin() + " PRIVATE \"${CMAKE_CURRENT_BINARY_DIR}/" + file +
                      "\")\n");
    }
    // mud fills in a template in these folders too that the CMake build does not, unless this file names it.
    for (const std::string& file : in_.files) {
      if (!is_template_name(file) || is_vendored(file) || !in_.read) continue;
      if (std::ranges::any_of(filled_, [&](const auto& one) { return one.second + ".in" == file; })) continue;
      const bool named = std::ranges::any_of(first, [&](const std::string& text) { return text.find(file_name(file)) != std::string::npos; });
      if (named || !is_template(read_template(file, in_.read(file), Manifest{}))) continue;
      first.push_back("# " + file + " is not filled in here: your CMake files do not do it on " + in_.system + " either.\n");
    }
    for (const auto& [name, text] : build_.headers) {
      if (!written_.contains(name)) first.push_back("# " + name + ", a header: make it here.\n");
    }
    script_[generated].insert(script_[generated].begin(), first.begin(), first.end());
  }

  // --- Everything else ---------------------------------------------------------------------------

  void write_rest() {
    for (const ScriptCommand& command : in_.commands) {
      if (is_vendored(command.file) || done_.contains(&command)) continue;
      // Behind an option that is off: it runs on no system.
      if (std::ranges::all_of(command.systems.on, [](Systems::Holds holds) { return holds == Systems::Holds::no; })) {
        continue;
      }
      const std::string& name = command.name;
      const std::string kind = command.args.empty() ? std::string() : command.args[0];
      const std::string note =
          place_text(command) + (command.condition.empty() ? "" : ", in " + command.condition) + ":\n";
      if (name == "option" || name == "cmake_dependent_option") {
        const auto value = build_.cache.find(kind);
        add(options, "# " + kind + " is " + (value == build_.cache.end() ? "not set" : value->second) + "  (" +
                         place_text(command) + ")\n");
      } else if (name == "add_custom_command" || name == "add_custom_target" || name == "execute_process" ||
                 name == "generate_export_header" ||
                 (name == "file" && (kind == "GENERATE" || kind == "CONFIGURE" || kind == "WRITE" ||
                                     kind == "DOWNLOAD" || kind == "COPY"))) {
        add(generated, commented(note + command.text));
      } else if (name.starts_with("check_") || name == "try_compile" || name == "try_run") {
        // One whose answer a template above asked for is there already.
        if (!said(command.text)) add(checks, commented(note + command.text));
      } else if (name == "install" && kind != "TARGETS" && kind != "EXPORT") {
        add(installs, commented(note + command.text));
      } else if ((name == "set_source_files_properties" ||
                  (name == "set_property" && kind == "SOURCE")) &&
                 std::ranges::any_of(command.args, [&](const std::string& argument) {
                   return elsewhere_.contains(named_file(argument, command.file, in_.files)) &&
                          !compiled_.contains(named_file(argument, command.file, in_.files));
                 })) {
        add(others, commented(note + command.text));
      } else if ((name == "add_subdirectory" || (name == "include" && kind.find_first_of("./") != std::string::npos)) &&
                 command.systems.holds(in_.system) == Systems::Holds::no && !command.systems.tables().empty()) {
        add(others, commented(note + command.text));
      } else if (name == "configure_file") {
        add(installs, commented(note + command.text));
      }
    }
    // Files that the CMake files name and that nothing here compiles, for a reason that is no system.
    std::map<const ScriptCommand*, std::vector<std::string>> left;
    for (const auto& [file, mention] : mentions_) {
      if (compiled_.contains(file) || elsewhere_.contains(file)) continue;
      left[mention.second.front()].push_back(file);
    }
    for (const auto& [command, files] : left) {
      std::string text = "# " + place_text(*command) +
                         (command->condition.empty() ? "" : ", in " + command->condition) + ":";
      for (const std::string& file : files) text += " " + file;
      add(left_files, replaced(text, "\n", " ") + "\n");
    }
  }

  bool said(const std::string& text) const {
    return std::ranges::any_of(script_[generated], [&](const std::string& one) {
      return one.find("\n" + text + "\n") != std::string::npos || one.starts_with(text + "\n");
    });
  }

  // --- The two texts -----------------------------------------------------------------------------

  static std::string table_text(const std::string& head, const Table& table, const std::string& more = {}) {
    std::string out = head + "\n";
    if (!table.unseen.empty()) {
      std::string places;
      for (std::size_t i = 0; i < table.unseen.size(); ++i) {
        places += (i == 0 ? "" : i + 1 == table.unseen.size() ? " and " : ", ") + table.unseen[i];
      }
      out += "# Read in " + places + ": this system could not check it.\n";
    }
    for (const std::string& place : table.asked) {
      out += "# " + place + ": it holds here, the other systems may differ.\n";
    }
    out += more;
    if (!table.sources.empty()) out += toml_list("sources", table.sources);
    if (!table.defines.empty()) out += toml_list("defines", table.defines);
    if (!table.links.empty()) out += toml_list("links", table.links);
    if (!table.flags.empty()) out += toml_list("flags", table.flags);
    return out;
  }

  static void add_system_tables(std::string& out, const std::string& name,
                                const std::map<std::string, Table>& tables) {
    for (const auto& [system, table] : tables) {
      if (!system.empty() && !table.empty()) out += "\n" + table_text("[" + name + "." + system + "]", table);
    }
  }

  std::string own_includes(const std::string& key, const Part& part) const {
    const auto found = own_includes_.find(&part);
    return found == own_includes_.end() ? std::string() : toml_list(key, found->second);
  }

  std::string library_text(Part& part) {
    Table& table = part.tables[""];
    std::string more;
    const bool compiled = !part.sources.empty() || !generated_.empty();
    const bool shared = std::ranges::any_of(part.of, [](const BuildTarget* target) {
      return target->kind == Kind::shared_library;
    });
    const bool others = std::ranges::any_of(part.of, [](const BuildTarget* target) {
      return target->kind == Kind::static_library || target->kind == Kind::objects;
    });
    if (shared && !others) more += "type = \"shared\"\n";
    if (!compiled) more += "sources = []\n";
    if (!table.sources.empty()) more += toml_list("sources", table.sources);
    more += own_includes("private-include", part);
    if (!public_includes_.empty() || has_folder("include")) {
      more += toml_list("include", {public_includes_.begin(), public_includes_.end()});
    }
    Table rest = table;
    rest.sources.clear();
    std::string out = "\n" + table_text("[lib]", rest, more);
    add_system_tables(out, "lib", part.tables);
    return out;
  }

  // What a program's table says after its name and its file, those for one system too.
  std::string settings_text(const Part& part, const std::vector<std::string>& left_out = {}) const {
    Table table = part.tables.contains("") ? part.tables.at("") : Table{};
    std::vector<std::string> sources = std::move(table.sources);
    table.sources.clear();
    sources.insert(sources.end(), left_out.begin(), left_out.end());
    std::string more;
    if (!sources.empty()) more += toml_list("sources", sources);
    more += own_includes("include", part);
    if (part.gui) more += "gui = true\n";
    if (!part.args.empty()) more += toml_list("args", part.args);
    if (!part.folder.empty()) more += "folder = " + toml_text(part.folder) + "\n";
    std::string out = table_text("", table, more).substr(1); // without the line of the head
    add_system_tables(out, part.is == Part::Is::program ? "bin" : "test", part.tables);
    return out;
  }

  // The programs or the tests, each with a table; those that are alike but for their file share one,
  // whose `main` is a pattern and that names each after its file.
  std::string programs_text(Part::Is is) const {
    const std::string head = is == Part::Is::program ? "\n[[bin]]\n" : "\n[[test]]\n";
    std::map<std::string, std::map<std::string, const Part*>> alike; // settings -> main -> part
    std::set<std::string> mains;
    for (const Part& part : parts_) {
      if (part.is == Part::Is::library) continue;
      mains.insert(part.main);
      const std::string file = file_name(part.main);
      if (part.is != is || part.main.empty() || file.substr(0, file.size() - ending(file).size()) != part.name) continue;
      alike[settings_text(part)][part.main] = &part;
    }
    std::map<const Part*, std::string> shared; // the table of each that has one with others
    for (const auto& [settings, parts] : alike) {
      if (parts.size() < 2) continue;
      std::set<std::string> wanted;
      for (const auto& [main, part] : parts) wanted.insert(main);
      std::set<std::string> beside = mains;
      const Part& first = *parts.begin()->second;
      beside.insert(first.sources.begin(), first.sources.end());
      std::vector<std::string> patterns = source_patterns(wanted, beside, in_.files, true);
      std::vector<std::string> left_out;
      for (const std::string& one : patterns) {
        if (one.starts_with("!")) left_out.push_back(one);
      }
      for (const std::string& pattern : patterns) {
        if (!is_pattern(pattern) || pattern.starts_with("!")) continue;
        const std::string text = "main = " + toml_text(pattern) + "\n" + settings_text(first, left_out);
        for (const auto& [main, part] : parts) {
          const bool deep = pattern.find("**/") != std::string::npos;
          const std::string where = deep ? pattern.substr(0, pattern.find("**/")) : folder_of(pattern);
          if (main.starts_with(where) && (deep || folder_of(main) == where) &&
              segment_matches(file_name(pattern), file_name(main))) {
            shared.emplace(part, text);
          }
        }
      }
    }
    std::string out;
    std::set<std::string> said;
    for (const Part& part : parts_) {
      if (part.is != is) continue;
      if (const auto one = shared.find(&part); one != shared.end()) {
        if (said.insert(one->second).second) out += head + one->second;
        continue;
      }
      out += head + "name = " + toml_text(part.name) + "\nmain = " + toml_text(part.main) + "\n" + settings_text(part);
    }
    return out;
  }

  std::string manifest() {
    std::string out = "# Written by `mud init --pure` from what CMake builds on " + in_.system +
                      ". `mud build --pure` builds from it,\n"
                      "# and `mud compare` says what differs from the build with your CMake files.\n\n"
                      "[package]\nname = " + toml_text(in_.name) + "\nversion = " + toml_text(in_.version) + "\n";
    if (!cpp_.empty()) out += "cpp = " + cpp_ + "\n";
    if (!c_.empty()) out += "c = " + c_ + "\n";
    Table& build = build_tables_[""];
    if (!build.empty() || static_runtime_) {
      out += "\n" + table_text("[build]", build, static_runtime_ ? "msvc-runtime = \"static\"\n" : "");
    }
    add_system_tables(out, "build", build_tables_);
    if (Part* part = library()) {
      out += library_text(*part);
    } else if (std::ranges::any_of(in_.files, [&](const std::string& file) {
                 return file.starts_with("src/") && can_be_program(source_kind(file)) && !compiled_.contains(file) &&
                        !elsewhere_.contains(file);
               })) {
      // Without this table, what no program names in src/ would be the library.
      out += "\n[lib]\n# Nothing compiles the other files in src/ here.\nsources = []\n";
    }
    for (const Part::Is is : {Part::Is::program, Part::Is::test}) out += programs_text(is);
    for (const Script& test : scripts_) {
      out += "\n[[test]]\nname = " + toml_text(test.name) + "\n" + toml_list("script", test.words, 140) + // a command is read as one
             (test.folder.empty() ? "" : "folder = " + toml_text(test.folder) + "\n");
    }
    if (!switches_.empty()) {
      std::string list;
      for (const auto& [name, value] : switches_) {
        const std::string word = lowered(value);
        const bool on = word == "1" || word == "on" || word == "true" || word == "yes";
        const bool off = word == "0" || word == "off" || word == "false" || word == "no";
        list += (list.empty() ? "" : ", ") + name + " = " + (on ? "true" : off ? "false" : toml_text(value));
      }
      out += "\n[cmake]\noptions = { " + list + " }\n";
    }
    out += dependencies();
    return out;
  }

  std::string dependencies() const {
    // The tables that are there, each with the libraries that belong to it at its end.
    std::string text = in_.dependencies;
    for (const bool dev : {false, true}) {
      std::string lines;
      for (const PureLibrary& library : in_.libraries) {
        if (library.dev == dev) lines += library.name + " = " + library.entry + "\n";
      }
      if (lines.empty()) continue;
      const std::string head = dev ? "[dev-dependencies]" : "[dependencies]";
      std::size_t at = text.starts_with(head) ? 0 : text.find("\n" + head);
      if (at == std::string::npos) {
        // Before the tables of single libraries would be as good: TOML takes them in any order.
        text += (text.empty() || text.ends_with("\n\n") ? "" : "\n") + head + "\n" + lines;
        continue;
      }
      // At the end of that table, before the empty line or the head that ends it.
      at = text.find('\n', at + 1);
      while (at != std::string::npos && at + 1 < text.size() && text[at + 1] != '\n' && text[at + 1] != '[') {
        at = text.find('\n', at + 1);
      }
      if (at == std::string::npos) {
        text += "\n" + lines;
      } else {
        text.insert(at + 1, lines);
      }
    }
    while (text.ends_with("\n\n")) text.pop_back();
    return text.empty() ? text : "\n" + text;
  }

  std::string script() const {
    std::string out;
    for (std::size_t i = 0; i < script_.size(); ++i) {
      if (script_[i].empty()) continue;
      out += "\n# --- " + std::string(sections[i]) + "\n";
      if (i == options) {
        out += "# Decide on one value for each, or give it a line in [cmake] options of mud.pure.toml.\n";
      } else if (i == installs) {
        out += "# `mud install` takes your programs, library and its headers along. The rest was:\n";
      } else if (i == left_files) {
        out += "# Nothing compiles these on this system, with these options.\n";
      }
      for (const std::string& one : script_[i]) out += one;
    }
    if (out.empty()) return out;
    return "# What mud.pure.toml has no key for, written by `mud init --pure`. Plain CMake, which runs after\n"
           "# mud's own: your program `x` is the target bin_x, a test `x` is test_x, and the library is\n"
           "# " + in_.name + ". Comments hold lines of your CMake files that you may still need.\n" + out;
  }

  const PureInput& in_;
  std::vector<std::string> files_; // of the project, and what mud makes of its templates
  std::map<std::string, std::string> filled_;   // `version.h` -> src/version.h, which a template gives
  std::map<std::string, std::string> built_as_; // and the file of the CMake build
  std::optional<std::set<std::string>> angled_;
  std::vector<Script> scripts_;
  std::set<std::string> test_names_;
  // The include folders of the project that a part alone has, which no user of the library gets.
  std::map<const Part*, std::vector<std::string>> own_includes_;
  const BuildDescription& build_;
  std::map<std::pair<std::string, std::size_t>, const ScriptCommand*> by_place_;
  std::vector<Part> parts_; // the library first, then programs, then tests
  std::set<const BuildTest*> registered_; // those that a [[test]] registers
  std::map<std::string, std::pair<Systems, std::vector<const ScriptCommand*>>> mentions_;
  std::set<std::string> compiled_;
  std::set<std::string> elsewhere_; // files that a table for a system names
  std::map<std::string, std::map<const Part*, std::set<std::string>>> foreign_;
  std::map<const Part*, std::map<std::string, std::set<std::string>>> by_table_;
  std::map<std::string, std::set<std::string>> generated_; // a generated source -> its targets
  std::set<std::string> written_;
  std::set<const ScriptCommand*> done_;
  std::map<std::string, Table> build_tables_;
  std::set<std::string> for_users_;
  std::set<std::string> public_includes_;
  std::string cpp_;
  std::string c_;
  bool static_runtime_ = false;
  std::map<std::string, std::string> switches_;
  std::array<std::vector<std::string>, std::size(sections)> script_;
};

} // namespace

std::string toml_text(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (c == '\t') {
      out += "\\t";
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out += c;
    }
  }
  return out + "\"";
}

std::vector<std::string> source_patterns(const std::set<std::string>& wanted,
                                         const std::set<std::string>& elsewhere,
                                         const std::vector<std::string>& files, bool leave_out) {
  std::set<std::string> left = wanted;
  std::vector<std::string> out;
  std::set<std::string> excluded;
  const auto matches = [](const std::string& file, const std::string& folder, bool deep, const std::string& name) {
    if (!file.starts_with(folder)) return false;
    const std::string_view rest = std::string_view(file).substr(folder.size());
    if (rest.starts_with(".") || rest.find("/.") != std::string_view::npos) return false;
    return (deep || rest.find('/') == std::string_view::npos) && segment_matches(name, file_name(rest));
  };
  // Takes the pattern when it has `least` of what is left, and nothing beside that is not spoken for
  // or, with `others`, few enough to be left out.
  const auto take = [&](const std::string& folder, bool deep, const std::string& name, std::size_t least, bool others) {
    std::size_t count = 0;
    std::vector<std::string> beside;
    for (auto at = std::ranges::lower_bound(files, folder); at != files.end() && at->starts_with(folder); ++at) {
      if (source_kind(*at) == SourceKind::none || !matches(*at, folder, deep, name)) continue;
      count += left.contains(*at) ? 1 : 0;
      if (!wanted.contains(*at) && !elsewhere.contains(*at)) beside.push_back(*at);
    }
    if (count < least || (!beside.empty() && (!others || beside.size() * 4 > count))) return;
    std::erase_if(left, [&](const std::string& file) { return matches(file, folder, deep, name); });
    out.push_back(folder + (deep ? "**/" : "") + name);
    for (const std::string& file : beside) excluded.insert("!" + file);
  };
  for (const bool others : leave_out ? std::vector<bool>{false, true} : std::vector<bool>{false}) {
    // The highest folder first: `src/**/*.cpp` says more than one line for each folder in it.
    std::set<std::pair<std::string, std::string>> tried;
    for (const std::string& file : wanted) {
      const std::string end = ending(file);
      for (std::size_t slash = file.find('/'); slash != std::string::npos; slash = file.find('/', slash + 1)) {
        const std::string folder = file.substr(0, slash + 1);
        if (!left.contains(file) || !tried.emplace(folder, end).second) continue;
        const bool below = std::ranges::any_of(left, [&](const std::string& other) {
          return other.starts_with(folder) && other.ends_with(end) && other.find('/', folder.size()) != std::string::npos;
        });
        if (below) take(folder, true, "*" + end, 2, others);
        if (left.contains(file)) take(folder, false, "*" + end, 2, others);
      }
    }
  }
  // Names that begin or end alike: `src/*_test.cc`.
  for (const std::string& file : wanted) {
    const std::string folder = folder_of(file);
    const std::string name = file_name(file);
    const std::string end = ending(file);
    const std::string stem = name.substr(0, name.size() - end.size());
    for (const bool others : {false, true}) {
      if (others && !leave_out) continue;
      if (const std::size_t at = stem.find_last_of("_-."); left.contains(file) && at != std::string::npos && at > 0) {
        take(folder, false, "*" + stem.substr(at) + end, 3, others);
      }
      if (const std::size_t at = stem.find_first_of("_-."); left.contains(file) && at != std::string::npos && at > 0) {
        take(folder, false, stem.substr(0, at + 1) + "*" + end, 3, others);
      }
    }
  }
  out.insert(out.end(), left.begin(), left.end());
  std::ranges::sort(out);
  out.insert(out.end(), excluded.begin(), excluded.end());
  return out;
}

PureFiles write_pure(const PureInput& input) { return Writer(input).write(); }

} // namespace mud

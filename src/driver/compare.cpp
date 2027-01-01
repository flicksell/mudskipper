#include "driver/compare.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <utility>

#include "driver/uses.hpp"
#include "util/library_names.hpp"
#include "util/names.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

const std::string cmake_build = "the CMake build";
const std::string pure_build = "the " + std::string(names::pure_manifest) + " build";

// "a", "a and b", "a, b and 4 more".
std::string few(const std::vector<std::string>& names, bool ticks = false) {
  const std::size_t shown = names.size() <= 3 ? names.size() : 2;
  std::string out;
  for (std::size_t i = 0; i < shown; ++i) {
    if (i > 0) out += i + 1 == names.size() ? " and " : ", ";
    out += ticks ? ticked(names[i]) : names[i];
  }
  if (shown < names.size()) out += " and " + std::to_string(names.size() - shown) + " more";
  return out;
}

std::string lowered(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

std::string file_name(std::string_view path) {
  return std::string(path.substr(path.find_last_of('/') + 1));
}

// A definition split at its `=`; NAME alone is NAME=1 to every compiler.
std::pair<std::string, std::string> definition(const std::string& text) {
  const std::size_t equals = text.find('=');
  if (equals == std::string::npos) return {text, "1"};
  return {text.substr(0, equals), text.substr(equals + 1)};
}

bool is_idle_definition(const std::string& name) {
  // mud's own for Visual C++, and the one CMake gives a shared library.
  return name == "_CRT_SECURE_NO_WARNINGS" || name.ends_with("_EXPORTS");
}

std::string language_name(const std::string& language) {
  if (language == "CXX") return "C++";
  if (language == "OBJC") return "Objective-C";
  if (language == "OBJCXX") return "Objective-C++";
  return language;
}

// A source as one build compiles it.
struct Compiled {
  const BuildTarget* target = nullptr;
  const BuildSource* source = nullptr;
  const CompileGroup& group() const { return target->groups[source->group]; }
};

// What tells whether two sources are one: generated ones only by name, for the folders differ.
std::string source_key(const BuildSource& source) {
  return source.generated ? "<generated>/" + file_name(source.path) : source.path;
}

// The definitions that `group` has: all of them, or the project's own alone, without those that came
// with a library of another's.
std::map<std::string, std::string> definitions(const BuildDescription& build, const CompileGroup& group,
                                               bool own_only) {
  std::map<std::string, std::string> out;
  for (const BuildItem& item : group.defines) {
    auto [name, value] = definition(item.text);
    if (is_idle_definition(name)) continue;
    if (own_only && item.inherited()) {
      const bool own = std::ranges::any_of(build.targets, [&](const BuildTarget& target) {
        return std::ranges::any_of(target.groups, [&](const CompileGroup& other) {
          return std::ranges::any_of(other.defines, [&](const BuildItem& there) {
            return there.text == item.text && !there.inherited();
          });
        });
      });
      // An interface library compiles nothing, and so shows no definition of its own.
      const bool interface = std::ranges::any_of(build.targets, [](const BuildTarget& target) {
        return target.kind == BuildTarget::Kind::interface;
      });
      if (!own && !interface) continue;
    }
    out[name] = value;
  }
  return out;
}

// Whether it is the program of a [[test]], which mud calls test_<name>: a [[bin]] is bin_<name>, whatever
// its file is called.
bool is_test_program(const BuildTarget& target) {
  return !target.from.empty() && target.from.front().file.starts_with(names::project_dir) &&
         target.name.starts_with("test_");
}

class Comparing {
public:
  Comparing(const BuildDescription& cmake, const BuildDescription& pure, const CompareHelp& help)
      : cmake_(cmake), pure_(pure), help_(help) {
    pair_tests();
  }

  Comparison run() {
    for (const BuildTarget& target : cmake_.targets) {
      if (target.is_library()) continue;
      const BuildTarget* other = program(pure_, paired_key(target));
      if (other == nullptr) {
        say(ticked(target.output) + ": " + cmake_build + " makes this program, " + pure_build + " does not");
        missing_.insert(target.id);
      }
      // What is a test in mud.pure.toml is counted with the tests.
      out_.programs += other == nullptr || !is_test_program(*other) ? 1 : 0;
    }
    for (const BuildTarget& target : pure_.targets) {
      if (!target.is_library() && program(cmake_, paired_key(target)) == nullptr) {
        say(ticked(shown(target)) + ": " + pure_build + " makes this program, " + cmake_build + " does not");
      }
    }
    std::set<std::string> counted;
    for (const BuildTarget& target : cmake_.targets) {
      for (const BuildSource& source : target.sources) counted.insert(source_key(source));
      if (missing_.contains(target.id)) continue;
      compare_sources(target);
    }
    out_.sources = counted.size();
    only_pure_sources();
    for (const BuildTarget& target : cmake_.targets) {
      if (!target.is_library() && !missing_.contains(target.id)) compare_link(target);
    }
    compare_headers();
    compare_tests();
    finish();
    return std::move(out_);
  }

private:
  // A [[test]] is called as the test, which the project may have given another name than the program
  // that it starts: `sky`, which starts sky-test. It is that program.
  void pair_tests() {
    for (const BuildTest& test : pure_.tests) {
      const BuildTarget* made = program_of(pure_, test);
      if (made == nullptr || !is_test_program(*made)) continue;
      const auto named = std::ranges::find_if(cmake_.tests, [&](const BuildTest& other) {
        return key_name(other.name) == key_name(test.name) && !other.target.empty();
      });
      if (named == cmake_.tests.end()) continue;
      const BuildTarget* meant = program_of(cmake_, *named);
      if (meant == nullptr) continue;
      const bool program_too = std::ranges::any_of(pure_.targets, [&](const BuildTarget& other) {
        return !other.is_library() && !is_test_program(other) && program_key(other) == program_key(*meant);
      });
      if (!program_too) paired_[made] = program_key(*meant);
    }
    // Under no name that the CMake build knows, `main = "tests/*.c"` say: the program of the same files.
    for (const BuildTarget& made : pure_.targets) {
      if (made.is_library() || !is_test_program(made) || program(cmake_, paired_key(made)) != nullptr) continue;
      const std::set<std::string> files = files_of(made);
      const auto same = std::ranges::find_if(cmake_.targets, [&](const BuildTarget& other) {
        return !other.is_library() && files_of(other) == files && program(pure_, program_key(other)) == nullptr;
      });
      if (same != cmake_.targets.end()) paired_[&made] = program_key(*same);
    }
  }
  static std::set<std::string> files_of(const BuildTarget& target) {
    std::set<std::string> out;
    for (const BuildSource& source : target.sources) out.insert(source_key(source));
    return out;
  }

  // The name that the programs of both builds are compared by.
  std::string paired_key(const BuildTarget& target) const {
    const auto paired = paired_.find(&target);
    return paired == paired_.end() ? program_key(target) : paired->second;
  }

  // Of a whole target: the same of another goes into one line with it.
  void say_of(const std::string& name, const std::string& what) {
    const auto at = std::ranges::find(together_, what, &Together::what);
    if (at == together_.end()) {
      together_.push_back({out_.differences.size(), what, {name}});
      out_.differences.emplace_back(); // written by finish()
    } else if (std::ranges::find(at->names, name) == at->names.end()) {
      at->names.push_back(name);
    }
  }
  void finish() {
    for (const Together& one : together_) {
      out_.differences[one.line] = few(one.names, true) + ": " + one.what;
    }
  }

  void say(std::string line) {
    if (std::ranges::find(out_.differences, line) == out_.differences.end()) {
      out_.differences.push_back(std::move(line));
    }
  }

  const BuildTarget* program(const BuildDescription& build, const std::string& wanted) const {
    for (const BuildTarget& target : build.targets) {
      if (!target.is_library() && paired_key(target) == wanted) return &target;
    }
    return nullptr;
  }

  // What the user calls it: of a program its file, less mud's `test_`.
  std::string shown(const BuildTarget& target) const {
    if (target.is_library()) return target.name;
    return target.name == target.output && target.name.starts_with("test_") && pure_.find(target.id) == &target
               ? target.output.substr(5)
               : target.output;
  }

  static std::optional<Compiled> in(const BuildTarget& target, const std::string& key) {
    for (const BuildSource& source : target.sources) {
      if (source_key(source) == key) return Compiled{&target, &source};
    }
    return std::nullopt;
  }

  // Where the other build compiles a source of `target`: in the same program, in a library, or, for
  // a library's, in every program that links it.
  std::optional<Compiled> counterpart(const BuildTarget& target, const std::string& key) const {
    if (!target.is_library()) {
      if (const BuildTarget* same = program(pure_, paired_key(target))) {
        if (auto found = in(*same, key)) return found;
      }
    }
    for (const BuildTarget& other : pure_.targets) {
      if (!other.is_library()) continue;
      if (auto found = in(other, key)) return found;
    }
    if (!target.is_library()) return std::nullopt;
    std::optional<Compiled> found;
    for (const BuildTarget& user : cmake_.targets) {
      if (user.is_library() || std::ranges::find(user.uses, target.id) == user.uses.end()) continue;
      const BuildTarget* same = program(pure_, paired_key(user));
      if (same == nullptr) continue;
      found = in(*same, key);
      if (!found) return std::nullopt;
    }
    return found;
  }

  void compare_sources(const BuildTarget& target) {
    std::vector<std::string> gone;
    std::vector<std::string> gone_generated;
    std::size_t both = 0;
    // What differs -> the files that it holds for.
    std::vector<std::pair<std::string, std::vector<std::string>>> differing;
    const auto add = [&](std::string what, const std::string& file) {
      auto at = std::ranges::find(differing, what, &std::pair<std::string, std::vector<std::string>>::first);
      if (at == differing.end()) at = differing.insert(differing.end(), {std::move(what), {}});
      at->second.push_back(file);
    };
    for (const BuildSource& source : target.sources) {
      const auto other = counterpart(target, source_key(source));
      if (!other) {
        (source.generated ? gone_generated : gone)
            .push_back(source.generated ? file_name(source.path) : source.path);
        continue;
      }
      ++both;
      for (std::string& what : differences({&target, &source}, *other)) {
        add(std::move(what), source.generated ? file_name(source.path) : source.path);
      }
    }
    const std::string name = ticked(shown(target));
    if (target.is_library() && both == 0 && !target.sources.empty()) {
      say(name + ": " + pure_build + " has nothing of this library, which " + cmake_build +
          " makes from " + few(gone.empty() ? gone_generated : gone));
      return;
    }
    if (!gone.empty()) {
      say(name + ": " + cmake_build + " compiles " + few(gone) + ", " + pure_build + " does not");
    }
    if (!gone_generated.empty()) {
      say(name + ": " + cmake_build + " generates and compiles " + few(gone_generated) + ", " +
          pure_build + " does not");
    }
    for (const auto& [what, files] : differing) {
      if (files.size() == both) {
        say_of(shown(target), what);
      } else {
        say(name + ", in " + few(files) + ": " + what);
      }
    }
  }

  // What differs in how a source is compiled, in words that go after the target's name.
  std::vector<std::string> differences(const Compiled& here, const Compiled& there) const {
    std::vector<std::string> out;
    const CompileGroup& a = here.group();
    const CompileGroup& b = there.group();
    if (a.language != b.language) {
      out.push_back("compiled as " + language_name(a.language) + " in " + cmake_build + ", as " +
                    language_name(b.language) + " in " + pure_build);
      return out; // the rest follows from it
    }
    // A project that names no standard takes whatever its compiler has, and the next has a newer one.
    const bool newer = !a.named_standard && standard_rank(b.standard) > standard_rank(a.standard);
    if (a.standard != b.standard && !a.standard.empty() && !b.standard.empty() && !newer) {
      const auto standard = [](const CompileGroup& group) {
        return language_name(group.language) + group.standard +
               (group.named_standard ? "" : ", the compiler's default,");
      };
      out.push_back(standard(a) + " in " + cmake_build + ", " + standard(b) + " in " + pure_build);
    }
    if (a.language == "C" && a.extensions && !b.extensions) {
      out.push_back(cmake_build + " allows the compiler's extensions in C (-std=gnu" + a.standard + "), " +
                    pure_build + " does not");
    }
    const auto defined = definitions(cmake_, a, false);
    const auto pure_defined = definitions(pure_, b, false);
    const auto as_text = [](const std::string& name, const std::string& value) {
      return ticked(value == "1" ? name : name + "=" + value);
    };
    for (const auto& [name, value] : definitions(cmake_, a, true)) {
      const auto other = pure_defined.find(name);
      if (other == pure_defined.end()) {
        out.push_back(cmake_build + " defines " + as_text(name, value) + ", " + pure_build + " does not");
      } else if (other->second != value) {
        out.push_back(cmake_build + " defines " + as_text(name, value) + ", " + pure_build + " " +
                      as_text(name, other->second));
      }
    }
    for (const auto& [name, value] : definitions(pure_, b, true)) {
      if (!defined.contains(name) && !only_linked_now(*here.target, b, name)) {
        out.push_back(pure_build + " defines " + as_text(name, value) + ", " + cmake_build + " does not");
      }
    }
    for (const BuildItem& include : a.includes) {
      // One in the build folder is there for what is in it, which compare_headers() looks at.
      if (include.text.starts_with("<build>")) continue;
      if (std::ranges::find(b.includes, include.text, &BuildItem::text) != b.includes.end() ||
          std::ranges::find(b.quoted, include.text, &BuildItem::text) != b.quoted.end()) {
        continue;
      }
      out.push_back(cmake_build + " has the include folder " +
                    ticked(include.text == "." ? "./" : include.text + "/") + ", " + pure_build + " does not");
    }
    for (const BuildItem& include : b.includes) {
      if (std::ranges::find(a.includes, include.text, &BuildItem::text) != a.includes.end()) continue;
      const auto header = help_.system_header ? help_.system_header(include.text) : std::string();
      if (header.empty()) continue;
      out.push_back("with the include folder " + ticked(include.text + "/") + ", which only " + pure_build +
                    " has, " + ticked(header) + " takes the place of the system's " + ticked("<" + file_name(header) + ">"));
    }
    add_flags(out, a.flags, b.flags, cmake_build + " passes ", ", " + pure_build + " does not");
    add_flags(out, b.flags, a.flags, pure_build + " passes ", ", " + cmake_build + " does not");
    return out;
  }

  // Whether a program has the definition because mud links it with all of the project's libraries: it
  // comes along, and from a library that the program did not link.
  bool only_linked_now(const BuildTarget& program, const CompileGroup& compiled, const std::string& name) const {
    const auto defines = [&](const BuildItem& one) { return definition(one.text).first == name; };
    const auto there = std::ranges::find_if(compiled.defines, defines);
    if (there == compiled.defines.end() || !there->inherited()) return false;
    return std::ranges::any_of(cmake_.targets, [&](const BuildTarget& library) {
      return library.is_library() && std::ranges::find(program.uses, library.id) == program.uses.end() &&
             std::ranges::any_of(library.groups, [&](const CompileGroup& group) {
               return std::ranges::any_of(group.defines, defines);
             });
    });
  }

  static void add_flags(std::vector<std::string>& out, const std::vector<BuildItem>& these,
                        const std::vector<BuildItem>& those, const std::string& before,
                        const std::string& after) {
    for (const BuildItem& flag : these) {
      const auto same = [&](const BuildItem& other) {
        // cl takes a flag with `/` or `-`.
        return other.text == flag.text || (other.text.substr(1) == flag.text.substr(1) &&
                                           (flag.text.front() == '/' || other.text.front() == '/'));
      };
      if (std::ranges::none_of(those, same)) out.push_back(before + ticked(flag.text) + after);
    }
  }

  void only_pure_sources() {
    for (const BuildTarget& target : pure_.targets) {
      const BuildTarget* same = target.is_library() ? nullptr : program(cmake_, paired_key(target));
      if (!target.is_library() && same == nullptr) continue;
      std::vector<std::string> extra;
      for (const BuildSource& source : target.sources) {
        const std::string key = source_key(source);
        bool known = false;
        for (const BuildTarget& other : cmake_.targets) {
          // A program's own sources have to be in that program of the CMake build, or in a library
          // that it links; what the library holds may be from anywhere.
          const bool counts = same == nullptr || &other == same ||
                              std::ranges::find(same->uses, other.id) != same->uses.end();
          known = known || (counts && in(other, key).has_value());
        }
        if (!known) extra.push_back(source.generated ? file_name(source.path) : source.path);
      }
      if (extra.empty()) continue;
      say(ticked(shown(target)) + ": " + pure_build + " compiles " + few(extra) + ", " + cmake_build +
          " does not");
    }
  }

  void compare_link(const BuildTarget& target) {
    const BuildTarget* other = program(pure_, paired_key(target));
    std::set<std::string> there;
    for (const BuildItem& item : other->linked) {
      there.insert(without_version(linked_name(item.text)));
      if (help_.package) there.insert(help_.package(item.text));
    }
    // Without these a program does not link, or it links them unasked.
    static const std::set<std::string> everywhere = {"c",  "m",  "dl",    "rt",     "pthread", "gcc",
                                                     "gcc_s", "stdc++", "c++", "System", "util"};
    std::set<std::string> said;
    for (const BuildItem& item : target.linked) {
      const std::string name = linked_name(item.text);
      if (name.empty() || everywhere.contains(name) || there.contains(without_version(name))) continue;
      const std::string package = help_.package ? help_.package(item.text) : std::string();
      if (!package.empty() && there.contains(package)) continue;
      // libfmtd.a, a library's debug build
      if (name.ends_with('d') && there.contains(name.substr(0, name.size() - 1))) continue;
      if (!said.insert(package.empty() ? name : package).second) continue;
      say_of(shown(target), cmake_build + " links " + ticked(package.empty() ? name : package) + ", " +
                                pure_build + " does not");
    }
    std::vector<std::string> flags;
    add_flags(flags, target.link_flags, other->link_flags, cmake_build + " links with ",
              ", " + pure_build + " does not");
    for (const std::string& line : flags) say_of(shown(target), line);
  }

  // A header's text for comparing: no comments, no empty lines, single spaces.
  static std::vector<std::string> meaning(const std::string& text) {
    std::vector<std::string> out;
    bool comment = false;
    for (const std::string_view line : lines_of(text)) {
      std::string kept;
      for (std::size_t i = 0; i < line.size(); ++i) {
        if (comment) {
          if (line.substr(i).starts_with("*/")) {
            comment = false;
            ++i;
          }
        } else if (line.substr(i).starts_with("/*")) {
          comment = true;
          ++i;
        } else if (line.substr(i).starts_with("//") && std::ranges::count(kept, '"') % 2 == 0) {
          break;
        } else if (line[i] == ' ' || line[i] == '\t') {
          if (!kept.empty() && kept.back() != ' ') kept += ' ';
        } else {
          kept += line[i];
        }
      }
      while (kept.ends_with(' ')) kept.pop_back();
      // In an export header: the definition that CMake gives a shared library, by its target's name.
      if (const std::size_t sign = kept.find("_EXPORTS"); sign != std::string::npos) {
        const std::size_t start = kept.rfind(' ', sign);
        kept.erase(start == std::string::npos ? 0 : start + 1, sign - (start == std::string::npos ? 0 : start + 1));
      }
      if (!kept.empty()) out.push_back(std::move(kept));
    }
    return out;
  }

  void compare_headers() {
    std::set<std::string> made;
    for (const auto& [name, text] : cmake_.headers) made.insert(name);
    for (const BuildTarget& target : cmake_.targets) {
      for (const std::string& file : target.generated) {
        if (file.find(".h") != std::string::npos) made.insert(file);
      }
    }
    std::vector<std::string> gone;
    for (const std::string& name : made) {
      const auto other = pure_.headers.find(name);
      if (other == pure_.headers.end()) {
        const bool listed = std::ranges::any_of(pure_.targets, [&](const BuildTarget& target) {
          return std::ranges::find(target.generated, name) != target.generated.end();
        });
        if (!listed) gone.push_back(name);
        continue;
      }
      const auto here = cmake_.headers.find(name);
      if (here == cmake_.headers.end() || !here->second.text || !other->second.text) continue;
      const std::vector<std::string> a = meaning(*here->second.text);
      const std::vector<std::string> b = meaning(*other->second.text);
      if (a == b) continue;
      const auto [x, y] = std::ranges::mismatch(a, b);
      say("the generated header " + ticked(name) + " differs: " +
          (x == a.end() ? "nothing" : ticked(*x)) + " in " + cmake_build + ", " +
          (y == b.end() ? "nothing" : ticked(*y)) + " in " + pure_build);
    }
    for (const std::string& name : gone) {
      say(cmake_build + " generates the header " + ticked(name) + ", " + pure_build + " does not");
    }
  }

  // --- Tests -------------------------------------------------------------------------------------

  static const BuildTarget* program_of(const BuildDescription& build, const BuildTest& test) {
    for (const BuildTarget& target : build.targets) {
      if (!target.is_library() && target.name == test.target) return &target;
    }
    return nullptr;
  }

  // What a test runs: the program's key, or the name of another program's file, and its arguments,
  // in which the programs of the project are named alike, and its files as they are from `folder`.
  std::vector<std::string> command(const BuildDescription& build, const BuildTest& test,
                                          const std::string& folder) {
    std::vector<std::string> out;
    if (const BuildTarget* target = program_of(build, test)) {
      out.push_back("program " + paired_key(*target));
    }
    for (const std::string& argument : test.args) {
      std::string text = argument;
      if (out.empty()) { // python3.12 of one folder, python3 of another
        text = key_name(linked_name(file_name(text)));
        text = text.starts_with("python") ? "python" : text;
      }
      for (const BuildTarget& target : build.targets) {
        if (target.is_library()) continue;
        const std::size_t at = text.find("<build>/");
        if (at == std::string::npos) break;
        std::size_t end = text.find_first_of(" \"'", at);
        end = end == std::string::npos ? text.size() : end;
        std::string file = file_name(text.substr(at, end - at));
        if (file.ends_with(".exe")) file.resize(file.size() - 4);
        if (file == target.output) text.replace(at, end - at, "<program " + paired_key(target) + ">");
      }
      out.push_back(seen_from(std::move(text), folder));
    }
    return out;
  }

  // One case of a test program: what its tests are called comes from the program once it is built.
  static bool is_one_case(const BuildTest& test) {
    return !test.target.empty() && test.args.size() >= 1 &&
           (test.args[0].starts_with("--gtest_filter=") || test.args[0].starts_with("--test-case=") ||
            (test.args.size() == 1 && test.args[0] == test.name));
  }

  void compare_tests() {
    std::set<std::string> counted;
    for (const BuildTest& test : cmake_.tests) {
      const bool whole = test.discovered || is_one_case(test);
      const BuildTarget* target = program_of(cmake_, test);
      if (target != nullptr && missing_.contains(target->id)) continue;
      if (whole && !test.target.empty()) {
        if (!counted.insert("program " + test.target).second) continue;
      } else {
        counted.insert("test " + test.name);
      }
      const auto wanted_from = [&](const std::string& folder) {
        std::vector<std::string> wanted = command(cmake_, test, folder);
        if (whole) wanted.resize(std::min<std::size_t>(wanted.size(), 1));
        return wanted;
      };
      const BuildTest* other = nullptr;
      const BuildTest* named = nullptr;
      for (const BuildTest& there : pure_.tests) {
        if (key_name(there.name) == key_name(test.name)) named = &there;
        std::vector<std::string> has = command(pure_, there, start_folder(there));
        if (is_one_case(there)) has.resize(1);
        if (has == wanted_from(start_folder(there)) && (other == nullptr || named == &there)) other = &there;
      }
      if (other == nullptr && named == nullptr) {
        say("the test " + ticked(test.name) + " is only in " + cmake_build);
        continue;
      }
      if (other == nullptr) {
        say("the test " + ticked(test.name) + " runs " + ticked(joined(wanted_from(start_folder(*named)))) + " in " + cmake_build +
            ", " + ticked(joined(command(pure_, *named, start_folder(*named)))) + " in " + pure_build);
        continue;
      }
      const std::string folder = start_folder(test);
      if (!folder.empty() && folder != start_folder(*other)) {
        say("the test " + ticked(test.name) + " starts in " + ticked(folder + "/") + " in " + cmake_build +
            ", in the project's folder in " + pure_build);
      }
    }
    out_.tests = counted.size();
  }

  // The folder of the project that a test asks to start in, when it is not the top one.
  static std::string start_folder(const BuildTest& test) {
    const auto folder = test.properties.find("WORKING_DIRECTORY");
    constexpr std::string_view own = "<project>/";
    if (folder == test.properties.end() || !folder->second.starts_with(own)) return {};
    return folder->second.substr(own.size());
  }

  static std::string joined(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& word : words) {
      out += (out.empty() ? "" : " ") + (word.starts_with("program ") ? word.substr(8) : word);
    }
    return out;
  }

  const BuildDescription& cmake_;
  const BuildDescription& pure_;
  const CompareHelp& help_;
  std::map<const BuildTarget*, std::string> paired_;
  struct Together {
    std::size_t line; // in `differences`
    std::string what;
    std::vector<std::string> names;
  };
  std::vector<Together> together_;
  std::set<std::string> missing_; // ids of the programs that only the CMake build makes
  Comparison out_;
};

} // namespace

std::string key_name(std::string_view name) {
  std::string out;
  for (const char c : name) {
    if (c >= 'A' && c <= 'Z') {
      out += static_cast<char>(c - 'A' + 'a');
    } else {
      out += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ? c : '-';
    }
  }
  return out;
}

bool is_system_header(std::string_view name) {
  static const std::set<std::string_view> names = {
      "assert.h", "complex.h", "ctype.h", "errno.h", "fenv.h", "float.h", "inttypes.h", "iso646.h",
      "limits.h", "locale.h", "math.h", "setjmp.h", "signal.h", "stdalign.h", "stdarg.h", "stdatomic.h",
      "stdbool.h", "stddef.h", "stdint.h", "stdio.h", "stdlib.h", "stdnoreturn.h", "string.h", "tgmath.h",
      "threads.h", "time.h", "uchar.h", "wchar.h", "wctype.h", "memory.h", "malloc.h", "alloca.h",
      "dirent.h", "dlfcn.h", "fcntl.h", "getopt.h", "glob.h", "grp.h", "iconv.h", "langinfo.h", "libgen.h",
      "netdb.h", "poll.h", "pthread.h", "pwd.h", "regex.h", "sched.h", "search.h", "semaphore.h", "spawn.h",
      "strings.h", "syslog.h", "termios.h", "ucontext.h", "unistd.h", "utime.h", "wordexp.h", "endian.h",
      "byteswap.h", "elf.h", "err.h", "error.h", "features.h", "fnmatch.h", "fts.h", "link.h", "pty.h",
      "queue.h", "stab.h", "sysexits.h", "term.h", "io.h", "process.h", "direct.h", "conio.h", "windows.h",
      "winsock2.h", "intrin.h", "tchar.h", "version", "new", "memory", "string", "span", "ranges"};
  return names.contains(name);
}

std::string seen_from(std::string word, const std::string& folder) {
  constexpr std::string_view own = "<project>";
  const std::filesystem::path from(folder.empty() ? "." : folder);
  for (std::size_t at = word.find(own); at != std::string::npos; at = word.find(own, at)) {
    const std::size_t end = std::min(word.find_first_of(" \"';:,", at), word.size());
    std::string path = word.substr(at + own.size(), end - at - own.size());
    if (!path.empty() && path.front() != '/') { // another folder, whose name begins as the project's
      at = end;
      continue;
    }
    path.erase(0, 1);
    std::string seen = std::filesystem::path(path).lexically_relative(from).generic_string();
    if (path.empty()) { // the project's folder itself: one `..` for each part
      seen = folder.empty() ? "." : "..";
      for (const char c : folder) seen += c == '/' ? "/.." : "";
    }
    word.replace(at, end - at, seen);
    at += seen.size();
  }
  return word;
}

int standard_rank(const std::string& standard) {
  static const std::vector<std::string> order = {"90", "98", "99", "03", "11", "14", "17", "20", "23", "26"};
  const auto at = std::ranges::find(order, standard);
  return at == order.end() ? -1 : static_cast<int>(at - order.begin());
}

std::string program_key(const BuildTarget& target) {
  // The file of bin_<name> is <name>, and that of test_<name> is test_<name>.
  return key_name(is_test_program(target) ? target.name.substr(5) : target.output);
}

std::string linked_name(const std::string& linked) {
  if (linked.starts_with("-framework ")) return linked;
  if (linked.starts_with("-l")) return lowered(linked.substr(2));
  return lowered(library_stem(linked).value_or(file_name(linked)));
}

Comparison compare_builds(const BuildDescription& cmake, const BuildDescription& pure,
                          const CompareHelp& help) {
  return Comparing(cmake, pure, help).run();
}

} // namespace mud

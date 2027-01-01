#include "driver/cmake_files.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

#include "util/cmake_reader.hpp"
#include "util/glob.hpp"

namespace mud {
namespace {

using Holds = Systems::Holds;

constexpr Holds both(Holds a, Holds b) {
  if (a == Holds::no || b == Holds::no) return Holds::no;
  return a == Holds::yes && b == Holds::yes ? Holds::yes : Holds::maybe;
}
constexpr Holds negated(Holds a) {
  return a == Holds::maybe ? a : a == Holds::yes ? Holds::no : Holds::yes;
}

Systems only(bool windows, bool macos, bool linux_) {
  const auto value = [](bool on) { return on ? Holds::yes : Holds::no; };
  return Systems{{value(windows), value(macos), value(linux_)}};
}
const Systems unknown{{Holds::maybe, Holds::maybe, Holds::maybe}};

std::string upper(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return out;
}

std::string without_reference(std::string_view word) {
  if (word.starts_with("${") && word.ends_with("}")) word = word.substr(2, word.size() - 3);
  return std::string(word);
}

// A condition, read with CMake's precedence: NOT, then comparisons, then AND and OR from the left
// (which older policies and newer agree on for what people write).
class Condition {
public:
  Condition(const std::vector<std::string>& words, const KnownOptions& known)
      : words_(words), known_(known) {}

  Systems value() {
    Systems left = term();
    while (at_ < words_.size()) {
      const std::string word = upper(words_[at_]);
      if (word != "AND" && word != "OR") return unknown;
      ++at_;
      const Systems right = term();
      left = word == "AND" ? left & right : left | right;
    }
    return left;
  }

private:
  Systems term() {
    if (at_ >= words_.size()) return unknown;
    const std::string word = upper(words_[at_]);
    if (word == "NOT") {
      ++at_;
      return !term();
    }
    const std::string name = without_reference(words_[at_++]);
    if (at_ < words_.size()) {
      const std::string compare = upper(words_[at_]);
      if (compare == "STREQUAL" || compare == "MATCHES" || compare == "EQUAL" || compare == "IN_LIST" ||
          compare.starts_with("VERSION_") || compare.starts_with("STR") || compare == "LESS" ||
          compare == "GREATER" || compare == "GREATER_EQUAL" || compare == "LESS_EQUAL" ||
          compare == "PATH_EQUAL") {
        ++at_;
        const std::string value = at_ < words_.size() ? words_[at_++] : std::string();
        return compared(name, compare, value);
      }
    }
    static const std::set<std::string_view> tests = {"EXISTS", "DEFINED", "TARGET", "COMMAND", "POLICY",
                                                     "TEST", "IS_DIRECTORY", "IS_SYMLINK", "IS_ABSOLUTE"};
    if (tests.contains(word)) {
      if (at_ < words_.size()) ++at_;
      return unknown;
    }
    return variable(name);
  }

  Systems variable(const std::string& name) const {
    if (const auto value = known_.find(name); value != known_.end()) {
      return value->second ? Systems{} : only(false, false, false);
    }
    if (name == "WIN32" || name == "MSVC" || name == "MINGW" || name == "CMAKE_HOST_WIN32") {
      return name == "MINGW" ? Systems{{Holds::maybe, Holds::no, Holds::no}} : only(true, false, false);
    }
    if (name == "APPLE") return only(false, true, false);
    if (name == "UNIX") return only(false, true, true);
    if (name == "LINUX") return only(false, false, true);
    static const std::set<std::string_view> others = {"CYGWIN", "MSYS", "ANDROID", "IOS", "BSD",
                                                      "EMSCRIPTEN", "HAIKU", "AIX", "SOLARIS", "WINCE"};
    if (others.contains(name)) return only(false, false, false);
    const std::string word = upper(name);
    if (word == "TRUE" || word == "ON" || word == "YES" || word == "1") return Systems{};
    if (word == "FALSE" || word == "OFF" || word == "NO" || word == "0") return only(false, false, false);
    return unknown;
  }

  static Systems compared(const std::string& name, const std::string& how, const std::string& value) {
    if (how != "STREQUAL" && how != "MATCHES") return unknown;
    if (name == "CMAKE_SYSTEM_NAME" || name == "CMAKE_HOST_SYSTEM_NAME") {
      const auto has = [&](std::string_view system) {
        return how == "STREQUAL" ? value == system : value.find(system) != std::string::npos;
      };
      // An expression with anything but names and bars could match more.
      if (value.find_first_of(".*+?[") != std::string::npos) return unknown;
      return only(has("Windows"), has("Darwin"), has("Linux"));
    }
    if (name == "CMAKE_CXX_COMPILER_ID" || name == "CMAKE_C_COMPILER_ID") {
      const bool msvc = value == "MSVC";
      const bool others = value.find("MSVC") == std::string::npos;
      if (msvc) return only(true, false, false);
      // GCC and Clang are there on Windows too, but not what a build there takes by itself.
      if (others && value.find("Clang") != std::string::npos) {
        const bool gnu = value.find("GNU") != std::string::npos;
        return Systems{{Holds::maybe, Holds::yes, gnu ? Holds::yes : Holds::maybe}};
      }
      return unknown;
    }
    return unknown;
  }

  const std::vector<std::string>& words_;
  const KnownOptions& known_;
  std::size_t at_ = 0;
};

// One if() that is open.
struct Block {
  Systems outer;    // around it
  Systems before;   // none of its branches so far
  Systems here;     // of the branch that is read
  std::string text; // "if(WIN32)"
  std::string outer_text;
};

std::string folder_of(std::string_view file) {
  const std::size_t slash = file.rfind('/');
  return slash == std::string_view::npos ? std::string() : std::string(file.substr(0, slash + 1));
}

// `path` below `folder`, its `.` and `..` worked out; empty when it leads out.
std::string below(const std::string& folder, std::string_view path) {
  std::string whole =
      (std::filesystem::path(folder) / std::filesystem::path(path)).lexically_normal().generic_string();
  return whole.starts_with("..") || whole.starts_with("/") ? std::string() : whole;
}

// An argument without a variable for the folder it is in, and whether what is left starts at the
// project's.
struct Written {
  std::string text;
  bool from_top = false;
  bool open = false; // an unknown variable stood before it
};
Written written(std::string_view argument) {
  if (argument.starts_with("$<")) return {{}, false, false};
  for (const std::string_view here : {"${CMAKE_CURRENT_SOURCE_DIR}/", "${CMAKE_CURRENT_LIST_DIR}/"}) {
    if (argument.starts_with(here)) return {std::string(argument.substr(here.size()))};
  }
  for (const std::string_view top : {"${CMAKE_SOURCE_DIR}/", "${PROJECT_SOURCE_DIR}/"}) {
    if (argument.starts_with(top)) return {std::string(argument.substr(top.size())), true};
  }
  if (argument.find("BINARY_DIR}") != std::string_view::npos) return {};
  const std::size_t last = argument.rfind('}');
  if (argument.starts_with("${") && last != std::string_view::npos && last + 1 < argument.size() &&
      argument[last + 1] == '/') {
    return {std::string(argument.substr(last + 2)), false, true};
  }
  return argument.find('$') == std::string_view::npos ? Written{std::string(argument)} : Written{};
}

} // namespace

Holds Systems::holds(std::string_view system) const {
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (names[i] == system) return on[i];
  }
  return on[2]; // another Unix reads the tables of `unix`; Linux is nearest
}

bool Systems::everywhere() const {
  return std::ranges::all_of(on, [](Holds holds) { return holds == Holds::yes; });
}
bool Systems::certain() const {
  return std::ranges::none_of(on, [](Holds holds) { return holds == Holds::maybe; });
}

std::vector<std::string> Systems::tables() const {
  const auto has = [&](std::size_t i) { return on[i] != Holds::no; };
  if (has(0) && has(1) && has(2)) return {};
  std::vector<std::string> out;
  if (has(0)) out.emplace_back("windows");
  if (has(1) && has(2)) {
    out.emplace_back("unix");
  } else if (has(1)) {
    out.emplace_back("macos");
  } else if (has(2)) {
    out.emplace_back("linux");
  }
  return out;
}

Systems Systems::operator&(const Systems& other) const {
  Systems out;
  for (std::size_t i = 0; i < on.size(); ++i) out.on[i] = both(on[i], other.on[i]);
  return out;
}
Systems Systems::operator!() const {
  Systems out;
  for (std::size_t i = 0; i < on.size(); ++i) out.on[i] = negated(on[i]);
  return out;
}
Systems Systems::operator|(const Systems& other) const { return !((!*this) & (!other)); }

Systems systems_of(const std::vector<std::string>& condition, bool parentheses, const KnownOptions& known) {
  const Systems value = Condition(condition, known).value();
  const bool mixed =
      std::ranges::any_of(condition, [](const std::string& word) { return upper(word) == "OR"; }) &&
      std::ranges::any_of(condition, [](const std::string& word) { return upper(word) == "AND"; });
  const bool negates =
      std::ranges::any_of(condition, [](const std::string& word) { return upper(word) == "NOT"; });
  return parentheses && (mixed || negates) ? unknown : value;
}

std::vector<ScriptCommand> read_script(std::string_view text, const std::string& file,
                                       const KnownOptions& known) {
  std::vector<ScriptCommand> out;
  std::vector<Block> blocks;
  Systems now;
  std::string condition;
  CMakeReader reader(text);
  // What else changes whether a command runs is no system, and does not end at an endif().
  while (auto command = reader.next()) {
    const std::size_t close = command->close == std::string_view::npos ? text.size() : command->close + 1;
    const std::string_view inside =
        text.substr(command->open + 1, close > command->open + 2 ? close - command->open - 2 : 0);
    const auto value = [&] { return systems_of(command->args, inside.find('(') != std::string_view::npos, known); };
    if (command->name == "if") {
      const Systems holds = value();
      blocks.push_back({now, !holds, holds, "if(" + std::string(inside) + ")", condition});
      now = now & holds;
      condition = blocks.back().text;
      continue;
    }
    if (command->name == "elseif" || command->name == "else") {
      if (blocks.empty()) continue;
      Block& block = blocks.back();
      const Systems holds = command->name == "else" ? Systems{} : value();
      now = block.outer & block.before & holds;
      condition = command->name == "else" ? "else of " + block.text : "elseif(" + std::string(inside) + ")";
      block.before = block.before & !holds;
      continue;
    }
    if (command->name == "endif") {
      if (blocks.empty()) continue;
      now = blocks.back().outer;
      condition = blocks.back().outer_text;
      blocks.pop_back();
      continue;
    }
    ScriptCommand one;
    one.file = file;
    one.line = command->line;
    one.name = command->name;
    one.args = std::move(command->args);
    one.text = command->name + std::string(text.substr(command->open, close - command->open));
    one.systems = now;
    one.condition = condition;
    out.push_back(std::move(one));
  }
  return out;
}

std::string named_file(std::string_view argument, std::string_view file,
                       const std::vector<std::string>& files) {
  const Written given = written(argument);
  if (given.text.empty() || given.text.find('$') != std::string::npos) return {};
  const auto there = [&](const std::string& path) {
    return !path.empty() && std::binary_search(files.begin(), files.end(), path);
  };
  if (!given.from_top && !given.open) {
    if (const std::string path = below(folder_of(file), given.text); there(path)) return path;
  }
  if (const std::string path = below("", given.text); there(path)) return path;
  if (!given.open) return {};
  if (const std::string path = below(folder_of(file), given.text); there(path)) return path;
  std::string found;
  for (const std::string& each : files) {
    if (!each.ends_with("/" + given.text)) continue;
    if (!found.empty()) return {};
    found = each;
  }
  return found;
}

std::vector<std::string> matched_files(std::string_view argument, std::string_view file,
                                       const std::vector<std::string>& files, bool recurse) {
  const Written given = written(argument);
  std::vector<std::string> out;
  if (given.text.find('*') == std::string::npos || given.text.find('$') != std::string::npos) return out;
  for (const std::string& folder : {folder_of(file), std::string()}) {
    if (given.from_top && !folder.empty()) continue;
    const std::string pattern = below(folder, given.text);
    const std::string where = folder_of(pattern);
    if (where.find('*') != std::string::npos) return out;
    const std::string_view name = std::string_view(pattern).substr(where.size());
    for (const std::string& each : files) {
      if (!each.starts_with(where)) continue;
      const std::string_view rest = std::string_view(each).substr(where.size());
      const std::size_t slash = rest.rfind('/');
      if (slash != std::string_view::npos && !recurse) continue;
      if (segment_matches(name, slash == std::string_view::npos ? rest : rest.substr(slash + 1))) {
        out.push_back(each);
      }
    }
    if (!out.empty()) return out;
  }
  return out;
}

} // namespace mud

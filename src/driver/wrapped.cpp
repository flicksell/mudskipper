// What wrapped mode reads besides the manifest. Rules: docs/contracts/wrapped.md.
#include "driver/wrapped.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <system_error>
#include <utility>

#include "deps/backends.hpp"
#include "deps/plan.hpp"
#include "nlohmann/json.hpp"
#include "spec/spec.hpp"
#include "util/credentials.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud::wrapped {
namespace {

namespace fs = std::filesystem;

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool is_name_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool is_name_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

struct Command {
  std::string name; // lower case
  std::vector<std::string> args;
  std::size_t line = 1;
};

// Reads CMake's language just far enough to list its commands and their arguments.
class Reader {
public:
  explicit Reader(std::string_view text) : text_(text) {}

  // The next command, or nothing at the end of the text.
  std::optional<Command> next() {
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (is_space(c)) {
        advance();
      } else if (c == '#') {
        skip_comment();
      } else if (is_name_start(c)) {
        const std::size_t start = pos_;
        const std::size_t cmd_line = line_;
        while (pos_ < text_.size() && is_name_char(text_[pos_])) advance();
        Command command{lower(text_.substr(start, pos_ - start)), {}, cmd_line};
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) advance();
        if (pos_ < text_.size() && text_[pos_] == '(') {
          advance();
          read_arguments(command.args);
          return command;
        }
      } else {
        advance();
      }
    }
    return std::nullopt;
  }

private:
  char advance() {
    const char c = text_[pos_++];
    if (c == '\n') ++line_;
    return c;
  }

  void advance_to(std::size_t target) {
    while (pos_ < target) advance();
  }

  // At `[`: the length of a bracket opening `[==[`, or 0 when it is none.
  std::size_t bracket_open(std::size_t at, std::size_t& equals) const {
    std::size_t i = at + 1;
    while (i < text_.size() && text_[i] == '=') ++i;
    if (i < text_.size() && text_[i] == '[') {
      equals = i - at - 1;
      return i - at + 1;
    }
    return 0;
  }

  // Past the matching `]==]`; returns the text inside.
  std::string read_bracket(std::size_t open_length, std::size_t equals) {
    const std::string close = "]" + std::string(equals, '=') + "]";
    const std::size_t start = pos_ + open_length;
    const std::size_t end = text_.find(close, start);
    const std::size_t stop = end == std::string_view::npos ? text_.size() : end;
    advance_to(end == std::string_view::npos ? text_.size() : end + close.size());
    return std::string(text_.substr(start, stop - start));
  }

  void skip_comment() {
    std::size_t equals = 0;
    if (pos_ + 1 < text_.size() && text_[pos_ + 1] == '[') {
      advance();
      if (const std::size_t open = bracket_open(pos_, equals)) {
        read_bracket(open, equals);
        return;
      }
    }
    while (pos_ < text_.size() && text_[pos_] != '\n') advance();
  }

  void read_arguments(std::vector<std::string>& args) {
    int depth = 0;
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      std::size_t equals = 0;
      if (is_space(c)) {
        advance();
      } else if (c == '#') {
        skip_comment();
      } else if (c == '(') {
        ++depth;
        advance();
      } else if (c == ')') {
        advance();
        if (depth-- == 0) return;
      } else if (c == '"') {
        std::string value;
        advance();
        while (pos_ < text_.size() && text_[pos_] != '"') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) advance();
          value += advance();
        }
        if (pos_ < text_.size()) advance();
        args.push_back(std::move(value));
      } else if (c == '[' && bracket_open(pos_, equals)) {
        args.push_back(read_bracket(bracket_open(pos_, equals), equals));
      } else {
        std::string value;
        while (pos_ < text_.size() && !is_space(text_[pos_]) && text_[pos_] != '(' &&
               text_[pos_] != ')' && text_[pos_] != '"' && text_[pos_] != '#') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) value += advance();
          value += advance();
        }
        args.push_back(std::move(value));
      }
    }
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  std::size_t line_ = 1;
};

std::vector<std::string_view> version_parts(std::string_view version) {
  std::vector<std::string_view> parts;
  std::size_t i = 0;
  while (i < version.size()) {
    const std::size_t start = i;
    while (i < version.size() && version[i] >= '0' && version[i] <= '9') {
      ++i;
    }
    if (i == start) {
      break;
    }
    parts.push_back(version.substr(start, i - start));
    if (i < version.size() && version[i] == '.') {
      ++i;
    } else {
      break;
    }
  }
  return parts;
}

// Compares two runs of decimal digits without converting to a fixed-width integer.
int compare_digits(std::string_view a, std::string_view b) {
  a.remove_prefix(std::min(a.find_first_not_of('0'), a.size()));
  b.remove_prefix(std::min(b.find_first_not_of('0'), b.size()));
  if (a.size() != b.size()) {
    return a.size() < b.size() ? -1 : 1;
  }
  const int order = a.compare(b);
  return (order > 0) - (order < 0);
}

bool is_compiler_variable(std::string_view var) {
  return var == "CMAKE_C_COMPILER" || var == "CMAKE_CXX_COMPILER" ||
         var == "CMAKE_OBJC_COMPILER" || var == "CMAKE_OBJCXX_COMPILER";
}

bool is_hook_variable(std::string_view var) {
  return var == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES" || var == "CMAKE_PROJECT_INCLUDE" ||
         var == "CMAKE_PROJECT_INCLUDE_BEFORE";
}

bool is_search_restriction_variable(std::string_view var) {
  return var == "CMAKE_PREFIX_PATH" || var == "CMAKE_FIND_FRAMEWORK" ||
         var == "CMAKE_FIND_ROOT_PATH" || var.starts_with("CMAKE_FIND_ROOT_PATH_MODE_") ||
         var.starts_with("CMAKE_FIND_USE_") || var.starts_with("CMAKE_IGNORE_") ||
         var.starts_with("CMAKE_SYSTEM_IGNORE_");
}

std::optional<std::string_view> find_command_name(std::string_view lower_name) {
  for (const std::string_view cmd :
       {"find_package", "find_library", "find_path", "find_file", "find_program"}) {
    if (lower_name == cmd) return cmd;
  }
  return std::nullopt;
}

// A keyword of find_program that ends its list of NAMES.
bool is_find_keyword(std::string_view arg) {
  for (const std::string_view keyword :
       {"NAMES_PER_DIR", "HINTS", "PATHS", "PATH_SUFFIXES", "DOC", "NO_CACHE", "REQUIRED",
        "OPTIONAL", "VALIDATOR", "REGISTRY_VIEW", "ENV", "NO_DEFAULT_PATH",
        "NO_PACKAGE_ROOT_PATH", "NO_CMAKE_PATH", "NO_CMAKE_ENVIRONMENT_PATH",
        "NO_SYSTEM_ENVIRONMENT_PATH", "NO_CMAKE_SYSTEM_PATH", "NO_CMAKE_INSTALL_PREFIX",
        "CMAKE_FIND_ROOT_PATH_BOTH", "ONLY_CMAKE_FIND_ROOT_PATH", "NO_CMAKE_FIND_ROOT_PATH"}) {
    if (arg == keyword) return true;
  }
  return false;
}

// Compiler caches: what a project looks for before project() so that project() can put it in
// front of the compiler. Finding one on the machine changes no output.
bool is_compiler_cache(std::string_view program) {
  return program == "ccache" || program == "sccache";
}

// A name mud can pass to CMake as part of a variable name.
bool is_plain_name(std::string_view name) {
  return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '+' ||
           c == '-';
  });
}

// What becomes of a command before project() (wrapped.md, "Checks before configuring").
enum class Early {
  allowed,   // a tool, looked for on the machine as after project()
  not_found, // an optional find_package, answered "not found"
  refused,   // the check fails
};

Early classify(const BeforeProject& item, const std::vector<std::string>& tools) {
  if (item.kind != BeforeProject::Kind::find_command) {
    return Early::refused;
  }
  if (item.name == "find_program") {
    return !item.programs.empty() &&
                   std::all_of(item.programs.begin(), item.programs.end(), is_compiler_cache)
               ? Early::allowed
               : Early::refused;
  }
  if (item.name != "find_package" || !is_plain_name(item.package)) {
    return Early::refused;
  }
  if (std::find(tools.begin(), tools.end(), item.package) != tools.end()) {
    return Early::allowed;
  }
  return item.required ? Early::refused : Early::not_found;
}

std::optional<std::string_view> fetch_command_name(std::string_view lower_name) {
  if (lower_name == "fetchcontent_makeavailable") return "FetchContent_MakeAvailable";
  if (lower_name == "fetchcontent_populate") return "FetchContent_Populate";
  return std::nullopt;
}

} // namespace

Scan scan(std::string_view cmakelists) {
  Scan result;
  Reader reader(cmakelists);
  // The open if, foreach and while blocks (block() is unconditional). Of an if block: whether
  // the branch being read has called project(), whether every branch before it did, and
  // whether it has an else, which together say whether project() has run when it ends.
  struct Block {
    bool is_if = false;
    bool branch_has_project = false;
    bool every_branch_has_project = true;
    bool has_else = false;
  };
  std::vector<Block> blocks;
  bool project_ran = false; // a project() call has certainly run by this point
  bool top_level_name = false; // project_name is that of a call outside any block
  int definition = 0;       // function and macro bodies, which run only when called
  const auto after_project = [&] {
    return project_ran || std::any_of(blocks.begin(), blocks.end(),
                                      [](const Block& b) { return b.branch_has_project; });
  };
  while (const auto command = reader.next()) {
    const std::string& name = command->name;
    if (name == "function" || name == "macro") {
      ++definition;
      continue;
    }
    if (name == "endfunction" || name == "endmacro") {
      definition = std::max(0, definition - 1);
      continue;
    }
    if (definition > 0) continue;
    const std::size_t depth = blocks.size();
    if (name == "if" || name == "foreach" || name == "while") {
      blocks.push_back(Block{name == "if"});
      continue;
    }
    if ((name == "elseif" || name == "else") && !blocks.empty() && blocks.back().is_if) {
      Block& block = blocks.back();
      block.every_branch_has_project = block.every_branch_has_project && block.branch_has_project;
      block.branch_has_project = false;
      block.has_else = block.has_else || name == "else";
      continue;
    }
    if (name == "endif" || name == "endforeach" || name == "endwhile") {
      if (blocks.empty()) continue;
      const Block block = blocks.back();
      blocks.pop_back();
      // An if whose every branch, else included, called project(): it has run either way. A
      // loop may run no times.
      if (block.is_if && block.has_else && block.every_branch_has_project &&
          block.branch_has_project) {
        if (blocks.empty()) {
          project_ran = true;
        } else {
          blocks.back().branch_has_project = true;
        }
      }
      continue;
    }
    // A project() call in a branch loads the hook when that branch runs.
    if (name == "project") {
      // The name: of the first call outside any block, else of the first call.
      if ((!result.has_project || (depth == 0 && !top_level_name)) && !command->args.empty()) {
        result.project_name = command->args.front();
      }
      if (depth == 0 && !top_level_name) {
        top_level_name = true;
      }
      result.has_project = true;
      if (blocks.empty()) {
        project_ran = true;
      } else {
        blocks.back().branch_has_project = true;
      }
      continue;
    }
    if (depth == 0 && name == "cmake_minimum_required" && !result.min_version) {
      const auto& args = command->args;
      const auto version = std::find(args.begin(), args.end(), "VERSION");
      if (version != args.end() && version + 1 != args.end()) {
        const std::string range = *(version + 1);
        result.min_version = range.substr(0, range.find("..."));
      }
      continue;
    }
    if (after_project()) continue;

    if (const auto cmd = find_command_name(name)) {
      BeforeProject item{BeforeProject::Kind::find_command, std::string(*cmd), command->line};
      const auto& args = command->args;
      if (*cmd == "find_package" && !args.empty()) {
        item.package = args.front();
        item.required = std::find(args.begin(), args.end(), "REQUIRED") != args.end();
      } else if (*cmd == "find_program" && args.size() > 1) {
        // find_program(<var> <name>) or find_program(<var> NAMES <name>... <keyword> ...)
        if (args[1] != "NAMES") {
          item.programs.push_back(args[1]);
        } else {
          for (std::size_t i = 2; i < args.size() && !is_find_keyword(args[i]); ++i) {
            item.programs.push_back(args[i]);
          }
        }
      }
      result.before_project.push_back(std::move(item));
    } else if (const auto fetch = fetch_command_name(name)) {
      result.before_project.push_back(
          {BeforeProject::Kind::fetch_content, std::string(*fetch), command->line, false});
    } else if ((name == "set" || name == "unset") && !command->args.empty()) {
      const std::string& variable = command->args.front();
      const bool is_unset = name == "unset";
      if (variable == "CMAKE_TOOLCHAIN_FILE") {
        if (depth == 0 || is_unset) {
          result.before_project.push_back(
              {BeforeProject::Kind::toolchain, variable, command->line, is_unset});
          if (!is_unset) result.set_before_project.push_back(variable);
        }
      } else if (is_compiler_variable(variable)) {
        if (depth == 0 || is_unset) {
          result.before_project.push_back(
              {BeforeProject::Kind::compiler, variable, command->line, is_unset});
          if (!is_unset && (variable == "CMAKE_C_COMPILER" || variable == "CMAKE_CXX_COMPILER")) {
            result.set_before_project.push_back(variable);
          }
        }
      } else if (is_hook_variable(variable)) {
        result.before_project.push_back(
            {BeforeProject::Kind::hook_variable, variable, command->line, is_unset});
      } else if (is_search_restriction_variable(variable)) {
        result.before_project.push_back(
            {BeforeProject::Kind::search_restriction, variable, command->line, is_unset});
      }
    }
  }
  return result;
}

std::optional<std::size_t> declaration_line(std::string_view cmake_text, std::string_view name) {
  Reader reader(cmake_text);
  const std::string wanted = lower(name);
  while (auto command = reader.next()) {
    if (command->name == "fetchcontent_declare" && !command->args.empty() &&
        lower(command->args.front()) == wanted) {
      return command->line;
    }
  }
  return std::nullopt;
}

std::vector<std::string> declared_sources(std::string_view cmake_text) {
  Reader reader(cmake_text);
  std::vector<std::string> out;
  while (auto command = reader.next()) {
    if (command->name != "fetchcontent_declare") {
      continue;
    }
    for (std::size_t i = 1; i + 1 < command->args.size(); ++i) {
      if (command->args[i] == "GIT_REPOSITORY" || command->args[i] == "URL") {
        out.push_back(command->args[i + 1]);
      }
    }
  }
  return out;
}

namespace {
// The paths of a GIT_SUBMODULES whose values start at `args[at]`, up to the next keyword; empty
// ones left out. Nothing when one is a variable, which only the configure knows.
std::optional<std::vector<std::string>> submodules_after(const std::vector<std::string>& args,
                                                         std::size_t at) {
  std::vector<std::string> paths;
  for (; at < args.size(); ++at) {
    const std::string& path = args[at];
    if (path.find("${") != std::string::npos) {
      return std::nullopt;
    }
    if (path.empty()) {
      continue;
    }
    if (std::isupper(static_cast<unsigned char>(path.front())) &&
        std::all_of(path.begin(), path.end(), [](unsigned char c) {
          return std::isupper(c) || std::isdigit(c) || c == '_';
        })) {
      break;
    }
    paths.push_back(path);
  }
  return paths;
}
} // namespace

std::vector<Declaration> written_declarations(std::string_view cmake_text) {
  Reader reader(cmake_text);
  std::vector<Declaration> out;
  while (auto command = reader.next()) {
    if (command->name != "fetchcontent_declare" || command->args.empty()) {
      continue;
    }
    Declaration declaration;
    declaration.name = command->args.front();
    for (std::size_t i = 1; i + 1 < command->args.size(); ++i) {
      const std::string& key = command->args[i];
      const std::string& value = command->args[i + 1];
      if (key == "GIT_REPOSITORY" || key == "URL") {
        declaration.url = without_credentials(value);
        declaration.git = key == "GIT_REPOSITORY";
      } else if (key == "GIT_TAG") {
        declaration.ref = deps::declared_ref(value);
      } else if (key == "URL_HASH") {
        declaration.hash = value;
      } else if (key == "URL_MD5") {
        declaration.hash = "MD5=" + value;
      } else if (key == "SOURCE_SUBDIR") {
        declaration.subdir = value;
      } else if (key == "GIT_SUBMODULES") {
        declaration.submodules = submodules_after(command->args, i + 1);
      }
    }
    if (!declaration.url.empty()) {
      out.push_back(std::move(declaration));
    }
  }
  return out;
}

namespace {

// The target an error message of CMake's says there is none of, or empty.
std::string absent_target(std::string_view text) {
  // Each message from its first words, the name between two of them.
  struct Words {
    std::string_view start;  // what the message begins with
    std::string_view before; // what the name follows
    std::string_view after;  // what follows the name; empty: the name is the last word
  };
  static constexpr Words messages[] = {
      // target_compile_options and its kin
      {"Cannot specify ", " for target \"", "\" which is not built by this project"},
      {"set_target_properties Can not find target", "properties to: ", ""},
      {"set_property could not find TARGET ", "could not find TARGET ", ". Perhaps"},
      {"get_target_property() called with non-existent target", "target \"", "\""},
      {"The dependency target \"", "target \"", "\" of target"},
      {"Target \"", "links to: ", " but the target was not found"},
      {"Error evaluating generator expression:", "No target \"", "\""},
      {"Error evaluating generator expression:", "Objects of target \"",
       "\" referenced but no such target exists"},
      {"add_library cannot create ALIAS target", "because target \"",
       "\" does not already exist"},
      {"add_executable cannot create ALIAS target", "because target \"",
       "\" does not already exist"},
  };
  for (const Words& words : messages) {
    const std::size_t before = text.starts_with(words.start) ? text.find(words.before)
                                                             : std::string_view::npos;
    if (before == std::string_view::npos) {
      continue;
    }
    std::string_view name = text.substr(before + words.before.size());
    const std::size_t end = words.after.empty() ? name.size() : name.find(words.after);
    if (end == std::string_view::npos) {
      continue;
    }
    name = name.substr(0, end);
    if (!name.empty() && name.find(' ') == std::string_view::npos) {
      return std::string(name);
    }
  }
  return {};
}

} // namespace

std::vector<ImportedTargetChange> imported_target_changes(std::string_view output) {
  std::vector<ImportedTargetChange> out;
  std::vector<std::string_view> lines;
  for (std::size_t start = 0; start <= output.size();) {
    std::size_t end = output.find('\n', start);
    if (end == std::string_view::npos) {
      end = output.size();
    }
    std::string_view line = output.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    lines.push_back(line);
    start = end + 1;
  }
  // The quoted word after `after` in `text`, or empty.
  const auto quoted = [](std::string_view text, std::string_view after) -> std::string {
    const std::size_t at = text.find(after);
    if (at == std::string_view::npos) {
      return {};
    }
    const std::size_t begin = at + after.size();
    const std::size_t close = text.find('"', begin);
    return close == std::string_view::npos ? std::string()
                                           : std::string(text.substr(begin, close - begin));
  };
  constexpr std::string_view at_prefix = "CMake Error at ";
  for (std::size_t i = 0; i < lines.size(); ++i) {
    // "CMake Error at <file>:<line> (<command>):"
    const std::string_view head = lines[i];
    if (!head.starts_with(at_prefix) || !head.ends_with("):")) {
      continue;
    }
    const std::size_t open = head.rfind(" (");
    const std::size_t colon = open == std::string_view::npos ? open : head.rfind(':', open);
    if (colon == std::string_view::npos || colon < at_prefix.size() || colon + 1 >= open ||
        !std::all_of(head.begin() + static_cast<std::ptrdiff_t>(colon + 1),
                     head.begin() + static_cast<std::ptrdiff_t>(open),
                     [](char c) { return c >= '0' && c <= '9'; })) {
      continue;
    }
    // The message: the indented lines that follow, joined as one, with the empty ones between.
    std::string message;
    for (std::size_t j = i + 1;
         j < lines.size() && (lines[j].starts_with("  ") ||
                              (lines[j].empty() && j + 1 < lines.size() &&
                               lines[j + 1].starts_with("  ")));
         ++j) {
      if (lines[j].empty()) {
        continue;
      }
      std::string_view part = lines[j];
      while (!part.empty() && part.front() == ' ') {
        part.remove_prefix(1);
      }
      message += (message.empty() ? "" : " ") + std::string(part);
    }
    ImportedTargetChange change{
        std::string(head.substr(at_prefix.size(), colon - at_prefix.size())),
        static_cast<std::size_t>(std::stoul(std::string(head.substr(colon + 1, open - colon - 1)))),
        {},
        false};
    // CMake's words from 3.28 on: the first two name no target, the call does. Older CMake
    // named the target.
    const std::string_view text = message;
    if (text.find(" may only set INTERFACE properties on ") != std::string_view::npos ||
        text.starts_with("INTERFACE library can only be used with the INTERFACE keyword") ||
        text.starts_with("IMPORTED library can only be used with the INTERFACE keyword")) {
    } else if (text.starts_with("Cannot specify ") &&
               text.find(" for imported target \"") != std::string_view::npos) {
      change.target = quoted(text, " for imported target \"");
    } else if (text.starts_with("install TARGETS given target \"") &&
               (text.find("\" which does not exist") != std::string_view::npos ||
                text.find("\" which is not built by this project") != std::string_view::npos)) {
      change.target = quoted(text, "given target \"");
      change.absent = true;
    } else if (std::string absent = absent_target(text); !absent.empty()) {
      change.target = std::move(absent);
      change.absent = true;
    } else {
      continue;
    }
    out.push_back(std::move(change));
  }
  return out;
}

std::vector<std::string> linked_by_name(std::string_view build_ninja) {
  std::vector<std::string> names;
  constexpr std::string_view head = "  LINK_LIBRARIES = ";
  while (!build_ninja.empty()) {
    const std::size_t end = std::min(build_ninja.find('\n'), build_ninja.size());
    std::string_view line = build_ninja.substr(0, end);
    build_ninja.remove_prefix(std::min(end + 1, build_ninja.size()));
    if (!line.starts_with(head)) {
      continue;
    }
    line.remove_prefix(head.size());
    while (!line.empty()) {
      const std::size_t space = std::min(line.find_first_of(" \r"), line.size());
      std::string_view word = line.substr(0, space);
      line.remove_prefix(std::min(space + 1, line.size()));
      if (word.starts_with("-l")) {
        word.remove_prefix(2);
      } else if (word.ends_with(".lib") && word.find_first_of("/\\:") == std::string_view::npos) {
        word.remove_suffix(4);
      } else {
        continue;
      }
      if (!word.empty() && std::ranges::find(names, word) == names.end()) {
        names.emplace_back(word);
      }
    }
  }
  return names;
}

bool makes_target(std::string_view cmake_text, std::string_view target) {
  Reader reader(cmake_text);
  while (const auto command = reader.next()) {
    if ((command->name == "add_library" || command->name == "add_executable") &&
        !command->args.empty() && command->args.front() == target) {
      return true;
    }
  }
  return false;
}

std::string first_argument(std::string_view cmake_text, std::size_t line) {
  Reader reader(cmake_text);
  while (auto command = reader.next()) {
    if (command->line == line) {
      if (command->args.empty() || command->args.front().empty() ||
          command->args.front().find("${") != std::string::npos ||
          command->args.front().find("$<") != std::string::npos) {
        return {};
      }
      return command->args.front();
    }
    if (command->line > line) {
      break;
    }
  }
  return {};
}

std::optional<std::string> declared_owner(
    std::string_view target, const std::vector<Request>& requests,
    const std::map<std::string, std::vector<std::string>>& declared) {
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::fetch_content || request.answer != Request::Answer::store) {
      continue;
    }
    const auto it = declared.find(request.package);
    if (it == declared.end()) {
      continue;
    }
    const bool made =
        std::any_of(request.targets.begin(), request.targets.end(), [&](const std::string& t) {
          return t == target || (t.size() > target.size() + 2 && t.ends_with(target) &&
                                 t.substr(t.size() - target.size() - 2, 2) == "::");
        }) ||
        std::find(it->second.begin(), it->second.end(), target) != it->second.end();
    if (made) {
      return request.package;
    }
  }
  return std::nullopt;
}

bool newer(std::string_view a, std::string_view b) {
  const std::vector<std::string_view> left = version_parts(a);
  const std::vector<std::string_view> right = version_parts(b);
  const std::size_t size = std::max(left.size(), right.size());
  for (std::size_t i = 0; i < size; ++i) {
    const int order =
        compare_digits(i < left.size() ? left[i] : "0", i < right.size() ? right[i] : "0");
    if (order != 0) {
      return order > 0;
    }
  }
  return false;
}

Result<void> check_cmake_version(const Scan& scan, std::string_view file,
                                 std::string_view cmake_version) {
  if (scan.min_version && newer(*scan.min_version, cmake_version)) {
    return fail("`" + std::string(file) + "` requires CMake " + *scan.min_version +
                    " or newer, and mud's CMake is " + std::string(cmake_version),
                "set MUD_CMAKE to a newer cmake");
  }
  return {};
}

Result<void> check(std::string_view cmakelists, std::string_view file,
                   std::string_view cmake_version, const std::vector<std::string>& tools) {
  const Scan found = scan(cmakelists);
  const std::string name = "`" + std::string(file) + "`";
  if (!found.has_project) {
    return fail(name + " has no project() call",
                "mud adds its targets after the first project() call of the top-level "
                "CMakeLists.txt: call project() there",
                exit_usage);
  }
  // A lookup of a tool is passed to CMake's own search after project() too: before it, it
  // escapes nothing (upx looks Git up first). An optional lookup of anything else is answered
  // "not found"; only a required one cannot be answered at all.
  const auto refused = std::find_if(
      found.before_project.begin(), found.before_project.end(),
      [&](const BeforeProject& item) { return classify(item, tools) == Early::refused; });
  if (refused != found.before_project.end()) {
    const BeforeProject& item = *refused;
    const std::string where = "`" + std::string(file) + ":" + std::to_string(item.line) + "`";
    const std::string verb = item.is_unset ? "unsets " : "sets ";
    switch (item.kind) {
    case BeforeProject::Kind::toolchain:
      return fail(where + " " + verb + "CMAKE_TOOLCHAIN_FILE before project(), which would replace "
                          "mud's toolchain file",
                  "remove the line that sets CMAKE_TOOLCHAIN_FILE, or guard it with "
                  "`if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`: mud's toolchain file chooses the "
                  "compiler and where packages are found",
                  exit_usage);
    case BeforeProject::Kind::compiler:
      return fail(where + " " + verb + item.name +
                      " before project(), which would replace mud's compiler",
                  "remove the line: mud chooses the compiler, and the CC and CXX environment "
                  "variables choose another",
                  exit_usage);
    case BeforeProject::Kind::hook_variable:
      return fail(where + " " + verb + item.name +
                      " before project(), which would disable mud's hook or target integration",
                  "remove the line: mud uses " + item.name + " to supply dependencies and targets",
                  exit_usage);
    case BeforeProject::Kind::search_restriction:
      return fail(where + " " + verb + item.name +
                      " before project(), which would override mud's search restrictions",
                  "remove the line, or move it after project(): mud sets search restrictions in "
                  "its toolchain file",
                  exit_usage);
    case BeforeProject::Kind::find_command:
      return fail(where + " calls " + item.name +
                      "() before project(), before mud's toolchain and hook are loaded",
                  item.name == "find_package" && item.required
                      ? "move the find_package() call after the first project() call: there "
                        "mud answers it; before it, only an optional lookup is let through, as "
                        "not found"
                      : "move the " + item.name + "() call after the first project() call",
                  exit_usage);
    case BeforeProject::Kind::fetch_content:
      break;
    }
    return fail(where + " calls " + item.name +
                    "() before project(), before mud's dependency hook is loaded",
                "move the " + item.name + "() call after the first project() call", exit_usage);
  }
  return check_cmake_version(found, file, cmake_version);
}

std::vector<BeforeProject> not_found_before_project(const Scan& scan,
                                                    const std::vector<std::string>& tools) {
  std::vector<BeforeProject> out;
  for (const BeforeProject& item : scan.before_project) {
    if (classify(item, tools) == Early::not_found &&
        std::none_of(out.begin(), out.end(),
                     [&](const BeforeProject& seen) { return seen.package == item.package; })) {
      out.push_back(item);
    }
  }
  return out;
}

fs::path query_file(const fs::path& build_dir) {
  return build_dir / ".cmake" / "api" / "v1" / "query" / "client-mud" / "codemodel-v2";
}

namespace {

fs::path reply_dir(const fs::path& build_dir) {
  return build_dir / ".cmake" / "api" / "v1" / "reply";
}

// The latest index file's reply to our query: the codemodel file, or empty.
fs::path codemodel_file(const fs::path& build_dir) {
  std::error_code error;
  fs::path latest;
  for (fs::directory_iterator it(reply_dir(build_dir), error), end; !error && it != end;
       it.increment(error)) {
    const std::string name = it->path().filename().string();
    if (name.starts_with("index-") && name.ends_with(".json") &&
        (latest.empty() || name > latest.filename().string())) {
      latest = it->path();
    }
  }
  if (latest.empty()) return {};
  const auto text = read_file(latest);
  if (!text) return {};
  const nlohmann::json index = nlohmann::json::parse(*text, nullptr, false);
  if (!index.is_object()) return {};
  const auto reply = index.find("reply");
  if (reply == index.end() || !reply->is_object()) return {};
  const auto client = reply->find("client-mud");
  if (client == reply->end() || !client->is_object()) return {};
  const auto codemodel = client->find("codemodel-v2");
  if (codemodel == client->end() || !codemodel->is_object()) return {};
  const auto file = codemodel->find("jsonFile");
  if (file == codemodel->end() || !file->is_string()) return {};
  return reply_dir(build_dir) / file->get<std::string>();
}

Result<nlohmann::json> read_json(const fs::path& path) {
  auto text = read_file(path);
  if (!text) return std::unexpected(text.error());
  nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) return fail("cannot read CMake's File API reply " + path.string());
  return json;
}

std::string string_at(const nlohmann::json& json, const char* key) {
  const auto found = json.find(key);
  return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
}

} // namespace

bool has_reply(const fs::path& build_dir) {
  std::error_code error;
  const fs::path file = codemodel_file(build_dir);
  return !file.empty() && fs::is_regular_file(file, error);
}

Result<std::vector<Executable>> executables(const fs::path& build_dir) {
  const fs::path file = codemodel_file(build_dir);
  if (file.empty()) return fail("CMake wrote no File API reply in " + build_dir.string());
  auto codemodel = read_json(file);
  if (!codemodel) return std::unexpected(codemodel.error());
  std::vector<Executable> found;
  const auto configurations = codemodel->find("configurations");
  if (configurations == codemodel->end() || !configurations->is_array() ||
      configurations->empty()) {
    return found;
  }
  // One configuration: the build directory is a single-configuration Ninja one.
  const auto targets = configurations->front().find("targets");
  if (targets == configurations->front().end() || !targets->is_array()) return found;
  for (const auto& entry : *targets) {
    if (!entry.is_object()) continue;
    auto target = read_json(reply_dir(build_dir) / string_at(entry, "jsonFile"));
    if (!target) return std::unexpected(target.error());
    if (string_at(*target, "type") != "EXECUTABLE") continue;
    const std::string on_disk = string_at(*target, "nameOnDisk");
    const auto artifacts = target->find("artifacts");
    if (artifacts == target->end() || !artifacts->is_array()) continue;
    // The program itself; on Windows a .pdb is listed beside it.
    for (const auto& artifact : *artifacts) {
      const fs::path path(string_at(artifact, "path"));
      if (path.empty() || (!on_disk.empty() && path.filename() != on_disk)) continue;
      found.push_back({string_at(*target, "name"),
                       (path.is_absolute() ? path : build_dir / path).lexically_normal()});
      break;
    }
  }
  std::sort(found.begin(), found.end(),
            [](const Executable& a, const Executable& b) { return a.name < b.name; });
  return found;
}

Result<std::vector<Subproject>> subprojects(const fs::path& build_dir) {
  const fs::path file = codemodel_file(build_dir);
  if (file.empty()) return fail("CMake wrote no File API reply in " + build_dir.string());
  auto codemodel = read_json(file);
  if (!codemodel) return std::unexpected(codemodel.error());
  std::vector<Subproject> found;
  const auto configurations = codemodel->find("configurations");
  if (configurations == codemodel->end() || !configurations->is_array() ||
      configurations->empty()) {
    return found;
  }
  const nlohmann::json& configuration = configurations->front();
  const auto directories = configuration.find("directories");
  const auto projects = configuration.find("projects");
  if (directories == configuration.end() || !directories->is_array() ||
      projects == configuration.end() || !projects->is_array()) {
    return found;
  }
  // Project 0 is the top-level one. A folder inside the source tree is given relative to it.
  for (std::size_t i = 1; i < projects->size(); ++i) {
    const nlohmann::json& project = (*projects)[i];
    const auto folders = project.find("directoryIndexes");
    if (!project.is_object() || folders == project.end() || !folders->is_array() ||
        folders->empty() || !folders->front().is_number_unsigned()) {
      continue;
    }
    const auto index = folders->front().get<std::size_t>();
    if (index >= directories->size()) continue;
    const fs::path folder(string_at((*directories)[index], "source"));
    const std::string text = folder.generic_string();
    if (text.empty() || folder.is_absolute() || folder.has_root_name() || text == "." ||
        text.starts_with("..")) {
      continue;
    }
    const auto targets = project.find("targetIndexes");
    found.push_back({string_at(project, "name"), text,
                     targets != project.end() && targets->is_array() ? targets->size() : 0});
  }
  std::sort(found.begin(), found.end(),
            [](const Subproject& a, const Subproject& b) { return a.folder < b.folder; });
  return found;
}

Result<std::vector<Test>> parse_tests(std::string_view ctest_json) {
  const nlohmann::json json = nlohmann::json::parse(ctest_json, nullptr, false);
  if (!json.is_object()) return fail("cannot read the list of tests from CTest");
  std::vector<Test> tests;
  const auto list = json.find("tests");
  if (list == json.end() || !list->is_array()) return tests;
  for (const auto& entry : *list) {
    if (!entry.is_object()) continue;
    Test test{string_at(entry, "name"), {}};
    const auto command = entry.find("command");
    if (command != entry.end() && command->is_array() && !command->empty() &&
        command->front().is_string()) {
      test.command = command->front().get<std::string>();
    }
    tests.push_back(std::move(test));
  }
  return tests;
}

namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string dep_name_hint(std::string_view cmake_name) {
  std::string lowered = lower(cmake_name);
  return is_package_name(lowered) ? lowered : "<name>";
}

bool looks_like_archive_url(std::string_view url) {
  const std::string lowered = lower(url);
  const std::string_view path = std::string_view(lowered).substr(0, lowered.find_first_of("?#"));
  for (const std::string_view ext :
       {".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz2", ".tar.zst", ".zip"}) {
    if (path.ends_with(ext)) return true;
  }
  return false;
}

} // namespace

std::optional<Error> diagnose_configure_failure(std::string_view project_name,
                                                const std::vector<Request>& requests,
                                                const NameMap& map, Os os,
                                                std::string_view os_release) {
  std::vector<const Request*> log;
  for (const Request& request : requests) {
    log.push_back(&request);
  }
  std::size_t at = log.size();
  while (at > 0 && !(log[at - 1]->required && !log[at - 1]->found)) {
    --at;
  }
  if (at == 0) {
    return std::nullopt;
  }
  const Request* failed = log[--at];

  const std::string tool(names::tool);
  const std::string self = ticked(project_name);

  if (failed->answer == Request::Answer::system) {
    return Error{self + " requires " + ticked(failed->name) +
                     ", a system package that is not installed",
                 deps::system_install_help(failed->name, os_release), exit_failure};
  }
  if (failed->answer == Request::Answer::tool) {
    // The program the tool's Find module looks for.
    const std::string program = tool_program(failed->name, os);
    // With parts asked for, the program may be there and a part missing (Doxygen's `dot`).
    std::string parts;
    for (const std::string& part : failed->components) {
      parts += (parts.empty() ? " with " : ", ") + ticked(part);
    }
    return Error{self + " needs " + ticked(program) + parts +
                     (parts.empty() ? ", which is not installed"
                                    : ", which this machine does not have"),
                 deps::tool_install_help(program, os, os_release,
                                         failed->name == "PkgConfig"
                                             ? ""
                                             : "`from-machine = [\"" + failed->name + "\"]`"),
                 exit_failure};
  }

  const std::optional<std::string> mapped =
      (failed->kind == Request::Kind::fetch_content && !failed->url.empty())
          ? map.package_for_url(failed->url, failed->ref, failed->name)
          : map.package_for_find(failed->name);

  if (failed->answer == Request::Answer::store_rejected) {
    std::string what = ticked(failed->name);
    if (!failed->version.empty()) {
      what += " version " + failed->version;
    }
    for (std::size_t i = 0; i < failed->components.size(); ++i) {
      what += (i == 0 ? " with components " : ", ") + failed->components[i];
    }
    const std::string copy =
        mapped ? "the built " + ticked(*mapped) : "the store's copy";
    if (failed->reason.ends_with("which is outside the store")) {
      return Error{self + " requires " + what + ", which was mixed with a copy from elsewhere",
                   failed->reason, exit_failure};
    }
    const std::string why = not_found_chain(log, at);
    std::string help =
        "mud builds one version of each package; check the version or components required";
    // Parts of it that other packages provide: qtsvg for the Svg of Qt6.
    if (const auto parts = deps::missing_parts(log, at, map); !parts.empty()) {
      help = "add what it lacks with: ";
      for (std::size_t i = 0; i < parts.size(); ++i) {
        help += (i == 0 ? "" : ", then ") + tool + " add " + parts[i].package;
      }
    }
    return Error{self + " requires " + what + ", which " + copy + " does not satisfy" +
                     (why.empty() ? "" : ": " + why),
                 help, exit_failure};
  }

  if (failed->answer == Request::Answer::machine) {
    return Error{self + " requires the CMake package " + ticked(failed->name) +
                     ", which CMake does not find on this machine",
                 mapped ? "install it, or take it from the index: " + tool + " add " + *mapped
                        : "install it, as the project's instructions say",
                 exit_failure};
  }
  if (failed->answer != Request::Answer::not_found) {
    return std::nullopt;
  }
  // A project adopting mud may leave a package to the machine instead (docs/adopting.md).
  const std::string or_machine = ", or leave it to this machine with `from-machine = [\"" +
                                 failed->name + "\"]` under [cmake]";

  if (const auto elsewhere = mapped ? map.elsewhere.find(*mapped) : map.elsewhere.end();
      elsewhere != map.elsewhere.end()) {
    std::string systems;
    for (std::size_t i = 0; i < elsewhere->second.size(); ++i) {
      systems += (i == 0 ? "" : i + 1 == elsewhere->second.size() ? " and " : ", ") +
                 elsewhere->second[i];
    }
    return Error{self + (failed->kind == Request::Kind::fetch_content ? " fetches " : " requires ") +
                     ticked(failed->name) + ", and the index builds " + ticked(*mapped) + " on " +
                     systems + " only",
                 "switch off what needs it on " + std::string(host_system()) +
                     ", or look it up only on " + systems,
                 exit_failure};
  }

  if (failed->kind == Request::Kind::fetch_content) {
    const std::string from = failed->url.empty() ? "" : " from " + failed->url;
    if (mapped) {
      const std::string suffix = lower(failed->name) == lower(*mapped)
                                     ? ", which is in the index"
                                     : ", which is in the index as " + ticked(*mapped);
      return Error{self + " fetches " + ticked(failed->name) + from + suffix,
                   "add it with: " + tool + " add " + *mapped, exit_failure};
    }
    if (const auto claims = map.by_url.find(normalize_url(failed->url));
        !failed->url.empty() && claims != map.by_url.end() && claims->second.size() > 1) {
      return deps::shared_url_error(project_name, *failed, claims->second);
    }
    const std::string dep = dep_name_hint(failed->name);
    const std::string source_flag =
        failed->url.empty()
            ? "--git <url>"
            : (looks_like_archive_url(failed->url) ? "--url " : "--git ") + failed->url;
    return Error{self + " fetches " + ticked(failed->name) + from +
                     ", which is neither a dependency nor in the index",
                 "add it with: " + tool + " add " + dep + " " + source_flag, exit_failure};
  }

  if (mapped) {
    const std::string suffix = lower(failed->name) == lower(*mapped)
                                   ? ", which is in the index"
                                   : ", which is in the index as " + ticked(*mapped);
    return Error{self + " requires the CMake package " + ticked(failed->name) + suffix,
                 "add it with: " + tool + " add " + *mapped + or_machine, exit_failure};
  }
  return Error{self + " requires the CMake package " + ticked(failed->name) +
                   ", which is neither a dependency nor in the index",
               "add it with: " + tool + " add " + dep_name_hint(failed->name) + " --git <url>" +
                   or_machine,
               exit_failure};
}

} // namespace mud::wrapped

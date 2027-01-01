// Parses and validates mud.toml. Rules: docs/contracts/manifest.md.
#include "manifest/manifest.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "spec/build_toml.hpp"
#include "spec/spec.hpp"
#include "tomlplusplus/toml.hpp"
#include "util/credentials.hpp"
#include "util/glob.hpp"
#include "util/links.hpp"
#include "util/names.hpp"
#include "util/suggest.hpp"

namespace mud {
namespace {

using Keys = std::initializer_list<std::string_view>;
using Region = toml::source_region;

constexpr int cpp_standards[] = {11, 14, 17, 20, 23, 26};
constexpr int c_standards[] = {99, 11, 17, 23};

bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_alnum(char c) { return is_lower(c) || is_digit(c) || (c >= 'A' && c <= 'Z'); }
bool is_hex_digit(char c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

template <class Allowed>
bool all_of(std::string_view text, Allowed allowed) {
  return std::all_of(text.begin(), text.end(), allowed);
}

bool is_hex(std::string_view text, std::size_t length) {
  return text.size() == length && all_of(text, is_hex_digit);
}

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

bool is_reserved_option(std::string_view name) {
  if (name.starts_with("FETCHCONTENT_SOURCE_DIR_")) return true;
  if (name == names::hook_dir_variable) return true;
  for (const std::string_view reserved :
       {"CMAKE_INSTALL_PREFIX", "CMAKE_TOOLCHAIN_FILE", "CMAKE_BUILD_TYPE", "CMAKE_PREFIX_PATH",
        "CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_MAKE_PROGRAM"}) {
    if (name == reserved) return true;
  }
  return false;
}

bool is_reserved_cmake_option(std::string_view name) {
  if (is_reserved_option(name)) return true;
  for (const std::string_view reserved :
       {"CMAKE_PROJECT_INCLUDE", "CMAKE_PROJECT_INCLUDE_BEFORE", "MUD_PROFILE"}) {
    if (name == reserved) return true;
  }
  return false;
}

bool is_reserved_find_variable(std::string_view name) {
  for (const std::string_view prefix :
       {"MUD_", "CMAKE_IGNORE_", "CMAKE_FIND_", "CMAKE_SYSTEM_", "CMAKE_PROJECT_"}) {
    if (name.starts_with(prefix)) return true;
  }
  for (const std::string_view exact :
       {"CMAKE_PREFIX_PATH", "CMAKE_MODULE_PATH", "CMAKE_TOOLCHAIN_FILE"}) {
    if (name == exact) return true;
  }
  return false;
}

// ^[A-Za-z0-9_][A-Za-z0-9_.+-]*$
bool valid_cmake_package_name(std::string_view name) {
  const auto allowed = [](char c) {
    return is_alnum(c) || c == '_' || c == '.' || c == '+' || c == '-';
  };
  return !name.empty() && (is_alnum(name[0]) || name[0] == '_') && all_of(name, allowed);
}

// ^[A-Za-z0-9_][A-Za-z0-9_.+-]*(::[A-Za-z0-9_][A-Za-z0-9_.+-]*)*$
bool valid_cmake_target_name(std::string_view name) {
  if (name.empty()) {
    return false;
  }
  for (;;) {
    const std::size_t sep = name.find("::");
    const std::string_view part = name.substr(0, sep);
    if (!valid_cmake_package_name(part)) {
      return false;
    }
    if (sep == std::string_view::npos) {
      return true;
    }
    name.remove_prefix(sep + 2);
  }
}

bool valid_vendor_name(std::string_view name) { return is_package_name(name); }

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// `{ unset = true }`: the value of an option that removes it (index.md, "Settings by system").
bool is_unset(const toml::node& value) {
  const toml::table* table = value.as_table();
  if (table == nullptr || table->size() != 1) return false;
  const toml::node* flag = table->get("unset");
  return flag != nullptr && flag->as_boolean() != nullptr && flag->as_boolean()->get();
}

std::string one_line(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else {
      out += c;
    }
  }
  return out;
}

std::vector<std::string_view> split(std::string_view text, char separator) {
  std::vector<std::string_view> parts;
  while (true) {
    const std::size_t end = text.find(separator);
    parts.push_back(text.substr(0, end));
    if (end == std::string_view::npos) return parts;
    text.remove_prefix(end + 1);
  }
}

// What to write instead of a compiler flag that mud passes for a key of mud.toml, and whose value
// the libraries have to agree with or CMake has to know; else empty.
std::string flag_help(std::string_view flag) {
  if (flag.starts_with("-std=") || flag.starts_with("/std:") || flag.starts_with("-std:")) {
    return std::string("set `cpp` or `c` in [package]") +
           (flag.find("gnu") == std::string_view::npos
                ? ""
                : ", and for the compiler's extensions write `set_target_properties(${MUD_TARGETS} "
                  "PROPERTIES CXX_EXTENSIONS ON C_EXTENSIONS ON)` in " +
                      std::string(names::default_script));
  }
  for (const std::string_view runtime : {"/MD", "/MDd", "/MT", "/MTd", "-MT", "-MTd", "-MDd"}) {
    if (flag == runtime) return "set `msvc-runtime` in [build]";
  }
  if (flag.starts_with("-l") || flag.starts_with("-framework")) {
    return "a library is linked with `links = [\"" +
           std::string(flag.starts_with("-l") ? flag.substr(2) : flag) + "\"]`";
  }
  return {};
}

// ^[a-z][a-z0-9_-]{0,63}$
bool valid_name(std::string_view name) {
  return !name.empty() && name.size() <= 64 && is_lower(name[0]) &&
         all_of(name, [](char c) { return is_lower(c) || is_digit(c) || c == '_' || c == '-'; });
}

// ^[A-Za-z][A-Za-z0-9_-]{0,63}$: a program is called what its project calls it.
bool valid_program_name(std::string_view name) {
  return !name.empty() && name.size() <= 64 && is_alpha(name[0]) &&
         all_of(name, [](char c) { return is_alnum(c) || c == '_' || c == '-'; });
}

// ^[A-Za-z_][A-Za-z0-9_.-]*$
bool valid_option_name(std::string_view name) {
  const auto allowed = [](char c) { return is_alnum(c) || c == '_' || c == '.' || c == '-'; };
  return !name.empty() && ((is_alnum(name[0]) && !is_digit(name[0])) || name[0] == '_') &&
         all_of(name, allowed);
}

// MAJOR.MINOR.PATCH with an optional -prerelease, as in semantic versioning: numbers have no
// leading zeros and the prerelease is dot-separated identifiers of letters, digits and '-'.
bool valid_version(std::string_view version) {
  const std::size_t dash = version.find('-');
  const std::vector<std::string_view> numbers = split(version.substr(0, dash), '.');
  if (numbers.size() != 3) return false;
  for (std::string_view number : numbers) {
    if (number.empty() || !all_of(number, is_digit)) return false;
    if (number.size() > 1 && number[0] == '0') return false;
  }
  if (dash == std::string_view::npos) return true;
  for (std::string_view identifier : split(version.substr(dash + 1), '.')) {
    const auto allowed = [](char c) { return is_alnum(c) || c == '-'; };
    if (identifier.empty() || !all_of(identifier, allowed)) return false;
  }
  return true;
}

// NAME or NAME=VALUE, where NAME is a C identifier.
bool valid_define(std::string_view define) {
  const std::string_view name = define.substr(0, define.find('='));
  return !name.empty() && !is_digit(name[0]) &&
         all_of(name, [](char c) { return is_alnum(c) || c == '_'; });
}

// Checks the path rules. Returns what is wrong, or an empty string after rewriting `path`
// without "." and ".." segments, so that it can be compared with the names of files.
std::string normalize_path(std::string& path) {
  if (path.empty()) return "must not be empty";
  if (path.find('\\') != std::string::npos) return "must use `/` as the separator";
  const bool drive = path.size() >= 2 && path[1] == ':';
  if (path[0] == '/' || drive) return "must be relative to the project";

  std::vector<std::string_view> kept;
  for (std::string_view segment : split(path, '/')) {
    if (segment.empty() || segment == ".") continue;
    if (segment != "..") {
      kept.push_back(segment);
    } else if (kept.empty()) {
      return "must stay inside the project";
    } else {
      kept.pop_back();
    }
  }
  std::string normal;
  for (std::string_view segment : kept) {
    if (!normal.empty()) normal += '/';
    normal += segment;
  }
  path = normal.empty() ? "." : normal;
  return {};
}

std::string_view describe(const toml::node& node) {
  switch (node.type()) {
    case toml::node_type::string:
      return "a string";
    case toml::node_type::integer:
      return "an integer";
    case toml::node_type::floating_point:
      return "a float";
    case toml::node_type::boolean:
      return "a boolean";
    case toml::node_type::array:
      return "an array";
    case toml::node_type::table:
      return "a table";
    default:
      return "a date or time";
  }
}

// For a key that the table at `path` does not have: what it was meant to be, when the word is not a
// slip of the pen but another table's key, or what other tools call it. Else empty.
std::string meant_key_help(std::string_view key, std::string_view path) {
  const auto any = [](std::string_view one, std::initializer_list<std::string_view> all) {
    return std::ranges::find(all, one) != all.end();
  };
  const bool of_program = path == "bin" || path == "test";
  if (any(key, {"gui", "files", "icon"}) && any(path, {"", "package", "build", "lib"})) {
    return ticked(key == "icon" ? "files" : key) + " is a key of a program: write it under its [[bin]]";
  }
  if (key == "icon" && path == "bin") {
    return "the icon of a Mac application is an `.icns` file in `files`, and that of a program for "
           "Windows is in a resource file, such as `src/icon.rc`";
  }
  if (any(key, {"assets", "data", "resources"}) && path == "bin") return "did you mean `files`?";
  if (any(key, {"exclude", "excludes", "ignore"}) && (of_program || path == "lib")) {
    return "`!` in `sources` leaves files out, as in `sources = [\"src/**/*.cpp\", \"!src/old/**\"]`";
  }
  if (key == "private-include" && of_program) {
    return "did you mean `include`? Nobody else gets the folders of a program or a test";
  }
  if (key == "include-private" && path == "lib") return "did you mean `private-include`?";
  if (key == "arguments" && path == "test") return "did you mean `args`?";
  if (any(key, {"dir", "directory", "cwd", "working-directory"}) && path == "test") {
    return "did you mean `folder`?";
  }
  if (any(key, {"command", "cmd", "run"}) && path == "test") return "did you mean `script`?";
  return {};
}

// Keeps the first problem found; the checks after it still run but report nothing.
struct Context {
  std::string_view file;
  std::optional<Error> error;
  std::string_view system; // whose `[linux]`, `[macos]` or `[windows]` settings apply

  void fail(const Region& at, std::string message, std::string help = {}) {
    if (error) return;
    std::string where(file);
    if (at.begin.line > 0) where += ":" + std::to_string(at.begin.line);
    error = Error{where + ": " + std::move(message), std::move(help), exit_usage};
  }
};

// One table of the manifest, with typed access to its keys. A getter returns nullopt when
// the key is absent, and also when its value is wrong, which it reports.
struct Section {
  Context& ctx;
  const toml::table& table;
  std::string path;   // "package", "dependencies.fmt"; empty at the top level
  std::string header; // "[package]", "[[bin]]"; empty at the top level

  // How messages refer to a key: `package.name`.
  std::string name_of(std::string_view key) const {
    return ticked(path.empty() ? std::string(key) : path + "." + std::string(key));
  }

  bool has(std::string_view key) const { return table.contains(key); }
  const Region& at(std::string_view key) const { return table.get(key)->source(); }

  void wrong_type(std::string_view key, const toml::node& node, std::string_view expected,
                  std::string help = {}) const {
    ctx.fail(node.source(),
             name_of(key) + " must be " + std::string(expected) + ", found " +
                 std::string(describe(node)),
             std::move(help));
  }

  // Every key must be in `known`. Those in `reserved` belong to a later milestone.
  void check_keys(Keys known, Keys reserved = {}) const {
    const auto contains = [](Keys keys, std::string_view key) {
      return std::find(keys.begin(), keys.end(), key) != keys.end();
    };
    for (auto&& [key, value] : table) {
      const std::string_view name = key.str();
      if (contains(known, name)) continue;
      const bool is_table = path.empty() && (value.is_table() || value.is_array_of_tables());
      const auto shown = [&](std::string_view text) {
        return is_table ? "[" + std::string(text) + "]" : ticked(text);
      };
      if (contains(reserved, name)) {
        ctx.fail(key.source(), (is_table ? shown(name) : name_of(name)) + " is not supported yet");
        return;
      }
      std::string message = (is_table ? "unknown table " : "unknown key ") + shown(name);
      if (!path.empty()) message += " in " + header;
      // `[lib.win32]`, `[bin.mac]`: a table in a table that one system has.
      const bool system = value.is_table() && contains(known, "unix");
      const std::string meant = system ? std::string() : meant_key_help(name, path);
      const std::string_view guess =
          system ? closest(name, system_words)
                 : closest(name, known);
      ctx.fail(key.source(), std::move(message),
               !meant.empty()   ? meant
               : !guess.empty() ? "did you mean " + ticked(guess) + "?"
               : system ? "a table for one system is called `windows`, `macos`, `linux` or `unix`"
                        : std::string());
      return;
    }
  }

  void require(std::string_view key) const {
    if (!has(key)) ctx.fail(table.source(), "missing required key " + name_of(key));
  }

  template <class T>
  std::optional<T> value(std::string_view key, std::string_view expected) const {
    const toml::node* node = table.get(key);
    if (!node) return std::nullopt;
    if (const toml::value<T>* typed = node->as<T>()) return typed->get();
    wrong_type(key, *node, expected);
    return std::nullopt;
  }
  std::optional<std::string> string(std::string_view key) const {
    return value<std::string>(key, "a string");
  }
  std::optional<bool> boolean(std::string_view key) const { return value<bool>(key, "a boolean"); }

  // A string that must say something.
  std::optional<std::string> text(std::string_view key) const {
    auto found = string(key);
    if (found && found->empty()) {
      ctx.fail(at(key), name_of(key) + " must not be empty");
      return std::nullopt;
    }
    return found;
  }

  // The URL of a source: text without a user name or a password, which would be committed and
  // written to mud.lock (manifest.md, "Credentials").
  std::optional<std::string> url(std::string_view key) const {
    auto found = text(key);
    if (found && has_credentials(*found)) {
      ctx.fail(at(key), name_of(key) + " holds a user name or a password", credentials_help);
      return std::nullopt;
    }
    return found;
  }

  std::optional<std::string> name(std::string_view key) const {
    auto found = string(key);
    if (found && !valid_name(*found)) {
      ctx.fail(at(key), name_of(key) + " is not a valid name: " + ticked(*found),
               "a name starts with a lower-case letter and continues with lower-case letters, "
               "digits, `_` or `-`, up to 64 characters");
      return std::nullopt;
    }
    return found;
  }

  std::optional<std::string> program_name(std::string_view key) const {
    auto found = string(key);
    if (found && !valid_program_name(*found)) {
      ctx.fail(at(key), name_of(key) + " is not a valid name: " + ticked(*found),
               "a name starts with a letter and continues with letters, digits, `_` or `-`, up to 64 "
               "characters");
      return std::nullopt;
    }
    return found;
  }

  // A language standard: an integer out of a fixed list.
  std::optional<int> standard(std::string_view key, std::span<const int> allowed) const {
    const auto found = value<std::int64_t>(key, "an integer");
    if (!found) return std::nullopt;
    std::string list;
    for (int candidate : allowed) {
      if (*found == candidate) return candidate;
      list += (list.empty() ? "" : ", ") + std::to_string(candidate);
    }
    ctx.fail(at(key),
             name_of(key) + " must be one of " + list + ", found " + std::to_string(*found));
    return std::nullopt;
  }

  // A string out of a fixed list, mapped to its enumerator.
  template <class T>
  std::optional<T> choice(std::string_view key,
                          std::initializer_list<std::pair<std::string_view, T>> choices) const {
    const auto found = string(key);
    if (!found) return std::nullopt;
    std::string list;
    for (const auto& [spelling, result] : choices) {
      if (*found == spelling) return result;
      list += (list.empty() ? "\"" : ", \"") + std::string(spelling) + "\"";
    }
    ctx.fail(at(key), name_of(key) + " must be one of " + list + ", found \"" + *found + "\"");
    return std::nullopt;
  }

  void check_path(std::string_view key, const Region& where, std::string& path_text) const {
    const std::string original = path_text;
    if (original.find("$<") != std::string::npos) {
      // CMake expands it even when the `$` is escaped, so no path may carry it.
      ctx.fail(where, name_of(key) + " contains `$<`, which CMake would read as a generator " +
                          "expression: " + ticked(original));
      return;
    }
    const std::string problem = normalize_path(path_text);
    if (problem.empty()) return;
    ctx.fail(where,
             name_of(key) + " " + problem + (original.empty() ? "" : ": " + ticked(original)));
  }

  std::optional<std::string> file_path(std::string_view key) const {
    auto found = string(key);
    if (found) check_path(key, at(key), *found);
    return found;
  }

  // The array of strings at `key`. `each(region, element)` may check or rewrite an element.
  template <class Each>
  std::optional<std::vector<std::string>> strings(std::string_view key, Each each) const {
    const toml::node* node = table.get(key);
    if (!node) return std::nullopt;
    const toml::array* array = node->as_array();
    if (!array) {
      wrong_type(key, *node, "an array of strings");
      return std::nullopt;
    }
    std::vector<std::string> out;
    for (const toml::node& element : *array) {
      const toml::value<std::string>* item = element.as_string();
      if (!item) {
        wrong_type(key, element, "an array of strings");
        return std::nullopt;
      }
      out.push_back(item->get());
      each(element.source(), out.back());
    }
    return out;
  }
  std::optional<std::vector<std::string>> strings(std::string_view key) const {
    return strings(key, [](const Region&, std::string&) {});
  }
  // `submodules`: `true`, or an array of submodule paths (sorted, without duplicates).
  Submodules submodules(std::string_view key) const {
    Submodules out;
    const toml::node* node = table.get(key);
    if (node == nullptr) return out;
    if (const auto* flag = node->as_boolean()) {
      if (!flag->get()) {
        ctx.fail(node->source(), name_of(key) + " must be `true` or an array of paths",
                 "leave it out to fetch no submodules");
      }
      out.all = flag->get();
      return out;
    }
    if (!node->is_array()) {
      wrong_type(key, *node, "`true` or an array of strings");
      return out;
    }
    out.paths = strings(key, [&](const Region& where, std::string& item) {
                  if (const std::string problem = check_submodule_path(item); !problem.empty()) {
                    ctx.fail(where,
                             name_of(key) + " path " + problem + ": " + ticked(one_line(item)));
                  }
                }).value_or(std::vector<std::string>());
    std::sort(out.paths.begin(), out.paths.end());
    out.paths.erase(std::unique(out.paths.begin(), out.paths.end()), out.paths.end());
    return out;
  }
  std::optional<std::vector<std::string>> paths(std::string_view key) const {
    return strings(key,
                   [&](const Region& where, std::string& item) { check_path(key, where, item); });
  }
  // Patterns for source files. One that starts with `!` leaves files out.
  std::optional<std::vector<std::string>> patterns(std::string_view key) const {
    return strings(key, [&](const Region& where, std::string& item) {
      const bool leaves_out = item.starts_with('!');
      if (leaves_out) item.erase(0, 1);
      check_path(key, where, item);
      if (leaves_out) item.insert(0, 1, '!');
    });
  }
  // What is put beside a program: files and folders by their own names.
  std::vector<std::string> beside(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      if (is_pattern(item)) {
        ctx.fail(where, name_of(key) + " takes no pattern: " + ticked(item),
                 "name the folder, and all of it goes beside the program");
        return;
      }
      check_path(key, where, item);
      if (item == ".") {
        ctx.fail(where, name_of(key) + " names the whole project", "name the folders and files in it");
      }
    });
    return found.value_or(std::vector<std::string>{});
  }
  // The words of a command, which CMake writes into a test's.
  std::vector<std::string> words(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      if (item.find("$<") != std::string::npos) {
        ctx.fail(where, name_of(key) + " contains `$<`, which CMake would read as a generator " +
                            "expression: " + ticked(one_line(item)));
      } else if (item.find_first_of("\r\n") != std::string::npos) {
        ctx.fail(where, name_of(key) + " has a line break in " + ticked(one_line(item)));
      }
    });
    return found.value_or(std::vector<std::string>{});
  }
  std::vector<std::string> defines(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      if (!valid_define(item)) {
        ctx.fail(where, name_of(key) + " has an invalid definition: " + ticked(item),
                 "write NAME or NAME=VALUE, where NAME is made of letters, digits and `_`");
      } else if (const std::string_view problem = define_problem(item); !problem.empty()) {
        ctx.fail(where, name_of(key) + " has a definition that " + std::string(problem) + ": " +
                            ticked(one_line(item)));
      }
    });
    return found.value_or(std::vector<std::string>{});
  }

  // System libraries.
  std::vector<std::string> links(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      if (const std::string_view problem = link_problem(item); !problem.empty()) {
        ctx.fail(where, name_of(key) + ": " + ticked(one_line(item)) + " " + std::string(problem),
                 std::string(link_help));
      }
    });
    return found.value_or(std::vector<std::string>{});
  }

  // Compiler flags, each one argument.
  std::vector<std::string> flags(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      const std::string shown = name_of(key) + ": " + ticked(one_line(item));
      if (item.empty() || item.find_first_of("\r\n") != std::string::npos ||
          item.find("$<") != std::string::npos) {
        ctx.fail(where, shown + " is not a flag", "write each flag as the compiler takes it");
      } else if (const std::string help = flag_help(item); !help.empty()) {
        ctx.fail(where, shown + " has a key of its own", help);
      }
    });
    return found.value_or(std::vector<std::string>{});
  }

  // `options = { KEY = value }`: CMake cache variables.
  std::map<std::string, OptionValue> options(std::string_view key) const {
    std::map<std::string, OptionValue> out;
    const auto entries = child(key);
    if (!entries) return out;
    for (auto&& [name, value] : entries->table) {
      if (!valid_option_name(name.str())) {
        ctx.fail(name.source(),
                 "invalid option name " + ticked(one_line(name.str())) + " in " + entries->header,
                 "an option name starts with a letter or `_` and continues with letters, digits, "
                 "`_`, `.` or `-`");
        continue;
      }
      if (is_reserved_cmake_option(name.str())) {
        ctx.fail(name.source(),
                 entries->name_of(name.str()) + " is reserved by " + std::string(names::tool) +
                     " and cannot be set",
                 std::string(names::tool) +
                     " sets this variable itself when configuring the project");
        continue;
      }
      if (const auto* text_value = value.as_string()) {
        out.emplace(name.str(), text_value->get());
      } else if (const auto* flag = value.as_boolean()) {
        out.emplace(name.str(), flag->get());
      } else if (const auto* number = value.as_integer()) {
        out.emplace(name.str(), number->get());
      } else {
        entries->wrong_type(name.str(), value, "a string, a boolean or an integer");
      }
    }
    return out;
  }

  enum class ReservedCheck { dep_option, find_variable };

  // `options` or `find-variables` of a dependency: CMake values stored as text.
  // With `unset`, a value may also be `{ unset = true }`, whose name goes there.
  std::map<std::string, std::string> text_options(std::string_view key, ReservedCheck reserved,
                                                  std::string_view noun,
                                                  std::set<std::string>* unset = nullptr) const {
    std::map<std::string, std::string> out;
    const auto entries = child(key);
    if (!entries) return out;
    for (auto&& [name, value] : entries->table) {
      if (!valid_option_name(name.str())) {
        const std::string article = noun == "option" ? "an option" : "a variable";
        ctx.fail(name.source(),
                 "invalid " + std::string(noun) + " name " + ticked(one_line(name.str())) +
                     " in " + entries->header,
                 article + " name starts with a letter or `_` and continues with letters, digits, "
                           "`_`, `.` or `-`");
        continue;
      }
      if (reserved == ReservedCheck::dep_option && is_reserved_option(name.str())) {
        const bool is_fetch = name.str().starts_with("FETCHCONTENT_SOURCE_DIR_");
        ctx.fail(name.source(),
                 entries->name_of(name.str()) + " is reserved by " + std::string(names::tool) +
                     " and cannot be set",
                 is_fetch ? "use `vendor` to supply a FetchContent source"
                          : std::string(names::tool) +
                                " sets this variable itself when configuring dependencies");
        continue;
      }
      if (reserved == ReservedCheck::find_variable && is_reserved_find_variable(name.str())) {
        ctx.fail(name.source(),
                 entries->name_of(name.str()) + " is reserved by " + std::string(names::tool) +
                     " and cannot be set",
                 std::string(names::tool) +
                     " controls search restrictions and hook variables itself");
        continue;
      }
      if (const auto* text_value = value.as_string()) {
        out.emplace(name.str(), text_value->get());
      } else if (const auto* flag = value.as_boolean()) {
        out.emplace(name.str(), flag->get() ? "ON" : "OFF");
      } else if (const auto* number = value.as_integer()) {
        out.emplace(name.str(), std::to_string(number->get()));
      } else if (unset != nullptr && is_unset(value)) {
        unset->insert(std::string(name.str()));
      } else {
        entries->wrong_type(name.str(), value,
                            unset != nullptr
                                ? "a string, a boolean, an integer or `{ unset = true }`"
                                : "a string, a boolean or an integer");
      }
    }
    return out;
  }

  // The table at `key`.
  std::optional<Section> child(std::string_view key) const {
    const toml::node* node = table.get(key);
    if (!node) return std::nullopt;
    const toml::table* found = node->as_table();
    if (!found) {
      wrong_type(key, *node, "a table");
      return std::nullopt;
    }
    std::string child_path = path.empty() ? std::string(key) : path + "." + std::string(key);
    std::string child_header = "[" + child_path + "]";
    return Section{ctx, *found, std::move(child_path), std::move(child_header)};
  }
};

void read_package(const Section& package, Manifest& manifest) {
  package.check_keys(
      {"name", "version", "cpp", "c", "description", "license", "authors", "repository"});
  package.require("name");
  package.require("version");
  if (auto name = package.name("name")) manifest.name = *name;
  if (auto version = package.string("version")) {
    if (valid_version(*version)) {
      manifest.version = *version;
    } else {
      package.ctx.fail(package.at("version"),
                       package.name_of("version") + " is not a valid version: " + ticked(*version),
                       "write MAJOR.MINOR.PATCH, such as 0.1.0 or 1.2.3-beta.1");
    }
  }
  if (auto cpp = package.standard("cpp", cpp_standards)) {
    manifest.cpp = *cpp;
    manifest.cpp_set = true;
  }
  manifest.c = package.standard("c", c_standards);
  // Not used by the build, but still checked for type.
  package.string("description");
  package.string("license");
  package.strings("authors");
  package.string("repository");
}

// The lists that a table of the project's own code has and its tables for one system add to: [build]
// has `flags`, the others `sources`, and [[bin]] `files`.
struct CodeLists {
  std::vector<std::string>* defines;
  std::vector<std::string>* links;
  std::vector<std::string>* flags = nullptr;
  std::vector<SystemSources>* system_sources = nullptr;
  std::vector<std::string>* files = nullptr;
  std::vector<std::string>* other_files = nullptr; // what the tables for other systems say of them
};

// `defines`, `links` and `flags` of `table`, and with them what [<table>.windows], .macos, .linux and
// .unix say, for the system built for. Those of every system are checked, and their `sources` kept.
void read_code(const Section& table, const CodeLists& lists) {
  const auto read = [&](const Section& from, bool here) {
    const auto add = [&](std::vector<std::string>* to, const std::vector<std::string>& found) {
      if (here) to->insert(to->end(), found.begin(), found.end());
    };
    add(lists.defines, from.defines("defines"));
    add(lists.links, from.links("links"));
    if (lists.flags != nullptr) add(lists.flags, from.flags("flags"));
    if (lists.files != nullptr) {
      const std::vector<std::string> files = from.beside("files");
      std::vector<std::string>* to = here ? lists.files : lists.other_files;
      to->insert(to->end(), files.begin(), files.end());
    }
  };
  read(table, true);
  // `unix` first, so that a flag of the system itself has the last word.
  for (const std::string_view system : {"unix", "windows", "macos", "linux"}) {
    const auto own = table.child(system);
    if (!own) continue;
    if (lists.flags != nullptr) {
      own->check_keys({"defines", "links", "flags"});
    } else if (lists.files != nullptr) {
      own->check_keys({"sources", "defines", "links", "files"});
    } else {
      own->check_keys({"sources", "defines", "links"});
    }
    read(*own, means_system(system, table.ctx.system));
    if (lists.system_sources != nullptr) {
      if (auto sources = own->patterns("sources")) {
        lists.system_sources->push_back({std::string(system), std::move(*sources)});
      }
    }
  }
}

void read_build(const Section& build, Manifest& manifest) {
  build.check_keys({"defines", "links", "flags", "warnings", "warnings-as-errors", "msvc-runtime",
                    "debug-dependencies", "windows", "macos", "linux", "unix"});
  read_code(build, {&manifest.defines, &manifest.links, &manifest.flags});
  const auto warnings = build.choice<Warnings>(
      "warnings",
      {{"none", Warnings::none}, {"default", Warnings::standard}, {"all", Warnings::all}});
  if (warnings) manifest.warnings = *warnings;
  if (auto strict = build.boolean("warnings-as-errors")) manifest.warnings_as_errors = *strict;
  if (auto runtime = build.choice<bool>("msvc-runtime", {{"dll", false}, {"static", true}})) {
    manifest.msvc_static_runtime = *runtime;
  }
  if (auto debug = build.boolean("debug-dependencies")) manifest.debug_dependencies = *debug;
}

LibSpec read_lib(const Section& lib) {
  lib.check_keys({"type", "sources", "include", "private-include", "defines", "links", "windows",
                  "macos", "linux", "unix"});
  LibSpec spec;
  spec.type = lib.choice<LibType>("type", {{"static", LibType::static_lib},
                                           {"shared", LibType::shared_lib},
                                           {"header-only", LibType::header_only}});
  spec.sources = lib.patterns("sources");
  spec.include = lib.paths("include");
  spec.private_include = lib.paths("private-include").value_or(std::vector<std::string>{});
  read_code(lib, {&spec.defines, &spec.links, nullptr, &spec.system_sources});
  return spec;
}

// What only a [[test]] has: how it is run, and that a command may be the whole test.
void read_test(const Section& test, ExeSpec& spec) {
  spec.args = test.words("args");
  if (auto folder = test.file_path("folder")) spec.folder = *folder == "." ? "" : *folder;
  if (!test.has("script")) return;
  spec.script = test.words("script");
  if (spec.script.empty() || spec.script.front().empty()) {
    test.ctx.fail(test.at("script"), test.name_of("script") + " names no program",
                  "write the command word by word: script = [\"python3\", \"tests/check.py\"]");
  }
  for (const std::string_view key :
       {"main", "sources", "include", "defines", "links", "args", "windows", "macos", "linux", "unix"}) {
    if (!test.has(key)) continue;
    test.ctx.fail(test.at(key), test.name_of(key) + " does not go with " + test.name_of("script"),
                  key == "args" ? "put them into `script`, after the program"
                                : "a script is a command, and nothing is compiled for it");
  }
}

// [[bin]] or [[test]].
std::vector<ExeSpec> read_exes(const Section& top, std::string_view key) {
  std::vector<ExeSpec> specs;
  const toml::node* node = top.table.get(key);
  if (!node) return specs;
  const std::string header = "[[" + std::string(key) + "]]";
  if (node->is_array() && node->as_array()->empty()) {
    // An array of tables has at least one: an empty one is a mistake, not a way to say "none".
    const std::string noun = key == "bin" ? "executable" : "test";
    top.ctx.fail(node->source(),
                 top.name_of(key) + " must be an array of tables, found an empty array",
                 "write each " + noun + " as a " + header + " table, or leave " +
                     top.name_of(key) + " out");
    return specs;
  }
  if (!node->is_array_of_tables()) {
    // `[bin.macos]` with no [[bin]] above it.
    const toml::table* table = node->as_table();
    const auto of_system = [](const auto& entry) {
      return std::ranges::find(system_words, entry.first.str()) != std::ranges::end(system_words);
    };
    const bool alone = table != nullptr && !table->empty() && std::all_of(table->begin(), table->end(), of_system);
    top.wrong_type(key, *node, "an array of tables",
                   alone ? "[" + std::string(key) + "." + std::string(table->begin()->first.str()) +
                               "] adds to the " + header + " above it: write that one first"
                         : "write it as " + header);
    return specs;
  }
  for (const toml::node& element : *node->as_array()) {
    const Section exe{top.ctx, *element.as_table(), std::string(key), header};
    ExeSpec spec;
    if (key == "test") {
      exe.check_keys({"name", "main", "sources", "include", "defines", "links", "windows", "macos",
                      "linux", "unix", "args", "folder", "script"});
      read_test(exe, spec);
    } else {
      exe.check_keys({"name", "main", "sources", "include", "defines", "links", "files", "gui",
                      "windows", "macos", "linux", "unix"});
      if (auto gui = exe.boolean("gui")) spec.gui = *gui;
    }
    if (auto main = exe.file_path("main")) spec.main = *main;
    if (!is_pattern(spec.main)) {
      exe.require("name");
      if (spec.script.empty()) exe.require("main");
    } else if (exe.has("name")) {
      exe.ctx.fail(exe.at("name"), exe.name_of("name") + " does not go with a pattern in `main`",
                   "remove it: each file that " + ticked(spec.main) + " matches is named after itself");
    }
    if (auto name = exe.program_name("name")) spec.name = *name;
    if (auto sources = exe.patterns("sources")) spec.sources = *sources;
    if (auto include = exe.paths("include")) spec.include = *include;
    CodeLists lists{&spec.defines, &spec.links, nullptr, &spec.system_sources};
    if (key == "bin") {
      lists.files = &spec.files;
      lists.other_files = &spec.other_files;
    }
    read_code(exe, lists);
    specs.push_back(std::move(spec));
  }
  return specs;
}

void check_dependency_version(Context& ctx, const Region& where, const std::string& key_name,
                              std::string_view text, std::string& out) {
  if (text == "*") {
    out.clear();
  } else if (is_library_version(text)) {
    out = std::string(text);
  } else {
    ctx.fail(where, key_name + " is not a valid version: " + ticked(one_line(text)),
             "write one to four numbers separated by dots (such as \"12\" or \"1.3.2\"), or "
             "\"*\" for any");
  }
}

std::string check_hex(const Section& spec, std::string_view key, std::size_t length) {
  const auto value = spec.text(key);
  if (!value) return {};
  if (!is_hex(*value, length)) {
    spec.ctx.fail(spec.at(key),
                  spec.name_of(key) + " must be " + std::to_string(length) +
                      " hexadecimal characters: " + ticked(one_line(*value)));
    return {};
  }
  return ascii_lower(*value);
}

std::map<std::string, Pin> read_vendor(const Section& spec) {
  std::map<std::string, Pin> out;
  const auto vendor = spec.child("vendor");
  if (!vendor) return out;
  Context& ctx = spec.ctx;
  for (auto&& [key, value] : vendor->table) {
    const std::string_view raw_name = key.str();
    if (!valid_vendor_name(raw_name)) {
      ctx.fail(key.source(),
               "invalid vendor name " + ticked(one_line(raw_name)) + " in " + vendor->header,
               "a vendor name starts with a lower-case letter or a digit and continues with "
               "lower-case letters, digits, `_`, `.`, `+` or `-`");
      continue;
    }
    const auto found = vendor->child(raw_name);
    if (!found) continue;
    const Section& vspec = *found;
    vspec.check_keys({"git", "rev", "url", "sha256"});

    const bool has_git = vspec.has("git");
    const bool has_url = vspec.has("url");
    if (has_git + has_url != 1) {
      ctx.fail(value.source(),
               vendor->name_of(raw_name) + " needs exactly one of `git` or `url`");
      continue;
    }
    Pin pin;
    if (has_git) {
      if (vspec.has("sha256")) {
        ctx.fail(vspec.at("sha256"), vspec.name_of("sha256") + " needs a `url` source");
      }
      const auto git = vspec.url("git");
      if (!vspec.has("rev")) {
        ctx.fail(value.source(),
                 vendor->name_of(raw_name) + " has a `git` source, which requires `rev`");
      }
      const std::string rev = check_hex(vspec, "rev", 40);
      pin.kind = Pin::Kind::git;
      pin.url = git.value_or("");
      pin.ref_kind = "rev";
      pin.ref = rev;
      pin.commit = rev;
    } else {
      if (vspec.has("rev")) {
        ctx.fail(vspec.at("rev"), vspec.name_of("rev") + " needs a `git` source");
      }
      const auto url = vspec.url("url");
      if (!vspec.has("sha256")) {
        ctx.fail(value.source(),
                 vendor->name_of(raw_name) + " has a `url` source, which requires `sha256`");
      }
      pin.kind = Pin::Kind::url;
      pin.url = url.value_or("");
      pin.sha256 = check_hex(vspec, "sha256", 64);
    }
    out.emplace(raw_name, std::move(pin));
  }
  return out;
}

// `targets`, `find` and `components` of an entry; empty when not set.
std::vector<std::string> read_targets(const Section& spec) {
  return spec.strings("targets", [&](const Region& where, std::string& item) {
    if (item.empty()) {
      spec.ctx.fail(where, spec.name_of("targets") + " must not contain an empty name");
    } else if (item.find("$<") != std::string::npos) {
      spec.ctx.fail(where,
               spec.name_of("targets") +
                   " contains `$<`, which CMake would read as a generator expression: " +
                   ticked(one_line(item)));
    } else if (!valid_cmake_target_name(item)) {
      spec.ctx.fail(where,
               spec.name_of("targets") + " has an invalid target name: " + ticked(one_line(item)),
               "a target name starts with a letter, digit or `_` and continues with letters, "
               "digits, `_`, `.`, `+`, `-` or `::`");
    }
  })
      .value_or(std::vector<std::string>());
}

std::vector<std::string> read_find(const Section& spec) {
  return spec.strings("find", [&](const Region& where, std::string& item) {
    if (item.empty()) {
      spec.ctx.fail(where, spec.name_of("find") + " must not contain an empty name");
    } else if (!valid_cmake_package_name(item)) {
      spec.ctx.fail(where,
               spec.name_of("find") + " has an invalid CMake package name: " +
                   ticked(one_line(item)),
               "a CMake package name starts with a letter, digit or `_` and continues with "
               "letters, digits, `_`, `.`, `+` or `-`");
    }
  })
      .value_or(std::vector<std::string>());
}

std::vector<std::string> read_components(const Section& spec) {
  return spec.strings("components", [&](const Region& where, std::string& item) {
    if (!valid_cmake_package_name(item)) {
      spec.ctx.fail(where,
               spec.name_of("components") + " has an invalid component name: " +
                   ticked(one_line(item)),
               "a component name starts with a letter, digit or `_` and continues with "
               "letters, digits, `_`, `.`, `+` or `-`");
    }
  })
      .value_or(std::vector<std::string>());
}

// The settings of a dependency entry `spec`: its own keys (`top` null), or those of its
// `[linux]`, `[macos]` or `[windows]` table, where `top` is the entry's own settings and `find`
// is refused.
Settings read_dep_settings(const Section& parent, const Section& spec, const Dependency& dep,
                           bool has_git, bool has_url, const Settings* top,
                           std::string_view system = {}) {
  Context& ctx = parent.ctx;
  Settings settings;
  if (top != nullptr) {
    for (const std::string_view key : {"profiles", "systems"}) {
      if (!spec.has(key)) continue;
      ctx.fail(spec.at(key), "unknown key " + spec.name_of(key) + " in " + spec.header,
               ticked(key) + " is said once for all systems: write it in the entry of " +
                   ticked(dep.name) + " itself");
    }
    for (auto&& [key, value] : spec.table) {
      (void)value;
      if (const std::string help = system_table_refusal(key.str()); !help.empty()) {
        ctx.fail(key.source(), "unknown key " + spec.name_of(key.str()) + " in " + spec.header,
                 help);
      }
    }
    spec.check_keys({"options", "targets", "cpp", "subdir", "module-only", "components",
                     "aliases", "find-variables", "vendor", "build", "deps", "sources", "commands",
                     "submodules", "trim"},
                    {"features", "default-features"});
  }
  settings.options =
      spec.text_options("options", Section::ReservedCheck::dep_option, "option",
                        &settings.unset_options);
  settings.targets = read_targets(spec);
  settings.cpp = spec.standard("cpp", cpp_standards);

  if (auto subdir = spec.string("subdir")) {
    if (const std::string problem = check_subdir(*subdir); !problem.empty()) {
      ctx.fail(spec.at("subdir"),
               spec.name_of("subdir") + " " + problem + ": " + ticked(one_line(*subdir)));
    } else {
      settings.subdir = std::move(*subdir);
    }
  }

  settings.find = read_find(spec);
  settings.components = read_components(spec);

  const auto module_only =
      spec.strings("module-only", [&](const Region& where, std::string& item) {
        if (item.empty()) {
          ctx.fail(where, spec.name_of("module-only") + " must not contain an empty name");
          return;
        }
        if (!valid_cmake_package_name(item)) {
          ctx.fail(where,
                   spec.name_of("module-only") + " has an invalid CMake package name: " +
                       ticked(one_line(item)),
                   "a CMake package name starts with a letter, digit or `_` and continues with "
                   "letters, digits, `_`, `.`, `+` or `-`");
          return;
        }
        // An entry with no source of its own and no `find` overrides an index entry whose
        // `find` list is merged later; membership is checked after that merge.
        const std::vector<std::string>& find_names = top != nullptr ? top->find : settings.find;
        if (!has_git && !has_url && find_names.empty()) {
          return;
        }
        const std::string lower = ascii_lower(item);
        const bool in_find =
            std::any_of(find_names.begin(), find_names.end(),
                        [&](const std::string& f) { return ascii_lower(f) == lower; });
        if (lower != ascii_lower(dep.name) && !in_find) {
          ctx.fail(where,
                   spec.name_of("module-only") + " names " + ticked(one_line(item)) +
                       ", which is not " + ticked(dep.name) + " or in `find`",
                   "add " + ticked(one_line(item)) + " to `find`, or remove it from `module-only`");
        }
      });
  if (module_only) settings.module_only = *module_only;

  if (const auto aliases = spec.child("aliases")) {
    for (auto&& [alias_key, alias_val] : aliases->table) {
      const std::string_view alias = alias_key.str();
      if (alias.empty()) {
        ctx.fail(alias_key.source(), "alias name must not be empty in " + aliases->header);
        continue;
      }
      if (alias.find("$<") != std::string_view::npos) {
        ctx.fail(alias_key.source(),
                 aliases->name_of(one_line(alias)) +
                     " contains `$<`, which CMake would read as a generator expression");
        continue;
      }
      if (!valid_cmake_target_name(alias)) {
        ctx.fail(alias_key.source(),
                 "invalid alias name " + ticked(one_line(alias)) + " in " + aliases->header,
                 "an alias name starts with a letter, digit or `_` and continues with letters, "
                 "digits, `_`, `.`, `+`, `-` or `::`");
        continue;
      }
      const auto* target_str = alias_val.as_string();
      if (!target_str) {
        aliases->wrong_type(alias, alias_val, "a string");
        continue;
      }
      if (target_str->get().empty()) {
        ctx.fail(alias_val.source(), aliases->name_of(alias) + " must not be empty");
        continue;
      }
      if (target_str->get().find("$<") != std::string::npos) {
        ctx.fail(alias_val.source(),
                 aliases->name_of(alias) +
                     " contains `$<`, which CMake would read as a generator expression: " +
                     ticked(one_line(target_str->get())));
        continue;
      }
      if (!valid_cmake_target_name(target_str->get())) {
        ctx.fail(alias_val.source(),
                 aliases->name_of(alias) + " has an invalid target name: " +
                     ticked(one_line(target_str->get())),
                 "a target name starts with a letter, digit or `_` and continues with letters, "
                 "digits, `_`, `.`, `+`, `-` or `::`");
        continue;
      }
      settings.aliases.emplace(alias, target_str->get());
    }
  }

  settings.find_variables =
      spec.text_options("find-variables", Section::ReservedCheck::find_variable, "variable");
  settings.vendor = read_vendor(spec);
  settings.submodules = spec.submodules("submodules");
  settings.trim = spec.boolean("trim");
  if (auto problem = read_build_settings(spec.table, settings, system)) {
    ctx.fail(problem->where, parent.name_of(dep.name) + ": " + problem->message, problem->help);
  }
  return settings;
}

// `profiles` or `systems` of a dependency: those of `known` it names, in that order. `noun` is one.
std::vector<std::string> read_limit(const Section& parent, const Section& spec,
                                    std::string_view dependency, std::string_view key,
                                    std::string_view noun,
                                    std::span<const std::string_view> known) {
  std::vector<std::string> named;
  if (parent.path == "overrides" && spec.has(key)) {
    spec.ctx.fail(spec.at(key), spec.name_of(key) + " has no meaning in [overrides]",
                  "an override adds no dependency: write " + ticked(key) +
                      " in the entry of the dependency that needs " + ticked(dependency));
    return named;
  }
  std::string all;
  for (const std::string_view name : known) {
    all += (all.empty() ? "" : ", ") + std::string(name);
  }
  const auto written = spec.strings(key, [&](const Region& where, std::string& item) {
    if (std::ranges::find(known, item) == known.end()) {
      spec.ctx.fail(where, spec.name_of(key) + " names a " + std::string(noun) +
                               " that does not exist: " + ticked(one_line(item)),
                    "the " + std::string(key) + " are: " + all);
    }
  });
  if (!written) return named;
  if (written->empty()) {
    spec.ctx.fail(spec.at(key), spec.name_of(key) + " is empty",
                  "name the " + std::string(key) + " that have " + ticked(dependency) + " (" + all +
                      "), or remove " + ticked(key) + " to have it in all");
  }
  for (const std::string_view name : known) {
    if (std::ranges::find(*written, name) != written->end()) named.emplace_back(name);
  }
  return named;
}

// Which builds have a dependency (manifest.md, "Dependencies of some profiles" and "... of some
// systems"). A list that leaves nothing out is as none.
Limits read_limits(const Section& parent, const Section& spec, std::string_view dependency) {
  Limits only;
  only.profiles = read_limit(parent, spec, dependency, "profiles", "profile", names::profiles);
  if (only.profiles.size() == std::size(names::profiles)) only.profiles.clear();
  only.systems = read_limit(parent, spec, dependency, "systems", "system", system_words);
  if (has_system(only, "windows") && has_system(only, "unix")) only.systems.clear();
  return only;
}

Dependency read_dependency(const Section& parent, const toml::key& key, const toml::node& value) {
  Context& ctx = parent.ctx;
  Dependency dep;
  dep.name = key.str();
  if (!is_package_name(dep.name)) {
    ctx.fail(key.source(), "invalid dependency name " + ticked(dep.name) + " in " + parent.header,
             "a dependency name starts with a lower-case letter or a digit and continues with "
             "lower-case letters, digits, `_`, `.`, `+` or `-`");
    return dep;
  }
  if (const auto* version = value.as_string()) {
    check_dependency_version(ctx, value.source(), parent.name_of(dep.name), version->get(),
                             dep.version);
    return dep;
  }
  if (!value.is_table()) {
    parent.wrong_type(dep.name, value, "a string or a table",
                      value.is_number() ? "write the version in quotes, as in " + dep.name + " = \"12.2.1\""
                      : value.is_array() || value.is_boolean()
                          ? "a key belongs to the table that it is written under: is " + ticked(dep.name) +
                                " one of a table further up?"
                          : "");
    return dep;
  }
  const auto found = parent.child(dep.name);
  if (!found) return dep;
  const Section& spec = *found;
  spec.check_keys({"git", "tag", "rev", "branch", "url", "sha256", "version", "options", "targets",
                   "cpp", "subdir", "find", "module-only", "components", "aliases",
                   "find-variables", "vendor",
                   "build", "deps", "sources", "commands", "submodules", "trim", "path", "linux",
                   "macos", "windows", "unix", "profiles", "systems"},
                  {"features", "default-features"});
  dep.only = read_limits(parent, spec, dep.name);

  const bool has_git = spec.has("git");
  const bool has_url = spec.has("url");
  const bool has_path = spec.has("path");
  if (has_git + has_url + has_path > 1) {
    ctx.fail(value.source(),
             parent.name_of(dep.name) +
                 " takes only one of `git`, `url`, `path` and `from-machine`");
    return dep;
  }

  if (spec.has("version")) {
    if (has_git || has_url || has_path) {
      ctx.fail(spec.at("version"),
               spec.name_of("version") + " cannot be used with `" +
                   std::string(has_git ? "git" : has_url ? "url" : "path") + "`");
    } else if (const auto version = spec.string("version")) {
      check_dependency_version(ctx, spec.at("version"), spec.name_of("version"), *version,
                               dep.version);
    }
  }

  const Keys refs = {"tag", "rev", "branch"};
  if (has_git) {
    const auto git = spec.url("git");
    if (spec.has("tag") + spec.has("rev") + spec.has("branch") > 1) {
      ctx.fail(value.source(),
               parent.name_of(dep.name) + " takes at most one of `tag`, `rev` or `branch`");
    }
    const auto tag = spec.text("tag");
    const std::string rev = check_hex(spec, "rev", 40);
    const auto branch = spec.text("branch");
    if (git) dep.source = GitSource{*git, tag.value_or(""), rev, branch.value_or("")};
  } else {
    for (std::string_view ref : refs) {
      if (spec.has(ref)) ctx.fail(spec.at(ref), spec.name_of(ref) + " needs a `git` source");
    }
  }
  if (has_url) {
    const auto url = spec.url("url");
    if (!spec.has("sha256")) {
      ctx.fail(value.source(),
               parent.name_of(dep.name) + " has a `url` source, which requires `sha256`");
    }
    const std::string sha256 = check_hex(spec, "sha256", 64);
    if (url) dep.source = UrlSource{*url, sha256};
  } else if (spec.has("sha256")) {
    ctx.fail(spec.at("sha256"), spec.name_of("sha256") + " needs a `url` source");
  }
  if (has_path) {
    // Relative to the manifest's folder, and free to leave it (manifest.md, "path").
    if (const auto path = spec.text("path")) {
      if (path->find('\\') != std::string::npos) {
        ctx.fail(spec.at("path"), spec.name_of("path") + " must use `/` as the separator: " +
                                      ticked(one_line(*path)));
      } else if (path->find("$<") != std::string::npos) {
        ctx.fail(spec.at("path"),
                 spec.name_of("path") +
                     " contains `$<`, which CMake would read as a generator expression: " +
                     ticked(one_line(*path)));
      } else if (path->starts_with("$env{")) {
        ctx.fail(spec.at("path"),
                 spec.name_of("path") + " may start with `$env{NAME}` for a prebuilt library only: " +
                     ticked(one_line(*path)),
                 "name the files of a prebuilt library in `libs`; one that mud builds needs the "
                 "folder itself, a git repository or an archive");
      } else {
        dep.source = PathSource{*path};
      }
    }
  }

  dep.settings = read_dep_settings(parent, spec, dep, has_git, has_url, nullptr);
  std::map<std::string, Settings> systems;
  for (const std::string_view name : system_words) {
    if (const auto table = spec.child(name)) {
      systems[std::string(name)] =
          read_dep_settings(parent, *table, dep, has_git, has_url, &dep.settings, name);
    }
  }
  if (!dep.settings.submodules.empty() && has_url) {
    ctx.fail(spec.at("submodules"), spec.name_of("submodules") + " needs a `git` source");
  }
  if (ctx.error) return dep;
  // Complete only with `build`; otherwise the index's is laid under it and checked then.
  if (!dep.settings.build.empty()) {
    if (const std::string wrong = check_build_settings(dep.settings); !wrong.empty()) {
      ctx.fail(value.source(), parent.name_of(dep.name) + ": " + wrong,
               "see docs/contracts/backends.md");
    }
  }
  for (const std::string_view word : system_words) {
    const std::string system(word);
    // Of the two that may hold there, the one to name.
    const std::string name = systems.contains(system) || word == "windows" ? system : "unix";
    if (!systems.contains(name)) continue;
    const Settings on = settings_on_system(dep.settings, systems, system);
    if (!on.submodules.empty() && has_url) {
      ctx.fail(spec.at(name), spec.name_of(name + ".submodules") + " needs a `git` source");
    } else if (!on.build.empty()) {
      if (const std::string wrong = check_build_settings(on); !wrong.empty()) {
        ctx.fail(spec.at(name), parent.name_of(dep.name) + " on " + name + ": " + wrong,
                 "see docs/contracts/backends.md");
      }
    }
  }
  dep.settings = settings_on_system(dep.settings, systems, ctx.system);
  return dep;
}

// `cmake.toolchain`: a relative path inside the project, an absolute path, or `$env{NAME}`
// followed by nothing or by `/` and a path. Empty when it is valid, else what is wrong.
std::string toolchain_problem(std::string_view text) {
  if (text.empty()) return "must not be empty";
  if (text.find("$<") != std::string_view::npos) {
    return "contains `$<`, which CMake would read as a generator expression";
  }
  if (text.find('\\') != std::string_view::npos) return "must use `/`, not `\\`";
  if (text.starts_with("$env{")) {
    const std::size_t close = text.find('}');
    const std::string_view name =
        close == std::string_view::npos ? std::string_view() : text.substr(5, close - 5);
    const bool valid_name = !name.empty() && !is_digit(name[0]) &&
                            all_of(name, [](char c) { return is_alnum(c) || c == '_'; });
    if (!valid_name) return "must start `$env{NAME}` with a variable name";
    const std::string_view rest = text.substr(close + 1);
    if (!rest.empty() && rest[0] != '/') return "must continue `$env{NAME}` with `/`";
    return {};
  }
  if (text.find('$') != std::string_view::npos) {
    return "may use `$` only in a leading `$env{NAME}`";
  }
  const bool absolute = text[0] == '/' || (text.size() > 2 && is_alpha(text[0]) &&
                                           text[1] == ':' && text[2] == '/');
  if (absolute) return {};
  std::string path(text);
  return normalize_path(path);
}

// ------------------------------------------------------------ libraries mud does not build

// The keys that make an entry one of a library that mud does not build, but for `from-machine`.
constexpr std::string_view unbuilt_keys[] = {"pkg-config", "libs", "debug-libs", "include"};

// Whether the entry `table` is one: by its own keys, or those of one of its systems.
bool is_unbuilt(const toml::table& table) {
  const auto has = [](const toml::table& keys) {
    return std::ranges::any_of(unbuilt_keys,
                               [&](std::string_view key) { return keys.contains(key); });
  };
  return table.contains("from-machine") || has(table) ||
         std::ranges::any_of(system_words, [&](std::string_view system) {
           const toml::node* node = table.get(system);
           return node != nullptr && node->is_table() && has(*node->as_table());
         });
}

// What is wrong with `file` as one of `libs` beside a `path`, by its ending, or an empty string.
std::string library_file_problem(std::string_view file) {
  const std::string name = ascii_lower(file.substr(file.rfind('/') + 1));
  for (const std::string_view ending : {".a", ".so", ".dylib", ".tbd", ".lib", ".dll", ".framework"}) {
    if (name.ends_with(ending) && name.size() > ending.size()) return {};
  }
  const std::size_t so = name.find(".so.");
  if (so != std::string::npos && so > 0 &&
      all_of(std::string_view(name).substr(so + 4), [](char c) { return is_digit(c) || c == '.'; })) {
    return {};
  }
  return "is no library: " + ticked(one_line(file));
}

// `libs` or `debug-libs`: files relative to `path`, or names.
std::optional<std::vector<std::string>> read_libs(const Section& spec, std::string_view key,
                                                  bool files) {
  return spec.strings(key, [&](const Region& where, std::string& item) {
    if (!files) {
      if (item.find_first_of("/\\") != std::string::npos) {
        spec.ctx.fail(where, spec.name_of(key) + " names a file: " + ticked(one_line(item)),
                      "with `from-machine` it takes names, such as \"ws2_32\"; for files, give their "
                      "folder as `path` in place of `from-machine`");
      } else if (!valid_cmake_package_name(item)) {
        spec.ctx.fail(where, spec.name_of(key) + " has an invalid library name: " +
                                 ticked(one_line(item)),
                      "write the name without `-l`, such as \"ws2_32\" or \"Metal\"");
      }
      return;
    }
    const std::string written = item;
    std::string problem = item.find("$<") != std::string::npos
                              ? "contains `$<`, which CMake would read as a generator expression"
                              : normalize_path(item);
    if (problem.ends_with("the project")) {
      problem.replace(problem.size() - 11, 11, "`path`");
    }
    if (!problem.empty()) {
      spec.ctx.fail(where, spec.name_of(key) + " " + problem +
                               (written.empty() ? "" : ": " + ticked(one_line(written))));
    } else if (key != "include" && !(problem = library_file_problem(item)).empty()) {
      spec.ctx.fail(where, spec.name_of(key) + " " + problem,
                    "it takes .a, .so, .dylib, .tbd, .lib and .dll files and .framework folders");
    }
  });
}

// Lays the keys of `spec`, the entry itself or the table of one of its systems, over `out`.
void read_unbuilt_keys(const Section& spec, bool of_system, Unbuilt& out) {
  Context& ctx = spec.ctx;
  const bool files = !out.path.empty();
  const auto refuse = [&](std::string_view key, std::string why, std::string help) {
    ctx.fail(spec.at(key), spec.name_of(key) + " " + std::move(why), std::move(help));
  };
  for (auto&& [key, value] : spec.table) {
    (void)value;
    const std::string_view name = key.str();
    const bool either = name == "libs";
    const bool of_files = name == "debug-libs" || name == "include";
    const bool of_machine = name == "pkg-config" || name == "components" || name == "targets" ||
                            (!of_system && (name == "find" || name == "find-variables"));
    if (either || (files ? of_files : of_machine)) continue;
    if (of_system && (name == "profiles" || name == "systems")) {
      refuse(name, "cannot be set for one system",
             ticked(name) + " is said once for all systems: write it in the entry itself");
    }
    if (!of_system && (name == "from-machine" || name == "path" || name == "profiles" ||
                       name == "systems" ||
                       std::ranges::find(system_words, name) != std::end(system_words))) {
      continue;
    }
    if (of_files || of_machine) {
      refuse(name, files ? "cannot be used with `path`" : "needs a `path`",
             files ? "a prebuilt library is the files that `libs` and `include` name"
                   : "it names files of a prebuilt library; one of the machine is found by its name");
    } else if (of_system && (name == "find" || name == "find-variables")) {
      refuse(name, "cannot be set for one system", "write it in the entry itself");
    } else {
      static constexpr Keys built = {"version", "git", "tag", "rev", "branch", "url", "sha256",
                                     "options", "cpp", "subdir", "module-only", "aliases", "vendor",
                                     "build", "deps", "sources", "commands", "submodules", "trim"};
      if (std::ranges::find(built, name) != built.end()) {
        refuse(name, std::string("says how ") + std::string(names::tool) +
                         " builds a library, and this one is not built",
               "remove it, or remove " +
                   std::string(files ? "`libs` and `include`" : "`from-machine`") + " to have " +
                   std::string(names::tool) + " build the library");
      }
    }
  }
  spec.check_keys({"from-machine", "path", "find", "find-variables", "components", "targets",
                   "pkg-config", "libs", "debug-libs", "include", "linux", "macos", "windows", "unix", "profiles",
                   "systems"},
                  {"features", "default-features"});
  if (ctx.error) return;

  int ways = 0;
  for (const std::string_view key : {"find", "pkg-config", "libs"}) ways += spec.has(key);
  if (ways > 1) {
    ctx.fail(spec.table.source(), spec.header + " takes only one of `find`, `pkg-config` and `libs`",
             "each says where the library is");
  }
  if (ways > 0) { // it takes the place of what the entry itself says
    out.find.clear();
    out.pkg_config.clear();
    out.libs.clear();
    if (spec.has("libs")) out.debug_libs.reset();
  }
  if (auto find = read_find(spec); !find.empty()) out.find = std::move(find);
  if (auto components = read_components(spec); !components.empty()) {
    out.components = std::move(components);
  }
  if (auto targets = read_targets(spec); !targets.empty()) out.targets = std::move(targets);
  if (spec.has("find-variables")) {
    out.find_variables =
        spec.text_options("find-variables", Section::ReservedCheck::find_variable, "variable");
  }
  if (auto modules = spec.strings("pkg-config", [&](const Region& where, std::string& item) {
        if (!valid_cmake_package_name(item)) {
          ctx.fail(where, spec.name_of("pkg-config") + " has an invalid module name: " +
                              ticked(one_line(item)),
                   "write the name `pkg-config --exists` takes, such as \"gtk4\"");
        }
      })) {
    out.pkg_config = std::move(*modules);
  }
  if (auto libs = read_libs(spec, "libs", files)) out.libs = std::move(*libs);
  if (auto libs = read_libs(spec, "debug-libs", files)) out.debug_libs = std::move(*libs);
  if (auto include = read_libs(spec, "include", true)) out.include = std::move(*include);
}

// The entry `key` of `parent`, for which is_unbuilt holds (manifest.md, "Libraries that `mud` does
// not build").
Unbuilt read_unbuilt(const Section& parent, const toml::key& key) {
  Context& ctx = parent.ctx;
  Unbuilt out;
  out.name = key.str();
  out.dev = parent.path == "dev-dependencies";
  const Section spec = *parent.child(out.name);
  if (!is_package_name(out.name)) {
    ctx.fail(key.source(), "invalid dependency name " + ticked(out.name) + " in " + parent.header,
             "a dependency name starts with a lower-case letter or a digit and continues with "
             "lower-case letters, digits, `_`, `.`, `+` or `-`");
    return out;
  }
  if (parent.path == "overrides") {
    ctx.fail(key.source(),
             ticked(out.name) + " in [overrides] is a library that " + std::string(names::tool) +
                 " does not build",
             "[overrides] says how a library that others need is built; what your own code uses "
             "goes into [dependencies]");
    return out;
  }
  const bool machine = spec.has("from-machine");
  if (machine) {
    if (const auto value = spec.boolean("from-machine"); value && !*value) {
      ctx.fail(spec.at("from-machine"), spec.name_of("from-machine") + " can only be `true`",
               "leave it out to have " + std::string(names::tool) + " build the library");
    }
  }
  int sources = 0;
  for (const std::string_view source : {"git", "url", "path", "from-machine"}) {
    sources += spec.has(source);
  }
  if (sources > 1) {
    ctx.fail(spec.table.source(), parent.name_of(out.name) +
                                      " takes only one of `git`, `url`, `path` and `from-machine`");
    return out;
  }
  if (spec.has("path")) {
    if (auto path = spec.text("path")) {
      std::string problem;
      if (path->starts_with("$env{")) {
        problem = toolchain_problem(*path);
      } else if (path->find('\\') != std::string::npos) {
        problem = "must use `/` as the separator";
      } else if (path->find("$<") != std::string::npos) {
        problem = "contains `$<`, which CMake would read as a generator expression";
      }
      if (!problem.empty()) {
        ctx.fail(spec.at("path"),
                 spec.name_of("path") + " " + problem + ": " + ticked(one_line(*path)));
      }
      out.path = std::move(*path);
    }
  } else if (!machine) {
    ctx.fail(spec.table.source(),
             parent.name_of(out.name) + " names a library that is built already, and not where it is",
             "give the folder of its files as `path`, or write `from-machine = true` for one that is "
             "installed on this machine");
  }
  out.only = read_limits(parent, spec, out.name);
  if (ctx.error) return out;
  read_unbuilt_keys(spec, false, out);

  // Each system's table is laid over what the entry itself says, and all of them are checked.
  const Unbuilt top = out;
  const auto placed = [](const Unbuilt& entry, const Section& written) {
    return !entry.find.empty() || !entry.pkg_config.empty() || !entry.libs.empty() ||
           written.has("libs");
  };
  const bool anywhere = placed(top, spec);
  std::vector<std::string> systems;
  bool here = false;
  Unbuilt unix = top; // what the others but Windows' are laid over
  for (const std::string_view system : {"unix", "linux", "macos", "windows"}) {
    const auto table = spec.child(system);
    if (!table) continue;
    Unbuilt on = system == "windows" ? top : unix;
    read_unbuilt_keys(*table, true, on);
    if (placed(on, *table) || table->has("include")) {
      systems.emplace_back(system);
      here = here || means_system(system, ctx.system);
    }
    if (means_system(system, ctx.system)) out = on;
    if (system == "unix") unix = std::move(on);
  }
  if (!anywhere && !systems.empty() && !here) out.only_on = std::move(systems);
  if (ctx.error || !out.only_on.empty()) return out;
  if (!out.path.empty() && out.libs.empty() && out.debug_libs) {
    ctx.fail(spec.table.source(), parent.name_of(out.name) + " has `debug-libs` and no `libs`",
             "`libs` are what `--release` links; without `debug-libs`, both builds do");
  }
  return out;
}

// [dependencies], [dev-dependencies] or [overrides], sorted by name. The libraries that mud does not
// build go into `unbuilt`.
std::vector<Dependency> read_dependencies(const Section& top, std::string_view key,
                                          std::vector<Unbuilt>& unbuilt) {
  std::vector<Dependency> deps;
  const auto section = top.child(key);
  if (!section) return deps;
  for (auto&& [name, value] : section->table) {
    if (value.is_table() && is_unbuilt(*value.as_table())) {
      unbuilt.push_back(read_unbuilt(*section, name));
    } else {
      deps.push_back(read_dependency(*section, name, value));
    }
  }
  std::sort(deps.begin(), deps.end(),
            [](const Dependency& a, const Dependency& b) { return a.name < b.name; });
  return deps;
}

// ^[A-Za-z0-9_][A-Za-z0-9_.+-]*$, optionally followed by one '*'.
bool valid_machine_pattern(std::string_view pattern) {
  if (pattern.ends_with('*')) pattern.remove_suffix(1);
  return valid_cmake_package_name(pattern);
}

// A CMake variable name, ending in '*' or not.
bool valid_variable_pattern(std::string_view pattern) {
  if (pattern.ends_with('*')) pattern.remove_suffix(1);
  return !pattern.empty() && !is_digit(pattern[0]) &&
         all_of(pattern, [](char c) { return is_alnum(c) || c == '_'; });
}

// [cmake] from-machine, pkg-config-from-machine, variables-from-machine, environment and toolchain
// (docs/adopting.md; generated-cmake.md, "What `build.cmake` may do").
void read_adoption(const Section& cmake, Manifest& manifest) {
  Context& ctx = cmake.ctx;
  struct List {
    std::string_view key;
    std::vector<std::string>* names;
    std::string_view what;  // "every <what> to the machine"
    std::string_view named; // "an invalid <named> name"
    bool (*valid)(std::string_view);
    std::string_view rule;
  };
  const std::string_view package_rule =
      "a name has letters, digits, `_`, `.`, `+` and `-`, and may end in `*` to stand for any "
      "ending";
  for (const List& list :
       {List{"from-machine", &manifest.from_machine, "package", "CMake package",
             valid_machine_pattern, package_rule},
        List{"pkg-config-from-machine", &manifest.pkg_config_from_machine, "module",
             "pkg-config module", valid_machine_pattern, package_rule},
        List{"variables-from-machine", &manifest.variables_from_machine, "variable",
             "CMake variable", valid_variable_pattern,
             "a name has letters, digits and `_`, and may end in `*` to stand for any ending"}}) {
    const std::string_view key = list.key;
    std::set<std::string> seen;
    *list.names = cmake.strings(key, [&](const Region& where, std::string& item) {
                   // Alone in from-machine: everything [dependencies] does not answer is the
                   // machine's, and the project is built as CMake builds it (wrapped.md, "Open
                   // and isolated builds"). The other lists are lists of names.
                   if (item == "*" && key == "from-machine") {
                     if (!seen.insert(item).second) {
                       ctx.fail(where, cmake.name_of(key) + " lists `*` twice");
                     }
                     return;
                   }
                   if (item == "*") {
                     ctx.fail(where,
                              cmake.name_of(key) + " cannot be `*` alone: that would leave every " +
                                  std::string(list.what) + " to the machine",
                              "list the names: `mud init` writes the list of what the project "
                              "finds on the machine");
                   } else if (!list.valid(item)) {
                     ctx.fail(where,
                              cmake.name_of(key) + " has an invalid " + std::string(list.named) +
                                  " name " + ticked(one_line(item)),
                              std::string(list.rule));
                   } else if (!seen.insert(item).second) {
                     ctx.fail(where, cmake.name_of(key) + " lists " + ticked(item) + " twice");
                   }
                 }).value_or(std::vector<std::string>());
  }
  // Variables a program the build runs reads; none that changes what CMake, pkg-config or the
  // compiler finds, which would undo the isolation that from-machine scopes.
  {
    std::set<std::string> seen;
    manifest.environment =
        cmake.strings("environment", [&](const Region& where, std::string& item) {
              const bool name = !item.empty() && !is_digit(item[0]) &&
                                all_of(item, [](char c) { return is_alnum(c) || c == '_'; });
              std::string upper = item;
              for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
              const bool searching =
                  upper == "PATH" || upper.starts_with("MUD_") || upper.starts_with("CMAKE_") ||
                  upper.starts_with("PKG_CONFIG") || upper.starts_with("DYLD_") ||
                  upper.starts_with("LD_") || upper.ends_with("_ROOT") ||
                  upper.ends_with("_DIR") || upper.ends_with("_PATH") ||
                  std::set<std::string>{"CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS",
                                        "SDKROOT", "MACOSX_DEPLOYMENT_TARGET", "INCLUDE", "LIB",
                                        "LIBPATH"}
                      .contains(upper);
              if (!name) {
                ctx.fail(where, "`cmake.environment` has an invalid variable name " +
                                    ticked(one_line(item)));
              } else if (searching) {
                ctx.fail(where,
                         "`cmake.environment` cannot pass " + ticked(item) +
                             ": it changes what CMake, pkg-config or the compiler finds",
                         "leave the package that needs it to the machine with `from-machine`, "
                         "which puts the variable back for its lookups");
              } else if (!seen.insert(item).second) {
                ctx.fail(where, "`cmake.environment` lists " + ticked(item) + " twice");
              }
            }).value_or(std::vector<std::string>());
  }
  if (cmake.has("toolchain")) {
    if (auto toolchain = cmake.string("toolchain")) {
      if (const std::string problem = toolchain_problem(*toolchain); !problem.empty()) {
        ctx.fail(cmake.at("toolchain"),
                 "`cmake.toolchain` " + problem + ": " + ticked(one_line(*toolchain)),
                 "name the file inside the project, by an absolute path, or as "
                 "`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`");
      } else {
        manifest.toolchain = std::move(*toolchain);
      }
    }
  }
}

// A from-machine name that is also a dependency's name or `find` name is an error: the
// dependency answers it.
void check_machine_names(const Section& top, const Manifest& manifest) {
  const auto cmake = top.child("cmake");
  if (!cmake || !cmake->has("from-machine")) return;
  const toml::array* array = cmake->table.get("from-machine")->as_array();
  if (!array) return;
  for (const auto& [table, deps] :
       {std::pair<std::string_view, const std::vector<Dependency>*>{"dependencies",
                                                                     &manifest.dependencies},
        {"dev-dependencies", &manifest.dev_dependencies},
        {"overrides", &manifest.overrides}}) {
    for (const Dependency& dep : *deps) {
      std::vector<std::string> names = {dep.name};
      names.insert(names.end(), dep.settings.find.begin(), dep.settings.find.end());
      for (const toml::node& element : *array) {
        const auto* item = element.as_string();
        if (!item || item->get().ends_with('*')) continue;
        for (const std::string& name : names) {
          if (ascii_lower(name) != ascii_lower(item->get())) continue;
          top.ctx.fail(element.source(),
                       ticked(item->get()) + " is in both [cmake] from-machine and [" +
                           std::string(table) + "] (as " + ticked(dep.name) + ")",
                       "remove it from `from-machine`: the dependency answers it now");
          return;
        }
      }
    }
  }
}

WorkspaceSpec read_workspace(const Section& workspace) {
  workspace.check_keys({"members", "exclude"});
  workspace.require("members");
  WorkspaceSpec spec;
  for (const auto& [key, list] :
       {std::pair{"members", &spec.members}, std::pair{"exclude", &spec.exclude}}) {
    *list = workspace.strings(key, [&](const Region& where, std::string& item) {
                       const std::string written = item;
                       workspace.check_path(key, where, item);
                       const std::vector<std::string_view> parts = split(item, '/');
                       if (item == "." && !written.empty()) {
                         workspace.ctx.fail(
                             where, workspace.name_of(key) + " names the workspace's own folder: " +
                                        ticked(written),
                             "the root is a member when its mud.toml has [package]");
                       } else if (std::ranges::find(parts, "**") != parts.end()) {
                         workspace.ctx.fail(where,
                                            workspace.name_of(key) + " cannot use `**`: " +
                                                ticked(written),
                                            "a `*` stands for one part of a path: write one "
                                            "pattern for each depth");
                       }
                     }).value_or(std::vector<std::string>());
  }
  return spec;
}

Manifest read_manifest(Context& ctx, const toml::table& root) {
  const Section top{ctx, root, "", ""};
  top.check_keys(
      {"package", "build", "lib", "bin", "test", "dependencies", "dev-dependencies", "overrides",
       "cmake", "workspace"},
      {"profile"});

  Manifest manifest;
  if (const auto workspace = top.child("workspace")) manifest.workspace = read_workspace(*workspace);
  if (top.has("workspace") && !top.has("package")) {
    // A virtual workspace is no package, and has nothing one has.
    for (auto&& [key, value] : root) {
      if (key.str() == "workspace" || key.str() == "overrides") continue;
      ctx.fail(key.source(),
               "[" + std::string(key.str()) + "] needs [package], which this workspace root lacks",
               "put it in the mud.toml of a member, or make the root a package with [package]");
    }
    manifest.overrides = read_dependencies(top, "overrides", manifest.unbuilt);
    return manifest;
  }
  if (!top.has("package")) ctx.fail(Region{}, "missing required table [package]");
  if (const auto package = top.child("package")) read_package(*package, manifest);
  if (const auto build = top.child("build")) read_build(*build, manifest);
  if (const auto lib = top.child("lib")) manifest.lib = read_lib(*lib);
  manifest.bins = read_exes(top, "bin");
  manifest.tests = read_exes(top, "test");

  // The names in one of the tables, sorted, whoever builds the library.
  const auto names_in = [&](std::string_view key) {
    std::vector<std::string> names;
    const toml::node* node = root.get(key);
    if (node != nullptr && node->is_table()) {
      for (auto&& [name, value] : *node->as_table()) {
        (void)value;
        names.emplace_back(name.str());
      }
    }
    std::ranges::sort(names);
    return names;
  };
  manifest.dependencies = read_dependencies(top, "dependencies", manifest.unbuilt);
  manifest.dev_dependencies = read_dependencies(top, "dev-dependencies", manifest.unbuilt);
  if (const auto dev = top.child("dev-dependencies")) {
    for (const std::string& name : names_in("dependencies")) {
      if (!dev->has(name)) continue;
      ctx.fail(
          dev->at(name),
          "dependency " + ticked(name) + " is in both [dependencies] and [dev-dependencies]",
          "keep it in [dependencies] only: tests link those too");
    }
  }
  manifest.overrides = read_dependencies(top, "overrides", manifest.unbuilt);
  if (const auto overrides = top.child("overrides")) {
    for (const std::string_view table : {"dependencies", "dev-dependencies"}) {
      for (const std::string& name : names_in(table)) {
        if (!overrides->has(name)) continue;
        ctx.fail(overrides->at(name),
                 ticked(name) + " is in both [overrides] and [" + std::string(table) + "]",
                 "put its settings on the dependency itself and remove it from [overrides]");
      }
    }
  }

  std::ranges::sort(manifest.unbuilt, {}, &Unbuilt::name);

  // Two dependencies must not claim the same CMake package name (case-insensitive).
  if (!ctx.error) {
    std::map<std::string, std::string> claimed;
    const auto claim = [&](const std::string& dep_name, std::string_view cmake_name,
                           const Region& where) {
      const auto [it, inserted] = claimed.emplace(ascii_lower(cmake_name), dep_name);
      if (!inserted && it->second != dep_name) {
        ctx.fail(where,
                 "dependencies " + ticked(it->second) + " and " + ticked(dep_name) +
                     " both claim CMake package name " + ticked(one_line(cmake_name)));
      }
    };
    const auto check_claims = [&](std::string_view table_key) {
      const toml::node* table_node = top.table.get(table_key);
      if (!table_node || !table_node->is_table()) return;
      const toml::table& tbl = *table_node->as_table();
      for (const std::string& name : names_in(table_key)) {
        const toml::node* dep_node = tbl.get(name);
        claim(name, name, dep_node->source());
        if (const toml::table* dep_table = dep_node->as_table()) {
          if (const toml::node* find_node = dep_table->get("find")) {
            if (const toml::array* find_arr = find_node->as_array()) {
              for (const toml::node& elem : *find_arr) {
                if (const auto* s = elem.as_string()) {
                  if (!s->get().empty()) claim(name, s->get(), elem.source());
                }
              }
            }
          }
        }
      }
    };
    for (const std::string_view table : {"dependencies", "dev-dependencies", "overrides"}) {
      check_claims(table);
    }
  }

  if (const auto cmake = top.child("cmake")) {
    cmake->check_keys({"options", "script", "root", "conventions", "from-machine",
                       "pkg-config-from-machine", "variables-from-machine", "environment",
                       "toolchain"});
    read_adoption(*cmake, manifest);
    manifest.cmake_options = cmake->options("options");
    manifest.script = cmake->file_path("script");
    manifest.root = cmake->file_path("root");
    if (!manifest.root && !ctx.error) {
      for (const auto& [name, value] : manifest.cmake_options) {
        const std::string help = generated_variable_help(manifest, name);
        if (help.empty()) continue;
        ctx.fail(cmake->child("options")->at(name),
                 "`cmake.options." + name + "` would have no effect: the build " +
                     std::string(names::tool) + " generates sets this variable itself",
                 help);
      }
    }
    if (manifest.root && !ctx.error) {
      const std::size_t slash = manifest.root->rfind('/');
      const std::string_view file_name =
          slash == std::string::npos ? std::string_view(*manifest.root)
                                     : std::string_view(*manifest.root).substr(slash + 1);
      if (file_name != "CMakeLists.txt") {
        ctx.fail(cmake->at("root"), "`cmake.root` must name a file called CMakeLists.txt: " +
                                        ticked(one_line(*manifest.root)));
      }
    }
    if (const auto conventions = cmake->boolean("conventions")) {
      if (!manifest.root) {
        ctx.fail(cmake->at("conventions"), "`cmake.conventions` needs `cmake.root`");
      }
      manifest.conventions = *conventions;
    }
  }
  if (!ctx.error) check_machine_names(top, manifest);
  return manifest;
}

} // namespace

std::string option_text(const OptionValue& value) {
  if (const auto* text = std::get_if<std::string>(&value)) return *text;
  if (const auto* flag = std::get_if<bool>(&value)) return *flag ? "ON" : "OFF";
  return std::to_string(std::get<std::int64_t>(value));
}

std::string generated_variable_help(const Manifest& manifest, std::string_view name) {
  if (name == "CMAKE_CXX_STANDARD") return "set `cpp` in [package]";
  if (name == "CMAKE_C_STANDARD" && manifest.c) return "set `c` in [package]";
  for (const std::string_view property :
       {"CXX_STANDARD_REQUIRED", "CXX_EXTENSIONS", "CXX_SCAN_FOR_MODULES", "C_STANDARD_REQUIRED",
        "C_EXTENSIONS"}) {
    if (name != "CMAKE_" + std::string(property)) continue;
    if (property.starts_with("C_") && !manifest.c) return {};
    return "set the property of the targets in " + std::string(names::default_script) +
           ": `set_target_properties(${MUD_TARGETS} PROPERTIES " + std::string(property) +
           " <value>)`";
  }
  for (const std::string_view own :
       {"CMAKE_RUNTIME_OUTPUT_DIRECTORY", "CMAKE_LIBRARY_OUTPUT_DIRECTORY",
        "CMAKE_ARCHIVE_OUTPUT_DIRECTORY"}) {
    if (name == own) {
      return std::string(names::tool) + " looks for what it built in its own folders: remove the option";
    }
  }
  for (const std::string_view own :
       {"MUD_PROJECT_DIR", "MUD_PACKAGE_NAME", "MUD_PACKAGE_VERSION", "MUD_PROFILE", "MUD_LIB",
        "MUD_BINS", "MUD_TESTS", "MUD_TARGETS", "MUD_DEP_TARGETS", "MUD_DEV_DEP_TARGETS",
        "MUD_AS_DEPENDENCY"}) {
    if (name == own) {
      return "it is one of the variables " + std::string(names::tool) + " gives " +
             std::string(names::default_script) + ": choose another name";
    }
  }
  return {};
}

bool has_system(const Limits& only, std::string_view system) {
  return only.systems.empty() || std::ranges::any_of(only.systems, [&](const std::string& word) {
           return means_system(word, system);
         });
}

bool allows(const Limits& only, std::string_view profile, std::string_view system) {
  return has_system(only, system) &&
         (only.profiles.empty() ||
          std::ranges::find(only.profiles, profile) != only.profiles.end());
}

void choose_build(Manifest& manifest, std::string_view profile, std::string_view system) {
  for (auto* deps : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (auto dep = deps->begin(); dep != deps->end();) {
      manifest.by_profile = manifest.by_profile || !dep->only.profiles.empty();
      if (allows(dep->only, profile, system)) {
        ++dep;
      } else {
        manifest.left_out.push_back(std::move(*dep));
        dep = deps->erase(dep);
      }
    }
  }
  std::ranges::sort(manifest.left_out, {}, &Dependency::name);
  for (Unbuilt& library : manifest.unbuilt) {
    manifest.by_profile = manifest.by_profile || !library.only.profiles.empty();
    library.left_out = !allows(library.only, profile, system);
  }
}

namespace {
std::string joined(const std::vector<std::string>& names, std::string_view between) {
  std::string text;
  for (const std::string& name : names) {
    text += (text.empty() ? "" : std::string(between)) + name;
  }
  return text;
}
} // namespace

std::string only_text(const Limits& only) {
  if (only.empty()) return {};
  std::string text = only.systems.empty() ? "" : "on " + joined(only.systems, " and ");
  if (!only.profiles.empty()) {
    text += (text.empty() ? "" : " and ") + ("in the " + joined(only.profiles, " and ")) + " profile";
  }
  return text + " only";
}

std::string only_mark(const Limits& only, bool short_form) {
  if (only.empty()) return {};
  std::string text = joined(only.systems, " and ");
  if (!only.profiles.empty()) {
    text += (text.empty() ? "" : ", ") + joined(only.profiles, " and ") +
            (short_form ? "" : " profile");
  }
  return text + " only";
}

std::string limits_toml(const Limits& only) {
  std::string text;
  for (const auto& [key, names] :
       {std::pair{"profiles", &only.profiles}, std::pair{"systems", &only.systems}}) {
    if (names->empty()) continue;
    text += (text.empty() ? "" : ", ") + std::string(key) + " = [\"" + joined(*names, "\", \"") +
            "\"]";
  }
  return text;
}

std::string_view limiting_key(const Limits& only) {
  return has_system(only) ? "profiles" : "systems";
}

bool is_open(const Manifest& manifest) {
  return std::ranges::find(manifest.from_machine, "*") != manifest.from_machine.end();
}

bool machine_pattern_matches(std::string_view pattern, std::string_view name) {
  if (pattern.ends_with('*')) {
    pattern.remove_suffix(1);
    return name.starts_with(pattern);
  }
  return name == pattern;
}

Result<std::optional<WorkspaceSpec>> parse_workspace(std::string_view toml_text,
                                                     std::string_view file_name) {
  // Asked at every command, of files that seldom are a workspace's: most need no parse.
  if (toml_text.find("workspace") == std::string_view::npos) return std::nullopt;
  try {
    const toml::table root = toml::parse(toml_text);
    if (!root.contains("workspace")) return std::nullopt;
    Context ctx{file_name, std::nullopt, target_system()};
    std::optional<WorkspaceSpec> spec;
    if (const auto workspace = Section{ctx, root, "", ""}.child("workspace")) {
      spec = read_workspace(*workspace);
    }
    if (ctx.error) return std::unexpected(*ctx.error);
    return spec;
  } catch (const toml::parse_error&) {
    return std::nullopt;
  }
}

Result<Manifest> parse_manifest(std::string_view toml_text, std::string_view file_name,
                                std::string_view system) {
  try {
    const toml::table root = toml::parse(toml_text);
    Context ctx{file_name, std::nullopt, system};
    Manifest manifest = read_manifest(ctx, root);
    if (ctx.error) return std::unexpected(*ctx.error);
    return manifest;
  } catch (const toml::parse_error& error) {
    // toml++ writes "Error while parsing <thing>: <what>". Ours are one line, lower-case.
    std::string what(error.description());
    std::replace(what.begin(), what.end(), '\n', ' ');
    if (!what.empty() && what[0] == 'E') what[0] = 'e';
    Context ctx{file_name, std::nullopt, system};
    ctx.fail(error.source(), "invalid TOML: " + what);
    return std::unexpected(*ctx.error);
  }
}

} // namespace mud

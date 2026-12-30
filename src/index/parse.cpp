// Reads and checks the files of one library of the index, and a library's own file. Rules:
// docs/contracts/index.md.
#include "index/index.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "spec/build_toml.hpp"
#include "tomlplusplus/toml.hpp"
#include "util/credentials.hpp"
#include "util/names.hpp"
#include "util/suggest.hpp"

namespace mud {
namespace {

using Keys = std::initializer_list<std::string_view>;
using Region = toml::source_region;

bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_alpha(char c) { return is_lower(c) || is_upper(c); }
bool is_alnum(char c) { return is_alpha(c) || is_digit(c); }
bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

std::string ascii_lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (is_upper(c)) {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

template <class Pred>
bool all_of(std::string_view text, Pred pred) {
  return std::all_of(text.begin(), text.end(), pred);
}

bool is_hex_string(std::string_view text, std::size_t length) {
  return text.size() == length && all_of(text, is_hex);
}

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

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

// ^[A-Za-z_][A-Za-z0-9_.-]*$
bool valid_option_name(std::string_view name) {
  const auto allowed = [](char c) { return is_alnum(c) || c == '_' || c == '.' || c == '-'; };
  return !name.empty() && (is_alpha(name[0]) || name[0] == '_') && all_of(name, allowed);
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

// Options set by mud on every dependency configure (interception.md, "Configure command for a
// dependency").
bool is_reserved_option(std::string_view name) {
  constexpr std::string_view reserved[] = {
      "CMAKE_INSTALL_PREFIX",
      "CMAKE_TOOLCHAIN_FILE",
      "CMAKE_BUILD_TYPE",
      "CMAKE_PREFIX_PATH",
      "CMAKE_PROJECT_TOP_LEVEL_INCLUDES",
      "CMAKE_MAKE_PROGRAM",
      names::hook_dir_variable,
  };
  for (const std::string_view item : reserved) {
    if (name == item) {
      return true;
    }
  }
  return name.starts_with("FETCHCONTENT_SOURCE_DIR_");
}

bool is_reserved_find_variable(std::string_view name) {
  for (const std::string_view prefix :
       {"MUD_", "CMAKE_IGNORE_", "CMAKE_FIND_", "CMAKE_SYSTEM_", "CMAKE_PROJECT_"}) {
    if (name.starts_with(prefix)) {
      return true;
    }
  }
  for (const std::string_view exact :
       {"CMAKE_PREFIX_PATH", "CMAKE_MODULE_PATH", "CMAKE_TOOLCHAIN_FILE"}) {
    if (name == exact) {
      return true;
    }
  }
  return false;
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

// `{ unset = true }`: the value of an option that removes it (index.md, "Settings by system").
bool is_unset(const toml::node& value) {
  const toml::table* table = value.as_table();
  if (table == nullptr || table->size() != 1) {
    return false;
  }
  const toml::node* flag = table->get("unset");
  return flag != nullptr && flag->as_boolean() != nullptr && flag->as_boolean()->get();
}

struct Context {
  std::string_view file; // of a node that does not say which file it was read from
  std::optional<Error> error;
  // Set for a fetched index: the values of keys this mud does not know, which are not an error
  // there (index.md, "How the format grows").
  std::set<const toml::node*>* ignored = nullptr;

  void fail(const Region& at, std::string message, std::string help = {},
            int exit_code = exit_failure) {
    if (error) {
      return;
    }
    std::string where = at.path ? *at.path : std::string(file);
    if (at.begin.line > 0) {
      where += ":" + std::to_string(at.begin.line);
    }
    error = Error{where + ": " + std::move(message), std::move(help), exit_code};
  }
};

struct Section {
  Context& ctx;
  const toml::table& table;
  std::string path; // empty at the top level, e.g. "options" or "vendor.imgui"

  std::string name_of(std::string_view key) const {
    return ticked(path.empty() ? one_line(key) : path + "." + one_line(key));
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

  void check_keys(Keys known, bool top_level = false) const {
    const auto contains = [](Keys keys, std::string_view key) {
      return std::find(keys.begin(), keys.end(), key) != keys.end();
    };
    for (auto&& [key, value] : table) {
      const std::string_view name = key.str();
      if (contains(known, name)) {
        continue;
      }
      if (ctx.ignored != nullptr) {
        ctx.ignored->insert(&value);
        continue;
      }
      std::string help;
      if (top_level && name == "cpp") {
        help = "`cpp` belongs to a manifest entry, not an index file";
      } else if (const std::string_view guess = closest(name, known); !guess.empty()) {
        help = "did you mean " + ticked(guess) + "?";
      }
      ctx.fail(key.source(), "unknown key " + name_of(name), std::move(help));
      return;
    }
  }

  void require(std::string_view key) const {
    if (!has(key)) {
      ctx.fail(table.source(), "missing required key " + name_of(key));
    }
  }

  std::optional<std::string> string(std::string_view key) const {
    const toml::node* node = table.get(key);
    if (!node) {
      return std::nullopt;
    }
    if (const auto* typed = node->as_string()) {
      return typed->get();
    }
    wrong_type(key, *node, "a string");
    return std::nullopt;
  }

  std::optional<std::string> text(std::string_view key) const {
    auto found = string(key);
    if (found && found->empty()) {
      ctx.fail(at(key), name_of(key) + " must not be empty");
      return std::nullopt;
    }
    return found;
  }

  // The URL of a source: text without a user name or a password.
  std::optional<std::string> url(std::string_view key) const {
    auto found = text(key);
    if (found && has_credentials(*found)) {
      ctx.fail(at(key), name_of(key) + " holds a user name or a password", credentials_help);
      return std::nullopt;
    }
    return found;
  }

  // `submodules`: `true`, or an array of submodule paths (sorted, without duplicates).
  Submodules submodules(std::string_view key) const {
    Submodules out;
    const toml::node* node = table.get(key);
    if (node == nullptr) {
      return out;
    }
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
        ctx.fail(where, name_of(key) + " path " + problem + ": " + ticked(one_line(item)));
      }
    });
    std::sort(out.paths.begin(), out.paths.end());
    out.paths.erase(std::unique(out.paths.begin(), out.paths.end()), out.paths.end());
    return out;
  }

  template <class Each>
  std::vector<std::string> strings(std::string_view key, Each each) const {
    const toml::node* node = table.get(key);
    if (!node) {
      return {};
    }
    const toml::array* array = node->as_array();
    if (!array) {
      wrong_type(key, *node, "an array of strings");
      return {};
    }
    std::vector<std::string> out;
    for (const toml::node& element : *array) {
      const auto* item = element.as_string();
      if (!item) {
        wrong_type(key, element, "an array of strings");
        return {};
      }
      out.push_back(item->get());
      each(element.source(), out.back());
    }
    return out;
  }

  std::optional<Section> child(std::string_view key) const {
    const toml::node* node = table.get(key);
    if (!node) {
      return std::nullopt;
    }
    const toml::table* found = node->as_table();
    if (!found) {
      wrong_type(key, *node, "a table");
      return std::nullopt;
    }
    std::string child_path = path.empty() ? one_line(key) : path + "." + one_line(key);
    return Section{ctx, *found, std::move(child_path)};
  }

  enum class ReservedCheck { option, find_variable };

  // Reads a table of CMake variable values (string, bool -> ON/OFF, int -> decimal digits).
  // With `unset`, a value may also be `{ unset = true }`, whose name goes there.
  std::map<std::string, std::string> cmake_variables(std::string_view key, ReservedCheck reserved,
                                                     std::set<std::string>* unset = nullptr) const {
    std::map<std::string, std::string> out;
    const auto entries = child(key);
    if (!entries) {
      return out;
    }
    for (auto&& [name, value] : entries->table) {
      const std::string_view var_name = name.str();
      if (!valid_option_name(var_name)) {
        ctx.fail(name.source(),
                 "invalid variable name " + ticked(one_line(var_name)) + " in " + name_of(key),
                 "a variable name starts with a letter or `_` and continues with letters, digits, "
                 "`_`, `.` or `-`");
        continue;
      }
      if (reserved == ReservedCheck::option && is_reserved_option(var_name)) {
        ctx.fail(name.source(), entries->name_of(var_name) + " is reserved by " +
                                    std::string(names::tool) + " and cannot be set");
        continue;
      }
      if (reserved == ReservedCheck::find_variable && is_reserved_find_variable(var_name)) {
        ctx.fail(name.source(),
                 entries->name_of(var_name) + " is reserved by " + std::string(names::tool) +
                     " and cannot be set",
                 std::string(names::tool) +
                     " controls search restrictions and hook variables itself",
                 exit_usage);
        continue;
      }
      if (const auto* text_value = value.as_string()) {
        out.emplace(var_name, text_value->get());
      } else if (const auto* flag = value.as_boolean()) {
        out.emplace(var_name, flag->get() ? "ON" : "OFF");
      } else if (const auto* number = value.as_integer()) {
        out.emplace(var_name, std::to_string(number->get()));
      } else if (unset != nullptr && is_unset(value)) {
        unset->insert(std::string(var_name));
      } else {
        entries->wrong_type(var_name, value,
                            unset != nullptr
                                ? "a string, a boolean, an integer or `{ unset = true }`"
                                : "a string, a boolean or an integer");
      }
    }
    return out;
  }

  Pin read_pin(bool allow_tag) const {
    Pin pin;
    const bool has_git = has("git");
    const bool has_url = has("url");
    if (has_git && has_url) {
      const std::string subject = path.empty() ? std::string() : ticked(path) + " ";
      ctx.fail(table.source(), subject + "cannot set both `git` and `url`");
      return pin;
    }
    if (!has_git && !has_url) {
      const std::string subject = path.empty() ? std::string() : ticked(path) + " ";
      ctx.fail(table.source(), subject + "must set either `git` or `url`");
      return pin;
    }

    if (has_git) {
      pin.kind = Pin::Kind::git;
      if (auto git = url("git")) {
        pin.url = std::move(*git);
      }
      if (has("sha256")) {
        ctx.fail(at("sha256"), name_of("sha256") + " requires a `url` source");
      }
      require("rev");
      if (auto rev = string("rev")) {
        if (!is_hex_string(*rev, 40)) {
          ctx.fail(at("rev"), name_of("rev") + " must be 40 hexadecimal characters, found " +
                                  ticked(one_line(*rev)));
        } else {
          pin.commit = ascii_lower(*rev);
        }
      }
      if (allow_tag) {
        if (auto tag = text("tag")) {
          pin.ref_kind = "tag";
          pin.ref = std::move(*tag);
        }
      }
    } else {
      pin.kind = Pin::Kind::url;
      if (auto archive = url("url")) {
        pin.url = std::move(*archive);
      }
      if (has("rev")) {
        ctx.fail(at("rev"), name_of("rev") + " requires a `git` source");
      }
      if (allow_tag && has("tag")) {
        ctx.fail(at("tag"), name_of("tag") + " requires a `git` source");
      }
      require("sha256");
      if (auto hash = string("sha256")) {
        if (!is_hex_string(*hash, 64)) {
          ctx.fail(at("sha256"), name_of("sha256") + " must be 64 hexadecimal characters, found " +
                                     ticked(one_line(*hash)));
        } else {
          pin.sha256 = ascii_lower(*hash);
        }
      }
    }
    return pin;
  }
};

std::map<std::string, std::string> read_aliases(const Section& top) {
  std::map<std::string, std::string> out;
  const auto aliases = top.child("aliases");
  if (!aliases) {
    return out;
  }
  for (auto&& [key, value] : aliases->table) {
    const std::string_view alias = key.str();
    if (alias.empty()) {
      top.ctx.fail(key.source(), "empty alias name in " + top.name_of("aliases"));
      continue;
    }
    if (alias.find("$<") != std::string_view::npos) {
      top.ctx.fail(key.source(), aliases->name_of(alias) +
                                     " contains `$<`, which CMake would read as a generator "
                                     "expression");
      continue;
    }
    if (!valid_cmake_target_name(alias)) {
      top.ctx.fail(key.source(),
                   "invalid alias name " + ticked(one_line(alias)) + " in " +
                       top.name_of("aliases"),
                   "an alias name starts with a letter, digit or `_` and continues with letters, "
                   "digits, `_`, `.`, `+`, `-` or `::`");
      continue;
    }
    const auto* target = value.as_string();
    if (!target) {
      aliases->wrong_type(alias, value, "a string");
      continue;
    }
    if (target->get().empty()) {
      top.ctx.fail(value.source(), aliases->name_of(alias) + " must not be empty");
      continue;
    }
    if (target->get().find("$<") != std::string::npos) {
      top.ctx.fail(value.source(), aliases->name_of(alias) +
                                       " contains `$<`, which CMake would read as a generator "
                                       "expression: " +
                                       ticked(one_line(target->get())));
      continue;
    }
    if (!valid_cmake_target_name(target->get())) {
      top.ctx.fail(value.source(),
                   aliases->name_of(alias) + " has an invalid target name: " +
                       ticked(one_line(target->get())),
                   "a target name starts with a letter, digit or `_` and continues with letters, "
                   "digits, `_`, `.`, `+`, `-` or `::`");
      continue;
    }
    out.emplace(alias, target->get());
  }
  return out;
}

std::map<std::string, Pin> read_vendor(const Section& top) {
  std::map<std::string, Pin> out;
  const auto vendor = top.child("vendor");
  if (!vendor) {
    return out;
  }
  for (auto&& [key, value] : vendor->table) {
    const std::string_view req_name = key.str();
    if (!is_package_name(req_name)) {
      top.ctx.fail(key.source(),
                   "invalid vendor request name " + ticked(one_line(req_name)) + " in " +
                       top.name_of("vendor"),
                   "a vendor request name must be lower case and match ^[a-z0-9][a-z0-9_.+-]*$");
      continue;
    }
    const auto* req_table = value.as_table();
    if (!req_table) {
      vendor->wrong_type(req_name, value, "a table");
      continue;
    }
    const Section req{top.ctx, *req_table, vendor->path + "." + std::string(req_name)};
    req.check_keys({"git", "rev", "url", "sha256"});
    out.emplace(req_name, req.read_pin(/*allow_tag=*/false));
  }
  return out;
}

// The settings keys of an entry: at its top level (`top` null), or in its `[linux]`, `[macos]`
// or `[windows]` table, where `top` is the top level's settings and `find` is refused.
Settings read_settings(const Section& in, const IndexEntry& entry, const Settings* top) {
  Context& ctx = in.ctx;
  Settings settings;
  if (top != nullptr) {
    for (auto&& [key, value] : in.table) {
      (void)value;
      if (const std::string help = system_table_refusal(key.str()); !help.empty()) {
        ctx.fail(key.source(), "unknown key " + in.name_of(key.str()), help);
      }
    }
    in.check_keys({"module-only", "components", "options", "targets", "subdir", "aliases",
                   "find-variables", "vendor", "build", "deps", "sources", "commands", "submodules",
                   "trim"});
  }
  settings.find = in.strings("find", [&](const Region& where, std::string& item) {
    if (item.empty()) {
      ctx.fail(where, in.name_of("find") + " must not contain an empty name");
    } else if (!valid_cmake_package_name(item)) {
      ctx.fail(where, in.name_of("find") + " has an invalid CMake package name: " +
                          ticked(one_line(item)),
               "a CMake package name starts with a letter, digit or `_` and continues with "
               "letters, digits, `_`, `.`, `+` or `-`");
    }
  });

  settings.components =
      in.strings("components", [&](const Region& where, std::string& item) {
        if (!valid_cmake_package_name(item)) {
          ctx.fail(where,
                   in.name_of("components") + " has an invalid component name: " +
                       ticked(one_line(item)),
                   "a component name starts with a letter, digit or `_` and continues with "
                   "letters, digits, `_`, `.`, `+` or `-`");
        }
      });

  settings.module_only =
      in.strings("module-only", [&](const Region& where, std::string& item) {
        if (item.empty()) {
          ctx.fail(where, in.name_of("module-only") + " must not contain an empty name");
          return;
        }
        if (!valid_cmake_package_name(item)) {
          ctx.fail(where,
                   in.name_of("module-only") + " has an invalid CMake package name: " +
                       ticked(one_line(item)),
                   "a CMake package name starts with a letter, digit or `_` and continues with "
                   "letters, digits, `_`, `.`, `+` or `-`");
          return;
        }
        // A library's own file without `name` is checked once it is combined with the name the
        // project gives it. (An index entry without a valid name has failed already.)
        if (entry.name.empty()) {
          return;
        }
        const std::string lower = ascii_lower(item);
        bool known = lower == ascii_lower(entry.name);
        if (!known) {
          for (const std::string& find_name : top != nullptr ? top->find : settings.find) {
            if (lower == ascii_lower(find_name)) {
              known = true;
              break;
            }
          }
        }
        if (!known) {
          ctx.fail(where, in.name_of("module-only") + " entry " + ticked(one_line(item)) +
                              " must be the package name or listed in `find`");
        }
      });

  settings.options =
      in.cmake_variables("options", Section::ReservedCheck::option, &settings.unset_options);

  settings.targets = in.strings("targets", [&](const Region& where, std::string& item) {
    if (item.empty()) {
      ctx.fail(where, in.name_of("targets") + " must not contain an empty name");
    } else if (item.find("$<") != std::string::npos) {
      ctx.fail(where, in.name_of("targets") +
                          " contains `$<`, which CMake would read as a generator expression: " +
                          ticked(one_line(item)));
    } else if (!valid_cmake_target_name(item)) {
      ctx.fail(where, in.name_of("targets") + " has an invalid target name: " +
                          ticked(one_line(item)),
               "a target name starts with a letter, digit or `_` and continues with letters, "
               "digits, `_`, `.`, `+`, `-` or `::`");
    }
  });

  if (auto subdir = in.string("subdir")) {
    if (const std::string problem = check_subdir(*subdir); !problem.empty()) {
      ctx.fail(in.at("subdir"), in.name_of("subdir") + " " + problem + ": " +
                                    ticked(one_line(*subdir)));
    } else {
      settings.subdir = std::move(*subdir);
    }
  }

  settings.aliases = read_aliases(in);
  settings.find_variables =
      in.cmake_variables("find-variables", Section::ReservedCheck::find_variable);
  settings.vendor = read_vendor(in);
  settings.submodules = in.submodules("submodules");
  if (const toml::node* trim = in.table.get("trim")) {
    if (const auto* flag = trim->as_boolean()) {
      settings.trim = flag->get();
    } else {
      in.wrong_type("trim", *trim, "a boolean");
    }
  }
  if (auto problem = read_build_settings(in.table, settings, in.path, ctx.ignored)) {
    ctx.fail(problem->where, problem->message, problem->help);
  }
  return settings;
}

// An index file, or a library's own file (index.md, "The library's own file"): the same
// settings, read by the same code; the own file has no source and its identity is optional.
// The index is reviewed with mud and the manifest is the user's own; a library's own file is
// neither, so a few settings are narrower there ("What it may hold").
enum class FileKind { index, own };

std::vector<std::string_view> split(std::string_view text, char separator) {
  std::vector<std::string_view> parts;
  while (true) {
    const std::size_t end = text.find(separator);
    parts.push_back(text.substr(0, end));
    if (end == std::string_view::npos) return parts;
    text.remove_prefix(end + 1);
  }
}

// Whether a `find-variables` name changes how a package is searched for or what a lookup
// answers: CMake's own variables, pkg-config's, and the hints and results of find modules and
// config lookups (`<Name>_DIR`, `<Name>_ROOT`, `<Name>_FOUND`, `<Name>_LIBRARY`, ...), by
// their parts between underscores, ignoring case.
bool steers_search(std::string_view name) {
  const std::string lower = ascii_lower(name);
  if (lower.starts_with("cmake_") || lower.starts_with("pkg_config")) {
    return true;
  }
  constexpr std::string_view parts[] = {"dir",     "dirs",      "root",    "found",
                                        "library", "libraries", "include", "executable",
                                        "path",    "paths",     "program", "module"};
  for (const std::string_view part : split(lower, '_')) {
    if (std::find(std::begin(parts), std::end(parts), part) != std::end(parts)) {
      return true;
    }
  }
  return false;
}

// The keys a library's own file cannot set, and why: they say what is fetched and where the
// file is, so they are needed before it can be read.
std::string_view refused_in_own_file(std::string_view key) {
  if (key == "git" || key == "url" || key == "rev" || key == "tag" || key == "sha256") {
    return "the file is part of the source it would name";
  }
  if (key == "repositories") {
    return "URLs are mapped to packages before any source is fetched";
  }
  if (key == "subdir") {
    return "the file is read from the folder `subdir` names";
  }
  if (key == "submodules") {
    return "submodules are fetched with the source, before the file is read";
  }
  return {};
}

// The keys of `in` (the file's top level or one system's table) that a library's own file
// cannot set.
void refuse_in_own_file(const Section& in) {
  for (auto&& [key, value] : in.table) {
    (void)value;
    if (const std::string_view why = refused_in_own_file(key.str()); !why.empty()) {
      in.ctx.fail(key.source(), in.name_of(key.str()) + " cannot be set in a library's own " +
                                    std::string(names::package_file) + ": " + std::string(why),
                  "set it in the index entry or in the using project's " +
                      std::string(names::manifest));
    }
  }
}

// The settings that are narrower in a library's own file: no `find-variables` that steer a
// lookup, no `vendor` source that does not name a host. `in` is where `settings` were read.
void narrow_own_settings(const Section& in, const Settings& settings) {
  for (const auto& [variable, value] : settings.find_variables) {
    (void)value;
    if (steers_search(variable)) {
      in.ctx.fail(in.at("find-variables"),
                  ticked((in.path.empty() ? "" : in.path + ".") + "find-variables." + variable) +
                      " cannot be set in a library's own " + std::string(names::package_file) +
                      ": it changes how packages are searched for or what a lookup finds",
                  "set it in the index entry or in the using project's " +
                      std::string(names::manifest));
    }
  }
  for (const auto& [request, pin] : settings.vendor) {
    if (!names_host(pin.url)) {
      in.ctx.fail(in.at("vendor"),
                  ticked((in.path.empty() ? "" : in.path + ".") + "vendor." + request) +
                      " in a library's own " + std::string(names::package_file) +
                      " must name a host: " + ticked(one_line(pin.url)),
                  "a library's own file cannot fetch a local path; set `vendor` in the index "
                  "entry or in the using project's " +
                      std::string(names::manifest));
    }
  }
}

// The `[patches]` or `[files]` table of an entry in one piece: path -> SHA-256.
std::vector<SourceChange> read_change_hashes(const Section& top, std::string_view key) {
  std::vector<SourceChange> out;
  const auto changes = top.child(key);
  if (!changes) {
    return out;
  }
  for (auto&& [path, value] : changes->table) {
    const auto* hash = value.as_string();
    if (hash == nullptr || !is_hex_string(hash->get(), 64)) {
      top.ctx.fail(value.source(),
                   changes->name_of(path.str()) + " must be 64 hexadecimal characters");
      return out;
    }
    out.push_back({std::string(path.str()), ascii_lower(hash->get()), {}});
  }
  return out;
}

IndexEntry read_entry(Context& ctx, const toml::table& root, std::string_view system,
                      FileKind kind) {
  const Section top{ctx, root, ""};
  const bool own = kind == FileKind::own;
  if (own) {
    refuse_in_own_file(top);
    for (const std::string_view name : system_names) {
      if (const auto table = top.child(name)) {
        refuse_in_own_file(*table);
      }
    }
    top.check_keys({"name", "version", "find", "module-only", "components", "options",
                    "targets", "aliases", "find-variables", "vendor", "build", "deps", "sources",
                    "commands", "trim", "linux", "macos", "windows"},
                   /*top_level=*/true);
  } else {
    top.check_keys({"name", "version", "git", "tag", "rev", "url", "sha256", "repositories",
                    "systems", "patches", "files", "find", "module-only", "components", "options",
                    "targets", "subdir", "aliases", "find-variables", "vendor", "build", "deps",
                    "sources", "commands", "submodules", "trim", "linux", "macos", "windows"},
                   /*top_level=*/true);
  }

  IndexEntry entry;

  // Identity: `name` and `version`. In a library's own file both are optional and only
  // informative: the package is named by the project that uses it.
  if (!own) {
    top.require("name");
  }
  if (auto name = top.string("name")) {
    if (!is_package_name(*name)) {
      ctx.fail(top.at("name"), "`name` is not a valid package name: " + ticked(one_line(*name)),
               "a package name starts with a lower-case letter or digit and continues with "
               "lower-case letters, digits, `_`, `.`, `+` or `-`");
    } else {
      entry.name = std::move(*name);
    }
  }

  if (!own) {
    top.require("version");
  }
  if (auto version = top.string("version")) {
    if (!is_library_version(*version)) {
      ctx.fail(top.at("version"), "`version` is not a valid version: " + ticked(one_line(*version)),
               "write one to four numbers separated by dots, such as 1.6.59, 1.1.1w or 2.0.0-rc1");
    } else {
      entry.version = std::move(*version);
    }
  }

  if (!own) {
    // Source: `git` (+ `rev`, optional `tag`) or `url` (+ `sha256`).
    entry.source = top.read_pin(/*allow_tag=*/true);
    entry.changes.patches = read_change_hashes(top, "patches");
    entry.changes.files = read_change_hashes(top, "files");

    // Additional repository or archive URLs.
    entry.repositories =
        top.strings("repositories", [&](const Region& where, std::string& item) {
          if (item.empty()) {
            ctx.fail(where, "`repositories` must not contain an empty URL");
          } else if (has_credentials(item)) {
            ctx.fail(where, "`repositories` holds a user name or a password", credentials_help);
          }
        });

    // The systems it is built on, when not every one.
    entry.systems = top.strings("systems", [&](const Region& where, std::string& item) {
      const bool known = std::ranges::find(system_names, item) != std::end(system_names);
      if (!known) {
        ctx.fail(where, "`systems` has an unknown system: " + ticked(one_line(item)),
                 "the systems are `linux`, `macos` and `windows`");
      }
    });
    if (top.has("systems") && !ctx.error) {
      std::vector<std::string> sorted = entry.systems;
      std::sort(sorted.begin(), sorted.end());
      if (sorted.empty()) {
        ctx.fail(top.at("systems"), "`systems` must not be empty",
                 "leave it out for an entry built on every system");
      } else if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
        ctx.fail(top.at("systems"), "`systems` names a system twice");
      }
      for (const std::string_view name : system_names) {
        if (top.has(name) && std::ranges::find(sorted, name) == sorted.end()) {
          ctx.fail(top.at(name),
                   "the table " + ticked("[" + std::string(name) + "]") +
                       " is for a system that `systems` leaves out",
                   "the entry is built on " + ticked(name) + " only when `systems` names it");
          break;
        }
      }
      entry.systems = std::move(sorted);
    }
  }

  // Settings: the top level, then each system's table over it.
  entry.settings = read_settings(top, entry, nullptr);
  if (own) {
    narrow_own_settings(top, entry.settings);
  }
  if (!entry.settings.unset_options.empty()) {
    ctx.fail(top.at("options"),
             "`options` unsets " + ticked(*entry.settings.unset_options.begin()) +
                 ", but nothing lies under an index entry's top-level settings",
             "`{ unset = true }` belongs in a `[linux]`, `[macos]` or `[windows]` table");
  }
  std::map<std::string, Settings> systems;
  for (const std::string_view name : system_names) {
    if (const auto table = top.child(name)) {
      systems[std::string(name)] = read_settings(*table, entry, &entry.settings);
      if (own) {
        narrow_own_settings(*table, systems[std::string(name)]);
      }
    }
  }
  if (!entry.settings.submodules.empty() && entry.source.kind != Pin::Kind::git) {
    ctx.fail(top.at("submodules"), "`submodules` needs a `git` source");
  }
  if (ctx.error) {
    return entry;
  }
  if (const std::string wrong = check_build_settings(entry.settings, true); !wrong.empty()) {
    ctx.fail(root.contains("build") ? top.at("build") : root.source(), wrong,
             "see docs/contracts/backends.md");
  }
  // Each system's settings must be complete too; only the requested system's are kept.
  for (const auto& each : systems) {
    const std::string& name = each.first;
    const Settings on = settings_on_system(entry.settings, systems, name);
    if (!on.submodules.empty() && entry.source.kind != Pin::Kind::git) {
      ctx.fail(top.at(name), ticked(name + ".submodules") + " needs a `git` source");
    } else if (const std::string wrong = check_build_settings(on, true); !wrong.empty()) {
      ctx.fail(top.at(name), "on " + name + ": " + wrong, "see docs/contracts/backends.md");
    }
  }
  entry.settings = settings_on_system(entry.settings, systems, system);

  return entry;
}

} // namespace

namespace {

// The error of a text that is not TOML.
Error parse_failure(const std::exception& error, std::string_view file_name) {
  Context ctx{file_name, std::nullopt};
  if (const auto* wrong = dynamic_cast<const toml::parse_error*>(&error)) {
    std::string what(wrong->description());
    std::replace(what.begin(), what.end(), '\n', ' ');
    if (!what.empty() && what[0] == 'E') {
      what[0] = 'e';
    }
    ctx.fail(wrong->source(), "invalid TOML: " + what);
  } else {
    ctx.fail(Region{}, std::string("invalid TOML: ") + one_line(error.what()));
  }
  return *ctx.error;
}

Result<IndexEntry> parse_file(std::string_view toml_text, std::string_view file_name,
                              std::string_view system, FileKind kind) {
  try {
    const toml::table root = toml::parse(toml_text);
    Context ctx{file_name, std::nullopt};
    IndexEntry entry = read_entry(ctx, root, system, kind);
    if (ctx.error) {
      return std::unexpected(*ctx.error);
    }
    return entry;
  } catch (const std::exception& error) {
    return std::unexpected(parse_failure(error, file_name));
  }
}

// ---------------------------------------------------------------------------- a library's files

constexpr std::string_view of_version[] = {"version", "tag", "rev", "url", "sha256", "withdrawn"};
constexpr std::string_view changes_keys[] = {"patches", "files"};

template <class List>
bool holds(const List& list, std::string_view key) {
  return std::find(std::begin(list), std::end(list), key) != std::end(list);
}

std::string dotted(const std::vector<std::string>& path, std::string_view key) {
  std::string out;
  for (const std::string& part : path) {
    out += part + ".";
  }
  return ticked(out + one_line(key));
}

// Whether `path` is the `options` of a system's table, whose `{ unset = true }` has a meaning of
// its own (index.md, "Settings by system").
bool is_system_options(const std::vector<std::string>& path) {
  return path.size() == 2 && path[1] == "options" && holds(system_names, path[0]);
}

void nothing_to_unset(Context& ctx, const toml::node& value, const std::vector<std::string>& path,
                      std::string_view key) {
  ctx.fail(value.source(), dotted(path, key) + " is not set in " + std::string(library_file) +
                               ", so there is nothing to unset");
}

void refuse_unsets(Context& ctx, const toml::table& own, std::vector<std::string>& path) {
  if (is_system_options(path)) {
    return;
  }
  for (auto&& [key, value] : own) {
    if (is_unset(value)) {
      nothing_to_unset(ctx, value, path, key.str());
    } else if (const toml::table* table = value.as_table()) {
      path.emplace_back(key.str());
      refuse_unsets(ctx, *table, path);
      path.pop_back();
    }
  }
}

// Lays `own`, a version's source.toml, over `common`, its library.toml (index.md, "How a version
// is put together"). The values are moved, so that each still says which file and line it is from.
void lay_over(Context& ctx, toml::table& common, toml::table& own, std::vector<std::string>& path) {
  // A source is one thing: another kind takes the whole place of the one that was there.
  if (path.empty() || (path.size() == 2 && path[0] == "vendor") ||
      (path.size() == 3 && holds(system_names, path[0]) && path[1] == "vendor")) {
    if (own.contains("url")) {
      for (const std::string_view key : {"git", "tag", "rev"}) common.erase(key);
    } else if (own.contains("git")) {
      for (const std::string_view key : {"url", "sha256"}) common.erase(key);
    }
  }
  for (auto&& [key, value] : own) {
    if (is_unset(value) && !is_system_options(path)) {
      if (common.erase(key) == 0) {
        nothing_to_unset(ctx, value, path, key.str());
      }
      continue;
    }
    toml::table* below = common[key].as_table();
    toml::table* table = value.as_table();
    if (table != nullptr && !is_unset(value)) {
      if (below == nullptr || is_unset(*below)) {
        // Laid over nothing: moved whole, once it is known to unset nothing.
        path.emplace_back(key.str());
        refuse_unsets(ctx, *table, path);
        path.pop_back();
      } else {
        path.emplace_back(key.str());
        lay_over(ctx, *below, *table, path);
        path.pop_back();
        continue;
      }
    }
    value.visit([&](auto& typed) { common.insert_or_assign(key, std::move(typed)); });
  }
}

// The text a reader is shown, taken out of the entry.
About take_about(Context& ctx, toml::table& root) {
  About about;
  const Section top{ctx, root, ""};
  for (const auto& [key, into] : {std::pair{"title", &about.title},
                                  std::pair{"description", &about.description},
                                  std::pair{"licence", &about.licence},
                                  std::pair{"homepage", &about.homepage},
                                  std::pair{"documentation", &about.documentation}}) {
    if (auto text = top.text(key)) {
      if (text->find_first_of("\r\n") != std::string::npos) {
        ctx.fail(top.at(key), top.name_of(key) + " must be one line");
      }
      *into = std::move(*text);
    }
    root.erase(key);
  }
  about.categories = top.strings("categories", [](const Region&, std::string&) {});
  root.erase("categories");
  if (const auto packages = top.child("install-first")) {
    packages->check_keys({"apt", "dnf", "pacman", "brew", "winget", "pip"});
    for (auto&& [manager, names] : packages->table) {
      if (ctx.ignored != nullptr && ctx.ignored->contains(&names)) {
        continue;
      }
      if (auto text = packages->text(manager.str())) {
        about.install_first.emplace(manager.str(), std::move(*text));
      }
    }
  }
  root.erase("install-first");
  return about;
}

constexpr std::string_view breaks_at_key = "breaks-at";

// Which number of the library's versions breaks code, taken out of the entry: it says how versions
// are chosen, not how one is built, so no lockfile records it.
std::optional<int> take_breaks_at(Context& ctx, toml::table& root) {
  std::optional<int> out;
  if (const toml::node* node = root.get(breaks_at_key)) {
    const auto* number = node->as_integer();
    if (number == nullptr || number->get() < 0 || number->get() > 4) {
      ctx.fail(node->source(), ticked(breaks_at_key) + " must be a number from 0 to 4",
               "1 is the first number of a version, and 0 says that no release breaks code");
    } else {
      out = static_cast<int>(number->get());
    }
    root.erase(breaks_at_key);
  }
  return out;
}

// ---------------------------------------------------------------------------- an entry in one piece

std::string toml_string(std::string_view text) {
  constexpr std::string_view digits = "0123456789ABCDEF";
  std::string out = "\"";
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\t') {
      out += "\\t";
    } else if (byte < 0x20 || byte == 0x7f) {
      out += "\\u00";
      out += digits[byte >> 4];
      out += digits[byte & 15];
    } else {
      out += c;
    }
  }
  return out + '"';
}

std::string toml_key(std::string_view key) {
  const bool bare = !key.empty() && all_of(key, [](char c) {
    return is_alnum(c) || c == '_' || c == '-';
  });
  return bare ? std::string(key) : toml_string(key);
}

std::string toml_value(const toml::node& node) {
  if (const auto* text = node.as_string()) {
    return toml_string(text->get());
  }
  if (const auto* flag = node.as_boolean()) {
    return flag->get() ? "true" : "false";
  }
  if (const auto* number = node.as_integer()) {
    return std::to_string(number->get());
  }
  std::string items;
  if (const toml::array* array = node.as_array()) {
    for (const toml::node& item : *array) {
      items += (items.empty() ? "" : ", ") + toml_value(item);
    }
    return "[" + items + "]";
  }
  if (const toml::table* table = node.as_table()) {
    for (auto&& [key, value] : *table) {
      items += (items.empty() ? "" : ", ") + toml_key(key.str()) + " = " + toml_value(value);
    }
    return "{ " + items + " }";
  }
  return "\"\""; // a date or a float, which no key of an entry takes
}

// Without the values in `ignored`, which this mud did not read.
void write_table(std::string& out, const toml::table& table, const std::string& path,
                 const std::set<const toml::node*>& ignored) {
  constexpr std::string_view first[] = {"name", "version", "git", "url", "tag", "rev", "sha256"};
  const auto is_table = [](const toml::node& node) { return node.is_table() && !is_unset(node); };
  if (path.empty()) {
    for (const std::string_view key : first) {
      if (const toml::node* value = table.get(key)) {
        out += toml_key(key) + " = " + toml_value(*value) + "\n";
      }
    }
  }
  for (auto&& [key, value] : table) {
    if (!is_table(value) && !(path.empty() && holds(first, key.str())) &&
        !ignored.contains(&value)) {
      out += toml_key(key.str()) + " = " + toml_value(value) + "\n";
    }
  }
  for (auto&& [key, value] : table) {
    if (is_table(value) && !ignored.contains(&value)) {
      const std::string name = path + toml_key(key.str());
      const toml::table& inner = *value.as_table();
      const bool only_tables =
          !inner.empty() && std::all_of(inner.begin(), inner.end(),
                                        [&](auto&& item) {
                                          return is_table(item.second) ||
                                                 ignored.contains(&item.second);
                                        });
      if (!only_tables) {
        out += "\n[" + name + "]\n";
      }
      write_table(out, inner, name + ".", ignored);
    }
  }
}

} // namespace

bool names_host(std::string_view url) {
  if (url.find("::") != std::string_view::npos) {
    return false;
  }
  if (const std::size_t end = url.find("://"); end != std::string_view::npos) {
    const std::string scheme = ascii_lower(url.substr(0, end));
    return !scheme.empty() && is_lower(scheme[0]) && scheme != "file" &&
           all_of(scheme, [](char c) { return is_alnum(c) || c == '+' || c == '.' || c == '-'; });
  }
  const std::size_t at = url.find('@');
  const std::size_t colon = url.find(':');
  return at != std::string_view::npos && colon != std::string_view::npos && at < colon &&
         url.find('/') > colon;
}

Result<std::vector<IndexEntry>> read_library(const LibraryFiles& files, std::string_view system,
                                             UnknownKeys unknown) {
  std::vector<IndexEntry> versions;
  const IndexFile* reading = &files.library;
  try {
    if (files.versions.empty()) {
      return fail(files.library.name + ": the library has no version",
                  "add versions/<version>/" + std::string(source_file));
    }
    for (const LibraryFiles::Version& version : files.versions) {
      // Read for each version, which takes the values out of it.
      reading = &files.library;
      toml::table entry = toml::parse(files.library.text, files.library.name);
      reading = &version.source;
      toml::table own = toml::parse(version.source.text, version.source.name);
      std::set<const toml::node*> ignored;
      Context ctx{version.source.name, std::nullopt,
                  unknown == UnknownKeys::ignored ? &ignored : nullptr};
      for (auto&& [key, value] : entry) {
        (void)value;
        if (holds(of_version, key.str())) {
          ctx.fail(key.source(), ticked(key.str()) + " is true of one version",
                   "set it in the version's " + std::string(source_file));
        }
      }
      for (toml::table* table : {&entry, &own}) {
        for (auto&& [key, value] : *table) {
          (void)value;
          if (holds(changes_keys, key.str())) {
            ctx.fail(key.source(), "unknown key " + ticked(key.str()),
                     "the patches and files of a version are the files in its folders `patches/` "
                     "and `files/`");
          }
        }
      }
      for (const std::string_view key : {std::string_view("name"), std::string_view("title"), breaks_at_key}) {
        if (own.contains(key)) {
          ctx.fail(own.get(key)->source(), ticked(key) + " is the same for every version",
                   "set it in " + std::string(library_file));
        }
      }
      if (!own.contains("version")) {
        ctx.fail(Region{}, "missing required key `version`");
      }
      std::vector<std::string> path;
      lay_over(ctx, entry, own, path);
      About about = take_about(ctx, entry);
      const std::optional<int> breaks_at = take_breaks_at(ctx, entry);
      std::string withdrawn;
      if (auto why = Section{ctx, entry, ""}.text("withdrawn")) {
        withdrawn = one_line(*why);
      }
      entry.erase("withdrawn");
      for (const auto& [key, changes] : {std::pair{"patches", &version.changes.patches},
                                         std::pair{"files", &version.changes.files}}) {
        if (!changes->empty()) {
          toml::table hashes;
          for (const SourceChange& change : *changes) {
            hashes.insert_or_assign(change.path, change.sha256);
          }
          entry.insert_or_assign(key, std::move(hashes));
        }
      }
      if (ctx.error) {
        return std::unexpected(*ctx.error);
      }
      IndexEntry read = read_entry(ctx, entry, system, FileKind::index);
      if (ctx.error) {
        return std::unexpected(*ctx.error);
      }
      read.about = std::move(about);
      read.withdrawn = std::move(withdrawn);
      read.breaks_at = breaks_at;
      read.changes = version.changes;
      write_table(read.text, entry, "", ignored);
      versions.push_back(std::move(read));
    }
  } catch (const std::exception& error) {
    return std::unexpected(parse_failure(error, reading->name));
  }
  return versions;
}

Result<IndexEntry> parse_index_entry(std::string_view toml_text, std::string_view file_name,
                                     std::string_view system) {
  return parse_file(toml_text, file_name, system, FileKind::index);
}

Result<PackageFile> parse_package_file(std::string_view toml_text, std::string_view file_name,
                                       std::string_view system) {
  auto entry = parse_file(toml_text, file_name, system, FileKind::own);
  if (!entry) {
    return std::unexpected(entry.error());
  }
  return PackageFile{std::move(entry->name), std::move(entry->version),
                     std::move(entry->settings)};
}

} // namespace mud

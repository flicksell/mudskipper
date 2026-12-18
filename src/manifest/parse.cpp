// Parses and validates mud.toml. Rules: docs/contracts/manifest.md.
#include "manifest/manifest.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <utility>

#include "tomlplusplus/toml.hpp"

namespace mud {
namespace {

using Keys = std::initializer_list<std::string_view>;
using Region = toml::source_region;

constexpr int cpp_standards[] = {11, 14, 17, 20, 23, 26};
constexpr int c_standards[] = {99, 11, 17, 23};

bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_alnum(char c) { return is_lower(c) || is_digit(c) || (c >= 'A' && c <= 'Z'); }

template <class Allowed>
bool all_of(std::string_view text, Allowed allowed) {
  return std::all_of(text.begin(), text.end(), allowed);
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

std::vector<std::string_view> split(std::string_view text, char separator) {
  std::vector<std::string_view> parts;
  while (true) {
    const std::size_t end = text.find(separator);
    parts.push_back(text.substr(0, end));
    if (end == std::string_view::npos) return parts;
    text.remove_prefix(end + 1);
  }
}

// ^[a-z][a-z0-9_-]{0,63}$
bool valid_name(std::string_view name) {
  return !name.empty() && name.size() <= 64 && is_lower(name[0]) &&
         all_of(name, [](char c) { return is_lower(c) || is_digit(c) || c == '_' || c == '-'; });
}

// ^[a-z0-9][a-z0-9_.+-]*$
bool valid_dependency_name(std::string_view name) {
  const auto allowed = [](char c) {
    return is_lower(c) || is_digit(c) || c == '_' || c == '.' || c == '+' || c == '-';
  };
  return !name.empty() && (is_lower(name[0]) || is_digit(name[0])) && all_of(name, allowed);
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

// The number of single-character edits (insert, delete, replace) between two keys.
std::size_t edit_distance(std::string_view a, std::string_view b) {
  std::vector<std::vector<std::size_t>> cost(a.size() + 1, std::vector<std::size_t>(b.size() + 1));
  for (std::size_t i = 0; i <= a.size(); ++i) cost[i][0] = i;
  for (std::size_t j = 0; j <= b.size(); ++j) cost[0][j] = j;
  for (std::size_t i = 1; i <= a.size(); ++i) {
    for (std::size_t j = 1; j <= b.size(); ++j) {
      const std::size_t replace = cost[i - 1][j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
      cost[i][j] = std::min({cost[i - 1][j] + 1, cost[i][j - 1] + 1, replace});
    }
  }
  return cost[a.size()][b.size()];
}

// The known key nearest to `key` when it is within two edits of it, else empty.
std::string_view closest(std::string_view key, Keys known) {
  std::string_view best;
  std::size_t best_distance = 3;
  for (std::string_view candidate : known) {
    const std::size_t distance = edit_distance(key, candidate);
    if (distance < best_distance) {
      best = candidate;
      best_distance = distance;
    }
  }
  return best;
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

// Keeps the first problem found; the checks after it still run but report nothing.
struct Context {
  std::string_view file;
  std::optional<Error> error;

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
      const std::string_view guess = closest(name, known);
      ctx.fail(key.source(), std::move(message),
               guess.empty() ? std::string() : "did you mean " + ticked(guess) + "?");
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
  std::optional<std::vector<std::string>> paths(std::string_view key) const {
    return strings(key,
                   [&](const Region& where, std::string& item) { check_path(key, where, item); });
  }
  std::vector<std::string> defines(std::string_view key) const {
    auto found = strings(key, [&](const Region& where, std::string& item) {
      if (!valid_define(item)) {
        ctx.fail(where, name_of(key) + " has an invalid definition: " + ticked(item),
                 "write NAME or NAME=VALUE, where NAME is made of letters, digits and `_`");
      } else if (item.find("$<") != std::string::npos) {
        // CMake expands it even when the `$` is escaped, so it cannot be passed through.
        ctx.fail(where,
                 name_of(key) + " has a definition containing `$<`, which CMake would read as "
                                "a generator expression: " +
                     ticked(item),
                 "remove the `$<` from the definition");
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
  if (auto cpp = package.standard("cpp", cpp_standards)) manifest.cpp = *cpp;
  manifest.c = package.standard("c", c_standards);
  // Not used by the build, but still checked for type.
  package.string("description");
  package.string("license");
  package.strings("authors");
  package.string("repository");
}

void read_build(const Section& build, Manifest& manifest) {
  build.check_keys({"defines", "warnings", "warnings-as-errors"});
  manifest.defines = build.defines("defines");
  const auto warnings = build.choice<Warnings>(
      "warnings",
      {{"none", Warnings::none}, {"default", Warnings::standard}, {"all", Warnings::all}});
  if (warnings) manifest.warnings = *warnings;
  if (auto strict = build.boolean("warnings-as-errors")) manifest.warnings_as_errors = *strict;
}

LibSpec read_lib(const Section& lib) {
  lib.check_keys({"type", "sources", "include", "defines"});
  LibSpec spec;
  spec.type = lib.choice<LibType>("type", {{"static", LibType::static_lib},
                                           {"shared", LibType::shared_lib},
                                           {"header-only", LibType::header_only}});
  spec.sources = lib.paths("sources");
  spec.include = lib.paths("include");
  spec.defines = lib.defines("defines");
  return spec;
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
    top.wrong_type(key, *node, "an array of tables", "write it as " + header);
    return specs;
  }
  for (const toml::node& element : *node->as_array()) {
    const Section exe{top.ctx, *element.as_table(), std::string(key), header};
    exe.check_keys({"name", "main", "sources"});
    exe.require("name");
    exe.require("main");
    ExeSpec spec;
    if (auto name = exe.name("name")) spec.name = *name;
    if (auto main = exe.file_path("main")) spec.main = *main;
    if (auto sources = exe.paths("sources")) spec.sources = *sources;
    specs.push_back(std::move(spec));
  }
  return specs;
}

Dependency read_dependency(const Section& parent, const toml::key& key, const toml::node& value) {
  Context& ctx = parent.ctx;
  Dependency dep;
  dep.name = key.str();
  if (!valid_dependency_name(dep.name)) {
    ctx.fail(key.source(), "invalid dependency name " + ticked(dep.name) + " in " + parent.header,
             "a dependency name starts with a lower-case letter or a digit and continues with "
             "lower-case letters, digits, `_`, `.`, `+` or `-`");
    return dep;
  }
  if (value.is_string()) {
    ctx.fail(value.source(),
             "registry dependencies are not supported yet: " + parent.name_of(dep.name),
             "give a source: { git = \"...\" }, { url = \"...\", sha256 = \"...\" } or "
             "{ path = \"...\" }");
    return dep;
  }
  const auto found = parent.child(dep.name);
  if (!found) return dep;
  const Section& spec = *found;
  spec.check_keys(
      {"git", "tag", "rev", "branch", "url", "sha256", "path", "options", "targets", "cpp"},
      {"features", "default-features"});

  const auto git = spec.text("git");
  const auto url = spec.text("url");
  const auto path = spec.text("path");
  if (spec.has("git") + spec.has("url") + spec.has("path") != 1) {
    ctx.fail(value.source(),
             parent.name_of(dep.name) + " needs exactly one of `git`, `url` or `path`");
    return dep;
  }

  const Keys refs = {"tag", "rev", "branch"};
  if (git) {
    if (spec.has("tag") + spec.has("rev") + spec.has("branch") > 1) {
      ctx.fail(value.source(),
               parent.name_of(dep.name) + " takes at most one of `tag`, `rev` or `branch`");
    }
    dep.source = GitSource{*git, spec.text("tag").value_or(""), spec.text("rev").value_or(""),
                           spec.text("branch").value_or("")};
  } else {
    for (std::string_view ref : refs) {
      if (spec.has(ref)) ctx.fail(spec.at(ref), spec.name_of(ref) + " needs a `git` source");
    }
  }
  if (url) {
    if (!spec.has("sha256")) {
      ctx.fail(value.source(),
               parent.name_of(dep.name) + " has a `url` source, which requires `sha256`");
    }
    dep.source = UrlSource{*url, spec.text("sha256").value_or("")};
  } else if (spec.has("sha256")) {
    ctx.fail(spec.at("sha256"), spec.name_of("sha256") + " needs a `url` source");
  }
  if (path) {
    // A path dependency may be absolute or outside the project, but still uses '/'.
    if (path->find('\\') != std::string::npos) {
      ctx.fail(spec.at("path"),
               spec.name_of("path") + " must use `/` as the separator: " + ticked(*path));
    }
    dep.source = PathSource{*path};
  }

  dep.options = spec.options("options");
  const auto targets = spec.strings("targets", [&](const Region& where, std::string& item) {
    if (item.empty()) ctx.fail(where, spec.name_of("targets") + " must not contain an empty name");
  });
  if (targets) dep.targets = *targets;
  dep.cpp = spec.standard("cpp", cpp_standards);
  return dep;
}

// [dependencies] or [dev-dependencies], sorted by name.
std::vector<Dependency> read_dependencies(const Section& top, std::string_view key) {
  std::vector<Dependency> deps;
  const auto section = top.child(key);
  if (!section) return deps;
  for (auto&& [name, value] : section->table) {
    deps.push_back(read_dependency(*section, name, value));
  }
  std::sort(deps.begin(), deps.end(),
            [](const Dependency& a, const Dependency& b) { return a.name < b.name; });
  return deps;
}

Manifest read_manifest(Context& ctx, const toml::table& root) {
  const Section top{ctx, root, "", ""};
  top.check_keys(
      {"package", "build", "lib", "bin", "test", "dependencies", "dev-dependencies", "cmake"},
      {"profile", "overrides"});

  Manifest manifest;
  if (!top.has("package")) ctx.fail(Region{}, "missing required table [package]");
  if (const auto package = top.child("package")) read_package(*package, manifest);
  if (const auto build = top.child("build")) read_build(*build, manifest);
  if (const auto lib = top.child("lib")) manifest.lib = read_lib(*lib);
  manifest.bins = read_exes(top, "bin");
  manifest.tests = read_exes(top, "test");

  manifest.dependencies = read_dependencies(top, "dependencies");
  manifest.dev_dependencies = read_dependencies(top, "dev-dependencies");
  if (const auto dev = top.child("dev-dependencies")) {
    for (const Dependency& dep : manifest.dependencies) {
      if (!dev->has(dep.name)) continue;
      ctx.fail(
          dev->at(dep.name),
          "dependency " + ticked(dep.name) + " is in both [dependencies] and [dev-dependencies]",
          "keep it in [dependencies] only: tests link those too");
    }
  }

  if (const auto cmake = top.child("cmake")) {
    cmake->check_keys({"options", "script"}, {"root"});
    manifest.cmake_options = cmake->options("options");
    manifest.script = cmake->file_path("script");
  }
  return manifest;
}

} // namespace

Result<Manifest> parse_manifest(std::string_view toml_text, std::string_view file_name) {
  try {
    const toml::table root = toml::parse(toml_text);
    Context ctx{file_name, std::nullopt};
    Manifest manifest = read_manifest(ctx, root);
    if (ctx.error) return std::unexpected(*ctx.error);
    return manifest;
  } catch (const toml::parse_error& error) {
    // toml++ writes "Error while parsing <thing>: <what>". Ours are one line, lower-case.
    std::string what(error.description());
    std::replace(what.begin(), what.end(), '\n', ' ');
    if (!what.empty() && what[0] == 'E') what[0] = 'e';
    Context ctx{file_name, std::nullopt};
    ctx.fail(error.source(), "invalid TOML: " + what);
    return std::unexpected(*ctx.error);
  }
}

} // namespace mud

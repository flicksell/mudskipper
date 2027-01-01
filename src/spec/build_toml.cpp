#include "spec/build_toml.hpp"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace mud {
namespace {

using Keys = std::initializer_list<std::string_view>;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string_view describe(const toml::node& node) {
  switch (node.type()) {
    case toml::node_type::string: return "a string";
    case toml::node_type::integer: return "an integer";
    case toml::node_type::floating_point: return "a float";
    case toml::node_type::boolean: return "a boolean";
    case toml::node_type::array: return "an array";
    case toml::node_type::table: return "a table";
    default: return "a date or time";
  }
}

// The recipe of a build system whose libraries are all built with the same commands (backends.md,
// "`autotools` and `meson`"): `build = "autotools"` or "meson"; nullopt for any other `build`.
std::optional<CommandsRecipe> recipe_of(std::string_view build) {
  CommandsRecipe recipe;
  if (build == "autotools") {
    recipe.tools = {"sh", "make"};
    // A configure script made by autoconf passes over an option it does not have.
    recipe.configure = {{"sh", "{source}/configure", "--prefix={prefix}", "--libdir={prefix}/lib",
                         "--disable-shared", "--enable-static", "--with-pic",
                         "--disable-dependency-tracking", "--disable-doc", "--disable-docs",
                         "--disable-nls"}};
    recipe.build = {{"make", "-j{jobs}"}};
    recipe.install = {{"make", "install", "DESTDIR={destdir}"}};
    return recipe;
  }
  if (build == "meson") {
    recipe.tools = {"meson", "ninja"};
    recipe.configure = {{"meson", "setup", ".", "{source}", "--prefix={prefix}", "--libdir=lib",
                         "--buildtype=plain", "--default-library=static", "--wrap-mode=nodownload",
                         "--auto-features=disabled"}};
    recipe.build = {{"meson", "compile", "-j", "{jobs}"}};
    recipe.install = {{"meson", "install"}}; // which reads DESTDIR from the environment
    return recipe;
  }
  return std::nullopt;
}

struct Reader {
  std::optional<TomlProblem> problem;
  std::string prefix; // "windows." in a system table, else empty
  std::set<const toml::node*>* ignored = nullptr; // where unknown keys go instead of failing

  void fail(const toml::node& at, std::string message, std::string help = {}) {
    if (!problem) {
      problem = TomlProblem{std::move(message), std::move(help), at.source()};
    }
  }
  void wrong(const toml::node& at, std::string_view path, std::string_view expected) {
    fail(at, ticked(prefix + std::string(path)) + " must be " + std::string(expected) + ", found " +
                 std::string(describe(at)));
  }

  void check_keys(const toml::table& table, std::string_view path, Keys known) {
    for (auto&& [key, value] : table) {
      bool found = false;
      for (const std::string_view name : known) {
        found = found || name == key.str();
      }
      if (!found && ignored != nullptr) {
        ignored->insert(&value);
      } else if (!found) {
        const std::string name = prefix + std::string(path) + "." + std::string(key.str());
        const bool nested = !prefix.empty() && path == "sources" &&
                            std::ranges::find(system_words, key.str()) != std::end(system_words);
        fail(value, "unknown key " + ticked(name),
             nested ? "a recipe in " + ticked(prefix.substr(0, prefix.size() - 1)) +
                          " applies on that system only: put these files, defines and links in " +
                          ticked(prefix + "sources") + " itself"
                    : "the keys of " + ticked(path) + " are in docs/contracts/backends.md");
      }
    }
  }

  std::vector<std::string> strings(const toml::table& table, std::string_view key,
                                   std::string_view path) {
    std::vector<std::string> out;
    const toml::node* node = table.get(key);
    if (node == nullptr) {
      return out;
    }
    const std::string full =
        path.empty() ? std::string(key) : std::string(path) + "." + std::string(key);
    const toml::array* array = node->as_array();
    if (array == nullptr) {
      wrong(*node, full, "an array of strings");
      return out;
    }
    for (const toml::node& item : *array) {
      if (const auto* text = item.as_string()) {
        out.push_back(text->get());
      } else {
        wrong(item, full, "an array of strings");
      }
    }
    return out;
  }

  std::vector<CommandsRecipe::Command> commands(const toml::table& table, std::string_view key) {
    std::vector<CommandsRecipe::Command> out;
    const toml::node* node = table.get(key);
    if (node == nullptr) {
      return out;
    }
    const std::string full = "commands." + std::string(key);
    const toml::array* array = node->as_array();
    if (array == nullptr) {
      wrong(*node, full, "an array of commands, each an array of strings");
      return out;
    }
    for (const toml::node& item : *array) {
      const toml::array* words = item.as_array();
      if (words == nullptr) {
        wrong(item, full, "an array of commands, each an array of strings");
        continue;
      }
      CommandsRecipe::Command command;
      for (const toml::node& word : *words) {
        if (const auto* text = word.as_string()) {
          command.push_back(text->get());
        } else {
          wrong(word, full, "an array of commands, each an array of strings");
        }
      }
      out.push_back(std::move(command));
    }
    return out;
  }

  const toml::table* table_at(const toml::table& parent, std::string_view key,
                              std::string_view path) {
    const toml::node* node = parent.get(key);
    if (node == nullptr) {
      return nullptr;
    }
    if (const toml::table* table = node->as_table()) {
      return table;
    }
    wrong(*node, path, "a table");
    return nullptr;
  }

  SourcesPart part(const toml::table& table, std::string_view path) {
    return SourcesPart{strings(table, "files", path), strings(table, "defines", path),
                       strings(table, "links", path)};
  }
};

} // namespace

std::optional<TomlProblem> read_build_settings(const toml::table& table, Settings& settings,
                                               std::string_view system,
                                               std::set<const toml::node*>* ignored) {
  Reader reader;
  reader.ignored = ignored;
  if (!system.empty()) {
    reader.prefix = std::string(system) + ".";
  }
  if (const toml::node* node = table.get("build")) {
    if (const auto* text = node->as_string()) {
      settings.build = text->get();
    } else {
      reader.wrong(*node, "build", "a string");
    }
  }
  settings.deps = reader.strings(table, "deps", "");
  if (const toml::table* sources = reader.table_at(table, "sources", "sources")) {
    if (system.empty()) {
      reader.check_keys(*sources, "sources",
                        {"files", "include", "headers", "defines", "links", "deps", "linux",
                         "macos", "windows", "unix", "libraries"});
    } else {
      reader.check_keys(*sources, "sources",
                        {"files", "include", "headers", "defines", "links", "deps", "libraries"});
    }
    SourcesRecipe recipe;
    recipe.all = reader.part(*sources, "sources");
    recipe.include = reader.strings(*sources, "include", "sources");
    recipe.headers = reader.strings(*sources, "headers", "sources");
    recipe.deps = reader.strings(*sources, "deps", "sources");
    for (const std::string_view os : system_words) {
      const std::string path = "sources." + std::string(os);
      if (const toml::table* part = reader.table_at(*sources, os, path)) {
        reader.check_keys(*part, path, {"files", "defines", "links"});
        recipe.platform[std::string(os)] = reader.part(*part, path);
      }
    }
    if (const toml::table* libraries =
            reader.table_at(*sources, "libraries", "sources.libraries")) {
      for (auto&& [key, value] : *libraries) {
        const std::string path = "sources.libraries." + std::string(key.str());
        const toml::table* library = value.as_table();
        if (library == nullptr) {
          reader.wrong(value, path, "a table");
          continue;
        }
        reader.check_keys(*library, path, {"files", "include", "headers", "defines", "links"});
        recipe.libraries[std::string(key.str())] =
            SourcesLibrary{reader.part(*library, path), reader.strings(*library, "include", path),
                           reader.strings(*library, "headers", path)};
      }
    }
    settings.sources = std::move(recipe);
  }
  // What the table gives is laid over the build system's recipe: `args` and `tools` are added,
  // and a step it gives replaces the recipe's.
  const std::optional<CommandsRecipe> known = recipe_of(settings.build);
  if (known) {
    settings.build = "commands";
    settings.commands = known;
  }
  if (const toml::table* commands = reader.table_at(table, "commands", "commands")) {
    reader.check_keys(*commands, "commands",
                      {"tools", "deps", "args", "configure", "build", "install"});
    CommandsRecipe recipe = known.value_or(CommandsRecipe{});
    for (std::string& tool : reader.strings(*commands, "tools", "commands")) {
      recipe.tools.push_back(std::move(tool));
    }
    recipe.deps = reader.strings(*commands, "deps", "commands");
    for (const auto& [key, step] : {std::pair{"configure", &recipe.configure},
                                    std::pair{"build", &recipe.build},
                                    std::pair{"install", &recipe.install}}) {
      if (commands->contains(key)) {
        *step = reader.commands(*commands, key);
      }
    }
    if (const toml::node* args = commands->get("args")) {
      if (!known || commands->contains("configure")) {
        reader.fail(*args, ticked(reader.prefix + "commands.args") +
                               " is added to the `configure` command of `build = \"autotools\"` or "
                               "`build = \"meson\"`",
                    "a recipe with a `configure` of its own gives the arguments there");
      } else {
        for (std::string& arg : reader.strings(*commands, "args", "commands")) {
          recipe.configure.front().push_back(std::move(arg));
        }
      }
    }
    settings.commands = std::move(recipe);
  }
  return reader.problem;
}

std::string system_table_refusal(std::string_view key) {
  for (const std::string_view source : {"name", "version", "git", "tag", "rev", "branch", "url",
                                        "sha256", "repositories", "path"}) {
    if (key == source) {
      return "the source and the version are the same on every system; a system table holds "
             "settings only";
    }
  }
  if (key == "find") {
    return "`find` says what a CMake package name means, which is the same on every system";
  }
  if (std::ranges::find(system_words, key) != std::end(system_words)) {
    return "system tables do not nest";
  }
  return {};
}

} // namespace mud

#include "spec/spec.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/credentials.hpp"
#include "util/hash.hpp"
#include "util/links.hpp"

namespace mud {
namespace {

constexpr std::string_view git_prefix = "git+";
constexpr std::string_view url_prefix = "url+";
constexpr std::string_view path_prefix = "path+";
constexpr std::string_view sha256_prefix = "sha256=";
constexpr std::size_t commit_length = 40;
constexpr std::size_t sha256_length = 64;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_lower_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) {
           return is_digit(c) || (c >= 'a' && c <= 'f');
         });
}

std::string ascii_lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

// Every key of `from` set in `onto`, replacing the value of a key that is already there.
template <class Table> void lay_over(Table& onto, const Table& from) {
  for (const auto& [key, value] : from) {
    onto.insert_or_assign(key, value);
  }
}

// The numbers of a version, as their digits. Empty when `text` is not a version.
std::vector<std::string_view> version_numbers(std::string_view text) {
  std::vector<std::string_view> numbers;
  std::size_t begin = 0;
  for (;;) {
    const std::size_t end = std::min(text.find('.', begin), text.size());
    const std::string_view number = text.substr(begin, end - begin);
    if (number.empty() || !std::all_of(number.begin(), number.end(), is_digit) ||
        numbers.size() == 4) {
      return {};
    }
    numbers.push_back(number);
    if (end == text.size()) {
      return numbers;
    }
    begin = end + 1;
  }
}

// Compares two runs of digits as numbers of any size: once leading zeros are gone, the longer
// one is the higher, and two of the same length compare as text.
int compare_numbers(std::string_view a, std::string_view b) {
  a.remove_prefix(std::min(a.find_first_not_of('0'), a.size()));
  b.remove_prefix(std::min(b.find_first_not_of('0'), b.size()));
  if (a.size() != b.size()) {
    return a.size() < b.size() ? -1 : 1;
  }
  const int order = a.compare(b);
  return (order > 0) - (order < 0);
}

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

bool is_word(std::string_view text) {
  return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           c == '.' || c == '+' || c == '-';
  });
}

// What is wrong with a path or glob of a `sources` recipe, or empty.
std::string path_problem(std::string_view path) {
  if (path.empty()) {
    return "is empty";
  }
  if (path.find("$<") != std::string_view::npos) {
    return "contains `$<`, which CMake would read as a generator expression";
  }
  if (path.find('\\') != std::string_view::npos) {
    return "must use `/` as the separator";
  }
  if (path.front() == '/' || (path.size() >= 2 && path[1] == ':')) {
    return "must be relative to the source folder";
  }
  std::size_t begin = 0;
  while (begin <= path.size()) {
    const std::size_t end = std::min(path.find('/', begin), path.size());
    if (path.substr(begin, end - begin) == "..") {
      return "must not contain `..`";
    }
    begin = end + 1;
  }
  return {};
}

std::string check_part(const SourcesPart& part, std::string_view where) {
  for (const std::string& glob : part.files) {
    if (std::string problem = path_problem(glob); !problem.empty()) {
      return std::string(where) + ".files: " + ticked(glob) + " " + problem;
    }
  }
  for (const std::string& define : part.defines) {
    if (define.empty() || define.front() == '=' || define.find("$<") != std::string::npos) {
      return std::string(where) + ".defines: " + ticked(define) + " is not NAME or NAME=VALUE";
    }
    if (const std::string_view problem = define_problem(define); !problem.empty()) {
      return std::string(where) + ".defines: " + ticked(define) + " " + std::string(problem);
    }
  }
  for (const std::string& link : part.links) {
    if (const std::string_view problem = link_problem(link); !problem.empty()) {
      return std::string(where) + ".links: " + ticked(link) + " " + std::string(problem) + ": " +
             std::string(link_help);
    }
  }
  return {};
}

std::string check_sources(const SourcesRecipe& recipe) {
  for (const std::string& folder : recipe.include) {
    if (std::string problem = path_problem(folder); !problem.empty()) {
      return "`sources.include`: " + ticked(folder) + " " + problem;
    }
  }
  for (const std::string& glob : recipe.headers) {
    if (std::string problem = path_problem(glob); !problem.empty()) {
      return "`sources.headers`: " + ticked(glob) + " " + problem;
    }
  }
  if (std::string problem = check_part(recipe.all, "`sources"); !problem.empty()) {
    return problem.insert(problem.find(':'), "`");
  }
  for (const std::string& dep : recipe.deps) {
    if (!is_package_name(dep)) {
      return "`sources.deps`: " + ticked(dep) + " is not a package name";
    }
  }
  for (const auto& [os, part] : recipe.platform) {
    if (std::ranges::find(system_words, os) == std::end(system_words)) {
      return "`sources." + os + "` is not a platform: use `windows`, `macos`, `linux` or `unix`";
    }
    if (std::string problem = check_part(part, "`sources." + os); !problem.empty()) {
      return problem.insert(problem.find(':'), "`");
    }
  }
  std::set<std::string> lowered;
  for (const auto& [name, library] : recipe.libraries) {
    const std::string where = "sources.libraries." + name;
    if (!is_word(name)) {
      return ticked(where) + ": " + ticked(name) +
             " is not a library name (letters, digits, `_ . + -`)";
    }
    if (!lowered.insert(ascii_lower(name)).second) {
      return ticked(where) + ": another library differs from it only in case";
    }
    for (const std::string& folder : library.include) {
      if (std::string problem = path_problem(folder); !problem.empty()) {
        return ticked(where + ".include") + ": " + ticked(folder) + " " + problem;
      }
    }
    for (const std::string& glob : library.headers) {
      if (std::string problem = path_problem(glob); !problem.empty()) {
        return ticked(where + ".headers") + ": " + ticked(glob) + " " + problem;
      }
    }
    if (std::string problem = check_part(library.all, "`" + where); !problem.empty()) {
      return problem.insert(problem.find(':'), "`");
    }
  }
  return {};
}

// An entry of the index is read by mud 0.1.1 too, which takes a platform package for a library of
// that name and refuses a framework.
std::string index_recipe_problem(const SourcesRecipe& recipe) {
  if (recipe.platform.contains("unix")) {
    return "`sources.unix` cannot be used in the index yet, since mud 0.1.1 does not know it: use "
           "`linux` and `macos`";
  }
  std::vector<std::string> links = recipe.all.links;
  for (const auto& each : recipe.platform) {
    links.insert(links.end(), each.second.links.begin(), each.second.links.end());
  }
  for (const auto& each : recipe.libraries) {
    links.insert(links.end(), each.second.all.links.begin(), each.second.all.links.end());
  }
  for (const std::string& link : links) {
    if (is_platform_package(link) || link.find(' ') != std::string::npos) {
      return "`sources.links`: " + ticked(link) + " cannot be used in the index yet: mud 0.1.1 does "
             "not know it";
    }
  }
  return {};
}

constexpr std::string_view command_placeholders[] = {
    "prefix", "destdir", "source", "build", "jobs", "cc", "cxx", "cflags", "cxxflags", "ldflags"};

std::string check_commands(const CommandsRecipe& recipe) {
  for (const std::string& tool : recipe.tools) {
    if (!is_word(tool)) {
      return "`commands.tools`: " + ticked(tool) +
             " is not a program name (letters, digits, `_ . + -`)";
    }
  }
  for (const std::string& dep : recipe.deps) {
    if (!is_package_name(dep)) {
      return "`commands.deps`: " + ticked(dep) + " is not a package name";
    }
  }
  if (recipe.build.empty() || recipe.install.empty()) {
    return "`commands` needs `build` and `install` commands";
  }
  const auto check_step = [&](const std::vector<CommandsRecipe::Command>& step,
                              std::string_view step_name) -> std::string {
    const std::string where = "`commands." + std::string(step_name) + "`";
    for (const CommandsRecipe::Command& command : step) {
      if (command.empty() || command.front().empty()) {
        return where + " has an empty command";
      }
      const std::string& program = command.front();
      const bool own_script = program.starts_with("{source}/") || program.starts_with("{build}/");
      if (!own_script &&
          std::find(recipe.tools.begin(), recipe.tools.end(), program) == recipe.tools.end()) {
        return where + ": " + ticked(program) +
               " is not in `commands.tools`; a command starts with a tool or with "
               "`{source}/` or `{build}/`";
      }
      // The library's own script stays inside its folder: `{source}/../x` is any program.
      if (own_script) {
        const std::string_view script = std::string_view(program).substr(program.find('/') + 1);
        std::string problem = path_problem(script);
        if (problem.empty() && script.find_first_of("{}") != std::string_view::npos) {
          problem = "has a placeholder after `{source}/` or `{build}/`";
        }
        if (!problem.empty()) {
          return where + ": the program " + ticked(program) + " " + problem;
        }
      }
      for (const std::string& argument : command) {
        auto names = placeholders_in(argument);
        if (!names) {
          return where + ": " + names.error().message;
        }
        for (const std::string& name : *names) {
          const bool known =
              std::find(std::begin(command_placeholders), std::end(command_placeholders), name) !=
              std::end(command_placeholders);
          const bool dep = name.starts_with("deps.") &&
                           std::find(recipe.deps.begin(), recipe.deps.end(), name.substr(5)) !=
                               recipe.deps.end();
          if (!known && !dep) {
            return where + ": unknown placeholder " + ticked("{" + name + "}") +
                   (name.starts_with("deps.") ? ", which names no package in `commands.deps`"
                                              : std::string());
          }
        }
      }
    }
    return {};
  };
  for (const auto& [step, name] :
       {std::pair{&recipe.configure, "configure"}, std::pair{&recipe.build, "build"},
        std::pair{&recipe.install, "install"}}) {
    if (std::string problem = check_step(*step, name); !problem.empty()) {
      return problem;
    }
  }
  return {};
}

} // namespace

std::string check_subdir(std::string_view subdir) {
  if (subdir.empty()) {
    return {};
  }
  if (subdir.find("$<") != std::string_view::npos) {
    return "contains `$<`, which CMake would read as a generator expression";
  }
  if (subdir.find('\\') != std::string_view::npos) {
    return "must use `/` as the separator";
  }
  if (subdir.front() == '/' || (subdir.size() >= 2 && subdir[1] == ':')) {
    return "must be relative to the source root";
  }
  std::size_t begin = 0;
  while (begin <= subdir.size()) {
    const std::size_t end = std::min(subdir.find('/', begin), subdir.size());
    const std::string_view part = subdir.substr(begin, end - begin);
    if (part == "..") {
      return "must not contain `..`";
    }
    if (part.empty() || part == ".") {
      return "must not have an empty or `.` part";
    }
    begin = end + 1;
  }
  return {};
}

std::string check_build_settings(const Settings& settings, bool in_index) {
  if (std::string problem = check_subdir(settings.subdir); !problem.empty()) {
    return "`subdir` " + problem + ": " + ticked(settings.subdir);
  }
  const std::string& build = settings.build;
  if (!build.empty() && build != "cmake" && build != "sources" && build != "commands") {
    return "`build` must be \"cmake\", \"sources\", \"autotools\", \"meson\" or \"commands\", found " +
           ticked(build);
  }
  if (settings.sources && build != "sources") {
    return "`sources` needs `build = \"sources\"`";
  }
  if (settings.commands && build != "commands") {
    return "`commands` needs `build = \"commands\"`";
  }
  if (!settings.deps.empty() && (build == "sources" || build == "commands")) {
    return "`deps` is for a CMake build; a recipe lists them as `" + build + ".deps`";
  }
  for (const std::string& dep : settings.deps) {
    if (!is_package_name(dep)) {
      return "`deps`: " + ticked(dep) + " is not a package name";
    }
  }
  if (build == "sources") {
    if (!settings.sources) {
      return "`build = \"sources\"` needs a `sources` table";
    }
    if (std::string problem = check_sources(*settings.sources); !problem.empty() || !in_index) {
      return problem;
    }
    return index_recipe_problem(*settings.sources);
  }
  if (build == "commands") {
    if (!settings.commands) {
      return "`build = \"commands\"` needs a `commands` table";
    }
    // Which is asked of the library, and not of a configure (interception.md, "Shared libraries").
    if (std::ranges::any_of(settings.options, [&](const auto& option) {
          return in_index || option.first != shared_option;
        })) {
      return "`options` cannot be used with `build = \"commands\"`: there is no CMake configure";
    }
    if (!settings.vendor.empty()) {
      return "`vendor` cannot be used with `build = \"commands\"`";
    }
    return check_commands(*settings.commands);
  }
  return {};
}

namespace {

// Walks `argument`: literal text to `text`, each placeholder name to `name`.
template <class Text, class Name>
Result<void> walk_placeholders(std::string_view argument, Text text, Name name) {
  std::size_t at = 0;
  while (at < argument.size()) {
    const char c = argument[at];
    if ((c == '{' || c == '}') && at + 1 < argument.size() && argument[at + 1] == c) {
      text(std::string_view(&argument[at], 1));
      at += 2;
      continue;
    }
    if (c == '}') {
      return fail("unmatched `}` in " + ticked(argument), "write `}}` for a literal `}`");
    }
    if (c == '{') {
      const std::size_t close = argument.find_first_of("{}", at + 1);
      if (close == std::string_view::npos || argument[close] != '}') {
        return fail("unmatched `{` in " + ticked(argument), "write `{{` for a literal `{`");
      }
      const std::string_view inner = argument.substr(at + 1, close - at - 1);
      if (inner.empty()) {
        return fail("empty placeholder `{}` in " + ticked(argument));
      }
      if (auto done = name(inner); !done) {
        return done;
      }
      at = close + 1;
      continue;
    }
    const std::size_t next = std::min(argument.find_first_of("{}", at), argument.size());
    text(argument.substr(at, next - at));
    at = next;
  }
  return {};
}

} // namespace

Result<std::vector<std::string>> placeholders_in(std::string_view argument) {
  std::vector<std::string> names;
  auto walked = walk_placeholders(
      argument, [](std::string_view) {},
      [&](std::string_view inner) -> Result<void> {
        names.emplace_back(inner);
        return {};
      });
  if (!walked) {
    return std::unexpected(walked.error());
  }
  return names;
}

Result<std::string> expand_placeholders(std::string_view argument,
                                        const std::map<std::string, std::string>& values) {
  std::string out;
  auto walked = walk_placeholders(
      argument, [&](std::string_view text) { out.append(text); },
      [&](std::string_view inner) -> Result<void> {
        const auto it = values.find(std::string(inner));
        if (it == values.end()) {
          return fail("unknown placeholder " + ticked("{" + std::string(inner) + "}") + " in " +
                      ticked(argument));
        }
        out.append(it->second);
        return {};
      });
  if (!walked) {
    return std::unexpected(walked.error());
  }
  return out;
}

std::string to_source_string(const Pin& pin) {
  if (pin.kind == Pin::Kind::path) {
    return std::string(path_prefix).append(pin.url);
  }
  if (pin.kind == Pin::Kind::url) {
    return source_identity(pin);
  }
  std::string text(git_prefix);
  text.append(pin.url);
  if (!pin.ref_kind.empty()) {
    text.append("?").append(pin.ref_kind).append("=").append(pin.ref);
  }
  return text.append("#").append(pin.commit);
}

Result<Pin> parse_source_string(std::string_view text) {
  // Takes its own copy of `text`: the message shows the string whole.
  const auto invalid = [text](std::string_view why) {
    return fail(std::string("invalid source \"").append(without_credentials(text)).append("\": ").append(why), {},
                exit_usage);
  };

  Pin pin;
  if (text.starts_with(path_prefix)) {
    // A folder is pinned to nothing: what follows is the path as written.
    pin.kind = Pin::Kind::path;
    pin.url = text.substr(path_prefix.size());
    if (pin.url.empty()) {
      return invalid("it has no path");
    }
    return pin;
  }
  if (text.starts_with(git_prefix)) {
    pin.kind = Pin::Kind::git;
  } else if (text.starts_with(url_prefix)) {
    pin.kind = Pin::Kind::url;
  } else {
    return invalid("it must start with \"git+\", \"url+\" or \"path+\"");
  }
  text.remove_prefix(git_prefix.size()); // both prefixes have the same length

  // What was pinned follows the last '#': neither a commit nor a hash can hold one, while a
  // URL and a tag can.
  const std::size_t hash = text.rfind('#');
  if (hash == std::string_view::npos) {
    return invalid("it has no \"#\" followed by what it is pinned to");
  }
  std::string_view asked = text.substr(0, hash);
  const std::string_view pinned = text.substr(hash + 1);

  if (pin.kind == Pin::Kind::url) {
    if (!pinned.starts_with(sha256_prefix) ||
        !is_lower_hex(pinned.substr(sha256_prefix.size()), sha256_length)) {
      return invalid("\"#sha256=\" and 64 lower-case hexadecimal characters must end it");
    }
    pin.sha256 = pinned.substr(sha256_prefix.size());
  } else {
    if (!is_lower_hex(pinned, commit_length)) {
      return invalid("\"#\" and a full commit, 40 lower-case hexadecimal characters, must end it");
    }
    pin.commit = pinned;

    // A git ref cannot hold '?', so the last '?' starts the ref when a ref kind follows it.
    // Otherwise it belongs to the URL.
    const std::size_t question = asked.rfind('?');
    if (question != std::string_view::npos) {
      const std::string_view ref = asked.substr(question + 1);
      for (const std::string_view kind : {"tag", "branch", "rev"}) {
        if (ref.starts_with(kind) && ref.substr(kind.size()).starts_with("=")) {
          pin.ref_kind = kind;
          pin.ref = ref.substr(kind.size() + 1);
          asked = asked.substr(0, question);
          break;
        }
      }
      if (!pin.ref_kind.empty() && pin.ref.empty()) {
        return invalid("its " + pin.ref_kind + " is empty");
      }
      if (pin.ref_kind == "rev" && ascii_lower(pin.ref) != pin.commit) {
        return invalid("its rev is not the commit it is pinned to");
      }
    }
  }

  if (asked.empty()) {
    return invalid("it has no URL");
  }
  // An older mud wrote what the manifest or a declaration had there.
  pin.url = without_credentials(asked);
  return pin;
}

std::string source_identity(const Pin& pin) {
  if (pin.kind == Pin::Kind::path) {
    return std::string(path_prefix).append(pin.dir).append("#").append(pin.fingerprint);
  }
  if (!pin.changes.empty()) {
    // Their names and hashes, each on a line of its own, so that no two lists read the same.
    std::string list;
    for (const auto& [kind, changes] :
         {std::pair{"patch ", &pin.changes.patches}, std::pair{"file ", &pin.changes.files}}) {
      for (const SourceChange& change : *changes) {
        list.append(kind).append(change.sha256).append(" ").append(change.path).append("\n");
      }
    }
    Pin plain = pin;
    plain.changes = {};
    return source_identity(plain).append("&changes=").append(sha256_hex(list));
  }
  if (pin.kind == Pin::Kind::url) {
    return std::string(url_prefix).append(pin.url).append("#").append(sha256_prefix).append(
        pin.sha256);
  }
  std::string identity = std::string(git_prefix).append(pin.url).append("#").append(pin.commit);
  if (pin.submodules.all) {
    identity.append("&submodules=*");
  } else if (!pin.submodules.paths.empty()) {
    std::vector<std::string> paths = pin.submodules.paths;
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    identity.append("&submodules=");
    for (std::size_t i = 0; i < paths.size(); ++i) {
      identity.append(i == 0 ? "" : ",").append(paths[i]);
    }
  }
  return identity;
}

std::string check_submodule_path(std::string_view path) {
  if (path.empty()) {
    return "must not be empty";
  }
  if (path.front() == '/' || path.back() == '/') {
    return "must be relative, without a leading or trailing `/`";
  }
  for (const char c : path) {
    const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || is_digit(c) ||
                         c == '_' || c == '.' || c == '+' || c == '-' || c == '@' || c == '/';
    if (!allowed) {
      return "may hold only letters, digits, `/`, `_`, `.`, `+`, `-` and `@`";
    }
  }
  std::size_t begin = 0;
  for (;;) {
    const std::size_t end = std::min(path.find('/', begin), path.size());
    const std::string_view segment = path.substr(begin, end - begin);
    if (segment.empty() || segment == "." || segment == "..") {
      return "must not have an empty, `.` or `..` segment";
    }
    if (end == path.size()) {
      return {};
    }
    begin = end + 1;
  }
}

std::string source_id(const Pin& pin) {
  // Changed when the files a commit is checked out as change: 2 since they are the committed bytes,
  // 3 since they have the line ends the source's own .gitattributes asks for.
  constexpr std::string_view git_files = "3\n";
  const std::string identity = source_identity(pin);
  return sha256_hex(pin.kind == Pin::Kind::git ? std::string(git_files) + identity : identity)
      .substr(0, 16);
}

Settings merge_settings(const Settings& base, const Settings& over) {
  Settings merged = base;
  for (const std::string& key : over.unset_options) {
    merged.options.erase(key);
  }
  lay_over(merged.options, over.options);
  // What `over` unsets stays unset under whatever is laid over the result; what it sets is no
  // longer unset.
  for (const auto& entry : over.options) {
    merged.unset_options.erase(entry.first);
  }
  merged.unset_options.insert(over.unset_options.begin(), over.unset_options.end());
  lay_over(merged.aliases, over.aliases);
  lay_over(merged.find_variables, over.find_variables);
  lay_over(merged.vendor, over.vendor);
  if (!over.targets.empty()) {
    merged.targets = over.targets;
  }
  if (!over.subdir.empty()) {
    merged.subdir = over.subdir;
  }
  if (!over.find.empty()) {
    merged.find = over.find;
  }
  if (!over.module_only.empty()) {
    merged.module_only = over.module_only;
  }
  if (!over.components.empty()) {
    merged.components = over.components;
  }
  if (!over.submodules.empty()) {
    merged.submodules = over.submodules;
  }
  if (over.cpp) {
    merged.cpp = over.cpp;
  }
  if (over.trim) {
    merged.trim = over.trim;
  }
  if (!over.build.empty()) {
    merged.build = over.build;
    // Choosing another way to build drops the recipe of the one below: a library built from a
    // recipe on two systems can be built with its CMake build on the third.
    if (over.build != "sources") {
      merged.sources.reset();
    }
    if (over.build != "commands") {
      merged.commands.reset();
    }
    if (over.build != "cmake") {
      merged.deps.clear();
    }
  }
  if (!over.deps.empty()) {
    merged.deps = over.deps;
  }
  if (over.sources) {
    merged.sources = over.sources;
  }
  if (over.commands) {
    merged.commands = over.commands;
  }
  return merged;
}

bool is_cmake_true(std::string_view value) {
  std::string upper(value);
  std::transform(upper.begin(), upper.end(), upper.begin(),
                 [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
  if (upper == "ON" || upper == "YES" || upper == "TRUE" || upper == "Y") {
    return true;
  }
  return !upper.empty() && std::all_of(upper.begin(), upper.end(), is_digit) &&
         upper.find_first_not_of('0') != std::string::npos;
}

bool asks_for_shared(const Settings& settings) {
  const auto option = settings.options.find(std::string(shared_option));
  return option != settings.options.end() && is_cmake_true(option->second);
}

std::string_view host_system() {
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#else
  return "linux";
#endif
}

bool means_system(std::string_view word, std::string_view system) {
  return word == "unix" ? system != "windows" : word == system;
}

namespace {
std::string& other_system() {
  static std::string system;
  return system;
}
} // namespace

std::string_view target_system() {
  return other_system().empty() ? host_system() : std::string_view(other_system());
}

void set_target_system(std::string system) { other_system() = std::move(system); }

Settings settings_on_system(const Settings& top, const std::map<std::string, Settings>& systems,
                            std::string_view system) {
  std::vector<std::string> words;
  if (means_system("unix", system)) words.emplace_back("unix");
  if (system != "unix") words.emplace_back(system);
  Settings settings = top;
  for (const std::string& word : words) {
    if (const auto table = systems.find(word); table != systems.end()) {
      settings = merge_settings(settings, table->second);
    }
  }
  if (settings.sources) {
    SourcesRecipe& recipe = *settings.sources;
    for (const std::string& word : words) {
      const auto part = recipe.platform.find(word);
      if (part == recipe.platform.end()) continue;
      const auto append = [](std::vector<std::string>& onto, const std::vector<std::string>& from) {
        onto.insert(onto.end(), from.begin(), from.end());
      };
      append(recipe.all.files, part->second.files);
      append(recipe.all.defines, part->second.defines);
      append(recipe.all.links, part->second.links);
    }
    recipe.platform.clear();
  }
  return settings;
}

std::string_view define_problem(std::string_view define) {
  if (define.find("$<") != std::string_view::npos) {
    // CMake expands it even when the `$` is escaped, so it cannot be passed through.
    return "contains `$<`, which CMake would read as a generator expression";
  }
  for (std::size_t at = 0; (at = define.find("$(", at)) != std::string_view::npos;) {
    at += 2;
    const std::size_t end = define.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_", at);
    if (end != std::string_view::npos && define[end] == ')') {
      return "contains `$(...)`, which CMake would leave as it is for `make` to read";
    }
  }
  // A compiler reads a definition as a `#define` line.
  if (define.find_first_of("\r\n") != std::string_view::npos) {
    return "holds a line break, where the compiler would end the definition";
  }
  if (define.ends_with('\\')) {
    return "ends in `\\`, which the compiler would read as a line that goes on";
  }
  return {};
}

bool is_package_name(std::string_view name) {
  const auto lower_or_digit = [](char c) { return (c >= 'a' && c <= 'z') || is_digit(c); };
  return !name.empty() && lower_or_digit(name.front()) &&
         std::all_of(name.begin(), name.end(), [&](char c) {
           return lower_or_digit(c) || c == '_' || c == '.' || c == '+' || c == '-';
         });
}

bool is_version(std::string_view text) { return !version_numbers(text).empty(); }

namespace {

struct LibraryVersion {
  std::vector<std::string_view> numbers; // empty: not a version
  char letter = 0;
  std::optional<std::string_view> prerelease;
};

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

LibraryVersion read_library_version(std::string_view text) {
  LibraryVersion version;
  if (const std::size_t dash = text.find('-'); dash != std::string_view::npos) {
    version.prerelease = text.substr(dash + 1);
    text = text.substr(0, dash);
    // Letters and digits, with one `.` or `-` between two groups of them.
    char before = '-';
    for (const char c : *version.prerelease) {
      const bool separator = c == '.' || c == '-';
      if (!(is_digit(c) || is_letter(c) || (separator && before != '.' && before != '-'))) {
        return {};
      }
      before = c;
    }
    if (before == '.' || before == '-') {
      return {};
    }
  }
  if (text.size() > 1 && text.back() >= 'a' && text.back() <= 'z') {
    version.letter = text.back();
    text.remove_suffix(1);
  }
  version.numbers = version_numbers(text);
  return version;
}

// The next run of digits or of letters of a pre-release; empty at its end.
std::string_view next_run(std::string_view& text) {
  while (!text.empty() && !is_digit(text.front()) && !is_letter(text.front())) {
    text.remove_prefix(1);
  }
  std::size_t size = 0;
  if (!text.empty()) {
    const bool digits = is_digit(text.front());
    while (size < text.size() && (digits ? is_digit(text[size]) : is_letter(text[size]))) {
      ++size;
    }
  }
  const std::string_view run = text.substr(0, size);
  text.remove_prefix(size);
  return run;
}

int compare_prereleases(std::string_view a, std::string_view b) {
  for (;;) {
    const std::string_view left = next_run(a);
    const std::string_view right = next_run(b);
    if (left.empty() || right.empty()) {
      return static_cast<int>(!left.empty()) - static_cast<int>(!right.empty());
    }
    const bool numbers = is_digit(left.front());
    if (numbers != is_digit(right.front())) {
      return numbers ? -1 : 1;
    }
    const int order = numbers ? compare_numbers(left, right) : left.compare(right);
    if (order != 0) {
      return order < 0 ? -1 : 1;
    }
  }
}

} // namespace

bool is_library_version(std::string_view text) {
  return !read_library_version(text).numbers.empty();
}

bool is_prerelease(std::string_view version) {
  return read_library_version(version).prerelease.has_value();
}

int compare_versions(std::string_view a, std::string_view b) {
  const LibraryVersion first = read_library_version(a);
  const LibraryVersion second = read_library_version(b);
  const std::vector<std::string_view>& left = first.numbers;
  const std::vector<std::string_view>& right = second.numbers;
  for (std::size_t index = 0; index < std::max(left.size(), right.size()); ++index) {
    const int order = compare_numbers(index < left.size() ? left[index] : "0",
                                      index < right.size() ? right[index] : "0");
    if (order != 0) {
      return order;
    }
  }
  if (first.letter != second.letter) {
    return first.letter < second.letter ? -1 : 1;
  }
  if (first.prerelease && second.prerelease) {
    return compare_prereleases(*first.prerelease, *second.prerelease);
  }
  return static_cast<int>(second.prerelease.has_value()) -
         static_cast<int>(first.prerelease.has_value());
}

bool compatible_versions(std::string_view a, std::string_view b, std::optional<int> breaks_at) {
  const std::vector<std::string_view> left = read_library_version(a).numbers;
  const std::vector<std::string_view> right = read_library_version(b).numbers;
  if (!breaks_at) {
    // The first number of a date is a year, or holds one: 2026.12.8, 20190702.
    const auto is_date = [](const std::vector<std::string_view>& numbers) {
      return compare_numbers(numbers.front(), "1990") >= 0;
    };
    if (is_date(left) || is_date(right)) {
      return is_date(left) && is_date(right);
    }
  }
  const std::size_t written = std::min(left.size(), right.size());
  for (std::size_t at = 0; at < written; ++at) {
    if (breaks_at && at >= static_cast<std::size_t>(*breaks_at)) {
      return true;
    }
    if (compare_numbers(left[at], right[at]) != 0) {
      return false;
    }
    if (!breaks_at && compare_numbers(left[at], "0") != 0) {
      return true;
    }
  }
  return true;
}

} // namespace mud

// The `pkg-config` program mud provides.
// See docs/contracts/interception.md, "What the hook cannot see".
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "inspect/inspect.hpp"
#include "util/fs.hpp"

namespace mud {
namespace fs = std::filesystem;
namespace {

// The pkg-config version this program answers to: the last release of freedesktop's.
constexpr std::string_view program_version = "0.29.2";

bool is_digit(char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; }
bool is_alpha(char ch) { return std::isalpha(static_cast<unsigned char>(ch)) != 0; }

// Compares two versions as pkg-config does (RPM's rule): runs of digits numerically, runs of
// letters as text, anything else separates; a number is newer than letters; when one runs out
// first, the longer one is newer.
int compare_versions(std::string_view a, std::string_view b) {
  std::size_t i = 0;
  std::size_t j = 0;
  while (true) {
    while (i < a.size() && !is_digit(a[i]) && !is_alpha(a[i])) {
      ++i;
    }
    while (j < b.size() && !is_digit(b[j]) && !is_alpha(b[j])) {
      ++j;
    }
    if (i >= a.size() || j >= b.size()) {
      break;
    }
    const bool numeric = is_digit(a[i]);
    const auto same_kind = [numeric](char ch) { return numeric ? is_digit(ch) : is_alpha(ch); };
    const std::size_t a_start = i;
    const std::size_t b_start = j;
    while (i < a.size() && same_kind(a[i])) {
      ++i;
    }
    while (j < b.size() && same_kind(b[j])) {
      ++j;
    }
    std::string_view x = a.substr(a_start, i - a_start);
    std::string_view y = b.substr(b_start, j - b_start);
    if (y.empty()) {
      return numeric ? 1 : -1;
    }
    if (numeric) {
      while (x.size() > 1 && x.front() == '0') {
        x.remove_prefix(1);
      }
      while (y.size() > 1 && y.front() == '0') {
        y.remove_prefix(1);
      }
      if (x.size() != y.size()) {
        return x.size() < y.size() ? -1 : 1;
      }
    }
    if (const int order = x.compare(y); order != 0) {
      return order < 0 ? -1 : 1;
    }
  }
  const bool a_left = i < a.size();
  const bool b_left = j < b.size();
  return a_left == b_left ? 0 : (a_left ? 1 : -1);
}

bool satisfies(std::string_view version, std::string_view op, std::string_view wanted) {
  const int order = compare_versions(version, wanted);
  if (op == "<") return order < 0;
  if (op == "<=") return order <= 0;
  if (op == "=") return order == 0;
  if (op == "!=") return order != 0;
  if (op == ">=") return order >= 0;
  if (op == ">") return order > 0;
  return false;
}

bool satisfies(std::string_view version, const PkgConfigModule& wanted) {
  return wanted.op.empty() || satisfies(version, wanted.op, wanted.version);
}

// `b >= 2`, or `b`.
std::string text_of(const PkgConfigModule& module) {
  return module.op.empty() ? module.name : module.name + " " + module.op + " " + module.version;
}

bool is_operator_char(char ch) { return ch == '<' || ch == '>' || ch == '=' || ch == '!'; }

// The modules of the command line, which may be split across arguments or not:
// `"a >= 1" b`, `a ">=" 1`, `a>=1,b`.
std::optional<std::vector<PkgConfigModule>> parse_queries(const std::vector<std::string>& words) {
  std::vector<std::string> tokens;
  for (const std::string& word : words) {
    std::size_t i = 0;
    while (i < word.size()) {
      const char ch = word[i];
      if (ch == ' ' || ch == '\t' || ch == ',' || ch == '\n') {
        ++i;
        continue;
      }
      const std::size_t start = i;
      const bool op = is_operator_char(ch);
      while (i < word.size() && word[i] != ' ' && word[i] != '\t' && word[i] != ',' &&
             word[i] != '\n' && is_operator_char(word[i]) == op) {
        ++i;
      }
      tokens.push_back(word.substr(start, i - start));
    }
  }
  std::vector<PkgConfigModule> queries;
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (is_operator_char(tokens[i].front())) {
      return std::nullopt;
    }
    PkgConfigModule query{tokens[i], "", ""};
    if (i + 1 < tokens.size() && is_operator_char(tokens[i + 1].front())) {
      if (i + 2 >= tokens.size()) {
        return std::nullopt;
      }
      query.op = tokens[i + 1];
      query.version = tokens[i + 2];
      i += 2;
    }
    queries.push_back(std::move(query));
  }
  return queries;
}

// A flag as pkg-config treats it: one argument, or a flag and its separate value.
using Unit = std::vector<std::string>;

std::vector<Unit> units_of(const std::vector<std::string>& args) {
  std::vector<Unit> units;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    const bool takes_value = arg == "-I" || arg == "-L" || arg == "-l" || arg == "-framework" ||
                             arg == "-isystem" || arg == "-include" || arg == "-Xlinker";
    if (takes_value && i + 1 < args.size()) {
      units.push_back({arg, args[i + 1]});
      ++i;
    } else {
      units.push_back({arg});
    }
  }
  return units;
}

bool starts(const Unit& unit, std::string_view prefix) { return unit.front().starts_with(prefix); }

// Escaped as FindPkgConfig splits it back (UNIX_COMMAND).
std::string escaped(std::string_view arg) {
  std::string out;
  for (const char ch : arg) {
    if (ch == ' ' || ch == '\t' || ch == '\\' || ch == '"' || ch == '\'') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
  return out;
}

std::string joined(const std::vector<Unit>& units) {
  std::string out;
  for (const Unit& unit : units) {
    for (const std::string& arg : unit) {
      out += escaped(arg);
      out.push_back(' ');
    }
  }
  return out;
}

// Keeps the first of equal units.
std::vector<Unit> deduplicated(const std::vector<Unit>& units) {
  std::vector<Unit> out;
  std::set<Unit> seen;
  for (const Unit& unit : units) {
    if (seen.insert(unit).second) {
      out.push_back(unit);
    }
  }
  return out;
}

// Libraries and the other linker flags among them, in order: a flag may say how the libraries
// after it are linked (`-Wl,--whole-archive`, `-Wl,--start-group`). So a library is dropped only
// when it comes again (libraries come after those that need them) before the next such flag.
std::vector<Unit> without_repeated_libraries(const std::vector<Unit>& units) {
  std::vector<Unit> out;
  std::set<Unit> later;
  for (auto it = units.rbegin(); it != units.rend(); ++it) {
    if (!starts(*it, "-l") && it->front() != "-framework") {
      later.clear();
    } else if (!later.insert(*it).second) {
      continue;
    }
    out.push_back(*it);
  }
  std::ranges::reverse(out);
  return out;
}

// Whether `unit` is an -I or -L of a folder the compiler or the linker searches by itself:
// /usr/include, /lib, /usr/lib, /usr/lib64 and the like, and those of an architecture below them
// (/usr/lib/x86_64-linux-gnu).
bool is_system_folder(const Unit& unit) {
  const bool include = starts(unit, "-I");
  if ((!include && !starts(unit, "-L")) || unit.size() > 2) {
    return false;
  }
  const std::string folder = unit.size() == 2 ? unit[1] : unit.front().substr(2);
  std::string path = fs::path(folder).lexically_normal().generic_string();
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  const std::size_t slash = path.rfind('/');
  if (slash != std::string::npos && path.find("-linux-", slash) != std::string::npos) {
    path.resize(slash);
  }
  if (include) {
    return path == "/usr/include";
  }
  const std::string_view below = path.starts_with("/usr/") ? std::string_view(path).substr(4) : path;
  return below == "/lib" || below == "/lib32" || below == "/lib64";
}

struct Options {
  PkgConfigSystemFlags system;
  bool modversion = false;
  bool cflags_i = false;
  bool cflags_other = false;
  bool libs_l_dirs = false;
  bool libs_l = false;
  bool libs_other = false;
  bool is_static = false;
  bool print_errors = false;
  bool silence_errors = false;
  bool errors_to_stdout = false;
  bool print_requires = false;
  bool print_requires_private = false;
  bool print_variables = false;
  bool list_all = false;
  std::optional<std::string> variable;
  std::map<std::string, std::string> defines;
  std::optional<std::pair<std::string, std::string>> version_check; // operator, version
  std::vector<std::string> words;
};

class Program {
public:
  Program(const std::vector<fs::path>& dirs, PkgConfigSystemFlags system) : dirs_(dirs) {
    options_.system = system;
  }

  PkgConfigOutput run(const std::vector<std::string>& args);

private:
  const std::vector<fs::path>& dirs_;
  Options options_;
  std::map<std::string, PkgConfigFile> loaded_;
  PkgConfigOutput output_;

  void error(const std::string& message) {
    if (options_.silence_errors) {
      return;
    }
    (options_.errors_to_stdout ? output_.out : output_.err) += message + "\n";
  }

  // The parsed `.pc` file of `name`, or an error message.
  const PkgConfigFile* load(const std::string& name, std::string& message);
  bool collect(const std::string& name, bool with_private, std::vector<std::string>& order,
               std::set<std::string>& visiting, const std::string& required_by);
  std::vector<std::string> closure(const std::vector<PkgConfigModule>& queries, bool with_private);
  void list_all();
};

const PkgConfigFile* Program::load(const std::string& name, std::string& message) {
  if (const auto it = loaded_.find(name); it != loaded_.end()) {
    return &it->second;
  }
  std::error_code ignored;
  for (const fs::path& dir : dirs_) {
    const fs::path file = dir / (name + ".pc");
    if (!fs::is_regular_file(file, ignored)) {
      continue;
    }
    auto text = read_file(file);
    if (!text) {
      message = text.error().message;
      return nullptr;
    }
    auto parsed = parse_pkgconfig(
        *text, {{"pcfiledir", dir.generic_string()}, {"pc_sysrootdir", "/"}}, options_.defines);
    if (!parsed) {
      message = file.generic_string() + ": " + parsed.error().message;
      return nullptr;
    }
    use_installed_names(*parsed);
    return &loaded_.emplace(name, std::move(*parsed)).first->second;
  }
  message = "Package '" + name + "' was not found: mud's pkg-config sees only the .pc files of " +
            "this build's dependencies";
  return nullptr;
}

// Adds `name` and what it requires to `order`, each after everything that requires it (a
// depth-first walk whose finishing order is reversed by the caller).
bool Program::collect(const std::string& name, bool with_private, std::vector<std::string>& order,
                      std::set<std::string>& visiting, const std::string& required_by) {
  if (std::ranges::find(order, name) != order.end() || visiting.contains(name)) {
    return true;
  }
  std::string message;
  const PkgConfigFile* pc = load(name, message);
  if (pc == nullptr) {
    error(required_by.empty() ? message
                              : message + " (required by '" + required_by + "')");
    return false;
  }
  visiting.insert(name);
  std::vector<PkgConfigModule> required = pc->requires_public;
  // pkg-config fails on a missing private requirement whatever is asked.
  required.insert(required.end(), pc->requires_private.begin(), pc->requires_private.end());
  bool ok = true;
  for (std::size_t i = 0; i < required.size(); ++i) {
    const bool is_private = i >= pc->requires_public.size();
    std::vector<std::string> ignored_order;
    std::set<std::string> ignored_visiting;
    std::string ignored_message;
    if (const PkgConfigFile* found = load(required[i].name, ignored_message);
        found != nullptr && !satisfies(found->version, required[i])) {
      error("Package '" + name + "' requires '" + text_of(required[i]) + "' but version of " +
            required[i].name + " is " + found->version);
      ok = false;
      continue;
    }
    if (is_private && !with_private) {
      ok = collect(required[i].name, false, ignored_order, ignored_visiting, name) && ok;
      continue;
    }
    ok = collect(required[i].name, with_private, order, visiting, name) && ok;
  }
  visiting.erase(name);
  order.push_back(name);
  return ok;
}

std::vector<std::string> Program::closure(const std::vector<PkgConfigModule>& queries, bool with_private) {
  std::vector<std::string> order;
  std::set<std::string> visiting;
  for (const PkgConfigModule& query : queries) {
    if (!collect(query.name, with_private, order, visiting, "")) {
      output_.exit_code = 1;
    }
  }
  std::ranges::reverse(order);
  return order;
}

void Program::list_all() {
  std::set<std::string> seen;
  std::error_code ignored;
  for (const fs::path& dir : dirs_) {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir, ignored)) {
      if (entry.path().extension() == ".pc") {
        files.push_back(entry.path());
      }
    }
    std::ranges::sort(files);
    for (const fs::path& file : files) {
      const std::string name = file.stem().string();
      if (!seen.insert(name).second) {
        continue;
      }
      std::string message;
      if (const PkgConfigFile* pc = load(name, message)) {
        output_.out += name + " " + pc->name + "\n";
      }
    }
  }
}

PkgConfigOutput Program::run(const std::vector<std::string>& args) {
  Options& o = options_;
  bool cflags_asked = false;
  bool libs_asked = false;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    // `--name=value` or `--name value`.
    const auto value_of = [&](std::string_view option) -> std::optional<std::string> {
      if (arg.starts_with(std::string(option) + "=")) {
        return arg.substr(option.size() + 1);
      }
      if (arg == option && i + 1 < args.size()) {
        return args[++i];
      }
      return std::nullopt;
    };
    if (arg == "--version") {
      output_.out = std::string(program_version) + "\n";
      return output_;
    }
    if (arg == "--help" || arg == "--usage" || arg == "-?") {
      output_.out = "Usage: pkg-config [OPTION...] [MODULE...]\n"
                    "mud's pkg-config: it reads the .pc files of this build's dependencies "
                    "and no others.\n";
      return output_;
    }
    if (auto wanted = value_of("--atleast-pkgconfig-version")) {
      output_.exit_code = compare_versions(program_version, *wanted) >= 0 ? 0 : 1;
      return output_;
    }
    if (arg == "--modversion") {
      o.modversion = true;
    } else if (arg == "--cflags") {
      o.cflags_i = o.cflags_other = cflags_asked = true;
    } else if (arg == "--cflags-only-I") {
      o.cflags_i = cflags_asked = true;
    } else if (arg == "--cflags-only-other") {
      o.cflags_other = cflags_asked = true;
    } else if (arg == "--libs") {
      o.libs_l_dirs = o.libs_l = o.libs_other = libs_asked = true;
    } else if (arg == "--libs-only-L") {
      o.libs_l_dirs = libs_asked = true;
    } else if (arg == "--libs-only-l") {
      o.libs_l = libs_asked = true;
    } else if (arg == "--libs-only-other") {
      o.libs_other = libs_asked = true;
    } else if (arg == "--static") {
      o.is_static = true;
    } else if (arg == "--print-errors") {
      o.print_errors = true;
    } else if (arg == "--silence-errors") {
      o.silence_errors = true;
    } else if (arg == "--errors-to-stdout") {
      o.errors_to_stdout = true;
    } else if (arg == "--print-requires") {
      o.print_requires = true;
    } else if (arg == "--print-requires-private") {
      o.print_requires_private = true;
    } else if (arg == "--print-variables") {
      o.print_variables = true;
    } else if (arg == "--list-all") {
      o.list_all = true;
    } else if (arg == "--keep-system-cflags") {
      o.system.cflags = true;
    } else if (arg == "--keep-system-libs") {
      o.system.libs = true;
    } else if (arg == "--exists" || arg == "--short-errors" || arg == "--shared" || arg == "--define-prefix" ||
               arg == "--dont-define-prefix" || arg == "--debug" || arg == "--validate") {
      // --exists is what happens when nothing is printed; the others change nothing here.
    } else if (arg == "--uninstalled") {
      // No module is uninstalled.
      output_.exit_code = 1;
      return output_;
    } else if (auto name = value_of("--variable")) {
      o.variable = *name;
    } else if (auto define = value_of("--define-variable")) {
      const std::size_t equals = define->find('=');
      if (equals == std::string::npos || equals == 0) {
        output_.err = "--define-variable argument does not have a value for the variable\n";
        output_.exit_code = 1;
        return output_;
      }
      o.defines[define->substr(0, equals)] = define->substr(equals + 1);
    } else if (auto at_least = value_of("--atleast-version")) {
      o.version_check = {{">=", *at_least}};
    } else if (auto exact = value_of("--exact-version")) {
      o.version_check = {{"=", *exact}};
    } else if (auto at_most = value_of("--max-version")) {
      o.version_check = {{"<=", *at_most}};
    } else if (arg.starts_with("--")) {
      output_.err = "Unknown option " + arg + "\n";
      output_.exit_code = 1;
      return output_;
    } else {
      o.words.push_back(arg);
    }
  }
  // Without anything to print, errors are shown only when asked for, as pkg-config does.
  const bool prints = o.modversion || cflags_asked || libs_asked || o.variable ||
                      o.print_requires || o.print_requires_private || o.print_variables;
  if (!prints && !o.print_errors) {
    o.silence_errors = true;
  }

  if (o.list_all) {
    list_all();
    return output_;
  }
  const auto queries = parse_queries(o.words);
  if (!queries) {
    error("Invalid version constraint in `" + [&] {
      std::string text;
      for (const std::string& word : o.words) {
        text += (text.empty() ? "" : " ") + word;
      }
      return text;
    }() + "`");
    output_.exit_code = 1;
    return output_;
  }
  if (queries->empty()) {
    error("Must specify package names on the command line");
    output_.exit_code = 1;
    return output_;
  }

  // Every module must exist, with its requirements, and satisfy its constraints.
  for (const PkgConfigModule& query : *queries) {
    std::string message;
    const PkgConfigFile* pc = load(query.name, message);
    if (pc == nullptr) {
      error(message);
      output_.exit_code = 1;
      continue;
    }
    std::optional<std::pair<std::string, std::string>> constraint;
    if (!query.op.empty()) {
      constraint = {{query.op, query.version}};
    } else if (o.version_check) {
      constraint = o.version_check;
    }
    if (constraint && !satisfies(pc->version, constraint->first, constraint->second)) {
      error("Requested '" + query.name + " " + constraint->first + " " + constraint->second +
            "' but version of " + pc->name + " is " + pc->version);
      output_.exit_code = 1;
    }
  }
  if (output_.exit_code != 0) {
    return output_;
  }
  // As pkg-config does, a module conflicts with what it requires itself, not with the other
  // modules asked for.
  for (const std::string& name : closure(*queries, true)) {
    const std::vector<PkgConfigModule>& conflicts = loaded_.at(name).conflicts;
    if (output_.exit_code != 0 || conflicts.empty()) {
      continue;
    }
    for (const std::string& required : closure({{name, {}, {}}}, true)) {
      const std::string& version = loaded_.at(required).version;
      for (const PkgConfigModule& conflict : conflicts) {
        if (conflict.name == required && satisfies(version, conflict)) {
          error("Version " + version + " of " + required + " creates a conflict.\n(" +
                text_of(conflict) + " conflicts with " + name + " " + loaded_.at(name).version +
                ")");
          output_.exit_code = 1;
        }
      }
    }
  }
  if (output_.exit_code != 0) {
    return output_;
  }

  if (o.modversion) {
    for (const PkgConfigModule& query : *queries) {
      output_.out += loaded_.at(query.name).version + "\n";
    }
  }
  if (o.variable) {
    std::string line;
    for (const PkgConfigModule& query : *queries) {
      const auto& variables = loaded_.at(query.name).variables;
      const auto it = variables.find(*o.variable);
      const std::string value = it == variables.end() ? "" : it->second;
      if (!value.empty()) {
        line += (line.empty() ? "" : " ") + value;
      }
    }
    output_.out += line + "\n";
  }
  if (o.print_variables) {
    for (const PkgConfigModule& query : *queries) {
      for (const auto& variable : loaded_.at(query.name).variables) {
        output_.out += variable.first + "\n";
      }
    }
  }
  if (o.print_requires || o.print_requires_private) {
    for (const PkgConfigModule& query : *queries) {
      const PkgConfigFile& pc = loaded_.at(query.name);
      for (const PkgConfigModule& module :
           o.print_requires ? pc.requires_public : pc.requires_private) {
        output_.out += text_of(module) + "\n";
      }
    }
  }
  if (cflags_asked || libs_asked) {
    std::vector<Unit> cflags;
    std::vector<Unit> libs;
    if (cflags_asked) {
      // Private requirements add their compile flags whatever is asked, as in pkg-config.
      for (const std::string& name : closure(*queries, true)) {
        for (Unit& unit : units_of(loaded_.at(name).cflags)) {
          const bool include = starts(unit, "-I");
          if (!o.system.cflags && is_system_folder(unit)) {
            continue;
          }
          if ((include && o.cflags_i) || (!include && o.cflags_other)) {
            cflags.push_back(std::move(unit));
          }
        }
      }
    }
    if (libs_asked) {
      for (const std::string& name : closure(*queries, o.is_static)) {
        const PkgConfigFile& pc = loaded_.at(name);
        std::vector<std::string> flags = pc.libs;
        if (o.is_static) {
          flags.insert(flags.end(), pc.libs_private.begin(), pc.libs_private.end());
        }
        for (Unit& unit : units_of(flags)) {
          const bool dir = starts(unit, "-L");
          const bool lib = starts(unit, "-l");
          if (!o.system.libs && is_system_folder(unit)) {
            continue;
          }
          if ((dir && o.libs_l_dirs) || (lib && o.libs_l) || (!dir && !lib && o.libs_other)) {
            libs.push_back(std::move(unit));
          }
        }
      }
    }
    // Library folders first, then everything else as the files have it, as pkg-config does.
    const auto others = std::ranges::stable_partition(
        libs, [](const Unit& unit) { return starts(unit, "-L"); });
    std::vector<Unit> all = deduplicated(cflags);
    for (Unit& unit : deduplicated({libs.begin(), others.begin()})) {
      all.push_back(std::move(unit));
    }
    for (Unit& unit : without_repeated_libraries({others.begin(), others.end()})) {
      all.push_back(std::move(unit));
    }
    output_.out += joined(all) + "\n";
  }
  return output_;
}

} // namespace

PkgConfigOutput pkg_config_program(const std::vector<std::string>& args,
                                   const std::vector<fs::path>& dirs,
                                   PkgConfigSystemFlags system) {
  return Program(dirs, system).run(args);
}

} // namespace mud

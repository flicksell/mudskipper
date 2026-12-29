// Reading `.pc` files, as pkg-config does, without running it.
// See docs/contracts/interception.md, "Target discovery".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "util/result.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

bool is_space(char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; }

std::string_view trim(std::string_view text) {
  while (!text.empty() && is_space(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && is_space(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

bool is_name_char(char ch) {
  const auto c = static_cast<unsigned char>(ch);
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         c == '_' || c == '.';
}

// The logical lines of a `.pc` file: a backslash before a line break joins two lines, `#` starts
// a comment, and `\#` is a `#`.
std::vector<std::string> logical_lines(std::string_view text) {
  std::vector<std::string> lines;
  std::string line;
  bool comment = false;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char ch = text[i];
    if (ch == '\\' && i + 1 < text.size()) {
      const char next = text[i + 1];
      if (next == '\n' || (next == '\r' && i + 2 < text.size() && text[i + 2] == '\n')) {
        i += next == '\r' ? 2 : 1;
        continue;
      }
      if (next == '#') {
        if (!comment) {
          line.push_back('#');
        }
        ++i;
        continue;
      }
    }
    if (ch == '\n') {
      lines.push_back(std::move(line));
      line.clear();
      comment = false;
      continue;
    }
    if (ch == '#') {
      comment = true;
    }
    if (!comment) {
      line.push_back(ch);
    }
  }
  lines.push_back(std::move(line));
  return lines;
}

Result<std::string> expand(std::string_view value, const std::map<std::string, std::string>& vars) {
  std::string out;
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '$' && i + 1 < value.size() && value[i + 1] == '$') {
      out.push_back('$');
      ++i;
      continue;
    }
    if (value[i] == '$' && i + 1 < value.size() && value[i + 1] == '{') {
      const std::size_t close = value.find('}', i + 2);
      if (close == std::string_view::npos) {
        return fail("unclosed `${` in `" + std::string(value) + "`");
      }
      const std::string name(value.substr(i + 2, close - i - 2));
      const auto it = vars.find(name);
      if (it == vars.end()) {
        return fail("variable `" + name + "` is not defined");
      }
      out += it->second;
      i = close;
      continue;
    }
    out.push_back(value[i]);
  }
  return out;
}

// Splits `text` into arguments as a POSIX shell would, without expansions.
Result<std::vector<std::string>> split_arguments(std::string_view text) {
  std::vector<std::string> args;
  std::string current;
  bool in_word = false;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char ch = text[i];
    if (is_space(ch)) {
      if (in_word) {
        args.push_back(std::move(current));
        current.clear();
        in_word = false;
      }
      continue;
    }
    in_word = true;
    if (ch == '\\') {
      if (i + 1 < text.size()) {
        current.push_back(text[++i]);
      }
      continue;
    }
    if (ch == '\'') {
      const std::size_t close = text.find('\'', i + 1);
      if (close == std::string_view::npos) {
        return fail("unclosed quote in `" + std::string(text) + "`");
      }
      current.append(text.substr(i + 1, close - i - 1));
      i = close;
      continue;
    }
    if (ch == '"') {
      std::size_t j = i + 1;
      for (; j < text.size() && text[j] != '"'; ++j) {
        if (text[j] == '\\' && j + 1 < text.size() &&
            (text[j + 1] == '"' || text[j + 1] == '\\' || text[j + 1] == '$' ||
             text[j + 1] == '`')) {
          ++j;
        }
        current.push_back(text[j]);
      }
      if (j >= text.size()) {
        return fail("unclosed quote in `" + std::string(text) + "`");
      }
      i = j;
      continue;
    }
    current.push_back(ch);
  }
  if (in_word) {
    args.push_back(std::move(current));
  }
  return args;
}

// A library writes its prefix into its `.pc` file as it is, also one with a space in it, of which
// the split made several words: a path (bare, or of -I and -L) takes in the words after it when
// with them it exists, also when it does without: beside `ann lee` there may be an `ann`.
void join_paths(std::vector<std::string>& args) {
  std::error_code error;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::size_t start = args[i].starts_with("-I") || args[i].starts_with("-L") ? 2 : 0;
    if (!fs::path(args[i].substr(start)).is_absolute()) {
      continue;
    }
    std::string joined = args[i];
    std::string longest;
    std::size_t taken = i;
    for (std::size_t next = i + 1; next < args.size() && !args[next].starts_with('-'); ++next) {
      joined += " " + args[next];
      if (fs::exists(joined.substr(start), error)) {
        longest = joined;
        taken = next;
      }
    }
    if (taken != i) {
      args[i] = std::move(longest);
      args.erase(args.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                 args.begin() + static_cast<std::ptrdiff_t>(taken) + 1);
    }
  }
}

bool is_operator_char(char ch) { return ch == '<' || ch == '>' || ch == '=' || ch == '!'; }

// The modules of a `Requires` or `Conflicts` field: separated by commas or spaces, each optionally
// followed by an operator and a version.
std::vector<PkgConfigModule> modules_of(std::string_view text) {
  std::vector<PkgConfigModule> modules;
  std::size_t i = 0;
  const auto skip_separators = [&] {
    while (i < text.size() && (is_space(text[i]) || text[i] == ',')) {
      ++i;
    }
  };
  while (true) {
    skip_separators();
    if (i >= text.size()) {
      break;
    }
    const std::size_t start = i;
    while (i < text.size() && !is_space(text[i]) && text[i] != ',' && !is_operator_char(text[i])) {
      ++i;
    }
    PkgConfigModule module{std::string(text.substr(start, i - start)), {}, {}};
    while (i < text.size() && is_space(text[i])) {
      ++i;
    }
    if (i < text.size() && is_operator_char(text[i])) {
      const std::size_t op = i;
      while (i < text.size() && is_operator_char(text[i])) {
        ++i;
      }
      module.op = text.substr(op, i - op);
      while (i < text.size() && is_space(text[i])) {
        ++i;
      }
      const std::size_t version = i;
      while (i < text.size() && !is_space(text[i]) && text[i] != ',') {
        ++i;
      }
      module.version = text.substr(version, i - version);
    }
    if (!module.name.empty()) {
      modules.push_back(std::move(module));
    }
  }
  return modules;
}

} // namespace

Result<PkgConfigFile> parse_pkgconfig(std::string_view text,
                                      const std::map<std::string, std::string>& predefined,
                                      const std::map<std::string, std::string>& overrides) {
  PkgConfigFile pc;
  pc.variables = predefined;
  for (const auto& [name, value] : overrides) {
    pc.variables[name] = value;
  }
  for (const std::string& raw : logical_lines(text)) {
    const std::string_view line = trim(raw);
    std::size_t end = 0;
    while (end < line.size() && is_name_char(line[end])) {
      ++end;
    }
    if (end == 0) {
      continue;
    }
    const std::string key(line.substr(0, end));
    std::string_view rest = line.substr(end);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
      rest.remove_prefix(1);
    }
    if (rest.empty() || (rest.front() != '=' && rest.front() != ':')) {
      continue;
    }
    const bool variable = rest.front() == '=';
    if (variable && overrides.contains(key)) {
      continue;
    }
    auto value = expand(trim(rest.substr(1)), pc.variables);
    if (!value) {
      return std::unexpected(value.error());
    }
    if (variable) {
      pc.variables[key] = std::move(*value);
      continue;
    }
    const auto arguments = [&](std::vector<std::string>& field) -> Result<void> {
      auto split = split_arguments(*value);
      if (!split) {
        return std::unexpected(split.error());
      }
      join_paths(*split);
      field.insert(field.end(), split->begin(), split->end());
      return {};
    };
    Result<void> parsed;
    if (key == "Name") {
      pc.name = *value;
    } else if (key == "Version") {
      pc.version = *value;
    } else if (key == "Cflags" || key == "CFlags" || key == "Cflags.private") {
      // The private ones are for static libraries, which mud's are: expat's -DXML_STATIC.
      parsed = arguments(pc.cflags);
    } else if (key == "Libs") {
      parsed = arguments(pc.libs);
    } else if (key == "Libs.private") {
      parsed = arguments(pc.libs_private);
    } else if (key == "Requires" || key == "Requires.private" || key == "Conflicts") {
      std::vector<PkgConfigModule>& field = key == "Requires"    ? pc.requires_public
                                            : key == "Conflicts" ? pc.conflicts
                                                                 : pc.requires_private;
      std::ranges::move(modules_of(*value), std::back_inserter(field));
    }
    if (!parsed) {
      return std::unexpected(parsed.error());
    }
  }
  return pc;
}

void use_installed_names(PkgConfigFile& pc) {
  std::set<std::string> files;
  for (const std::vector<std::string>* list : {&pc.libs, &pc.libs_private}) {
    for (const std::string& arg : *list) {
      std::error_code error;
      if (!arg.starts_with("-L") || arg.size() == 2) {
        continue;
      }
      for (fs::directory_iterator it(arg.substr(2), error), end; !error && it != end;
           it.increment(error)) {
        files.insert(it->path().filename().string());
      }
    }
  }
  // Whether `rest` is an ending: `_static`, `s`, `sd`, `_staticd`, `-static`, `d`.
  const auto is_ending = [](std::string_view rest) {
    const auto skip = [&](std::string_view part) {
      const bool found = rest.starts_with(part);
      rest.remove_prefix(found ? part.size() : 0);
      return found;
    };
    (void)(skip("_") || skip("-"));
    (void)(skip("static") || skip("s"));
    (void)(skip("_") || skip("-"));
    (void)skip("d");
    return rest.empty();
  };
  for (std::vector<std::string>* list : {&pc.libs, &pc.libs_private}) {
    for (std::string& arg : *list) {
      if (!arg.starts_with("-l") || arg.size() == 2) {
        continue;
      }
      const std::string name = arg.substr(2);
      std::vector<std::string> named;
      bool exact = false;
      for (const std::string& file : files) {
        if (!file.ends_with(".lib")) {
          exact = exact || file.starts_with("lib" + name + ".");
          continue;
        }
        exact = exact || file == name + ".lib";
        const std::string_view stem = std::string_view(file).substr(0, file.size() - 4);
        for (const std::string& start : {name, "lib" + name}) {
          if (stem.starts_with(start) && is_ending(stem.substr(start.size()))) {
            named.emplace_back(stem);
          }
        }
      }
      if (!exact && named.size() == 1) {
        arg = "-l" + named.front();
      }
    }
  }
}

} // namespace mud

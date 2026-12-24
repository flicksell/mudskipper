#include "deps/trim.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <vector>

#include "util/cmake_reader.hpp"
#include "util/fs.hpp"

namespace mud::deps {
namespace {

bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_alnum(char c) { return is_upper(c) || is_lower(c) || is_digit(c); }
char to_upper(char c) { return is_lower(c) ? static_cast<char>(c - 'a' + 'A') : c; }
char to_lower(char c) { return is_upper(c) ? static_cast<char>(c - 'A' + 'a') : c; }

// The last word of a name the rule switches. The tool words name programs, which a consumer
// may run; the others name nothing a consumer uses.
constexpr std::array<std::string_view, 24> extra_words = {
    "TEST",     "TESTS",      "TESTING",      "UNITTEST",      "UNITTESTS", "REGRESS",
    "EXAMPLE",  "EXAMPLES",   "SAMPLE",       "SAMPLES",       "DEMO",      "DEMOS",
    "BENCH",    "BENCHMARK",  "BENCHMARKS",   "BENCHMARKING",  "DOC",       "DOCS",
    "DOCUMENTATION", "MANPAGES", "FUZZ",      "FUZZING",       "FUZZER",    "FUZZERS",
};
constexpr std::array<std::string_view, 5> tool_words = {"TOOLS", "UTILS", "PROGRAMS", "APPS",
                                                         "CLI"};
// A tool option whose helpstring says any of these may build something a consumer needs: a
// library, or a generator or compiler that its build runs.
constexpr std::array<std::string_view, 5> tool_guards = {"librar", "generat", "compiler",
                                                         "codegen", "plugin"};
constexpr std::array<std::string_view, 4> negative_words = {"DISABLE", "NO", "SKIP", "WITHOUT"};
// Variables of CMake, its modules and CPM, not of the library.
constexpr std::array<std::string_view, 3> foreign_prefixes = {"CMAKE", "FETCHCONTENT", "CPM"};
// What CMake writes as the helpstring of a variable only the command line gave.
constexpr std::string_view command_line_help = "No help, variable specified on the command line.";

template <std::size_t N>
bool one_of(const std::array<std::string_view, N>& list, std::string_view word) {
  return std::find(list.begin(), list.end(), word) != list.end();
}

// The words of an option name, upper-cased. A word ends at any character that is not an ASCII
// letter or digit, and before an upper-case letter that follows a lower-case one (`BuildTests`)
// or that starts a capitalised word after an acronym (`JSONBuild`).
std::vector<std::string> words_of(std::string_view name) {
  std::vector<std::string> words;
  std::string word;
  for (std::size_t i = 0; i < name.size(); ++i) {
    const char c = name[i];
    if (!is_alnum(c)) {
      if (!word.empty()) {
        words.push_back(std::move(word));
        word.clear();
      }
      continue;
    }
    if (!word.empty() && is_upper(c)) {
      const char before = name[i - 1];
      const bool lower_next = i + 1 < name.size() && is_lower(name[i + 1]);
      if (is_lower(before) || (is_upper(before) && lower_next)) {
        words.push_back(std::move(word));
        word.clear();
      }
    }
    word.push_back(to_upper(c));
  }
  if (!word.empty()) {
    words.push_back(std::move(word));
  }
  return words;
}

bool mentions(std::string_view help, std::string_view part) {
  std::string lower(help);
  std::transform(lower.begin(), lower.end(), lower.begin(), to_lower);
  return lower.find(part) != std::string::npos;
}

// CMake's truth of a constant, as `if(<constant>)` reads it.
bool truthy(std::string_view value) {
  std::string upper(value);
  std::transform(upper.begin(), upper.end(), upper.begin(), to_upper);
  if (upper == "ON" || upper == "YES" || upper == "TRUE" || upper == "Y") {
    return true;
  }
  return !upper.empty() && std::all_of(upper.begin(), upper.end(), is_digit) &&
         upper.find_first_not_of('0') != std::string::npos;
}

std::string_view take_line(std::string_view& text) {
  const std::size_t end = text.find('\n');
  std::string_view line = text.substr(0, end);
  text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  return line;
}

struct CacheEntry {
  std::string name;
  std::string type;
  std::string value;
};

// `NAME:TYPE=VALUE`, or `"NAME":TYPE=VALUE` for a name with a colon or a space.
std::optional<CacheEntry> parse_entry(std::string_view line) {
  CacheEntry entry;
  std::string_view rest;
  if (line.front() == '"') {
    const std::size_t close = line.find('"', 1);
    if (close == std::string_view::npos) {
      return std::nullopt;
    }
    entry.name = line.substr(1, close - 1);
    rest = line.substr(close + 1);
    if (rest.empty() || rest.front() != ':') {
      return std::nullopt;
    }
    rest.remove_prefix(1);
  } else {
    const std::size_t eq = line.find('=');
    const std::size_t colon = line.substr(0, eq).rfind(':');
    if (colon == std::string_view::npos || colon == 0) {
      return std::nullopt;
    }
    entry.name = line.substr(0, colon);
    rest = line.substr(colon + 1);
  }
  const std::size_t eq = rest.find('=');
  if (eq == std::string_view::npos) {
    return std::nullopt;
  }
  entry.type = rest.substr(0, eq);
  entry.value = rest.substr(eq + 1);
  return entry;
}

} // namespace

std::optional<std::string> trim_value(std::string_view name, std::string_view help) {
  std::vector<std::string> words = words_of(name);
  if (words.empty() || one_of(foreign_prefixes, words.front())) {
    return std::nullopt;
  }
  if (words.size() >= 2 && words.back() == "PAGES" && words[words.size() - 2] == "MAN") {
    words.pop_back();
    words.back() = "MANPAGES";
  }
  const std::string& last = words.back();
  const bool tool = one_of(tool_words, last);
  if (!tool && !one_of(extra_words, last)) {
    return std::nullopt;
  }
  if (tool && std::any_of(tool_guards.begin(), tool_guards.end(),
                          [&](std::string_view guard) { return mentions(help, guard); })) {
    return std::nullopt;
  }
  // `DISABLE_TESTS` and `SKIP_BUILD_TESTS` are switched off by ON. A negative word anywhere else
  // (`PARSE_TESTS_NO_HIDDEN_TESTS`) makes the meaning unclear, and the option is left alone.
  const std::size_t count = words.size();
  const auto negative = [&](std::size_t index) { return one_of(negative_words, words[index]); };
  bool inverted = false;
  if (count >= 2 && negative(count - 2)) {
    inverted = true;
  } else if (count >= 3 && (words[count - 2] == "BUILD" || words[count - 2] == "INSTALL") &&
             negative(count - 3)) {
    inverted = true;
  } else {
    for (std::size_t index = 0; index + 1 < count; ++index) {
      if (negative(index)) {
        return std::nullopt;
      }
    }
  }
  return std::string(inverted ? "ON" : "OFF");
}

namespace {

struct Candidate {
  CacheEntry entry;
  std::string help;
};

// The options a library declared for its users, from the text of a CMakeCache.txt: the BOOL
// entries that have a helpstring and are not advanced.
std::vector<Candidate> declared_options(std::string_view cache_text) {
  std::vector<Candidate> candidates;
  std::set<std::string> advanced;
  std::string help;
  while (!cache_text.empty()) {
    const std::string_view line = take_line(cache_text);
    if (line.starts_with("//")) {
      if (!help.empty()) {
        help += ' ';
      }
      help += line.substr(2);
      continue;
    }
    if (line.empty() || line.front() == '#') {
      help.clear();
      continue;
    }
    if (std::optional<CacheEntry> entry = parse_entry(line)) {
      constexpr std::string_view advanced_suffix = "-ADVANCED";
      if (entry->type == "INTERNAL" && entry->name.ends_with(advanced_suffix)) {
        if (truthy(entry->value)) {
          advanced.insert(entry->name.substr(0, entry->name.size() - advanced_suffix.size()));
        }
      } else if (entry->type == "BOOL" && !help.empty() && help != command_line_help) {
        candidates.push_back({std::move(*entry), help});
      }
    }
    help.clear();
  }
  std::erase_if(candidates,
                [&](const Candidate& candidate) { return advanced.contains(candidate.entry.name); });
  return candidates;
}

} // namespace

std::map<std::string, std::string> trim_options(std::string_view cache_text,
                                                const std::map<std::string, std::string>& given) {
  std::map<std::string, std::string> out;
  for (const Candidate& candidate : declared_options(cache_text)) {
    const std::string& name = candidate.entry.name;
    if (given.contains(name)) {
      continue;
    }
    std::optional<std::string> value = trim_value(name, candidate.help);
    if (value && truthy(candidate.entry.value) != truthy(*value)) {
      out[name] = std::move(*value);
    }
  }
  return out;
}

std::map<std::string, std::string> trim_guess(const std::filesystem::path& source,
                                              const std::map<std::string, std::string>& given) {
  std::map<std::string, std::string> out;
  std::vector<std::filesystem::path> files = {source / "CMakeLists.txt"};
  for (std::size_t i = 0; i < files.size(); ++i) {
    const auto text = read_file(files[i]);
    if (!text) {
      continue;
    }
    CMakeReader reader(*text);
    while (const auto command = reader.next()) {
      const std::vector<std::string>& args = command->args;
      if (i == 0 && command->name == "include" && !args.empty()) {
        std::string_view file = args.front();
        for (const std::string_view root : {"${CMAKE_CURRENT_SOURCE_DIR}/", "${CMAKE_SOURCE_DIR}/",
                                            "${PROJECT_SOURCE_DIR}/"}) {
          if (file.starts_with(root)) {
            file.remove_prefix(root.size());
          }
        }
        if (file.ends_with(".cmake") && file.find('$') == std::string_view::npos) {
          files.push_back(source / file);
        }
      }
      if (command->name != "option" || args.size() < 2 || given.contains(args[0]) ||
          args[0].find('$') != std::string::npos) {
        continue;
      }
      const std::string_view standard = args.size() > 2 ? std::string_view(args[2]) : "OFF";
      const auto value = trim_value(args[0], args[1]);
      if (value && (standard.find('$') != std::string_view::npos ||
                    truthy(standard) != truthy(*value))) {
        out[args[0]] = *value;
      }
    }
  }
  return out;
}

std::map<std::string, std::string> trim_declared(std::string_view cache_text,
                                                 const std::map<std::string, std::string>& guessed) {
  std::map<std::string, std::string> out;
  for (const Candidate& candidate : declared_options(cache_text)) {
    if (const auto it = guessed.find(candidate.entry.name); it != guessed.end()) {
      out.insert(*it);
    }
  }
  return out;
}

} // namespace mud::deps

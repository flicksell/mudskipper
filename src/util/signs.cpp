#include "util/signs.hpp"

#include <cctype>

namespace mud::signs {
namespace {

// An error of CMake's about a target that is not there, from its first words, the name between two
// of them.
struct AbsentTarget {
  Sign start;  // what the message begins with
  Sign before; // what the name follows
  Sign after;  // what follows the name; empty: the name is the last word
};
constexpr AbsentTarget absent_targets[] = {
    // target_compile_options and its kin
    {"Cannot specify ", " for target \"", "\" which is not built by this project"},
    {"set_target_properties Can not find target", "properties to: ", ""},
    {"set_property could not find TARGET ", "could not find TARGET ", ". Perhaps"},
    {"get_target_property() called with non-existent target", "target \"", "\""},
    {"The dependency target \"", "target \"", "\" of target"},
    {"Target \"", "links to: ", target_not_found},
    {"Target \"", "links to target \"", "\" but the target was not found"}, // an older CMake's
    {"Error evaluating generator expression:", "No target \"", "\""},
    {"Error evaluating generator expression:", "Objects of target \"",
     "\" referenced but no such target exists"},
    {"add_library cannot create ALIAS target", "because target \"", "\" does not already exist"},
    {"add_executable cannot create ALIAS target", "because target \"", "\" does not already exist"},
};

} // namespace

std::string_view header_missing_in(std::string_view line) {
  for (const Named& message : missing_header) {
    if (const std::string_view name = name_in(line, message); !name.empty()) return name;
  }
  return {};
}

std::string absent_target(std::string_view message) {
  for (const AbsentTarget& words : absent_targets) {
    const std::size_t before =
        message.starts_with(words.start) ? message.find(words.before) : std::string_view::npos;
    if (before == std::string_view::npos) continue;
    std::string_view name = message.substr(before + words.before.size());
    const std::size_t end = words.after.empty() ? name.size() : name.find(words.after);
    if (end == std::string_view::npos) continue;
    name = name.substr(0, end);
    if (name.ends_with(' ')) name.remove_suffix(1);
    if (!name.empty() && name.find(' ') == std::string_view::npos) return std::string(name);
  }
  return {};
}

bool says_absent_target(std::string_view output) {
  std::string text; // on one line: CMake breaks a message anywhere
  for (const char c : output) {
    if (std::isspace(static_cast<unsigned char>(c)) == 0) {
      text += c;
    } else if (!text.ends_with(' ')) {
      text += ' ';
    }
  }
  return std::ranges::any_of(absent_targets, [&](const AbsentTarget& words) {
    for (std::size_t at = text.find(words.start); at != std::string::npos;
         at = text.find(words.start, at + 1)) {
      const std::size_t next = text.find(cmake_error, at);
      if (!absent_target(std::string_view(text).substr(at, next - at)).empty()) return true;
    }
    return false;
  });
}

} // namespace mud::signs

// Matching one part of a path against one part of a glob of mud.toml.
#pragma once
#include <cstddef>
#include <string_view>

namespace mud {

// Whether a path of mud.toml is a pattern and not one file.
inline bool is_pattern(std::string_view path) {
  return path.find_first_of("*?") != std::string_view::npos;
}

// `*` is any run of characters and `?` is any one character, within one path segment.
inline bool segment_matches(std::string_view pattern, std::string_view text) {
  constexpr std::size_t none = std::string_view::npos;
  std::size_t p = 0, t = 0, star = none, star_text = 0;
  while (t < text.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      star_text = t;
    } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
      ++p;
      ++t;
    } else if (star != none) {
      // Let the last `*` take one more character and try again from there.
      p = star + 1;
      t = ++star_text;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

} // namespace mud

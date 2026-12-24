// Small helpers over text.
#pragma once
#include <string_view>
#include <vector>

namespace mud {

// The lines of `text`, without a final '\r'.
inline std::vector<std::string_view> lines_of(std::string_view text) {
  std::vector<std::string_view> lines;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    if (line.ends_with('\r')) line.remove_suffix(1);
    lines.push_back(line);
    if (end == std::string_view::npos) break;
    text.remove_prefix(end + 1);
  }
  return lines;
}

// Whether `name` stands in `text` with nothing before or after it that is a letter, a digit or
// one of `joining`, and so could make it part of a longer name.
inline bool has_word(std::string_view text, std::string_view name, std::string_view joining = {}) {
  const auto part = [&](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           joining.find(c) != std::string_view::npos;
  };
  if (name.empty()) return false;
  for (std::size_t at = text.find(name); at != std::string_view::npos;
       at = text.find(name, at + 1)) {
    const std::size_t end = at + name.size();
    if ((at == 0 || !part(text[at - 1])) && (end == text.size() || !part(text[end]))) return true;
  }
  return false;
}

} // namespace mud

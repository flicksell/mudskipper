#include "model/entry_point.hpp"

#include <algorithm>
#include <string_view>

#include "model/source_kind.hpp"

namespace mud {
namespace {

bool is_word(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

struct Entries {
  bool win_main = false; // WinMain, wWinMain or _tWinMain
  bool wide_main = false;
};

// Which of them the code of `text` names, outside comments and strings.
Entries entries_in(std::string_view text) {
  Entries found;
  for (std::size_t at = 0; at < text.size();) {
    const std::string_view rest = text.substr(at);
    std::size_t length = 1;
    if (rest.starts_with("//")) {
      length = rest.find('\n');
    } else if (rest.starts_with("/*")) {
      const std::size_t end = rest.find("*/", 2);
      length = end == std::string_view::npos ? end : end + 2;
    } else if (rest[0] == '"') {
      while (length < rest.size() && rest[length] != '"' && rest[length] != '\n') {
        length += rest[length] == '\\' ? 2 : 1;
      }
      ++length;
    } else if (is_word(rest[0])) {
      while (length < rest.size() && is_word(rest[length])) ++length;
      const std::string_view word = rest.substr(0, length);
      found.win_main = found.win_main || word.ends_with("WinMain");
      found.wide_main = found.wide_main || word == "wmain";
    }
    at += std::min(length, rest.size());
  }
  return found;
}

} // namespace

void find_entry_points(Package& package, const std::function<std::string(const std::string&)>& read) {
  const auto entries_of = [&](const Target& target) {
    Entries all;
    for (const std::string& source : target.sources) {
      if (!can_be_program(source_kind(source))) continue;
      const Entries one = entries_in(read(source));
      all.win_main = all.win_main || one.win_main;
      all.wide_main = all.wide_main || one.wide_main;
    }
    return all;
  };
  if (std::ranges::none_of(package.executables, &Target::gui)) return;
  // A library may bring the WinMain that calls its programs.
  const bool from_library = package.library && entries_of(*package.library).win_main;
  for (Target& program : package.executables) {
    if (!program.gui) continue;
    const Entries own = entries_of(program);
    program.windows_entry = from_library || own.win_main ? ""
                            : own.wide_main              ? "wmainCRTStartup"
                                                         : "mainCRTStartup";
  }
}

} // namespace mud

// CMake's configure log, CMakeFiles/CMakeConfigureLog.yaml: the find_library, find_path, find_file
// and find_program calls of a configure ("find-v1" events, CMake 4.1 and newer).
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mud {
namespace {

// The scalar of a `key: "value"` line of the configure log, or nothing when it is not a string.
std::optional<std::string> quoted(std::string_view text) {
  if (text.size() < 2 || !text.starts_with('"') || !text.ends_with('"')) return std::nullopt;
  text = text.substr(1, text.size() - 2);
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 1 < text.size()) ++i;
    out += text[i];
  }
  return out;
}

} // namespace

std::vector<LoggedFind> find_events(std::string_view configure_log) {
  std::vector<LoggedFind> finds;
  LoggedFind find;
  bool is_find = false;
  std::string section; // the list that is being read
  const auto finish = [&] {
    if (is_find && !find.variable.empty() && !find.frames.empty()) {
      const auto same = std::ranges::find_if(finds, [&](const LoggedFind& other) {
        return other.variable == find.variable && by_source(other) == by_source(find);
      });
      if (same == finds.end()) {
        finds.push_back(std::move(find));
      } else {
        *same = std::move(find); // looked up again: what it found then
      }
    }
    find = {};
    section.clear();
    is_find = false;
  };
  while (!configure_log.empty()) {
    const std::size_t end = std::min(configure_log.find('\n'), configure_log.size());
    std::string_view line = configure_log.substr(0, end);
    configure_log.remove_prefix(std::min(end + 1, configure_log.size()));
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line == "  -") {
      finish();
      continue;
    }
    if (line.starts_with("      - ")) {
      if (section != "backtrace" && section != "names") continue;
      if (auto item = quoted(line.substr(8))) {
        (section == "backtrace" ? find.frames : find.names).push_back(std::move(*item));
      }
      continue;
    }
    if (!line.starts_with("    ") || line.starts_with("     ")) continue;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;
    section = line.substr(4, colon - 4);
    std::string_view value = line.substr(colon + 1);
    while (value.starts_with(' ')) value.remove_prefix(1);
    if (section == "kind") {
      is_find = value == "\"find-v1\"";
    } else if (section == "mode") {
      find.kind = quoted(value).value_or("");
    } else if (section == "variable") {
      find.variable = quoted(value).value_or("");
    } else if (section == "found") {
      find.found = quoted(value).value_or("");
    }
  }
  finish();
  return finds;
}

bool by_source(const LoggedFind& find) {
  if (find.frames.empty()) return false;
  // The hook's own frames come first where it looks in the dependencies' folders before the rest.
  const auto own = std::ranges::find_if(find.frames, [](const std::string& frame) {
    return frame.find("mud-hook") == std::string::npos;
  });
  const std::string& frame = own == find.frames.end() ? find.frames.back() : *own;
  return !std::filesystem::path(frame).has_root_directory() && !frame.starts_with("..");
}

} // namespace mud

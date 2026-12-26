// `mud search [<text>]`: the libraries of the index that match. Rules: docs/contracts/cli.md,
// `mud search` and `mud info`.
#include "cli/commands.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "index/index.hpp"
#include "util/log.hpp"

namespace mud::cli {
namespace {

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return out;
}

bool matches(const IndexEntry& entry, const std::string& wanted) {
  const auto has = [&](std::string_view text) {
    return lowered(text).find(wanted) != std::string::npos;
  };
  return has(entry.name) || has(entry.about.title) || has(entry.about.description) ||
         has(entry.source.url) ||
         std::any_of(entry.settings.find.begin(), entry.settings.find.end(), has) ||
         std::any_of(entry.repositories.begin(), entry.repositories.end(), has);
}

// What a row says of a library: its description, after its title when it has one of its own.
std::string shown(const IndexEntry& entry) {
  const About& about = entry.about;
  const std::string text = about.description.empty() ? entry.source.url : about.description;
  return about.title.empty() || about.title == entry.name ? text : about.title + ": " + text;
}

std::string padded(std::string text, std::size_t width) {
  text.resize(std::max(text.size(), width), ' ');
  return text;
}

} // namespace

std::string build_kind(const Settings& settings) {
  return settings.build.empty() ? "cmake" : settings.build;
}

Result<int> search_command(std::string_view text) {
  auto index = load_index();
  if (!index) {
    return std::unexpected(index.error());
  }
  const std::string wanted = lowered(text);
  std::vector<const IndexEntry*> found; // each library at its newest version
  std::size_t name_width = 0;
  std::size_t version_width = 0;
  for (const IndexEntry* entry : index->libraries()) {
    if (matches(*entry, wanted)) {
      found.push_back(entry);
      name_width = std::max(name_width, entry->name.size());
      version_width = std::max(version_width, entry->version.size());
    }
  }
  if (found.empty()) {
    warning("no library in the index matches `" + std::string(text) + "`");
    return 0;
  }
  std::string out;
  for (const IndexEntry* entry : found) {
    out += padded(entry->name, name_width + 2) + padded(entry->version, version_width + 2) +
           padded(build_kind(entry->settings), 10) + shown(*entry) + "\n";
  }
  print(out);
  return 0;
}

} // namespace mud::cli

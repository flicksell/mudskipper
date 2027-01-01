#include "model/included_sources.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>

#include "model/source_kind.hpp"

namespace mud {
namespace {

std::string folder_of(const std::string& file) {
  const std::size_t slash = file.rfind('/');
  return slash == std::string::npos ? std::string() : file.substr(0, slash + 1);
}

// The source files that `text` includes in quotes, as written.
std::vector<std::string> included_sources(std::string_view text) {
  constexpr std::string_view blank = " \t";
  std::vector<std::string> out;
  for (std::size_t at = text.find('#'); at != std::string_view::npos; at = text.find('#', at + 1)) {
    std::string_view rest = text.substr(at + 1);
    rest.remove_prefix(std::min(rest.find_first_not_of(blank), rest.size()));
    if (!rest.starts_with("include")) continue;
    rest.remove_prefix(std::string_view("include").size());
    rest.remove_prefix(std::min(rest.find_first_not_of(blank), rest.size()));
    if (!rest.starts_with('"')) continue;
    const std::string_view name = rest.substr(1, rest.find_first_of("\"\n", 1) - 1);
    if (source_kind(name) != SourceKind::none) out.emplace_back(name);
  }
  return out;
}

} // namespace

void find_included_sources(Package& package, const std::vector<std::string>& files,
                           const std::function<std::string(const std::string&)>& read) {
  if (!package.library || package.library->lib_type != LibType::static_lib) return;
  const std::vector<std::string>& library = package.library->sources;
  std::map<std::string, std::vector<std::string>> headers; // by folder
  if (!package.tests.empty()) {
    for (const std::string& file : files) {
      if (is_header(file)) headers[folder_of(file)].push_back(file);
    }
  }
  std::map<std::string, std::vector<std::string>> read_files; // the sources that each includes
  const auto includes_one = [&](const std::string& file, const std::vector<std::string>& search) {
    auto known = read_files.find(file);
    if (known == read_files.end()) {
      known = read_files.emplace(file, included_sources(read(file))).first;
    }
    return std::ranges::any_of(known->second, [&](const std::string& name) {
      const auto is_library = [&](const std::string& folder) {
        const std::filesystem::path path(folder + name);
        return std::ranges::binary_search(library, path.lexically_normal().generic_string());
      };
      return is_library(folder_of(file)) || std::ranges::any_of(search, is_library);
    });
  };
  for (Target& test : package.tests) {
    std::vector<std::string> search;
    for (const auto* folders : {&test.quote_includes, &test.private_includes}) {
      for (const std::string& folder : *folders) search.push_back(folder + "/");
    }
    std::set<std::string> looked_at(test.sources.begin(), test.sources.end());
    for (const std::string& source : test.sources) {
      const std::vector<std::string>& beside = headers[folder_of(source)];
      looked_at.insert(beside.begin(), beside.end());
    }
    test.links_whole = std::ranges::none_of(
        looked_at, [&](const std::string& file) { return includes_one(file, search); });
  }
}

} // namespace mud

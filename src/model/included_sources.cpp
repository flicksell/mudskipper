#include "model/included_sources.hpp"

#include <algorithm>
#include <filesystem>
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

bool includes_source_of(const Target& library, const Target& test,
                        const std::vector<std::string>& files,
                        const std::function<std::string(const std::string&)>& read) {
  std::set<std::string> looked_at(test.sources.begin(), test.sources.end());
  std::set<std::string> folders;
  for (const std::string& source : test.sources) folders.insert(folder_of(source));
  for (const std::string& file : files) {
    if (is_header(file) && folders.contains(folder_of(file))) looked_at.insert(file);
  }
  std::vector<std::string> search = {"src/", "tests/"};
  for (const std::string& folder : test.private_includes) search.push_back(folder + "/");
  for (const std::string& file : looked_at) {
    for (const std::string& name : included_sources(read(file))) {
      search.push_back(folder_of(file));
      for (const std::string& folder : search) {
        const std::string path =
            std::filesystem::path(folder + name).lexically_normal().generic_string();
        if (std::ranges::binary_search(library.sources, path)) return true;
      }
      search.pop_back();
    }
  }
  return false;
}

} // namespace mud

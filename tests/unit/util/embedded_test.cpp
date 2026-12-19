#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "test_support.hpp"
#include "util/embedded.hpp"

namespace {

// What the bootstrap build has to embed, read from the source tree: every file under
// registry/, every *.cmake file under src/ and every *.txt file under docs/help/, by its path
// from the repository root.
std::map<std::string, std::string> files_to_embed() {
  const std::filesystem::path repository = std::filesystem::path(MUD_TEST_DATA_DIR).parent_path();
  std::map<std::string, std::string> files;
  for (const char* folder : {"registry", "src", "docs/help"}) {
    const std::filesystem::path root = repository / folder;
    if (!std::filesystem::is_directory(root)) {
      continue;
    }
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(root)) {
      const std::string_view extension =
          std::string_view(folder) == "docs/help" ? ".txt" : ".cmake";
      const bool wanted =
          std::string_view(folder) == "registry" || entry.path().extension().string() == extension;
      if (wanted && entry.is_regular_file()) {
        files[std::filesystem::relative(entry.path(), repository).generic_string()] =
            test::get(entry.path());
      }
    }
  }
  return files;
}

std::vector<std::string> names_with_prefix(const std::map<std::string, std::string>& files,
                                           std::string_view prefix) {
  std::vector<std::string> names;
  for (const auto& file : files) {
    if (std::string_view(file.first).starts_with(prefix)) {
      names.push_back(file.first);
    }
  }
  return names; // a map is sorted already
}

std::vector<std::string> embedded_names(std::string_view prefix) {
  const std::vector<std::string_view> names = mud::embedded_files(prefix);
  return {names.begin(), names.end()};
}

} // namespace

TEST_CASE("every file to embed is in the binary, byte for byte") {
  for (const auto& [name, content] : files_to_embed()) {
    CAPTURE(name);
    const std::optional<std::string_view> embedded = mud::embedded_file(name);
    REQUIRE(embedded.has_value());
    CHECK(*embedded == content);
  }
}

TEST_CASE("embedded_files lists exactly the embedded names under a prefix, sorted") {
  const std::map<std::string, std::string> files = files_to_embed();
  for (const std::string_view prefix :
       {"", "registry/", "src/", "src/intercept/", "r", "s", "docs/help/"}) {
    CAPTURE(prefix);
    const std::vector<std::string> names = embedded_names(prefix);
    CHECK(names == names_with_prefix(files, prefix));
    CHECK(std::is_sorted(names.begin(), names.end()));
  }
}

TEST_CASE("a name that is not embedded gives nothing") {
  CHECK_FALSE(mud::embedded_file("").has_value());
  CHECK_FALSE(mud::embedded_file("registry").has_value());
  CHECK_FALSE(mud::embedded_file("registry/").has_value());
  CHECK_FALSE(mud::embedded_file("registry/no-such-library.toml").has_value());
  CHECK_FALSE(mud::embedded_file("CMakeLists.txt").has_value());
  CHECK_FALSE(mud::embedded_file("src/main.cpp").has_value());
  CHECK(mud::embedded_files("no-such-folder/").empty());
  CHECK(mud::embedded_files("tests/").empty());
}

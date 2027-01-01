// The golden runner of docs/contracts/testing.md: every folder under tests/golden/ is a case.
// Its project/ goes through manifest -> model -> gen, and the result is compared byte for byte
// with the files in expected/. A case that must be rejected has expected/error.txt instead,
// holding a substring of the error. A case with dependencies has a links.json beside project/,
// holding the DependencyLinks that gen is given:
//   {"finds": [{"name": "ZLIB", "module_mode": true}], "targets": [...], "dev_targets": [...]}
// A case may also have expected-dependency/, the files generate_installable gives for the same
// package and links: the form mud writes for it as another project's dependency.
// MUD_UPDATE_GOLDEN=1 rewrites the expected files.
#include "doctest/doctest.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "gen/gen.hpp"
#include "model/package.hpp"
#include "nlohmann/json.hpp"
#include "util/fs.hpp"

namespace fs = std::filesystem;

namespace {

// Without the line break an editor leaves at the end of error.txt.
std::string trimmed(std::string text) {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

// The case's links.json, or no links when there is none.
mud::DependencyLinks links_of(const fs::path& folder) {
  mud::DependencyLinks links;
  if (!fs::exists(folder / "links.json")) {
    return links;
  }
  const auto text = mud::read_file(folder / "links.json");
  REQUIRE(text.has_value());
  const auto json = nlohmann::json::parse(*text);
  for (const auto& find : json.at("finds")) {
    links.finds.push_back({find.at("name").get<std::string>(), find.at("module_mode").get<bool>()});
  }
  links.targets = json.at("targets").get<std::vector<std::string>>();
  links.dev_targets = json.at("dev_targets").get<std::vector<std::string>>();
  return links;
}

} // namespace

TEST_CASE("golden: every case under tests/golden") {
  const fs::path golden = fs::path(MUD_TEST_DATA_DIR) / "golden";
  const bool update = std::getenv("MUD_UPDATE_GOLDEN") != nullptr;

  std::vector<fs::path> cases;
  for (const fs::directory_entry& entry : fs::directory_iterator(golden)) {
    if (fs::is_directory(entry.path() / "project")) {
      cases.push_back(entry.path());
    }
  }
  REQUIRE_FALSE(cases.empty());

  std::size_t rejected = 0;
  std::size_t installable = 0;
  for (const fs::path& folder : cases) {
    CAPTURE(folder.filename().string());
    const fs::path expected = folder / "expected";
    const auto package = mud::load_package(folder / "project");

    if (fs::exists(expected / "error.txt")) {
      ++rejected;
      const auto wanted = mud::read_file(expected / "error.txt");
      REQUIRE(wanted.has_value());
      REQUIRE_FALSE(trimmed(*wanted).empty());
      REQUIRE_FALSE(package.has_value());
      CAPTURE(package.error().message);
      CHECK(package.error().message.find(trimmed(*wanted)) != std::string::npos);
      continue;
    }

    REQUIRE_MESSAGE(package.has_value(), (package ? "" : package.error().message));
    const auto compare = [&](const fs::path& into, mud::Generated generated) {
      generated.files.erase(std::string(mud::sources_file)); // the text of src/gen/mud-sources.cmake
      for (const auto& [name, content] : generated.files) {
        CAPTURE(name);
        if (update) {
          REQUIRE(mud::write_file_if_changed(into / name, content).has_value());
        }
        const auto wanted = mud::read_file(into / name);
        REQUIRE_MESSAGE(wanted.has_value(), "missing " << (into / name).string());
        CHECK(content == *wanted);
      }
      // And nothing is expected that gen does not produce.
      CHECK(mud::list_files(into).size() == generated.files.size());
    };
    compare(expected, mud::generate(*package, links_of(folder)));
    if (fs::is_directory(folder / "expected-dependency")) {
      ++installable;
      compare(folder / "expected-dependency", mud::generate_installable(*package, links_of(folder)));
    }
  }
  // The runner itself is exercised both ways.
  CHECK(rejected >= 1);
  CHECK(installable >= 1);
  CHECK(cases.size() > rejected);
}

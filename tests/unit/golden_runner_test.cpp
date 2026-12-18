// The golden runner of docs/contracts/testing.md: every folder under tests/golden/ is a case.
// Its project/ goes through manifest -> model -> gen, and the result is compared byte for byte
// with the files in expected/. A case that must be rejected has expected/error.txt instead,
// holding a substring of the error. MUD_UPDATE_GOLDEN=1 rewrites the expected files.
#include "doctest/doctest.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "gen/gen.hpp"
#include "model/package.hpp"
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
    const mud::Generated generated = mud::generate(*package);
    for (const auto& [name, content] : generated.files) {
      CAPTURE(name);
      if (update) {
        REQUIRE(mud::write_file_if_changed(expected / name, content).has_value());
      }
      const auto wanted = mud::read_file(expected / name);
      REQUIRE_MESSAGE(wanted.has_value(), "missing " << (expected / name).string());
      CHECK(content == *wanted);
    }
    // And nothing is expected that gen does not produce.
    CHECK(mud::list_files(expected).size() == generated.files.size());
  }
  // The runner itself is exercised both ways.
  CHECK(rejected >= 1);
  CHECK(cases.size() > rejected);
}

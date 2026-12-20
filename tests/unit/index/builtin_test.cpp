#include "doctest/doctest.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "index/index.hpp"
#include "util/embedded.hpp"
#include "util/fs.hpp"

// The index compiled into the binary must always load: a bad file under registry/ would
// otherwise only show up when a user runs `mud add`.
TEST_CASE("the built-in index loads") {
  REQUIRE_FALSE(mud::get_env("MUD_REGISTRY").has_value());
  const auto index = mud::load_index();
  REQUIRE_MESSAGE(index.has_value(), (index ? std::string() : index.error().message));
  CHECK(index->find("zlib") != nullptr);
  CHECK(index->find("fmt") != nullptr);
}

// OpenSSL is built with its own configure on every system: on Windows with Perl and nmake, with
// the same recipe as before on Linux and macOS.
TEST_CASE("the built-in openssl entry has a recipe for each system") {
  const auto text = mud::embedded_file("registry/openssl.toml");
  REQUIRE(text.has_value());
  for (const char* system : {"linux", "macos", "windows"}) {
    CAPTURE(system);
    const auto entry = mud::parse_index_entry(*text, "openssl.toml", system);
    REQUIRE_MESSAGE(entry.has_value(), (entry ? std::string() : entry.error().message));
    REQUIRE(entry->settings.commands.has_value());
    CHECK(entry->settings.build == "commands");
    const bool windows = std::string_view(system) == "windows";
    CHECK(entry->settings.commands->tools ==
          (windows ? std::vector<std::string>{"perl", "nmake"}
                   : std::vector<std::string>{"perl", "make"}));
    const std::vector<std::string>& configure = entry->settings.commands->configure.at(0);
    CHECK((std::find(configure.begin(), configure.end(), "VC-WIN64A") != configure.end()) ==
          windows);
  }
}

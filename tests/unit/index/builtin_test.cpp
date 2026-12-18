#include "doctest/doctest.h"

#include <string>

#include "index/index.hpp"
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

#include "doctest/doctest.h"

#include <ostream>

#include "util/names.hpp"
#include "util/result.hpp"

namespace {

mud::Result<int> half(int value) {
  if (value % 2 != 0) {
    return mud::fail("value is odd", "pass an even number", mud::exit_usage);
  }
  return value / 2;
}

} // namespace

TEST_CASE("fail carries message, help and exit code") {
  auto ok = half(4);
  REQUIRE(ok.has_value());
  CHECK(*ok == 2);

  auto bad = half(3);
  REQUIRE_FALSE(bad.has_value());
  CHECK(bad.error().message == "value is odd");
  CHECK(bad.error().help == "pass an even number");
  CHECK(bad.error().exit_code == mud::exit_usage);
}

TEST_CASE("names are defined in one place") {
  CHECK(mud::names::manifest == "mud.toml");
  CHECK(mud::names::lockfile == "mud.lock");
}

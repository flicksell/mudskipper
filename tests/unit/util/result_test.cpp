#include "doctest/doctest.h"

#include "util/names.hpp"
#include "util/result.hpp"

namespace {

cx::Result<int> half(int value) {
  if (value % 2 != 0) {
    return cx::fail("value is odd", "pass an even number", cx::exit_usage);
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
  CHECK(bad.error().exit_code == cx::exit_usage);
}

TEST_CASE("names are defined in one place") {
  CHECK(cx::names::manifest == "cx.toml");
  CHECK(cx::names::lockfile == "cx.lock");
}

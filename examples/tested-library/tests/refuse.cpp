#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "roman/roman.hpp"

TEST_CASE("numbers without a numeral") {
  CHECK_FALSE(roman::to_roman(0));
  CHECK_FALSE(roman::to_roman(-5));
  CHECK_FALSE(roman::to_roman(4000));
}

TEST_CASE("text that is no numeral") {
  const std::string text = GENERATE("", "IIII", "VX", "IC", "MMMM", "abc", "X ");
  CAPTURE(text);
  CHECK_FALSE(roman::from_roman(text));
}

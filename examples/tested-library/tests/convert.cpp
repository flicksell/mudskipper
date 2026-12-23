#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "roman/roman.hpp"

TEST_CASE("known numerals") {
  const auto [value, text] = GENERATE(table<int, std::string>({
      {1, "I"}, {4, "IV"}, {9, "IX"}, {49, "XLIX"}, {1994, "MCMXCIV"}, {2026, "MMXXVI"}, {3999, "MMMCMXCIX"},
  }));
  CHECK(roman::to_roman(value) == text);
  CHECK(roman::from_roman(text) == value);
}

TEST_CASE("every number there and back") {
  for (int value = 1; value <= 3999; ++value) {
    REQUIRE(roman::from_roman(*roman::to_roman(value)) == value);
  }
}

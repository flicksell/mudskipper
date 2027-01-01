#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <measure/length.hpp>

TEST_CASE("two places") { CHECK(measure::text(measure::feet(10)) == "3.05 m"); }

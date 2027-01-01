#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <measure/length.hpp>

TEST_CASE("ten feet") { CHECK(measure::feet(10).metres == doctest::Approx(3.048)); }

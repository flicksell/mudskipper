#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <orchard/store.hpp>
TEST_CASE("round trip") { Store s(":memory:"); s.add({"Fuji", 3}); CHECK(s.all().size() == 1); }

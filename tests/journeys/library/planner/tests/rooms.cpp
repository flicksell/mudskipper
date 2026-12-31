#include <sstream>

#include <catch2/catch_test_macros.hpp>

#include "rooms.hpp"

TEST_CASE("rooms are read") {
  std::istringstream in("kitchen 0,0 4,0 4,3 0,3\n\nhall 0,0 1,0 1,5 0,5\n");
  const std::vector<Room> rooms = read_rooms(in);
  REQUIRE(rooms.size() == 2);
  CHECK(rooms[1].name == "hall");
  CHECK(geometry::area(rooms[0].outline) == 12);
}

#pragma once

#include <istream>
#include <string>
#include <vector>

#include <geometry/shapes.hpp>

struct Room {
  std::string name;
  std::vector<geometry::Point> outline;
};

// One room a line: its name, then the corners as `x,y`.
std::vector<Room> read_rooms(std::istream& in);

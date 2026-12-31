#include "rooms.hpp"

#include <sstream>
#include <stdexcept>

std::vector<Room> read_rooms(std::istream& in) {
  std::vector<Room> rooms;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    Room room;
    if (!(words >> room.name)) continue;
    geometry::Point corner;
    for (char comma = 0; words >> corner.x >> comma >> corner.y;) {
      if (comma != ',') throw std::runtime_error("a corner is written x,y");
      room.outline.push_back(corner);
    }
    rooms.push_back(room);
  }
  return rooms;
}

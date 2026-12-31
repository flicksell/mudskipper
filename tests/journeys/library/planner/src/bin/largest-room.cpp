#include <algorithm>
#include <fstream>
#include <iostream>

#include "rooms.hpp"

int main() {
  std::ifstream in("flat.txt");
  const std::vector<Room> rooms = read_rooms(in);
  const auto largest = std::max_element(rooms.begin(), rooms.end(), [](const Room& a, const Room& b) {
    return geometry::area(a.outline) < geometry::area(b.outline);
  });
  if (largest != rooms.end()) std::cout << "the largest is the " << largest->name << "\n";
}

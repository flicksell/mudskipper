#include <fstream>
#include <iostream>

#include "rooms.hpp"

int main(int argc, char** argv) {
  std::ifstream in(argc > 1 ? argv[1] : "flat.txt");
  if (!in) {
    std::cerr << "planner: cannot read the rooms\n";
    return 1;
  }
  double sum = 0;
  for (const Room& room : read_rooms(in)) {
    const double area = geometry::area(room.outline);
    std::cout << room.name << ": " << area << " m2, " << geometry::around(room.outline) << " m of wall\n";
    sum += area;
  }
  std::cout << "together: " << sum << " m2\n";
}

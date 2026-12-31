#include <cassert>

#include <geometry/shapes.hpp>

int main() {
  const std::vector<geometry::Point> room{{0, 0}, {4, 0}, {4, 3}, {0, 3}};
  assert(geometry::area(room) == 12);
  assert(geometry::around(room) == 14);
}

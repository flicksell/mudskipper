#include <rocks/world.hpp>

int main() {
  rocks::World world(1);
  world.step(1);
  return world.rocks()[0].x == 10 && world.rocks()[0].y == 5 ? 0 : 1;
}

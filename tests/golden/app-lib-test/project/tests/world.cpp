#include "game/world.hpp"

int main() {
  if (game::add(2, 3) != 5) return 1;
  if (game::registered_systems() != 1) return 2;
  return 0;
}

#include "level.hpp"

int main() {
  const Level level = read_level("assets/level1.txt");
  return level.name == "First light" && level.comets == 2 ? 0 : 1;
}

#include <cstdio>

#include "game/world.hpp"

int main(int argc, char** argv) {
  std::printf("Hello from game! 2 + 3 = %d, systems = %d\n", game::add(2, 3),
              game::registered_systems());
  for (int i = 1; i < argc; ++i) {
    std::printf("arg: %s\n", argv[i]);
  }
  return 0;
}

#include <iostream>

#include "planets.hpp"

int main() {
  int moons = 0;
  for (const Planet& planet : planets) {
    moons += planet.moons;
    if (planet.radius_km >= LARGE_PLANET_KM) std::cout << planet.name << " is large\n";
  }
  std::cout << planets.size() << " planets, " << moons << " moons\n";
}

#include <zlib.h>

#include <almanac/sky.hpp>
#include <cstdio>

#include "version.h"

struct Planet {
  const char* name;
  int distance;
};

const Planet planets[] = {
#include "planets.inc"
};

int main() {
  std::printf("almanac %s, zlib %c, clock %s\n", ALMANAC_VERSION, zlibVersion()[0], sky::clock_runs() ? "runs" : "stands");
  for (const Planet& planet : planets) {
#ifdef ALMANAC_METRIC
    std::printf("%s: %d million km, %.2f years\n", planet.name, planet.distance, sky::year(planet.distance));
#else
    std::printf("%s: %.0f million miles, %.2f years\n", planet.name, planet.distance / 1.609, sky::year(planet.distance));
#endif
  }
}

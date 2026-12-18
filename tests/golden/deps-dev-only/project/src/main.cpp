#include <cstdio>

#include "units/units.hpp"

int main() {
  std::printf("units: 2 km = %g m\n", units::km_to_m(2.0));
  return 0;
}

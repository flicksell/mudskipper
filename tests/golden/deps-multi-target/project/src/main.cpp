#include <cstdio>

#include "geo/geo.hpp"
#include "standin_absl__strings.h"

int main() {
  std::printf("geo: layers = %d\n", geo::layers());
  return geo::layers() == 2 && standin_absl__strings() == 1 ? 0 : 1;
}

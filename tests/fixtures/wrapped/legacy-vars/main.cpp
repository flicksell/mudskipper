#include <cstdio>

#include "alpha/alpha.h"

extern "C" int part_value(void);

int main() {
  std::printf("alpha_value() = %d, part_value() = %d\n", alpha_value(), part_value());
  return 0;
}

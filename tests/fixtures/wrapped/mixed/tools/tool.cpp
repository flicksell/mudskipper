#include <cstdio>

#include "mixed/greet.hpp"

int main() {
#ifdef LATE_REACHED
  std::printf("tool: greet() = %d, late reached\n", greet());
#else
  std::printf("tool: greet() = %d\n", greet());
#endif
  return 0;
}

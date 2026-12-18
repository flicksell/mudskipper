#include <cstdio>

#include "calc/calc.hpp"

int main() {
  std::printf("tool: 4 + 5 = %d\n", calc::add(4, 5));
  return 0;
}

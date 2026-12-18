#include <cstdio>

#include "calc/calc.hpp"

int main() {
  std::printf("app: 2 + 3 = %d\n", calc::add(2, 3));
  return 0;
}

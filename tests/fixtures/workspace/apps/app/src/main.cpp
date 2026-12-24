#include "basic_leaf.hpp"
#include "greet/greet.hpp"
#include <cstdio>

int main() {
  std::printf("app %d %d\n", greet::value(), basic_leaf_value());
  return 0;
}

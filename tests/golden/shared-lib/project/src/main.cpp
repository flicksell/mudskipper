#include <cstdio>

#include "greet/greet.hpp"

int main() {
  std::printf("%s\n", greet::message("shared library").c_str());
  return 0;
}

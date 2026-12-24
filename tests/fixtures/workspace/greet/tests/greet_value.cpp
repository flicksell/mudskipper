#include "greet/greet.hpp"
#include <cstdio>

// A test runs in the folder of its member.
int main() {
  std::FILE* file = std::fopen("tests/data.txt", "r");
  if (file == nullptr) return 2;
  std::fclose(file);
  return greet::value() > 1000 ? 0 : 1;
}

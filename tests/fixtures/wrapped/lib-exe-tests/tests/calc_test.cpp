#include <cstdio>
#include <cstring>

#include "calc/calc.hpp"

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  if (std::strcmp(argv[1], "adds") == 0) return calc::add(1, 2) == 3 ? 0 : 1;
  if (std::strcmp(argv[1], "negative") == 0) return calc::add(-1, -2) == -3 ? 0 : 1;
  if (std::FILE* file = std::fopen("fail.txt", "r")) {
    std::fclose(file);
    std::printf("calc_test: fail.txt is here\n");
    return 1;
  }
  return 0;
}

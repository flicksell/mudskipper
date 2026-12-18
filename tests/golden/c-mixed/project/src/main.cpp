#include <cstdio>

#include "mixed/checksum.h"

int main() {
  std::printf("checksum(abc) = %u\n", checksum("abc"));
  return 0;
}

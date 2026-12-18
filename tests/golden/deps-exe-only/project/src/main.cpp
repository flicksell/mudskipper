#include <cstdio>

#include "standin_ZLIB__ZLIB.h"

int main() {
  std::printf("squash: zlib = %d\n", standin_ZLIB__ZLIB());
  return standin_ZLIB__ZLIB() == 1 ? 0 : 1;
}

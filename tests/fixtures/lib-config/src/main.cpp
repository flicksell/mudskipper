#include <cstdio>

#include "libcfg/api.hpp"

#ifndef LIB_PUBLIC_VAL
#define LIB_PUBLIC_VAL 0
#endif

int main() {
  std::printf("lib=%d def=%d excluded=%d\n", libcfg::value(), LIB_PUBLIC_VAL,
              libcfg::was_excluded());
  return 0;
}

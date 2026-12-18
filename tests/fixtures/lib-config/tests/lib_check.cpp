#include "libcfg/api.hpp"

#ifndef LIB_PUBLIC_VAL
#define LIB_PUBLIC_VAL 0
#endif

int main() {
  if (libcfg::value() != 10) return 1;
  if (LIB_PUBLIC_VAL != 77) return 2;
  if (libcfg::was_excluded() != 0) return 3;
  return 0;
}

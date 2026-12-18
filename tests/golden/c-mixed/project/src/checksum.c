#include "mixed/checksum.h"

#if __STDC_VERSION__ != 201112L
#error "package.c = 11 must select C11"
#endif

unsigned checksum(const char* text) {
  unsigned sum = 0;
  for (; *text; ++text) {
    sum += (unsigned char)*text;
  }
  return sum;
}

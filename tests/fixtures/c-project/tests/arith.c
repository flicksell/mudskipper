#include "cproj/arith.h"

int main(void) {
  if (cproj_add(2, 3) != 5) return 1;
  if (__STDC_VERSION__ != 201710L) return 2;
  return 0;
}

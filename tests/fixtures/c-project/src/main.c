#include <stdio.h>

#include "cproj/arith.h"

int main(void) {
  printf("sum=%d stdc=%ld\n", cproj_add(2, 3), (long)__STDC_VERSION__);
  return 0;
}

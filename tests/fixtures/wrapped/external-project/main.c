#include <stdio.h>

#include "inner.h"

int main(void) {
  printf("toolchain=%s\ngenerator=%s\ncompiler=%s\n", inner_toolchain(), inner_generator(),
         inner_c_compiler());
  return 0;
}

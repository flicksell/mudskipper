#include <stdio.h>

int main(void) {
#ifdef LEGACY
  puts("from 1994, LEGACY");
#else
  puts("from 1994");
#endif
  return 0;
}

#include <stdio.h>

int generated_major(void);
const char *generated_by(void);

int main(void) {
  printf("%d %s\n", generated_major(), generated_by());
  return 0;
}

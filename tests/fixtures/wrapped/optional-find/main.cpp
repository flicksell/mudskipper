#include <cstdio>

int main() {
#ifdef HAVE_ALPHA
  std::puts("with alpha");
#else
  std::puts("without alpha");
#endif
  return 0;
}

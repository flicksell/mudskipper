#include <cstdio>

// Both are in motto.cpp, which `embed` writes while the project is built.
extern const char* const motto;
extern const int written_by;

#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif

int main() {
  std::printf("%s (%d, %d)\n", motto, TC_FLAVOUR, written_by);
}

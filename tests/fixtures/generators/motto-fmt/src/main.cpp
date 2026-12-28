#include <fmt/format.h>

// Both are in motto.cpp, which `embed` writes while the project is built.
extern const char* const motto;
extern const int written_by;

#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif

int main() {
  fmt::print("{} ({}, {})\n", motto, TC_FLAVOUR, written_by);
}

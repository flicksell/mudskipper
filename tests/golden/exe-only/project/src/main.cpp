#include <cstdio>

int main(int argc, char**) {
  int unused = argc; // would warn with -Wall; warnings = "none" silences it
  std::printf("Hello from hello!\n");
  return 0;
}

#include <beacon.h>

#include <cstdio>

int main(int argc, char** argv) {
  const char* text = argc > 1 ? argv[1] : "ahoy";
  std::printf("beacon %s (header %s), %s\n", beacon_version(), BEACON_HEADER_VERSION, beacon_kind());
  std::printf("%s: %d flashes\n", text, beacon_flashes(text));
}

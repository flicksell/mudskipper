#include <cstdio>

#if __has_include(<beacon.h>)
#include <beacon.h>
#endif

int main() {
#if __has_include(<beacon.h>)
  std::printf("checked by beacon %s\n", beacon_version());
#else
  std::puts("not checked");
#endif
}

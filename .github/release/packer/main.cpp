#include <cstdio>
#ifdef WITH_ZLIB
#include <zlib.h>
#endif

int main() {
#ifdef WITH_ZLIB
  std::printf("packer with zlib %s\n", zlibVersion());
#else
  std::printf("packer without zlib\n");
#endif
}

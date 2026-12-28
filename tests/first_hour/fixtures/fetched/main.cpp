#include <fmt/core.h>
#ifdef HAVE_ZLIB
#include <zlib.h>
#endif

int main() {
#ifdef HAVE_ZLIB
  fmt::print("fetched with zlib {}\n", zlibVersion());
#else
  fmt::print("fetched without zlib\n");
#endif
}

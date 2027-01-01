#include <zlib.h>

#include <cstdio>
#include <string>
#include <vector>

int main() {
  const std::string text(1000, 'a');
  uLongf size = compressBound(static_cast<uLong>(text.size()));
  std::vector<Bytef> packed(size);
  compress(packed.data(), &size, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()));
  std::printf("1000 bytes become %lu with zlib %s (header %s)\n", size, zlibVersion(), ZLIB_VERSION);
}

// Prints the CRC-32 of each argument.
#include <cstring>

#include <fmt/format.h>
#include <zlib.h>

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const auto* bytes = reinterpret_cast<const Bytef*>(argv[i]);
    fmt::print("{:08x}  {}\n", crc32(0, bytes, static_cast<uInt>(std::strlen(argv[i]))), argv[i]);
  }
}

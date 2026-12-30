#include <fmt/core.h>
#include <orchard/store.hpp>
#include <sqlite3.h>
#include <zlib.h>
int main() {
  Store s(":memory:");
  s.add({"Gala", 12});
  fmt::print("{} crc {:x}\n", s.json(), checksum(s.json()));
  fmt::print("sqlite {} / {}, zlib {} / {}\n", SQLITE_VERSION, sqlite3_libversion(), ZLIB_VERSION, zlibVersion());
}

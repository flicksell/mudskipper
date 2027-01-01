// What a library file is called: src/util/library_names.cpp.
#include "doctest/doctest.h"

#include <ostream>

#include "util/library_names.hpp"

using mud::library_name;
using mud::link_name;

TEST_CASE("the library that a file is one of") {
  for (const char* file : {"libz.so", "/usr/lib/libz.so.1.3", "libz.a", "libz.1.dylib", "libz.1.3.1.dylib",
                           "libz.1.tbd", "libz.dll.a", "z.lib", "libz.lib", "z.dll", "Z.LIB"}) {
    CAPTURE(file);
    const auto name = library_name(file);
    REQUIRE(name.has_value());
    CHECK((*name == "z" || *name == "Z"));
  }
  // The letters of the file, and numbers that are part of the name.
  CHECK(library_name("libSDL2.so") == "SDL2");
  CHECK(library_name("liblua5.4.a") == "lua5.4");
  CHECK(library_name("liblua5.4.so.0") == "lua5.4");
  CHECK(library_name("lua5.4.lib") == "lua5.4");
  CHECK(library_name("libfoo.sort.so") == "foo.sort");
  CHECK(library_name("ld-linux-x86-64.so.2") == "ld-linux-x86-64");
  CHECK(library_name("libclang_rt.asan-x86_64.a") == "clang_rt.asan-x86_64");
  for (const char* file : {"z.h", "z", "lua5.4", ".so", ".a", "lib", ""}) {
    CAPTURE(file);
    CHECK_FALSE(library_name(file).has_value());
  }
}

TEST_CASE("what a linker is told to take a file itself") {
  CHECK(link_name("/usr/lib/libz.so") == "z");
  CHECK(link_name("libz.1.dylib") == "z.1");
  CHECK(link_name("libz.dll.a") == "z.dll");
  CHECK(link_name("libFoo.a") == "Foo");
  CHECK(link_name("libfoo.lib") == "libfoo");
  CHECK_FALSE(link_name("libz.so.1").has_value());
  CHECK_FALSE(link_name("z.a").has_value());
}

TEST_CASE("a library's name without the numbers at its end") {
  CHECK(mud::without_version("lua5.4") == "lua5");
  CHECK(mud::without_version("z.1.3.1") == "z");
  CHECK(mud::without_version("usb-1.0") == "usb-1");
  CHECK(mud::without_version("c++") == "c++");
  CHECK(mud::without_version("") == "");
}

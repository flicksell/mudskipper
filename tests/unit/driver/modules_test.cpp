// The `.pc` files mud makes for libraries that install none: src/driver/modules.cpp. Rules:
// docs/contracts/wrapped.md, "pkg-config modules of a library that installs none".
#include "doctest/doctest.h"

#include <algorithm>
#include <string>
#include <vector>

#include "driver/modules.hpp"

TEST_CASE("modules: the names projects ask for a library by") {
  const auto names = mud::module_names("lua", "5.4.9", {});
  for (const char* name : {"lua", "lua5", "lua-5", "lua5.4", "lua-5.4", "lua54", "liblua",
                           "liblua5.4"}) {
    CAPTURE(name);
    CHECK(std::ranges::find(names, name) != names.end());
  }
  CHECK(names.front() == "lua");
  CHECK(mud::module_names("libev", "", {}) == std::vector<std::string>{"libev", "ev"});
  mud::Installs row;
  row.package = "msgpack-cxx";
  row.modules = {"msgpack"};
  CHECK(mud::module_names("msgpack-cxx", "", {row}).front() == "msgpack");
}

TEST_CASE("modules: the CMake files that ask pkg-config") {
  CHECK(mud::asks_pkg_config("pkg_check_modules(A b)"));
  CHECK(mud::asks_pkg_config("PKG_SEARCH_MODULE(A b)"));
  CHECK(mud::asks_pkg_config("cmake_pkg_config(IMPORT b)"));
  CHECK(mud::asks_pkg_config("find_program(P pkg-config)"));
  CHECK_FALSE(mud::asks_pkg_config("find_package(ZLIB)"));
}

TEST_CASE("modules: the text of a .pc file") {
  mud::ModuleUse use;
  use.defines = "-DTERN_STATIC";
  use.includes = "-isystem /s/tern-1/include -isystem /s/gull-1/include -isystem /s/tern-1/include";
  use.link_libraries =
      "/s/tern-1/lib/libtern.a /s/gull-1/lib/libGull.a /usr/lib/libm.so -framework Cocoa -ldl";
  CHECK(mud::module_text("tern", "1.3.18", "/s/tern-1", use) ==
        "# Written by mud: `tern` installs no .pc file.\nprefix=/s/tern-1\nlibdir=${prefix}/lib\n"
        "includedir=${prefix}/include\n\nName: tern\nDescription: tern of mud's store\n"
        "Version: 1.3.18\nCflags: -I/s/tern-1/include -I/s/gull-1/include -DTERN_STATIC\n"
        "Libs: -L/s/tern-1/lib -L/s/gull-1/lib -ltern -lGull -lm -framework Cocoa -ldl\n");
  CHECK(mud::module_text("tern", "", "/s/tern-1", {}).find("Version: 0\n") != std::string::npos);
#ifdef _WIN32
  // As CMake gives them to cl and link; never with the backslashes, which FindPkgConfig takes for
  // escapes.
  use = {};
  use.includes = "-external:IC$:\\s\\tern-1\\include";
  use.link_path = "-LIBPATH:C$:\\s\\gull-1\\lib";
  use.link_libraries = "C$:\\s\\tern-1\\lib\\tern.lib gull.lib";
  const std::string text = mud::module_text("tern", "1", "C:\\s\\tern-1", use);
  CHECK(text.find("Cflags: -IC:/s/tern-1/include\n") != std::string::npos);
  CHECK(text.find("Libs: -LC:/s/gull-1/lib -LC:/s/tern-1/lib -ltern -lgull\n") !=
        std::string::npos);
#endif
}

#include "doctest/doctest.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"

namespace fs = std::filesystem;
using mud::Compiler;
using mud::Tools;
using mud::internal::CacheEntry;
using mud::internal::parse_cmake_cache;
using mud::internal::seed_cache_code;
using mud::internal::seed_key_json;

namespace {

// Stand-in executables in a temporary folder, and the inputs of a seed key made from them.
struct Inputs {
  test::TempDir dir;
  Tools tools;
  Compiler compiler;
  std::string toolchain = "set(CMAKE_C_COMPILER \"cc\")\n";
  std::map<std::string, std::string> environment = {{"PATH", "/usr/bin:/bin"}};

  Inputs() {
    for (const char* name : {"cmake", "ninja", "cc", "c++", "other-cc"}) {
      test::put(dir.path / name, std::string("binary of ") + name);
    }
    tools.cmake = dir.path / "cmake";
    tools.ninja = dir.path / "ninja";
    tools.cmake_version = "4.5.1";
    compiler.cc = dir.path / "cc";
    compiler.cxx = dir.path / "c++";
    compiler.id = "Clang";
    compiler.version = "21.0.0";
    compiler.c_id = "Clang";
    compiler.c_version = "21.0.0";
    compiler.frontend = "gnu";
    compiler.c_frontend = "gnu";
    compiler.stdlib = "libc++";
  }

  std::string key() const { return seed_key_json(tools, compiler, toolchain, environment); }
};

void touch_later(const fs::path& path) {
  fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(10));
}

} // namespace

// A seed is found only by its key, and the full key is compared when it is read: each thing
// detection depends on must change the key, or a seed made for another one would be used.
TEST_CASE("seed key: every input changes it") {
  const Inputs base;
  CHECK(base.key() == base.key());

  SUBCASE("another C compiler") {
    Inputs changed;
    const std::string before = changed.key();
    changed.compiler.cc = changed.dir.path / "other-cc";
    CHECK(changed.key() != before);
  }
  SUBCASE("the same compiler paths, replaced by another binary") {
    Inputs changed;
    const std::string before = changed.key();
    test::put(changed.compiler.cxx, "a newer compiler, longer than the first");
    CHECK(changed.key() != before);
  }
  SUBCASE("the same compiler, newer on disk") {
    Inputs changed;
    const std::string before = changed.key();
    touch_later(changed.compiler.cc);
    CHECK(changed.key() != before);
  }
  SUBCASE("the compiler's identity and version") {
    Inputs changed;
    const std::string before = changed.key();
    changed.compiler.version = "21.0.1";
    CHECK(changed.key() != before);
    changed.compiler.version = "21.0.0";
    changed.compiler.c_id = "GNU";
    CHECK(changed.key() != before);
  }
  SUBCASE("the SDK") {
    Inputs changed;
    const std::string before = changed.key();
    changed.compiler.sysroot = "/sdk/MacOSX27.3.sdk";
    changed.compiler.sdk_version = "27.3";
    CHECK(changed.key() != before);
  }
  SUBCASE("another CMake") {
    Inputs changed;
    const std::string before = changed.key();
    test::put(changed.dir.path / "cmake-2", "binary of cmake");
    changed.tools.cmake = changed.dir.path / "cmake-2";
    CHECK(changed.key() != before);
  }
  SUBCASE("the same CMake path, replaced") {
    Inputs changed;
    const std::string before = changed.key();
    touch_later(changed.tools.cmake);
    CHECK(changed.key() != before);
  }
  SUBCASE("CMake's version") {
    Inputs changed;
    const std::string before = changed.key();
    changed.tools.cmake_version = "4.5.2";
    CHECK(changed.key() != before);
  }
  SUBCASE("Ninja") {
    Inputs changed;
    const std::string before = changed.key();
    touch_later(changed.tools.ninja);
    CHECK(changed.key() != before);
  }
  SUBCASE("the toolchain file's text") {
    Inputs changed;
    const std::string before = changed.key();
    changed.toolchain += "set(CMAKE_C_FLAGS_INIT \"-m32\")\n";
    CHECK(changed.key() != before);
  }
  SUBCASE("the environment") {
    Inputs changed;
    const std::string before = changed.key();
    changed.environment["CFLAGS"] = "-m32";
    CHECK(changed.key() != before);
  }
  SUBCASE("but not the pkg-config folders, which differ between configures") {
    Inputs changed;
    const std::string before = changed.key();
    changed.environment["PKG_CONFIG_LIBDIR"] = "/store/zlib/lib/pkgconfig";
    CHECK(changed.key() == before);
  }
}

TEST_CASE("parse_cmake_cache: entries with their help text") {
  const std::string text = "# This is the CMakeCache file.\n"
                           "\n"
                           "//Path to a program.\n"
                           "CMAKE_AR:FILEPATH=/usr/bin/ar\n"
                           "\n"
                           "//No help, variable specified on the command line.\n"
                           "\"A:B\":STRING=x=y\n"
                           "//A long help text that CMake splits over more than one line\n"
                           "// when it is written.\n"
                           "LONG:BOOL=ON\r\n"
                           "CMAKE_AR-ADVANCED:INTERNAL=1\n";
  const std::vector<CacheEntry> entries = parse_cmake_cache(text);
  REQUIRE(entries.size() == 4);
  CHECK(entries[0].name == "CMAKE_AR");
  CHECK(entries[0].type == "FILEPATH");
  CHECK(entries[0].value == "/usr/bin/ar");
  CHECK(entries[0].help == "Path to a program.");
  CHECK(entries[1].name == "A:B");
  CHECK(entries[1].type == "STRING");
  CHECK(entries[1].value == "x=y");
  CHECK(entries[2].help ==
        "A long help text that CMake splits over more than one line when it is written.");
  CHECK(entries[2].value == "ON");
  CHECK(entries[3].name == "CMAKE_AR-ADVANCED");
  CHECK(entries[3].help.empty());
}

TEST_CASE("seed_cache_code: what detection made, for its language") {
  const std::vector<CacheEntry> detected = {
      {"CMAKE_AR", "FILEPATH", "/usr/bin/ar", "Path to a program."},
      {"CMAKE_AR-ADVANCED", "INTERNAL", "1", ""},
      {"CMAKE_BUILD_TYPE", "STRING", "Debug", "Choose."},
      {"CMAKE_CXX_COMPILER_AR", "FILEPATH", "/usr/bin/gcc-ar", "A wrapper"},
      {"CMAKE_C_COMPILER_AR", "FILEPATH", "/usr/bin/gcc-ar", "A wrapper"},
      {"CMAKE_EXECUTABLE_FORMAT", "INTERNAL", "ELF", "Executable \"file\" format $x"},
  };
  const std::vector<CacheEntry> seeded = {{"CMAKE_BUILD_TYPE", "STRING", "Debug", "Choose."}};
  const std::vector<std::string> languages = {"C", "CXX"};

  const std::string c = seed_cache_code(detected, seeded, "C", languages);
  CHECK(c == "set(CMAKE_AR \"/usr/bin/ar\" CACHE FILEPATH \"Path to a program.\")\n"
             "set_property(CACHE CMAKE_AR PROPERTY ADVANCED 1)\n"
             "set(CMAKE_C_COMPILER_AR \"/usr/bin/gcc-ar\" CACHE FILEPATH \"A wrapper\")\n"
             "set(CMAKE_EXECUTABLE_FORMAT \"ELF\" CACHE INTERNAL "
             "\"Executable \\\"file\\\" format \\$x\")\n");
  const std::string cxx = seed_cache_code(detected, seeded, "CXX", languages);
  CHECK(cxx.find("CMAKE_CXX_COMPILER_AR") != std::string::npos);
  CHECK(cxx.find("CMAKE_C_COMPILER_AR") == std::string::npos);
  CHECK(cxx.find("CMAKE_AR ") != std::string::npos);
  CHECK(cxx.find("CMAKE_BUILD_TYPE") == std::string::npos);
}

TEST_CASE("seed_configure: only a first configure is seeded") {
  test::TempDir dir;
  Tools tools;
  Compiler compiler;
  mud::Command configure;
  configure.base_env = std::map<std::string, std::string>{{"PATH", "/usr/bin:/bin"}};
  test::put(dir.path / "build" / "CMakeCache.txt", "");
  test::put(dir.path / "toolchain.cmake", "");
  CHECK_FALSE(mud::seed_configure(configure, dir.path / "build", dir.path / "home", tools,
                                  compiler, dir.path / "toolchain.cmake", mud::SeedMaking::make));
  CHECK(configure.args.empty());
  CHECK_FALSE(fs::exists(dir.path / "build" / "CMakeFiles"));
}

TEST_CASE("seed_refused: a refused seed leaves the folder as it was") {
  test::TempDir dir;
  const fs::path build = dir.path / "build";
  const fs::path platform = build / "CMakeFiles" / "4.5.1";
  test::put(platform / "mud-seed.cmake", "# check\n");
  test::put(platform / "CMakeCCompiler.cmake", "seeded\n");
  test::put(build / "CMakeFiles" / "mud-seed-refused.txt", "these variables differ\n");
  test::put(build / "CMakeCache.txt", "");
  test::put(build / "CMakeFiles" / "bin_app.dir" / "main.o", "an object from an earlier build");
  mud::Command configure;
  configure.args = {"-S", "src", "-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1", "-DX=1"};
  CHECK(mud::seed_refused(configure, build));
  CHECK(configure.args == std::vector<std::string>{"-S", "src", "-DX=1"});
  CHECK_FALSE(fs::exists(platform));
  CHECK_FALSE(fs::exists(build / "CMakeCache.txt"));
  CHECK_FALSE(fs::exists(build / "CMakeFiles" / "mud-seed-refused.txt"));
  CHECK(fs::exists(build / "CMakeFiles" / "bin_app.dir" / "main.o"));
}

TEST_CASE("seed_refused: a taken seed keeps the files CMake read, and only those") {
  test::TempDir dir;
  const fs::path build = dir.path / "build";
  const fs::path platform = build / "CMakeFiles" / "4.5.1";
  test::put(platform / "mud-seed.cmake", "# check\n");
  test::put(platform / "mud-seed-loaded.txt", "CMakeCXXCompiler.cmake\n");
  test::put(platform / "CMakeCCompiler.cmake", "seeded\n");
  test::put(platform / "CMakeCXXCompiler.cmake", "seeded\n");
  mud::Command configure;
  configure.args = {"-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1"};
  CHECK_FALSE(mud::seed_refused(configure, build));
  CHECK(configure.args.empty());
  // A later configure that enables C detects it; Ninja configures again when a file CMake read
  // is gone, so the check stays.
  CHECK_FALSE(fs::exists(platform / "CMakeCCompiler.cmake"));
  CHECK(fs::exists(platform / "CMakeCXXCompiler.cmake"));
  CHECK(fs::exists(platform / "mud-seed.cmake"));
}

TEST_CASE("seed_refused: a configure that stopped before any language detects afresh later") {
  test::TempDir dir;
  const fs::path build = dir.path / "build";
  const fs::path platform = build / "CMakeFiles" / "4.5.1";
  test::put(platform / "mud-seed.cmake", "# check\n");
  test::put(platform / "CMakeCCompiler.cmake", "seeded\n");
  mud::Command configure;
  CHECK_FALSE(mud::seed_refused(configure, build));
  CHECK_FALSE(fs::exists(platform));
}

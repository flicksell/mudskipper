// The words of other programs that mud knows: src/util/signs.hpp.
#include "doctest/doctest.h"

#include <ostream>

#include "util/signs.hpp"

namespace signs = mud::signs;

TEST_CASE("signs: a file or a folder that may not be written, in any letters") {
  for (const char* text : {"cp: a: Permission denied", "touch: a: Read-only file system", "Access is denied.",
                           "cannot remove C:\\x: access is denied"}) {
    CAPTURE(text);
    CHECK(signs::says(text, signs::no_permission));
  }
  CHECK_FALSE(signs::says("no such file or directory", signs::no_permission));
}

TEST_CASE("signs: the header that a compiler does not find") {
  CHECK(signs::header_missing_in("a.c:1:10: fatal error: a/b.h: No such file or directory") == "a/b.h");
  CHECK(signs::header_missing_in("a.c:1:10: fatal error: 'a/b.h' file not found") == "a/b.h");
  CHECK(signs::header_missing_in("a.c:1:10: error: 'b.h' file not found with <angled> include; use "
                                 "\"quotes\" instead") == "b.h");
  CHECK(signs::header_missing_in("a.c(1): fatal error C1083: Cannot open include file: 'a/b.h': No such "
                                 "file or directory") == "a/b.h");
  CHECK(signs::header_missing_in("a.c:1:1: error: unknown type name 'x'").empty());
}

TEST_CASE("signs: a name that no header has declared") {
  for (const char* text : {"a.cpp(8): error C2065: 'SIGINT': undeclared identifier",
                           "a.cpp(8): error C3861: 'signal': identifier not found",
                           "a.cpp(8,10): error: use of undeclared identifier 'SIGINT'"}) {
    CAPTURE(text);
    CHECK(signs::says(text, signs::undeclared_name));
  }
  CHECK_FALSE(signs::says("a.cpp(8): error C2143: syntax error", signs::undeclared_name));
}

TEST_CASE("signs: a linker that finds no symbol") {
  for (const char* text : {"a.cpp:(.text+0x5): undefined reference to `f()'", "ld.lld: error: undefined symbol: f",
                           "Undefined symbols for architecture arm64:",
                           "a.obj : error LNK2019: unresolved external symbol f referenced in function main"}) {
    CAPTURE(text);
    CHECK(signs::says(text, signs::undefined_symbol));
  }
}

TEST_CASE("signs: an error of CMake's about a target that is not there, as CMake breaks its lines") {
  CHECK(signs::says_absent_target("CMake Error at CMakeLists.txt:5 (target_link_libraries):\n"
                                  "  Target \"app\" links to:\n\n    fmt::fmt\n\n"
                                  "  but the target was not found.  Possible reasons include:\n"));
  CHECK(signs::says_absent_target("CMake Error at CMakeLists.txt:5 (target_link_libraries):\n"
                                  "  Target \"app\" links to target \"fmt::fmt\" but the target was not\n"
                                  "  found.\n"));
  CHECK(signs::says_absent_target("-- The C compiler\nCMake Error at CMakeLists.txt:5 (target_compile_options):\n"
                                  "  Cannot specify compile options for target \"fmt::fmt\" which is not\n"
                                  "  built by this project.\n"));
  CHECK(signs::says_absent_target("CMake Error at CMakeLists.txt:5 (add_custom_target):\n"
                                  "  Error evaluating generator expression:\n\n    $<TARGET_FILE:fmt::fmt>\n\n"
                                  "  No target \"fmt::fmt\"\n"));
  CHECK_FALSE(signs::says_absent_target("CMake Error at CMakeLists.txt:5 (message):\n  Target \"app\" is old\n"));
  CHECK_FALSE(signs::says_absent_target(""));
}

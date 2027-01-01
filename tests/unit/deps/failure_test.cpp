#include "doctest/doctest.h"

#include <optional>
#include <string>
#include <vector>

#include "deps/failure.hpp"
#include "util/fs.hpp"

using mud::disk_full;
using mud::deps::missing_modules;
using mud::deps::unfetched_submodule;

namespace {

const std::vector<std::string> folders = {"glm", "third_party/foo", "third_party/foo/deep"};

std::optional<std::string> points_at(const std::string& output) {
  return unfetched_submodule(output, folders, {"/h/src/lib-1", "C:/h/src/lib-1"});
}

// What Ninja prints for a compile that failed with `message`.
std::string failed_compile(const std::string& message) {
  return "[1/3] Building C object CMakeFiles/a.dir/b.c.o\n"
         "[2/3] Building C object CMakeFiles/a.dir/a.c.o\n"
         "FAILED: [code=1] CMakeFiles/a.dir/a.c.o \n"
         "/usr/bin/cc -DX=1 -I/h/src/lib-1/third_party/foo/include -c /h/src/lib-1/a.c\n" +
         message + "ninja: build stopped: subcommand failed.\n";
}

} // namespace

TEST_CASE("a full disk is told from the output of any step") {
  CHECK(disk_full("fatal error: error writing to /tmp/a.s: No space left on device\n"));
  CHECK(disk_full("There is not enough space on the disk.\n"));
  CHECK(disk_full("LINK : fatal error LNK1180: insufficient disk space to complete link\n"));
  CHECK_FALSE(disk_full("error: no space for x\n"));
}

TEST_CASE("a failure that names a submodule that was not fetched points at it") {
  CHECK(points_at("CMake Error at CMakeLists.txt:3 (add_subdirectory):\n  The source directory\n\n"
                  "    /h/src/lib-1/third_party/foo\n\n  does not contain a CMakeLists.txt file.\n") ==
        "third_party/foo");
  CHECK(points_at("CMake Error at CMakeLists.txt:3 (add_library):\n  Cannot find source file:\n\n"
                  "    third_party/foo/foo.c\n") == "third_party/foo");
  CHECK(points_at("CMake Error at CMakeLists.txt:3 (include):\n  include could not find requested "
                  "file:\n\n    C:\\h\\src\\lib-1\\glm\\x.cmake\n") == "glm");
  CHECK(points_at("ninja: error: '../third_party/foo/foo.c', needed by 'x', missing and no known "
                  "rule to make it\n") == "third_party/foo");
  CHECK(points_at("cp: third_party/foo: No such file or directory\n") == "third_party/foo");
  CHECK(points_at(failed_compile("/h/src/lib-1/a.c:1:10: fatal error: 'glm/glm.hpp' file not "
                                 "found\n")) == "glm");
}

TEST_CASE("a missing header points at a submodule the command searches") {
  CHECK(points_at(failed_compile("a.c:1:10: fatal error: foo.h: No such file or directory\n")) ==
        "third_party/foo");
  CHECK(points_at("cl /nologo /IC:\\h\\src\\lib-1\\third_party\\foo a.c\n"
                  "a.c(1): fatal error C1083: Cannot open include file: 'foo.h': No such file or "
                  "directory\n") == "third_party/foo");
  CHECK(points_at("cc -Ithird_party/foo -c a.c\na.c:1:10: fatal error: 'foo.h' file not found\n") ==
        "third_party/foo");
  CHECK(points_at("cc -Ithird_party/foo -c a.c\na.c:1:10: error: 'foo.h' file not found with <angled> "
                  "include; use \"quotes\" instead\n") == "third_party/foo");
}

TEST_CASE("a message about submodules points at one that is not known") {
  CHECK(points_at("CMake Error at CMakeLists.txt:3 (message):\n  The submodules were not "
                  "downloaded.\n") == "");
}

TEST_CASE("a failure that has nothing to do with submodules points at none") {
  // The include folder is on the command line of every compile.
  CHECK_FALSE(points_at(failed_compile("a.cpp:5:8: error: 'chrono' is not a member of 'std'\n")));
  CHECK_FALSE(points_at(failed_compile("a.cpp:1:10: fatal error: chrono: No such file or "
                                       "directory\n")));
  CHECK_FALSE(points_at(failed_compile("error writing to a.s: No space left on device\n")));
  // What the configure said before it failed for another reason.
  CHECK_FALSE(points_at("-- third_party/foo is not there: the submodule is optional\n"
                        "CMake Error at CMakeLists.txt:9 (message):\n  OPENSSL_USE_STATIC_LIBS is "
                        "not set\nCall Stack (most recent call first):\n  third_party/foo.cmake:3\n"));
  CHECK_FALSE(points_at("$ cmake -S /h/src/lib-1/third_party/foo\nerror: no\n"));
  // A folder of a similar name, one elsewhere, and a word that is no path.
  CHECK_FALSE(points_at("cp: third_party/foobar/x: No such file or directory\n"));
  CHECK_FALSE(points_at("cp: /usr/third_party/foo/x: No such file or directory\n"));
  CHECK_FALSE(points_at("could not find glm\n"));
  CHECK_FALSE(unfetched_submodule("git submodule update failed\n", {}, {}));
}

TEST_CASE("a program for another system that was started here") {
  using mud::deps::foreign_program;
  CHECK(foreign_program("/bin/sh: 1: ./tc-writer: Exec format error\n", ""));
  CHECK(foreign_program("/bin/sh: ./protoc: cannot execute binary file\n", ""));
  CHECK(foreign_program("/bin/sh: ./moc: Bad CPU type in executable\n", ""));
  CHECK_FALSE(foreign_program("/bin/sh: ./moc: No such file or directory\n", ""));
  // CMake's bare name for a program of the build, and a tool that the machine lacks.
  const std::string ninja = "# Object build statements for EXECUTABLE target tc-writer\n";
  CHECK(foreign_program("[3/5] a\n/bin/sh: 1: tc-writer: not found\nninja: stopped\n", ninja));
  CHECK(foreign_program("/bin/sh: tc-writer: command not found\n", ninja));
  CHECK(mud::deps::absent_program("[3/5] a\n/bin/sh: 1: other: not found\n", "") == "other");
  CHECK(mud::deps::absent_program("'other' is not recognized as an internal or external command,\r\n", "") == "other");
  const char* no_rule = "ninja: error: 'sub/moc', needed by 'a.cpp', missing and no known rule to make it\n";
  CHECK(mud::deps::absent_program(no_rule, "  COMMAND = cd /b && moc a.cpp\n") == "moc");
  CHECK(mud::deps::absent_program(no_rule, "  COMMAND = cd /b && touch sub/moc\n").empty());
  CHECK(mud::deps::absent_program("a.cpp:1: error: x\n", "").empty());
  CHECK_FALSE(foreign_program("/bin/sh: 1: perl: not found\n", ninja));
  CHECK(foreign_program("'tc-writer' is not recognized as an internal or external command,\r\n", ninja));
  CHECK_FALSE(foreign_program("'perl' is not recognized as an internal or external command,\r\n", ninja));
  CHECK_FALSE(foreign_program("/bin/sh: 1: writer: not found\n", ninja));
}

TEST_CASE("the pkg-config modules a configure stopped for") {
  CHECK(missing_modules("-- Checking for module 'zlib'\n"
                        "CMake Error at FindPkgConfig.cmake:1250 (message):\n"
                        "  The following required packages were not found:\n\n"
                        "   - zlib>=1.2\n   - libpng\n\n"
                        "Call Stack (most recent call first):\n   - no module\n") ==
        std::vector<std::string>{"zlib", "libpng"});
  CHECK(missing_modules("   - zlib\n").empty());
}

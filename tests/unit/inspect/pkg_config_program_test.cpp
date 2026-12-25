#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"

namespace fs = std::filesystem;

namespace {

// Two folders: `first` holds foo (which needs bar, and baz privately) and an old bar that the
// second folder's newer bar does not replace.
struct Folders {
  test::TempDir temp;
  fs::path first = temp.path / "first";
  fs::path second = temp.path / "second";

  Folders() {
    test::put(first / "foo.pc", "prefix=/s/foo\n"
                                "libdir=${prefix}/lib\n"
                                "Name: Foo\n"
                                "Version: 1.2.10\n"
                                "Requires: bar >= 1\n"
                                "Requires.private: baz\n"
                                "Cflags: -I${prefix}/include -DFOO\n"
                                "Libs: -L${libdir} -lfoo\n"
                                "Libs.private: -lm -framework CoreFoundation\n");
    test::put(first / "bar.pc", "Name: Bar\nVersion: 2.0\nCflags: -I/s/bar/include\n"
                                "Libs: -L/s/bar/lib -lbar\n");
    test::put(second / "bar.pc", "Name: Bar\nVersion: 3.0\nLibs: -lnewbar\n");
    test::put(second / "baz.pc", "Name: Baz\nVersion: 0.1\nCflags: -I\"/s/baz dir/include\"\n"
                                 "Libs: -lbaz\n");
    test::put(second / "broken.pc", "Name: Broken\nVersion: 1\nRequires: missing\n");
  }

  mud::PkgConfigOutput run(const std::vector<std::string>& args) const {
    return mud::pkg_config_program(args, {first, second});
  }
};

} // namespace

TEST_CASE("mud's pkg-config answers what FindPkgConfig asks") {
  const Folders f;
  CHECK(f.run({"--version"}).out == "0.29.2\n");

  const auto version = f.run({"--print-errors", "--short-errors", "--modversion", "foo"});
  CHECK(version.exit_code == 0);
  CHECK(version.out == "1.2.10\n");

  // Compile flags follow private requirements too; the first folder's bar wins.
  CHECK(f.run({"--cflags-only-I", "foo"}).out ==
        "-I/s/foo/include -I/s/baz\\ dir/include -I/s/bar/include \n");
  CHECK(f.run({"--cflags-only-other", "foo"}).out == "-DFOO \n");
  CHECK(f.run({"--libs", "foo"}).out == "-L/s/foo/lib -L/s/bar/lib -lfoo -lbar \n");
  CHECK(f.run({"--static", "--libs", "foo"}).out ==
        "-L/s/foo/lib -L/s/bar/lib -lfoo -lm -framework CoreFoundation -lbaz -lbar \n");
  CHECK(f.run({"--libs-only-l", "--static", "foo"}).out == "-lfoo -lm -lbaz -lbar \n");
  CHECK(f.run({"--variable=libdir", "foo"}).out == "/s/foo/lib\n");
  CHECK(f.run({"--variable", "pcfiledir", "foo"}).out == f.first.generic_string() + "\n");
  CHECK(f.run({"--define-variable=prefix=/x", "--variable=libdir", "foo"}).out == "/x/lib\n");
}

TEST_CASE("mud's pkg-config checks versions as pkg-config does") {
  const Folders f;
  CHECK(f.run({"--exists", "foo >= 1.2.9"}).exit_code == 0);
  CHECK(f.run({"--exists", "foo", ">=", "1.10"}).exit_code == 1);
  CHECK(f.run({"--exists", "foo>1.2.9,bar"}).exit_code == 0);
  CHECK(f.run({"--exists", "foo = 1.2.10"}).exit_code == 0);
  CHECK(f.run({"--atleast-version=1.2", "foo"}).exit_code == 0);
  CHECK(f.run({"--max-version=1.2", "foo"}).exit_code == 1);
  CHECK(f.run({"--exists", "foo >="}).exit_code == 1);
  const auto wrong = f.run({"--print-errors", "--modversion", "foo < 1"});
  CHECK(wrong.exit_code == 1);
  CHECK(wrong.err == "Requested 'foo < 1' but version of Foo is 1.2.10\n");
}

TEST_CASE("mud's pkg-config keeps linker flags at the libraries they are for") {
  const Folders f;
  test::put(f.first / "whole.pc", "Name: Whole\nVersion: 1\nRequires: whole-too\n"
                                  "Libs: -L/w -Wl,--whole-archive -lreg -Wl,--no-whole-archive "
                                  "-lx -lreg -lm\n");
  test::put(f.first / "whole-too.pc", "Name: Too\nVersion: 1\n"
                                      "Libs: -Wl,--whole-archive -ltoo -Wl,--no-whole-archive "
                                      "-L/t -lm -lt -lm\n");
  CHECK(f.run({"--libs", "whole"}).out ==
        "-L/w -L/t -Wl,--whole-archive -lreg -Wl,--no-whole-archive -lx -lreg -lm "
        "-Wl,--whole-archive -ltoo -Wl,--no-whole-archive -lt -lm \n");
  CHECK(f.run({"--libs-only-l", "whole"}).out == "-lx -lreg -ltoo -lt -lm \n");
  CHECK(f.run({"--libs-only-other", "whole"}).out ==
        "-Wl,--whole-archive -Wl,--no-whole-archive -Wl,--whole-archive -Wl,--no-whole-archive \n");
}

TEST_CASE("mud's pkg-config does not find a module whose requirements have another version") {
  const Folders f;
  const auto module = [&](const std::string& name, const std::string& fields) {
    test::put(f.first / (name + ".pc"), "Name: " + name + "\nVersion: 1\n" + fields);
  };
  module("newer", "Requires: foo >= 1.2, bar >= 99\n");
  const auto newer = f.run({"--print-errors", "--exists", "newer"});
  CHECK(newer.exit_code == 1);
  CHECK(newer.err == "Package 'newer' requires 'bar >= 99' but version of bar is 2.0\n");
  module("newer-private", "Requires.private: bar >= 99\n");
  CHECK(f.run({"--libs", "newer-private"}).exit_code == 1);
  module("through", "Requires: newer\n");
  CHECK(f.run({"--exists", "through"}).exit_code == 1);
  module("met", "Requires: foo >= 1.2, bar < 3 bar != 1\n");
  CHECK(f.run({"--exists", "met"}).exit_code == 0);
  CHECK(f.run({"--print-requires", "met"}).out == "foo >= 1.2\nbar < 3\nbar != 1\n");

  // A conflict is with what the module itself requires, however far down.
  module("conflicts", "Requires: foo\nConflicts: bar < 9\n");
  const auto conflicts = f.run({"--print-errors", "--exists", "conflicts"});
  CHECK(conflicts.exit_code == 1);
  CHECK(conflicts.err ==
        "Version 2.0 of bar creates a conflict.\n(bar < 9 conflicts with conflicts 1)\n");
  module("old-conflict", "Requires: foo\nConflicts: bar < 2, nothing\n");
  CHECK(f.run({"--exists", "old-conflict"}).exit_code == 0);
  module("any-version", "Requires: bar\nConflicts: bar\n");
  CHECK(f.run({"--exists", "any-version"}).exit_code == 1);
}

TEST_CASE("mud's pkg-config finds nothing outside its folders") {
  const Folders f;
  const auto missing = f.run({"--print-errors", "--short-errors", "--modversion", "zlib"});
  CHECK(missing.exit_code == 1);
  CHECK(missing.out.empty());
  CHECK(missing.err == "Package 'zlib' was not found: mud's pkg-config sees only the .pc files "
                       "of this build's dependencies\n");
  // --exists is silent unless asked; a missing requirement fails the module that needs it.
  CHECK(f.run({"--exists", "zlib"}).err.empty());
  CHECK(f.run({"--exists", "broken"}).exit_code == 1);
  CHECK(f.run({"--silence-errors", "--libs", "zlib"}).err.empty());
  CHECK(mud::pkg_config_program({"--exists", "foo"}, {}).exit_code == 1);
  CHECK(f.run({"--list-all"}).out == "bar Bar\nfoo Foo\nbaz Baz\nbroken Broken\n");
  CHECK(f.run({"--bogus", "foo"}).exit_code == 1);
}

// The machine's .pc files of the platform's packages, on Linux.
TEST_CASE("mud's pkg-config leaves out the folders searched anyway, unless told to keep them") {
  test::TempDir temp;
  test::put(temp.path / "sys.pc",
            "Name: Sys\nVersion: 1\n"
            "Cflags: -I/usr/include -I/usr/include/x86_64-linux-gnu/ -I/usr/include/sys -DSYS\n"
            "Libs: -L/usr/lib/x86_64-linux-gnu -L/lib64 -L/usr/lib/sys -L/s/a-linux-b -lsys\n");
  const auto run = [&](const std::vector<std::string>& args, mud::PkgConfigSystemFlags system) {
    return mud::pkg_config_program(args, {temp.path}, system).out;
  };
  CHECK(run({"--cflags", "sys"}, {}) == "-I/usr/include/sys -DSYS \n");
  CHECK(run({"--libs", "sys"}, {}) == "-L/usr/lib/sys -L/s/a-linux-b -lsys \n");
  CHECK(run({"--cflags-only-I", "sys"}, {true, false}) ==
        "-I/usr/include -I/usr/include/x86_64-linux-gnu/ -I/usr/include/sys \n");
  CHECK(run({"--keep-system-libs", "--libs-only-L", "sys"}, {}) ==
        "-L/usr/lib/x86_64-linux-gnu -L/lib64 -L/usr/lib/sys -L/s/a-linux-b \n");
}

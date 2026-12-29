#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"

using Strings = std::vector<std::string>;

TEST_CASE("parse_pkgconfig expands variables in order, with predefined ones") {
  const auto pc = mud::parse_pkgconfig("# a comment\n"
                                       "prefix=/opt/x\n"
                                       "exec_prefix=${prefix}\n"
                                       "libdir=${exec_prefix}/lib # trailing comment\n"
                                       "includedir=${pcfiledir}/../../include\n"
                                       "\n"
                                       "Name: x\n"
                                       "Version: 1.2.3\n"
                                       "Libs: -L${libdir} -lx\n"
                                       "Cflags: -I${includedir} -DPRICE=$$5\n",
                                       {{"pcfiledir", "/opt/x/lib/pkgconfig"}});
  REQUIRE(pc);
  CHECK(pc->variables.at("libdir") == "/opt/x/lib");
  CHECK(pc->name == "x");
  CHECK(pc->version == "1.2.3");
  CHECK(pc->libs == Strings{"-L/opt/x/lib", "-lx"});
  CHECK(pc->cflags == Strings{"-I/opt/x/lib/pkgconfig/../../include", "-DPRICE=$5"});
}

TEST_CASE("parse_pkgconfig fails on a variable that is not defined") {
  const auto pc = mud::parse_pkgconfig("Libs: -L${libdir}\n");
  REQUIRE_FALSE(pc);
  CHECK(pc.error().message.find("libdir") != std::string::npos);
}

TEST_CASE("parse_pkgconfig splits arguments as a shell does") {
  const auto pc = mud::parse_pkgconfig("dir=\"/a b/include\"\n"
                                       "Cflags: -I${dir} '-DNAME=\"x y\"' -DA\\ B \"-DQ=\\\"q\\\"\"\n"
                                       "Libs: -L/lib \\\n"
                                       "  -lz\n");
  REQUIRE(pc);
  CHECK(pc->cflags == Strings{"-I/a b/include", "-DNAME=\"x y\"", "-DA B", "-DQ=\"q\""});
  CHECK(pc->libs == Strings{"-L/lib", "-lz"});

  CHECK_FALSE(mud::parse_pkgconfig("Cflags: -I'/unclosed\n"));
}

TEST_CASE("parse_pkgconfig keeps a path with a space whole when it is there") {
  test::TempDir temp;
  const std::string prefix = (temp.path / "my home").generic_string();
  test::put(temp.path / "my home" / "lib" / "libx.a", "");
  const auto pc = mud::parse_pkgconfig("prefix=" + prefix +
                                       "\nLibs: -L${prefix}/lib -lx ${prefix}/lib/libx.a -lm\n"
                                       "Cflags: -I${prefix}/none\n");
  REQUIRE(pc);
  CHECK(pc->libs == Strings{"-L" + prefix + "/lib", "-lx", prefix + "/lib/libx.a", "-lm"});
  CHECK(pc->cflags.size() == 2);

  // Beside a folder of the name up to the blank.
  std::filesystem::create_directories(temp.path / "my" / "lib");
  const auto beside = mud::parse_pkgconfig("prefix=" + prefix +
                                           "\nLibs: -L${prefix}/lib -lx\nCflags: -I${prefix}\n");
  REQUIRE(beside);
  CHECK(beside->libs == Strings{"-L" + prefix + "/lib", "-lx"});
  CHECK(beside->cflags == Strings{"-I" + prefix});
}

TEST_CASE("parse_pkgconfig reads Requires and Conflicts with their version constraints") {
  const auto pc = mud::parse_pkgconfig("Requires: zlib >= 1.2, libpng16,glib-2.0>2.0 foo = 3\n"
                                       "Requires.private: libbrotlicommon >= 1.1.0 bar!=2\n"
                                       "Conflicts: old < 3, other\n");
  REQUIRE(pc);
  using Modules = std::vector<mud::PkgConfigModule>;
  CHECK(pc->requires_public == Modules{{"zlib", ">=", "1.2"},
                                       {"libpng16", "", ""},
                                       {"glib-2.0", ">", "2.0"},
                                       {"foo", "=", "3"}});
  CHECK(pc->requires_private == Modules{{"libbrotlicommon", ">=", "1.1.0"}, {"bar", "!=", "2"}});
  CHECK(pc->conflicts == Modules{{"old", "<", "3"}, {"other", "", ""}});
}

TEST_CASE("parse_pkgconfig keeps Libs.private apart from Libs") {
  const auto pc = mud::parse_pkgconfig("Libs: -lfoo\n"
                                       "Libs.private: -lm -pthread -framework CoreFoundation\n"
                                       "Description: Libs: not a field here\n");
  REQUIRE(pc);
  CHECK(pc->libs == Strings{"-lfoo"});
  CHECK(pc->libs_private == Strings{"-lm", "-pthread", "-framework", "CoreFoundation"});
}

TEST_CASE("parse_pkgconfig adds Cflags.private, which a static library's users need") {
  const auto pc = mud::parse_pkgconfig("Cflags: -Iinc\nCflags.private: -DXML_STATIC\n");
  REQUIRE(pc.has_value());
  CHECK(pc->cflags == std::vector<std::string>{"-Iinc", "-DXML_STATIC"});
}

TEST_CASE("use_installed_names finds the .lib file a -l means") {
  test::TempDir temp;
  const std::string dir = (temp.path / "lib").generic_string();
  const auto named = [&](const std::string& library, const std::vector<std::string>& files) {
    std::filesystem::remove_all(temp.path / "lib");
    for (const std::string& file : files) {
      test::put(temp.path / "lib" / file, "");
    }
    mud::PkgConfigFile pc;
    pc.libs = {"-L" + dir, "-l" + library};
    mud::use_installed_names(pc);
    return pc.libs.back();
  };
  CHECK(named("z", {"libzsd.lib"}) == "-llibzsd");
  CHECK(named("tidy", {"tidy_staticd.lib"}) == "-ltidy_staticd");
  CHECK(named("pcre2-8", {"pcre2-8-static.lib", "pcre2-posix-static.lib"}) == "-lpcre2-8-static");
  CHECK(named("foo", {"libfoo.lib"}) == "-llibfoo");
  // The name as it is, another library's, one of two, and where the files are not Visual C++'s.
  CHECK(named("foo", {"foo.lib", "food.lib"}) == "-lfoo");
  CHECK(named("foo", {"foobar.lib"}) == "-lfoo");
  CHECK(named("foo", {"foos.lib", "food.lib"}) == "-lfoo");
  CHECK(named("foo", {"libfoo.a", "libfoos.lib"}) == "-lfoo");
}

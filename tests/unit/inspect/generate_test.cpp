// Packages mud writes for entries whose install defines no target: what a `.pc` file or the
// entry's files may put into them. Rules: docs/contracts/interception.md, "Target discovery".
#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"
#include "store/store.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

std::string config_of(const fs::path& prefix, const std::string& find) {
  return test::get(prefix / "lib/cmake/mud-generated" / (find + "Config.cmake"));
}

// Configures a project that includes the generated config file; returns the configure's exit
// code. The project runs in `work`.
int load_config(const fs::path& work, const fs::path& config) {
  test::put(work / "src/CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.28)\nproject(load NONE)\ninclude(\"" +
                config.generic_string() + "\")\n");
  mud::Command command;
  command.program = MUD_TEST_CMAKE;
  command.args = {"-S", (work / "src").string(), "-B", (work / "build").string()};
  command.cwd = work;
  const auto ran = mud::capture(command);
  REQUIRE(ran.has_value());
  return ran->exit_code;
}

} // namespace

// Windows: a file name cannot hold a newline there.
TEST_CASE("generate_package leaves out a .pc file whose name is not a valid name" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  const std::string pc = "Name: x\nVersion: 1\nCflags: -DX=1\n";
  test::put(prefix / "include/x.h", "// x\n");
  test::put(prefix / "lib/pkgconfig/good.pc", pc);
  const std::string evil = "x)\nexecute_process(COMMAND touch PWNED)\n#.pc";
  test::put(prefix / "lib/pkgconfig" / evil, pc);

  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("pkg", prefix, {}, {}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  CHECK(made->files == std::vector<std::string>{"lib/pkgconfig/good.pc"});
  REQUIRE(skipped.size() == 1);
  CHECK(skipped[0].path == "lib/pkgconfig/x)?execute_process(COMMAND touch PWNED)?#.pc");

  const std::string config = config_of(prefix, "pkg");
  CHECK_FALSE(contains(config, "PWNED"));
  CHECK(contains(config, "add_library(\"pkg::good\" INTERFACE IMPORTED)"));
  // No installed text reaches a comment.
  CHECK_FALSE(contains(config, "good.pc"));

  CHECK(load_config(temp.path / "load", prefix / "lib/cmake/mud-generated/pkgConfig.cmake") == 0);
  CHECK_FALSE(fs::exists(temp.path / "load/build/PWNED"));
}

TEST_CASE("generate_package keeps a .pc value one item, refuses generator expressions and keeps "
          "relative folders inside the entry") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  fs::create_directories(prefix / "include/sub");
  fs::create_directories(temp.path / "outside");
  test::put(prefix / "lib/pkgconfig/v.pc",
            "Name: v\nVersion: 1\n"
            "Cflags: '-DA=1;B' -DC=$<1:x> -Iinclude/sub -I../../outside\n");

  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("v", prefix, {}, {}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  const std::string config = config_of(prefix, "v");
  CHECK(contains(config, "INTERFACE_COMPILE_DEFINITIONS \"A=1\\;B\""));
  CHECK_FALSE(contains(config, "$<"));
  CHECK(contains(config, "INTERFACE_INCLUDE_DIRECTORIES \"${_mud_prefix}/include/sub\""));
  CHECK_FALSE(contains(config, "outside"));
  REQUIRE(skipped.size() == 2);
  CHECK(skipped[0].path == "lib/pkgconfig/v.pc");
  CHECK(contains(skipped[0].reason, "generator expression"));
  CHECK(contains(skipped[1].reason, "leaves the entry"));
}

TEST_CASE("generate_package refuses a path from the machine that a .pc file assembles") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  const fs::path machine = temp.path / "machine";
  test::put(machine / "lib/libssl.a", "!<arch>\n");
  fs::create_directories(machine / "include");
  fs::create_directories(prefix / "include");
  const fs::path dep_prefix = temp.path / "dep";
  test::put(dep_prefix / "lib/libdep.a", "!<arch>\n");

  mud::Roots roots;
  roots.platform = {temp.path / "sdk"};
  std::vector<mud::SkippedFile> skipped;

  SUBCASE("a library path made of variables") {
    test::put(prefix / "lib/pkgconfig/s.pc", "root=" + machine.generic_string() +
                                                 "\nlibdir=${root}/lib\nName: s\nVersion: 1\n"
                                                 "Libs: ${libdir}/libssl.a\n");
    const auto made = mud::generate_package("s", prefix, {}, {}, roots, skipped);
    REQUIRE_FALSE(made.has_value());
    CHECK(contains(made.error().message, "libssl.a"));
  }
  SUBCASE("an -isystem folder") {
    test::put(prefix / "lib/pkgconfig/s.pc", "Name: s\nVersion: 1\nCflags: -isystem" +
                                                 (machine / "include").generic_string() + "\n");
    const auto made = mud::generate_package("s", prefix, {}, {}, roots, skipped);
    REQUIRE_FALSE(made.has_value());
    CHECK(contains(made.error().message, "machine/include"));
  }
  SUBCASE("a library of what the entry was built against is accepted") {
    test::put(prefix / "lib/pkgconfig/s.pc", "Name: s\nVersion: 1\nLibs: " +
                                                 (dep_prefix / "lib/libdep.a").generic_string() +
                                                 "\n");
    mud::BuiltAgainst dep{"dep", dep_prefix, {}};
    const auto made = mud::generate_package("s", prefix, {}, {dep}, roots, skipped);
    REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
    CHECK(contains(config_of(prefix, "s"), "libdep.a"));
  }
}

TEST_CASE("generate_package links what a package of headers was built against") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  test::put(prefix / "include/h.hpp", "#pragma once\n");

  mud::BuiltAgainst dep;
  dep.name = "base";
  dep.prefix = temp.path / "base";
  dep.meta.default_targets = {"Base::base"};
  dep.meta.packages = {
      mud::ExportedPackage{"Base", false, "lib/cmake/Base", {{"Base::base", "STATIC_LIBRARY", ""}}}};
  mud::BuiltAgainst none;
  none.name = "none";
  none.prefix = temp.path / "none";

  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("h", prefix, {}, {dep, none}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  CHECK(made->from == "headers");
  const std::string config = config_of(prefix, "h");
  CHECK(contains(config, "find_dependency(\"Base\")"));
  CHECK(contains(config, "INTERFACE_LINK_LIBRARIES \"Base::base\""));
  // A package of mud's that find_dependency() loads sets and unsets _mud_prefix in this scope.
  CHECK(config.find("find_dependency(") < config.find("get_filename_component(_mud_prefix"));
}

TEST_CASE("generate_package names a system library as Visual C++'s linker takes it") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  test::put(prefix / "include/e.h", "// e\n");
  test::put(prefix / "lib/e_staticd.lib", "!<arch>\n");
  test::put(prefix / "lib/pkgconfig/e.pc", "Name: e\nVersion: 1\nLibs: -L" +
                                               (prefix / "lib").generic_string() +
                                               " -le -lopengl32 -lm\n");
  test::put(temp.path / "sdk/opengl32.lib", "!<arch>\n");
  mud::Roots roots;
  roots.linker_dirs = {temp.path / "sdk"};
  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("e", prefix, {}, {}, roots, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  const std::string config = config_of(prefix, "e");
  CHECK(contains(config, "IMPORTED_LOCATION \"${_mud_prefix}/lib/e_staticd.lib\""));
  CHECK(contains(config, "INTERFACE_LINK_LIBRARIES \"opengl32.lib;-lm\""));
}

TEST_CASE("generate_package keeps libraries between the linker options a .pc file gives them") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  for (const char* name : {"reg", "a", "b", "x"}) {
    test::put(prefix / ("lib/lib" + std::string(name) + ".a"), "!<arch>\n");
  }
  const std::string head = "Name: v\nVersion: 1\nLibs: -L${pcfiledir}/.. ";
  test::put(prefix / "lib/pkgconfig/whole.pc",
            head + "-Wl,--whole-archive -lreg -pthread -Wl,--no-whole-archive -lx -lm\n");
  test::put(prefix / "lib/pkgconfig/group.pc",
            head + "-lx -Xlinker --start-group -la -lb -lgone -Xlinker --end-group\n");
  test::put(prefix / "lib/pkgconfig/one.pc",
            head + "-Wl,--whole-archive,-lreg,--no-whole-archive\n");
  test::put(prefix / "lib/pkgconfig/plain.pc", head + "-Wl,--as-needed -la -lb\n");

  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("v", prefix, {}, {}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  CHECK(skipped.empty());
  const std::string config = config_of(prefix, "v");
  CHECK(contains(config, "add_library(\"v::whole\" INTERFACE IMPORTED)"));
  CHECK(contains(config, "INTERFACE_LINK_LIBRARIES \"-Wl,--whole-archive,${_mud_prefix}/lib/libreg.a,"
                         "--no-whole-archive;${_mud_prefix}/lib/libx.a;-lm\""));
  CHECK(contains(config, "INTERFACE_LINK_OPTIONS \"-pthread\""));
  CHECK(contains(config, "INTERFACE_LINK_LIBRARIES \"${_mud_prefix}/lib/libx.a;-Wl,--start-group,"
                         "${_mud_prefix}/lib/liba.a,${_mud_prefix}/lib/libb.a,-lgone,--end-group\""));
  CHECK(contains(config, "INTERFACE_LINK_LIBRARIES \"-Wl,--whole-archive,${_mud_prefix}/lib/"
                         "libreg.a,--no-whole-archive\""));
  CHECK(contains(config, "add_library(\"v::plain\" STATIC IMPORTED)"));
  CHECK(load_config(temp.path / "load", prefix / "lib/cmake/mud-generated/vConfig.cmake") == 0);
}

TEST_CASE("generate_package keeps a definition with a # and names C++ for a library that holds it") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  test::put(prefix / "lib/libcxx-part.a", "!<arch>\n__gxx_personality_v0\n");
  test::put(prefix / "lib/libc-part.a", "!<arch>\nmalloc\n");
  for (const std::string name : {"cxx-part", "c-part"}) {
    test::put(prefix / ("lib/pkgconfig/" + name + ".pc"),
              "libdir=${pcfiledir}/..\nName: x\nVersion: 1\nCflags: -DHUE=\\#1\nLibs: -L${libdir} -l" +
                  name + "\n");
  }
  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("p", prefix, {}, {}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  const std::string config = config_of(prefix, "p");
  // CMake drops such a definition from INTERFACE_COMPILE_DEFINITIONS.
  CHECK(contains(config, "INTERFACE_COMPILE_OPTIONS \"-DHUE$<IF:"));
  CHECK(contains(config, ",#,=>#1\""));
  const std::string language = "IMPORTED_LINK_INTERFACE_LANGUAGES \"CXX\"";
  const std::size_t at = config.find(language);
  CHECK(at != std::string::npos);
  CHECK(config.find(language, at + 1) == std::string::npos);
  CHECK(at > config.find("p::cxx-part"));
}

TEST_CASE("generate_package takes the shared library that a linker looks for" * test::unix_only) {
  // libusb has a version in its name, and another behind it.
  test::TempDir temp;
  const fs::path prefix = temp.path / "entry";
  test::put(prefix / "include/usb.h", "// usb\n");
  test::put(prefix / "lib/libusb-1.0.0.dylib", "");
  fs::create_symlink("libusb-1.0.0.dylib", prefix / "lib/libusb-1.0.dylib");
  std::vector<mud::SkippedFile> skipped;
  const auto made = mud::generate_package("usb", prefix, {}, {}, mud::Roots{}, skipped);
  REQUIRE_MESSAGE(made.has_value(), (made ? std::string{} : made.error().message));
  CHECK(made->files == std::vector<std::string>{"include", "lib/libusb-1.0.dylib"});
  CHECK(contains(config_of(prefix, "usb"), "UNKNOWN IMPORTED"));
}

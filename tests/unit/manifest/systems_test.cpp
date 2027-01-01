// The tables for one system, `links` and `flags`, and a dependency's `systems` (manifest.md, "Tables
// for one system", "System libraries", "Dependencies of some systems").
#include "doctest/doctest.h"

#include <map>
#include <string>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

using Strings = std::vector<std::string>;

mud::Manifest parse_on(const std::string& system, const std::string& text) {
  auto result = mud::parse_manifest(package + text, "mud.toml", system);
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  return *result;
}

const std::string every_table = R"(
[build]
defines = ["ALL"]
flags = ["-fno-rtti"]
links = ["Threads"]
[build.windows]
defines = ["NOMINMAX"]
flags = ["/bigobj"]
links = ["ws2_32"]
[build.unix]
flags = ["-fvisibility=hidden"]
[build.linux]
links = ["OpenGL"]

[lib]
sources = ["src/*.cpp"]
defines = ["API"]
[lib.windows]
sources = ["src/*_win32.cpp"]
defines = ["API_WINDOWS"]
links = ["psapi"]
[lib.macos]
links = ["-framework Cocoa"]

[[bin]]
name = "one"
main = "one.cpp"
[bin.macos]
sources = ["one_mac.mm"]
defines = ["ONE_MAC"]
[[bin]]
name = "two"
main = "two.cpp"
defines = ["TWO"]
links = ["m"]

[[test]]
name = "three"
main = "three.cpp"
[test.windows]
links = ["dbghelp"]
)";

} // namespace

TEST_CASE("manifest: a table for one system adds to the table it is in") {
  const mud::Manifest windows = parse_on("windows", every_table);
  CHECK(windows.defines == Strings{"ALL", "NOMINMAX"});
  CHECK(windows.flags == Strings{"-fno-rtti", "/bigobj"});
  CHECK(windows.links == Strings{"Threads", "ws2_32"});
  CHECK(windows.lib->defines == Strings{"API", "API_WINDOWS"});
  CHECK(windows.lib->links == Strings{"psapi"});
  CHECK(windows.tests[0].links == Strings{"dbghelp"});
  CHECK(windows.bins[0].defines.empty());

  const mud::Manifest mac = parse_on("macos", every_table);
  CHECK(mac.defines == Strings{"ALL"});
  CHECK(mac.flags == Strings{"-fno-rtti", "-fvisibility=hidden"});
  CHECK(mac.lib->links == Strings{"-framework Cocoa"});
  CHECK(mac.bins[0].defines == Strings{"ONE_MAC"});
  CHECK(mac.bins[1].defines == Strings{"TWO"});
  CHECK(mac.bins[1].links == Strings{"m"});
  CHECK(mac.tests[0].links.empty());

  CHECK(parse_on("linux", every_table).links == Strings{"Threads", "OpenGL"});
  // `unix` is what is not Windows, also a system without a table of its own.
  CHECK(parse_on("android", every_table).flags == Strings{"-fno-rtti", "-fvisibility=hidden"});
  CHECK(parse_on("android", every_table).links == Strings{"Threads"});
}

TEST_CASE("manifest: a system's own table comes after unix, wherever it is written") {
  const mud::Manifest m = parse_on("macos", "[build.macos]\nflags = [\"-b\"]\n"
                                            "[build.unix]\nflags = [\"-a\"]\n");
  CHECK(m.flags == Strings{"-a", "-b"});
}

TEST_CASE("manifest: the sources of every system are kept, and [lib] sources as they are") {
  for (const char* system : {"windows", "macos", "linux"}) {
    const mud::Manifest m = parse_on(system, every_table);
    CHECK(m.lib->sources == Strings{"src/*.cpp"});
    REQUIRE(m.lib->system_sources.size() == 1);
    CHECK(m.lib->system_sources[0].system == "windows");
    CHECK(m.lib->system_sources[0].sources == Strings{"src/*_win32.cpp"});
    REQUIRE(m.bins[0].system_sources.size() == 1);
    CHECK(m.bins[0].system_sources[0].system == "macos");
    CHECK(m.bins[1].system_sources.empty());
  }
}

TEST_CASE("manifest: the tables of every system are checked on each") {
  for (const char* other : {"windows", "macos", "linux", "unix"}) {
    const std::string table = "[lib." + std::string(other) + "]\n";
    CHECK(message(package + table + "defines = [\"9\"]\n")
              .starts_with("mud.toml:5: `lib." + std::string(other) +
                           ".defines` has an invalid definition"));
    CHECK(message(package + table + "include = [\"x\"]\n") ==
          "mud.toml:5: unknown key `include` in [lib." + std::string(other) + "]");
  }
  CHECK(message(package + "[build.windows]\nwarnings = \"all\"\n") ==
        "mud.toml:5: unknown key `warnings` in [build.windows]");
  CHECK(message(package + "[build.windows]\nsources = [\"a.cpp\"]\n") ==
        "mud.toml:5: unknown key `sources` in [build.windows]");
  CHECK(message(package + "[lib.windows]\nflags = [\"/x\"]\n") ==
        "mud.toml:5: unknown key `flags` in [lib.windows]");
  CHECK(message(package + "[lib]\nwindows = 1\n") ==
        "mud.toml:5: `lib.windows` must be a table, found an integer");
  CHECK(message(package + "[lib.windows]\nsources = [\"../a.cpp\"]\n") ==
        "mud.toml:5: `lib.windows.sources` must stay inside the project: `../a.cpp`");
}

TEST_CASE("manifest: links are libraries, frameworks and packages of the platform") {
  CHECK(parse_ok(package + "[build]\nlinks = [\"ws2_32\", \"stdc++fs\", \"-framework IOKit\", "
                           "\"OpenGL\"]\n").links.size() == 4);
  for (const char* wrong : {"", "fmt::fmt", "libs/foo.lib", "a b", "-framework ", "$<x>"}) {
    const mud::Error error =
        parse_error(package + "[build]\nlinks = [\"" + std::string(wrong) + "\"]\n");
    CHECK(has(error.message, "is not the name of a library"));
    CHECK(has(error.help, "-framework Cocoa"));
  }
}

TEST_CASE("manifest: a flag with a key of its own names the key") {
  const auto help = [](const std::string& flag) {
    return parse_error(package + "[build]\nflags = [\"" + flag + "\"]\n").help;
  };
  CHECK(help("-std=c++20") == "set `cpp` or `c` in [package]");
  CHECK(help("/std:c++latest") == "set `cpp` or `c` in [package]");
  CHECK(has(help("-std=gnu++20"), "CXX_EXTENSIONS ON"));
  CHECK(help("/MT") == "set `msvc-runtime` in [build]");
  CHECK(help("-lz") == "a library is linked with `links = [\"z\"]`");
  CHECK(has(message(package + "[build]\nflags = [\"\"]\n"), "is not a flag"));
  CHECK(has(message(package + "[build]\nflags = [\"$<X:-g>\"]\n"), "is not a flag"));
}

TEST_CASE("manifest: a dependency's systems") {
  const auto systems = [](const std::string& list) {
    return parse_ok(package + "[dependencies]\ndbus = { version = \"1\", systems = " + list + " }\n")
        .dependencies[0].only.systems;
  };
  CHECK(systems("[\"linux\"]") == Strings{"linux"});
  CHECK(systems("[\"linux\", \"windows\", \"linux\"]") == Strings{"windows", "linux"});
  CHECK(systems("[\"unix\", \"windows\"]").empty()); // every one

  const auto wrong = [](const std::string& text) { return parse_error(package + text); };
  mud::Error error = wrong("[dependencies]\ndbus = { systems = [\"freebsd\"] }\n");
  CHECK(has(error.message, "`dependencies.dbus.systems` names a system that does not exist: `freebsd`"));
  CHECK(error.help == "the systems are: windows, macos, linux, unix");
  CHECK(has(wrong("[dependencies]\ndbus = { systems = [] }\n").message, "is empty"));
  CHECK(has(wrong("[overrides]\ndbus = { systems = [\"linux\"] }\n").message,
            "has no meaning in [overrides]"));
  CHECK(has(wrong("[dependencies.dbus.linux]\nsystems = [\"linux\"]\n").message,
            "unknown key `dependencies.dbus.linux.systems`"));
}

TEST_CASE("manifest: unix in a dependency's settings is every system but Windows") {
  const std::string text = R"(
[dependencies.curl]
options = { A = "top", B = "top", C = "top" }
[dependencies.curl.linux]
options = { C = "linux" }
[dependencies.curl.unix]
options = { B = "unix", C = "unix" }
[dependencies.ini]
git = "https://example.com/ini"
build = "sources"
[dependencies.ini.sources]
files = ["ini.c"]
[dependencies.ini.sources.unix]
defines = ["POSIX"]
[dependencies.ini.sources.linux]
links = ["m"]
[dependencies.gtk]
from-machine = true
[dependencies.gtk.unix]
pkg-config = ["gtk4"]
[dependencies.gtk.macos]
pkg-config = ["gtk4-quartz"]
)";
  const auto options = [&](const char* system) {
    return parse_on(system, text).dependencies[0].settings.options;
  };
  using Options = std::map<std::string, std::string>;
  CHECK(options("windows") == Options{{"A", "top"}, {"B", "top"}, {"C", "top"}});
  CHECK(options("macos") == Options{{"A", "top"}, {"B", "unix"}, {"C", "unix"}});
  // The system's own word wins, wherever it is written.
  CHECK(options("linux") == Options{{"A", "top"}, {"B", "unix"}, {"C", "linux"}});
  CHECK(options("android") == Options{{"A", "top"}, {"B", "unix"}, {"C", "unix"}});

  const auto recipe = [&](const char* system) {
    return parse_on(system, text).dependencies[1].settings.sources->all;
  };
  CHECK(recipe("windows").defines.empty());
  CHECK(recipe("linux").defines == Strings{"POSIX"});
  CHECK(recipe("linux").links == Strings{"m"});
  CHECK(recipe("android").defines == Strings{"POSIX"});

  CHECK(parse_on("windows", text).unbuilt[0].only_on == Strings{"unix", "macos"});
  CHECK(parse_on("linux", text).unbuilt[0].pkg_config == Strings{"gtk4"});
  CHECK(parse_on("macos", text).unbuilt[0].pkg_config == Strings{"gtk4-quartz"});
  CHECK(parse_on("android", text).unbuilt[0].pkg_config == Strings{"gtk4"});

  // Checked on every system.
  CHECK(has(message(package + "[dependencies.a.unix]\nfind = [\"A\"]\n"), "`dependencies.a.unix.find`"));
  CHECK(has(message(package + "[dependencies.a]\ngit = \"https://e.com/a\"\n[dependencies.a.unix]\n"
                              "build = \"sources\"\n"), "on unix: `build = \"sources\"` needs"));
}

TEST_CASE("manifest: a build leaves out what is for other systems and profiles") {
  const mud::Manifest all = parse_ok(package + R"(
[dependencies]
fmt = "12"
dbus = { version = "1", systems = ["linux"] }
glib = { version = "2", systems = ["unix"] }
tracy = { version = "0.15", profiles = ["dev"], systems = ["windows"] }
)");
  const auto kept = [&](std::string_view profile, std::string_view system) {
    mud::Manifest m = all;
    mud::choose_build(m, profile, system);
    CHECK(m.dependencies.size() + m.left_out.size() == 4);
    CHECK(m.by_profile);
    Strings names;
    for (const mud::Dependency& dep : m.dependencies) names.push_back(dep.name);
    return names;
  };
  CHECK(kept("dev", "linux") == Strings{"dbus", "fmt", "glib"});
  CHECK(kept("dev", "macos") == Strings{"fmt", "glib"});
  CHECK(kept("dev", "windows") == Strings{"fmt", "tracy"});
  CHECK(kept("release", "windows") == Strings{"fmt"});
  CHECK(kept("release", "android") == Strings{"fmt", "glib"});
}

TEST_CASE("manifest: which builds have a dependency, in words") {
  const mud::Limits dev{{"dev"}, {}};
  const mud::Limits two{{}, {"macos", "linux"}};
  const mud::Limits both{{"dev"}, {"linux"}};
  CHECK(mud::only_text({}).empty());
  CHECK(mud::only_text(dev) == "in the dev profile only");
  CHECK(mud::only_text(two) == "on macos and linux only");
  CHECK(mud::only_text(both) == "on linux and in the dev profile only");
  CHECK(mud::only_mark(dev) == "dev profile only");
  CHECK(mud::only_mark(dev, true) == "dev only");
  CHECK(mud::only_mark(both, true) == "linux, dev only");
  CHECK(mud::limits_toml(both) == "profiles = [\"dev\"], systems = [\"linux\"]");
}

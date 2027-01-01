// The entries of libraries that mud does not build: docs/contracts/manifest.md, "Libraries that
// `mud` does not build".
#include <optional>
#include <string>
#include <vector>

#include "helpers.hpp"

namespace {

using namespace manifest_test;
using Strings = std::vector<std::string>;

std::string with_dep(const std::string& entry) {
  return package + "[dependencies]\n" + entry + "\n";
}

mud::Unbuilt only(const std::string& entry, std::string_view system = "linux") {
  auto manifest = mud::parse_manifest(with_dep(entry), "mud.toml", system);
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  CHECK(manifest->dependencies.empty()); // nothing that builds libraries sees it
  REQUIRE(manifest->unbuilt.size() == 1);
  return manifest->unbuilt.front();
}

} // namespace

TEST_CASE("manifest unbuilt: a library of the machine") {
  mud::Unbuilt library = only("openssl = { from-machine = true }");
  CHECK(library.name == "openssl");
  CHECK_FALSE(library.dev);
  CHECK(library.path.empty());
  CHECK(library.find.empty());
  CHECK(library.only_on.empty());

  library = only("qt = { from-machine = true, find = [\"Qt6\"], components = [\"Widgets\"], "
                 "targets = [\"Qt6::Widgets\"], find-variables = { QT_X = true } }");
  CHECK(library.find == Strings{"Qt6"});
  CHECK(library.components == Strings{"Widgets"});
  CHECK(library.targets == Strings{"Qt6::Widgets"});
  CHECK(library.find_variables.at("QT_X") == "ON");
  CHECK(only("g = { from-machine = true, pkg-config = [\"gtk+-3.0\"] }").pkg_config ==
        Strings{"gtk+-3.0"});
  CHECK(only("m = { from-machine = true, libs = [\"ws2_32\"] }").libs == Strings{"ws2_32"});

  const mud::Manifest both = parse_ok(package + "[dependencies]\nb = { from-machine = true }\n"
                                                "fmt = \"12\"\n[dev-dependencies]\n"
                                                "a = { from-machine = true }\n");
  REQUIRE(both.unbuilt.size() == 2);
  CHECK(both.unbuilt[0].name == "a");
  CHECK(both.unbuilt[0].dev);
  CHECK(both.dependencies.size() == 1);
}

TEST_CASE("manifest unbuilt: a table for one system") {
  const std::string gl = "gl = { from-machine = true, pkg-config = [\"gl\"], "
                         "windows = { libs = [\"opengl32\"] } }";
  CHECK(only(gl).pkg_config == Strings{"gl"});
  CHECK(only(gl, "windows").pkg_config.empty()); // its way takes the place of the other
  CHECK(only(gl, "windows").libs == Strings{"opengl32"});

  const std::string sockets = "s = { from-machine = true, windows = { libs = [\"ws2_32\"] } }";
  CHECK(only(sockets, "windows").only_on.empty());
  CHECK(only(sockets, "linux").only_on == Strings{"windows"});
  CHECK(only(sockets, "emscripten").only_on == Strings{"windows"});

  // `include` alone at the top gives no library where none is named.
  const std::string sdk = "s = { path = \"sdk\", include = [\"inc\"], macos = { libs = [\"a.dylib\"] } }";
  CHECK(only(sdk, "macos").libs == Strings{"a.dylib"});
  CHECK(only(sdk, "macos").include == Strings{"inc"});
  CHECK(only(sdk, "linux").only_on == Strings{"macos"});
  // An empty list says that the headers are all there is.
  CHECK(only("s = { path = \"sdk\", macos = { libs = [\"a.dylib\"] }, linux = { libs = [] } }")
            .only_on.empty());
}

TEST_CASE("manifest unbuilt: prebuilt files") {
  mud::Unbuilt library =
      only("fmod = { path = \"$env{FMOD_SDK}/api\", include = [\"./inc/\"], "
           "libs = [\"lib/libfmod.so.13.2\", \"x/F.framework\"], debug-libs = [\"lib/libfmodL.so\"] }");
  CHECK(library.path == "$env{FMOD_SDK}/api");
  CHECK(library.include == Strings{"inc"});
  CHECK(library.libs == Strings{"lib/libfmod.so.13.2", "x/F.framework"});
  CHECK(library.debug_libs == Strings{"lib/libfmodL.so"});
  CHECK(only("h = { path = \"../headers\", include = [\".\"] }").libs.empty());
  // A system's own `libs` leave no `debug-libs` of others behind.
  CHECK_FALSE(only("f = { path = \"p\", libs = [\"a.a\"], debug-libs = [\"d.a\"], "
                   "linux = { libs = [\"b.a\"] } }")
                  .debug_libs);
}

TEST_CASE("manifest unbuilt: what is wrong is an error that names the line") {
  const auto fails = [](const std::string& entry, std::string_view part, std::string_view help = {}) {
    CAPTURE(entry);
    const mud::Error error = parse_error(with_dep(entry));
    CHECK(error.message.starts_with("mud.toml:5: "));
    CHECK_MESSAGE(has(error.message, part), error.message);
    CHECK_MESSAGE(has(error.help, help), error.help);
  };
  fails("a = { from-machine = false }", "can only be `true`");
  fails("a = { from-machine = true, git = \"u\" }", "takes only one of");
  fails("a = { from-machine = true, path = \"p\" }", "takes only one of");
  fails("a = { from-machine = true, version = \"1\" }", "`dependencies.a.version` says how mud builds");
  fails("a = { from-machine = true, options = { X = 1 } }", "says how mud builds");
  fails("a = { from-machine = true, include = [\"i\"] }", "needs a `path`");
  fails("a = { from-machine = true, libs = [\"lib/liba.so\"] }", "names a file", "`path`");
  fails("a = { from-machine = true, find = [\"A\"], libs = [\"a\"] }", "takes only one of `find`");
  fails("a = { from-machine = true, linux = { find = [\"A\"] } }", "cannot be set for one system");
  fails("a = { from-machine = true, linx = {} }", "unknown key `linx`", "`linux`");
  fails("a = { libs = [\"a\"] }", "not where it is", "`path`");
  fails("a = { pkg-config = [\"a\"] }", "not where it is", "from-machine = true");
  fails("a = { path = \"p\", libs = [\"a.txt\"] }", "is no library: `a.txt`", ".framework");
  fails("a = { path = \"p\", libs = [\"../a.so\"] }", "must stay inside `path`");
  fails("a = { path = \"p\", libs = [\"/a.so\"] }", "must be relative to `path`");
  fails("a = { path = \"p\", libs = [\"a.so\"], targets = [\"a\"] }", "cannot be used with `path`");
  fails("a = { path = \"p\", debug-libs = [\"a.so\"] }", "`debug-libs` and no `libs`");
  fails("a = { path = \"$env{1}/x\", libs = [\"a.so\"] }", "must start `$env{NAME}`");
  // On whichever system it is read.
  fails("a = { path = \"p\", libs = [\"a.so\"], windows = { libs = [\"b\"] } }", "is no library: `b`");
  // One that mud builds is on a folder, wherever that is.
  fails("a = { path = \"$env{A}\" }", "for a prebuilt library only", "`libs`");
}

TEST_CASE("manifest unbuilt: profiles") {
  mud::Manifest manifest =
      parse_ok(with_dep("pix = { path = \"pix\", libs = [\"p.a\"], profiles = [\"dev\"] }"));
  CHECK(manifest.unbuilt[0].only.profiles == Strings{"dev"});
  mud::choose_build(manifest, "dev");
  CHECK(manifest.by_profile);
  CHECK(manifest.unbuilt[0].used_here());
  mud::choose_build(manifest, "release");
  CHECK_FALSE(manifest.unbuilt[0].used_here());
  CHECK(has(message(with_dep("a = { from-machine = true, linux = { profiles = [\"dev\"] } }")),
            "cannot be set for one system"));
  mud::Unbuilt library;
  library.name = "a";
  library.only.profiles = {"dev"};
  const auto with = mud::with_machine_library(package, library);
  REQUIRE(with.has_value());
  CHECK(has(*with, "a = { from-machine = true, profiles = [\"dev\"] }\n"));
}

TEST_CASE("manifest unbuilt: one name, one source") {
  CHECK(has(message(package + "[dependencies]\nfmt = { from-machine = true }\n"
                              "[dev-dependencies]\nfmt = \"12\"\n"),
            "is in both [dependencies] and [dev-dependencies]"));
  CHECK(has(message(package + "[dependencies]\nfmt = { from-machine = true }\n"
                              "[overrides]\nfmt = \"12\"\n"),
            "is in both [overrides] and [dependencies]"));
  CHECK(has(message(package + "[overrides]\nfmt = { from-machine = true }\n"),
            "`fmt` in [overrides] is a library that mud does not build"));
  CHECK(has(message(package + "[dependencies]\nzlib = \"1\"\n"
                              "z = { from-machine = true, find = [\"ZLIB\"] }\n"),
            "both claim CMake package name `zlib`")); // whatever the case
}

TEST_CASE("manifest unbuilt: mud add writes the line and mud add takes it away") {
  const std::string text = package + "\n[dependencies]\nfmt = \"12\"\n";
  mud::Unbuilt library;
  library.name = "openssl";
  auto with = mud::with_machine_library(text, library);
  REQUIRE(with.has_value());
  CHECK(*with == text + "openssl = { from-machine = true }\n");
  CHECK(mud::without_dependency(*with, "openssl") == text);
  library.name = "gtk4";
  library.dev = true;
  library.pkg_config = {"gtk4"};
  with = mud::with_machine_library(text, library);
  REQUIRE(with.has_value());
  CHECK(has(*with, "[dev-dependencies]\ngtk4 = { from-machine = true, pkg-config = [\"gtk4\"] }\n"));
  // With the tables of its systems.
  const std::string tables = text + "\n[dependencies.s]\npath = \"p\"\n[dependencies.s.linux]\n"
                                    "libs = [\"a.so\"]\n";
  auto without = mud::without_dependency(tables, "s");
  REQUIRE(without.has_value());
  CHECK_FALSE(has(*without, "dependencies.s"));
}

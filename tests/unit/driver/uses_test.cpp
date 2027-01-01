// Where a build's libraries really come from: src/driver/uses.cpp. Rules:
// docs/contracts/wrapped.md, "Where a package comes from".
#include "doctest/doctest.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/uses.hpp"

namespace fs = std::filesystem;
using Words = std::vector<std::string>;

namespace {

mud::Request lookup(const std::string& name, mud::Request::Answer answer, const fs::path& where) {
  mud::Request request;
  request.name = name;
  request.answer = answer;
  request.found = true;
  request.from = "CMakeLists.txt";
  request.where = where.generic_string();
  return request;
}

// A store with the library `tern`, a machine, and a project.
struct World {
  test::TempDir temp;
  fs::path root = fs::weakly_canonical(temp.path);
  fs::path project = root / "project";
  fs::path entry = root / "store" / "tern-1";
  fs::path machine = root / "machine";
  std::vector<mud::StoreLibrary> store;
  mud::Lookups lookups;
  mud::PackageNamer namer;

  World() {
    test::put(project / "CMakeLists.txt", "");
    test::put(entry / "lib" / "libtern.a", "");
    test::put(machine / "lib" / "libtern.so", "");
    mud::StoreLibrary library;
    library.prefix = entry;
    library.meta.name = "tern";
    library.meta.packages = {{"Tern", false, "lib/cmake/tern", {}}};
    library.stems = {"tern"};
    store = {library};
    lookups.build_dir = project / ".mud" / "build" / "dev";
  }

  std::vector<mud::UsedPackage> used() const {
    return mud::used_packages(project, lookups, store, namer);
  }
};

} // namespace

TEST_CASE("uses: the name a linker takes for a library file") {
  CHECK(mud::library_stem("/usr/lib/libz.so") == "z");
  CHECK(mud::library_stem("/usr/lib/libz.so.1.3") == "z");
  CHECK(mud::library_stem("/usr/lib/libz.1.dylib") == "z");
  CHECK(mud::library_stem("libz.a") == "z");
  CHECK(mud::library_stem("libz.dll.a") == "z");
  CHECK(mud::library_stem("lua5.4.lib") == "lua5.4");
  CHECK(mud::library_stem("OpenAL32.lib") == "openal32");
  CHECK_FALSE(mud::library_stem("/usr/include/z.h").has_value());
  CHECK_FALSE(mud::library_stem("/usr/bin/z").has_value());
}

TEST_CASE("uses: the statements and words of a build.ninja") {
  const std::string ninja =
      "rule X\n  command = $DEFINES $INCLUDES\n\n"
      "build a$:b/main.cpp.o: CXX main.cpp | x\n"
      "  DEFINES = -DNAME=\\\"a\\\" -DB\n"
      "  FLAGS = -g\n"
      "  INCLUDES = -I/one -isystem /two$ words -I\"/three four\"\n\n"
      "build app: LINK a.o\n"
      "  LINK_LIBRARIES = -L/opt/lib -lz lib/own.a /usr/lib/libm.so\n"
      "  LINK_PATH = -L/first\n\n"
      "build all: phony app\n";
  std::vector<std::string> outputs;
  mud::each_statement(ninja, [&](const mud::BuildStatement& statement) {
    outputs.emplace_back(statement.output);
    if (statement.link_libraries.empty()) {
#ifndef _WIN32
      CHECK(mud::build_words(statement.defines) == Words{"-DNAME=\"a\"", "-DB"});
#endif
      CHECK(mud::include_folders(statement.includes) == Words{"/one", "/two", "/three four"});
    } else {
      CHECK(statement.link_path == "-L/first");
      CHECK(statement.link_libraries == "-L/opt/lib -lz lib/own.a /usr/lib/libm.so");
    }
  });
  CHECK(outputs == Words{"a$:b/main.cpp.o", "app"});
}

TEST_CASE("uses: a library linked by name is the file of its first folder") {
  test::TempDir temp;
  test::put(temp.path / "lib" / "libtern.a", "");
  const std::string folder = (temp.path / "lib").generic_string();
  const Words linked = mud::linked_libraries("-L/nowhere", "-L\"" + folder + "\"", "-ltern -lz own.a");
  CHECK(linked == Words{folder + "/libtern.a", "-lz"});
}

TEST_CASE("uses: the libraries a build links by name alone") {
  const std::string text =
      "build app: CXX_EXECUTABLE_LINKER__app main.o | /s/lib/libz.a\n"
      "  LINK_LIBRARIES = /s/lib/libz.a  -lmimalloc  -lm  -Wl,--no-as-needed\n"
      "build b.exe: CXX_EXECUTABLE_LINKER__b b.obj\n"
      "  LINK_LIBRARIES = _deps/x/own.lib  C$:/s/z.lib  foo.lib  kernel32.lib  -lm\r\n"
      "  OTHER = -lnot\n";
  CHECK(mud::linked_by_name(text) == Words{"mimalloc", "m", "foo", "kernel32"});
}

TEST_CASE("uses: the path decides, not how the project looked") {
  World world;
  world.lookups.requests = {
      lookup("Tern", mud::Request::Answer::machine, world.entry / "lib" / "cmake" / "tern"),
      lookup("Other", mud::Request::Answer::machine, world.machine / "lib" / "cmake" / "Other")};
  world.lookups.modules = {{"libtern", world.entry.generic_string()}};
  world.lookups.variables = {{"TERN_LIBRARY", (world.entry / "lib" / "libtern.a").generic_string()}};
  auto used = world.used();
  REQUIRE(used.size() == 2);
  CHECK(used[0].package == "tern");
  CHECK(used[0].store.size() == 3);
  CHECK(used[0].machine.empty());
  CHECK(used[1].name == "Other");
  CHECK(used[1].machine.size() == 1);
  auto result = mud::taken("tern", world.store, used);
  REQUIRE(result.has_value());
  CHECK(mud::taken_text("tern", *result).empty());

  // The same names, found on the machine.
  world.lookups.modules = {{"libtern", world.machine.generic_string()}};
  result = mud::taken("tern", world.store, world.used());
  REQUIRE(result.has_value());
  CHECK(mud::taken_text("tern", *result) ==
        "`tern` is in mud.toml, but the project also takes it from this machine through "
        "pkg-config module `libtern`");
  world.lookups.requests.clear();
  world.lookups.variables.clear();
  result = mud::taken("tern", world.store, world.used());
  CHECK(mud::taken_text("tern", *result) ==
        "`tern` is in mud.toml, but the project still takes it from this machine through "
        "pkg-config module `libtern`");
}

TEST_CASE("uses: a module that a library's own package asked for is not the project's") {
  World world;
  world.lookups.modules = {{"dbus-1", world.machine.generic_string(), "tern"}};
  CHECK(world.used().empty());
  world.lookups.modules = {{"dbus-1", world.machine.generic_string()}};
  CHECK(world.used().size() == 1);
}

TEST_CASE("uses: what the build itself makes is not the machine's") {
  World world;
  const fs::path made = world.lookups.build_dir / "third" / "tern";
  const fs::path elsewhere = world.project / "out" / "tern";
  test::put(made / "tern.h", "");
  test::put(world.project / "out" / "CMakeCache.txt", "");
  test::put(elsewhere / "tern.h", "");
  world.lookups.requests = {lookup("Tern", mud::Request::Answer::machine, made)};
  CHECK(world.used().empty());
  world.lookups.requests = {lookup("Tern", mud::Request::Answer::machine, elsewhere)};
  CHECK(world.used().size() == 1);
}

TEST_CASE("uses: ways to one package are one row") {
  World world;
  world.store.clear();
  world.lookups.requests = {
      lookup("Foo", mud::Request::Answer::machine, world.machine / "lib" / "cmake" / "Foo")};
  world.lookups.modules = {{"foo", world.machine.generic_string()}};
  world.lookups.variables = {
      {"FOO_LIBRARY", (world.machine / "lib" / "libfoo.so").generic_string()},
      {"FOO_INCLUDE_DIR", (world.machine / "include").generic_string()}};
  auto used = world.used();
  REQUIRE(used.size() == 1);
  CHECK(used[0].name == "Foo");
  CHECK(mud::machine_places(used[0]) == "this machine: " + world.machine.generic_string());

  world.lookups.modules = {{"foo", (world.root / "other").generic_string()}};
  used = world.used();
  REQUIRE(used.size() == 1);
  CHECK(mud::machine_places(used[0]) == "this machine: " + world.machine.generic_string() +
                                            " and pkg-config: " +
                                            (world.root / "other").generic_string());
}

TEST_CASE("uses: a part of a split library is used by naming its component") {
  World world;
  mud::StoreLibrary part;
  part.prefix = world.root / "store" / "tern-tools-1";
  part.meta.name = "tern-tools";
  part.meta.packages = {{"TernTools", false, "lib/cmake/TernTools", {}}};
  mud::StoreLibrary other = part;
  other.prefix = world.root / "store" / "gull-1";
  other.meta.name = "gull";
  other.meta.packages = {{"Gull", false, "lib/cmake/Gull", {}}};
  world.store.push_back(part);
  world.store.push_back(other);
  const fs::path config = world.entry / "lib" / "cmake" / "Tern" / "TernConfig.cmake";
  const auto nested = [&](const std::string& name) {
    mud::Request request = lookup(name, mud::Request::Answer::store, {});
    request.depth = 1;
    request.from = config.generic_string();
    return request;
  };
  const auto text = [&](const std::string& name) {
    return mud::taken_text(name, *mud::taken(name, world.store, world.used()));
  };
  world.lookups.requests = {lookup("Tern", mud::Request::Answer::store, {}), nested("TernTools"),
                            nested("Gull")};
  CHECK(text("tern-tools").empty());
  // A dependency of the library itself is no use of the project's.
  CHECK(text("gull") == "`gull` is in mud.toml, but nothing in the project's build uses it");
  // Nor is what mud's own lookup of every dependency loads.
  world.lookups.requests[0].from =
      (world.project / ".mud" / "gen" / "mud-deps.cmake").generic_string();
  test::put(world.lookups.requests[0].from, "");
  CHECK_FALSE(text("tern-tools").empty());
}

TEST_CASE("uses: a machine's package made for the machine's copy of a dependency") {
  const mud::PackageNamer namer;
  const std::string help = mud::mixed_copies_help(
      "CMake Error: The INTERFACE_SDL2_SHARED property of \"SDL2_mixer::SDL2_mixer\" does\n"
      "not agree with the value of SDL2_SHARED already determined\nfor \"engine\".\n",
      namer);
  CHECK(help.starts_with("`SDL2_mixer::SDL2_mixer` was made for this machine's copy"));
  CHECK(help.ends_with("mud add sdl2_mixer"));
  CHECK(mud::mixed_copies_help("CMake Error: something else", namer).empty());
}

TEST_CASE("uses: a target that a moved library does not have") {
  const mud::PackageNamer namer;
  REQUIRE(namer.index);
  const std::string output = "CMake Error at src/CMakeLists.txt:108 (target_link_libraries):\n"
                             "  Target \"turncommon\" links to:\n\n    libevent::openssl\n\n"
                             "  but the target was not found.  Possible reasons include:\n";
  CHECK(mud::missing_target_help(output, namer, {"libevent"}) ==
        "the project links `libevent::openssl`, which mud's `libevent` does not have");
  CHECK(mud::missing_target_help(output, namer, {"zlib"}).empty());
  CHECK(mud::missing_target_help("CMake Error: something else", namer, {"libevent"}).empty());
}

TEST_CASE("uses: what the build links decides when no lookup tells") {
  World world;
  const std::string ours = (world.entry / "lib" / "libtern.a").generic_string();
  const std::string theirs = (world.machine / "lib" / "libtern.so").generic_string();
  const auto text = [&](const std::string& libraries) {
    test::put(world.lookups.build_dir / "build.ninja",
              "build app: LINK a.o\n  LINK_LIBRARIES = " + libraries + "\n");
    return mud::taken_text("tern", *mud::taken("tern", world.store, world.used()));
  };
#ifndef _WIN32 // a ':' of a path is written "$:" there
  CHECK(text(ours).empty());
  CHECK(text(theirs) == "`tern` is in mud.toml, but the project still takes it from this machine "
                        "through the linked library `" + theirs + "`");
  CHECK(text(ours + " " + theirs).find("also takes it") != std::string::npos);
#endif
  CHECK(text("-ltern") == "`tern` is in mud.toml, but the project still takes it from this "
                          "machine through the linked library `-ltern`");
  CHECK(text("lib/libtern.a") ==
        "`tern` is in mud.toml, but nothing in the project's build uses it");
  // Its headers alone, of an entry that has a library: the project names none of its folders, but
  // Ninja's log says the compiler read one.
  test::put(world.lookups.build_dir / ".ninja_deps",
            "# ninjadeps\n" + (world.entry / "include" / "tern.h").generic_string());
  const auto read = mud::taken("tern", world.store, world.used());
  CHECK(read->store);
  CHECK(read->unlinked);
  CHECK(read->headers);
  fs::remove(world.lookups.build_dir / ".ninja_deps");
  test::put(world.lookups.build_dir / "build.ninja",
            "build a.o: CXX a.cpp\n  INCLUDES = -I" + (world.entry / "include").generic_string() +
                "\n");
#ifndef _WIN32
  const auto compiled = mud::taken("tern", world.store, world.used());
  CHECK(compiled->unlinked);
  CHECK(compiled->headers);
#endif
  // An entry the last build did not have: nothing is known.
  CHECK_FALSE(mud::taken("gull", world.store, world.used()).has_value());
}

TEST_CASE("uses: a library whose name ends in numbers, by each form of its file") {
  World world;
  test::put(world.entry / "lib" / "libtern-1.0.a", "");
  world.store.front().stems = {"tern-1.0", "tern-1"};
  for (const std::string library : {"-ltern-1.0", "/usr/lib/libtern-1.0.so", "/m/lib/libtern-1.0.dylib",
                                    "/m/lib/libtern-1.0.0.dylib"}) {
    CAPTURE(library);
#ifdef _WIN32 // no absolute paths there
    if (!library.starts_with("-l")) continue;
#endif
    test::put(world.lookups.build_dir / "build.ninja",
              "build app: LINK a.o\n  LINK_LIBRARIES = " + library + "\n");
    CHECK(mud::taken_text("tern", *mud::taken("tern", world.store, world.used())).find(library) !=
          std::string::npos);
  }
}

TEST_CASE("uses: a header in a folder with a library's name is that library's") {
  test::TempDir temp;
  const auto entry = [&](const std::string& name) {
    const auto library = temp.path / "libraries" / name;
    test::put(library / "library.toml",
              "name = \"" + name + "\"\ngit = \"https://example.org/x/" + name + "\"\n" +
                  (name == "googletest" ? "find = [\"GTest\"]\n" : ""));
    test::put(library / "versions" / "1.0" / "source.toml",
              "version = \"1.0\"\nrev = \"0123456789012345678901234567890123456789\"\n");
  };
  for (const char* name : {"asio", "boost", "googletest", "trompeloeil"}) entry(name);
  // trompeloeil puts an adapter for each test framework into a folder with that one's name.
  test::put(temp.path / "measured" / "installs.txt",
            "asio 1.0 include=asio,asio.hpp\n"
            "boost 1.0 include=boost\n"
            "googletest 1.0 include=gmock\n"
            "trompeloeil 1.0 include=boost,gtest,trompeloeil,trompeloeil.hpp\n");
  test::ScopedEnv registry("MUD_REGISTRY", temp.path.string());
  const mud::PackageNamer namer;
  const auto named = [&](const char* header) {
    return namer.package_for(header, mud::MissingLookup::Kind::include_file).value_or("");
  };
  CHECK(named("boost/asio.hpp") == "boost"); // not `asio`, whose header has that name
  CHECK(named("gtest/gtest.h") == "googletest");
  CHECK(named("asio/ip/tcp.hpp") == "asio");
  CHECK(named("asio.hpp") == "asio");
  CHECK(named("trompeloeil/mock.hpp") == "trompeloeil");
  CHECK(named("gmock/gmock.h") == "googletest"); // a folder with no library's name: the table
}

TEST_CASE("uses: what moves along with a package") {
  using Answer = mud::Request::Answer;
  test::TempDir temp;
  const fs::path cmake = temp.path / "lib" / "cmake";
  test::put(cmake / "SDL2_mixer" / "targets.cmake",
            "set_target_properties(SDL2_mixer::SDL2_mixer PROPERTIES INTERFACE_SDL2_SHARED ON)\n");
  test::put(cmake / "SDL2_net" / "SDL2_netConfig.cmake", "# made for libSDL2::none\n");
  test::put(cmake / "Qt6Tools" / "Qt6ToolsConfig.cmake", "target_link_libraries(x Qt6::Core)\n");
  mud::NameMap map;
  map.by_find = {{"qt", "qt"}, {"qt6", "qt"}, {"qt6core", "qt"},        {"qt6svg", "qtsvg"},
                 {"qt6tools", "qttools"}, {"qt6quick", "qtquick"},  {"sdl2", "sdl2"},
                 {"sdl2_mixer", "sdl2_mixer"}, {"sdl2_net", "sdl2_net"}};
  map.elsewhere = {{"qtquick", {"windows"}}};

  std::vector<mud::Request> requests;
  mud::Request qt = lookup("QT", Answer::machine, cmake / "Qt6");
  qt.names = {"Qt6", "Qt5"};
  qt.components = {"Core", "Svg", "Quick", "Unknown"};
  requests.push_back(qt);
  requests.push_back(lookup("Qt6Tools", Answer::machine, cmake / "Qt6Tools"));
  requests.push_back(lookup("SDL2", Answer::machine, cmake / "SDL2"));
  requests.push_back(lookup("SDL2_mixer", Answer::machine, cmake / "SDL2_mixer"));
  requests.push_back(lookup("SDL2_net", Answer::machine, cmake / "SDL2_net"));

  const auto moves = [&](const std::set<std::string>& added, const std::set<std::string>& known) {
    std::vector<std::string> out;
    for (const mud::MovesAlong& other : mud::moves_along(requests, map, added, known)) {
      out.push_back(other.package + " with " + other.with + ": " + other.why);
    }
    return out;
  };
  CHECK(moves({"qt"}, {}) ==
        Words{"qtsvg with qt: the project asks `Qt6` for `Svg`",
              "qttools with qt: this machine's `Qt6Tools` is made for its own `Qt6`"});
  CHECK(moves({"qt", "qtsvg"}, {"qttools"}).empty());
  CHECK(moves({"sdl2"}, {}) ==
        Words{"sdl2_mixer with sdl2: this machine's `SDL2_mixer` is made for its own `SDL2`"});
  CHECK(moves({"sdl2_mixer"}, {}).empty());
}

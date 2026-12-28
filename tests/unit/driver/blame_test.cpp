// Which library that was moved to mud stopped a build, and the way back: src/driver/blame.cpp.
// Rules: docs/contracts/wrapped.md, "When a library that was moved does not fit".
#include "doctest/doctest.h"

#include <map>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/blame.hpp"

namespace fs = std::filesystem;
using Names = std::set<std::string>;

namespace {

struct Store {
  test::TempDir temp;
  mud::Failure failure;

  Store() {
    add("libusb", {}, {"lib/libusb-1.0.a", "include/libusb-1.0/libusb.h"});
    add("sdl2", {}, {"lib/libSDL2.a", "include/SDL2/SDL.h"});
    add("sdl2_mixer", {"sdl2"}, {"lib/libSDL2_mixer.a", "include/SDL2/SDL_mixer.h"});
  }

  void add(const std::string& name, const std::vector<std::string>& deps,
           const std::vector<std::string>& files) {
    const fs::path prefix = temp.path / "store" / (name + "-0123456789abcdef");
    for (const std::string& file : files) test::put(prefix / file, "");
    failure.packages.push_back({name, prefix, deps});
  }

  Names pointed(const std::string& output, const std::string& error = "building `app` failed") {
    failure.output = output;
    return mud::pointed_at({"libusb", "sdl2_mixer"}, mud::Error{error, {}}, failure);
  }
};

} // namespace

TEST_CASE("blame: the library a failure points at") {
  Store store;
  const std::string entry = store.failure.packages[2].prefix.generic_string();
  CHECK(store.pointed("", "`libusb` needs `make`, which is not installed") == Names{"libusb"});
  // Not another package whose name is longer or shorter.
  CHECK(store.pointed("", "`libusb-win` is not there").empty());
  // The command that failed names every library; the compiler's words, one header.
  CHECK(store.pointed("FAILED: a.o\ncc -isystem " + entry + "/include -c a.c -o a.o\n"
                      "a.c:2:10: fatal error: SDL_mixer.h: No such file or directory\n") ==
        Names{"sdl2_mixer"});
  CHECK(store.pointed("a.c:2:10: fatal error: other.h: No such file or directory\n").empty());
  CHECK(store.pointed("CMake Error at macros.cmake:274 (message):\n"
                      "  \"libusb-1.0.a\" is not a .so shared library\n") == Names{"libusb"});
  CHECK(store.pointed("LINK : fatal error LNK1120\nC:\\store\\libusb-0123456789abcdef\\lib\\x.lib(a.obj)\n") ==
        Names{"libusb"});
  // What the configure said before it failed is no complaint.
  CHECK(store.pointed("-- Found LibUSB: " + store.failure.packages[0].prefix.generic_string() +
                      "/lib/libusb-1.0.a\nCMake Error at CMakeLists.txt:3 (message):\n  no\n")
            .empty());
  // Visual C++: Boost's headers name the DLL's library, and the store has the static one.
  store.add("boost", {}, {"lib/libboost_x-mt-1_93.lib"});
  const std::string boost = "libzs.lib(crc32.c.obj) : warning LNK4099: PDB 'z.pdb' was not found with "
                            "'libusb-1.0.a(a.obj)'\nLINK : fatal error LNK1104: cannot open file "
                            "'boost_x-mt-1_93.lib'\n";
  store.failure.output = "FAILED: app.exe\n" + boost;
  CHECK(mud::pointed_at({"boost", "libusb"}, mud::Error{"building `app` failed", {}}, store.failure) ==
        Names{"boost"});
  CHECK(mud::wanted_shared(store.failure.packages.back(), boost) == "libboost_x-mt-1_93.lib");
  CHECK(mud::wanted_shared(store.failure.packages.front(), boost).empty());
  store.failure.packages.pop_back();
  // A library that one of them brought.
  CHECK(store.pointed("a.c:1:10: fatal error: 'SDL.h' file not found\n") == Names{"sdl2_mixer"});
}

TEST_CASE("blame: the way back names one library, or those that may be meant") {
  Store store;
  const mud::Error error{"building `app` failed", {}};
  const std::string undo = "`mud remove libusb` undoes the add";
  const auto back = [&](const Names& now, std::optional<Names> before) {
    return mud::way_back(now, before, error, store.failure);
  };
  // What came along with an add goes with it.
  const std::map<std::string, std::string> along = {{"sdl2_mixer", "sdl2"}};
  for (const char* output : {"", "a.c:2:10: fatal error: SDL_mixer.h: No such file or directory\n"}) {
    store.failure.output = output;
    CHECK(mud::way_back({"sdl2", "sdl2_mixer", "zlib"}, Names{"zlib"}, error, store.failure, along) ==
          "the last build that worked was without `sdl2`: `mud remove sdl2` undoes the add");
  }
  store.failure.output.clear();
  CHECK(back({}, std::nullopt).empty());
  CHECK(back({"libusb"}, Names{"libusb"}).empty()); // it built with that
  CHECK(back({"libusb", "zlib"}, Names{"zlib"}) ==
        "the last build that worked was without `libusb`: " + undo);
  CHECK(back({"libusb"}, std::nullopt) ==
        "`libusb` comes from mud, not from this machine; if that is the cause, " + undo);
  CHECK(back({"libusb", "zlib"}, std::nullopt) ==
        "`libusb`, `zlib` come from mud, not from this machine; if one of them is the cause, "
        "`mud remove <name>` undoes the add");
  store.failure.output = "x.c: fatal error: 'libusb-1.0/libusb.h' file not found\n";
  CHECK(back({"libusb", "zlib"}, std::nullopt) ==
        "`libusb` from mud is the likely cause: " + undo);
  for (const char* output :
       {"CMake Error:\n  \"libusb-1.0.a\" is not a .so shared library\n",
        "CMake Error:\n  \"/store/libusb/lib/libusb-1.0.a\"\n  is not a .so shared library\n"}) {
    store.failure.output = output;
    for (const auto& before : {std::optional<Names>(), std::optional<Names>(Names{})}) {
      CHECK(back({"libusb"}, before) ==
            "this project needs `libusb` as a shared library: set `options = { BUILD_SHARED_LIBS = "
            "true }` on it in mud.toml, or " + undo);
      store.failure.packages[0].static_only = true;
      CHECK(back({"libusb"}, before) ==
            "this project needs `libusb` as a shared library, and mud can build it only as a "
            "static one: " + undo);
      store.failure.packages[0].static_only = false;
    }
  }
}

// The leak checks under a platform root that holds more than the platform, as /usr does on
// Linux: only the C and C++ runtime and toolchain and the system allowlist's packages are the
// platform's. Literal inputs in temporary folders stand in for /usr, so these run anywhere.
// Rules: docs/contracts/interception.md, "Leak checks".
#include "doctest/doctest.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"
#include "store/store.hpp"

namespace fs = std::filesystem;
using mud::Leak;
using mud::LinkItem;
using mud::PathNote;
using mud::PlatformContents;
using mud::Roots;
using mud::UnresolvedRequire;

namespace {

bool has(const std::vector<std::string>& list, const std::string& item) {
  return std::ranges::find(list, item) != list.end();
}

bool leaked(const std::vector<Leak>& leaks, const std::string& where, const fs::path& path) {
  return std::ranges::any_of(
      leaks, [&](const Leak& leak) { return leak.where == where && leak.path == path; });
}

// A stand-in /usr under `temp` with the platform's contents of a machine that has X11 and the
// C runtime, and brotli's development files besides.
struct FakeUsr {
  fs::path usr;
  fs::path lib;
  fs::path include;
  Roots roots;

  explicit FakeUsr(const fs::path& temp) : usr(temp / "usr") {
    lib = usr / "lib" / "x86_64-linux-gnu";
    include = usr / "include";
    for (const char* name : {"libm.so.6", "libX11.so.6.4.0", "libbrotlidec.so.1.1.0",
                             "libXft.so.2", "librt.a", "libstdc++.so.6", "libbrotlienc.so",
                             "libbrotlidec.a", "libzstd.so"}) {
      test::put(lib / name, "elf");
    }
    fs::create_symlink("libX11.so.6.4.0", lib / "libX11.so");
    fs::create_symlink("libbrotlidec.so.1.1.0", lib / "libbrotlidec.so");
    // A name that is the platform's, for a file that is not.
    fs::create_symlink("libbrotlidec.so.1.1.0", lib / "libGL.so");
    for (const char* header : {"stdio.h", "X11/Xlib.h", "brotli/decode.h", "zlib.h",
                               "x86_64-linux-gnu/bits/types.h", "c++/13/vector",
                               "x86_64-linux-gnu/c++/13/bits/c++config.h", "freetype2/ft2build.h",
                               "eigen3/Eigen/Dense"}) {
      test::put(include / header, "/* */");
    }
    test::put(usr / "lib/gcc/x86_64-linux-gnu/13/include/stddef.h", "/* */");
    // Debian 13's kernel headers, which /usr/include/x86_64-linux-gnu/asm links to.
    test::put(usr / "lib/linux/uapi/x86/asm/errno.h", "/* */");
    test::put(lib / "dbus-1.0/include/dbus/dbus-arch-deps.h", "/* */");
    test::put(lib / "glib-2.0/include/glibconfig.h", "/* */");
    fs::create_directories(usr / "share/wayland-protocols");

    roots.allowed = {temp / "store"};
    roots.platform = {usr};
    PlatformContents contents;
    contents.libraries = {"c", "m", "rt", "stdc++", "pthread", "X11", "xcb", "GL"};
    contents.headers = {"stdio.h", "bits", "c++", "X11", "xcb"};
    contents.include_dirs = {lib / "dbus-1.0/include"};
    contents.pc_names = {"x11", "xcb"};
    roots.platform_contents = contents;
  }
};

} // namespace

namespace {

// A 64-bit little-endian ELF file that asks the loader for `names`: its header, one segment that is
// loaded at 0x10000 and holds all of it, and the dynamic segment, whose names follow it.
std::string elf(const std::vector<std::string>& names) {
  std::string out("\x7f" "ELF\x02\x01\x01", 7);
  out.resize(64 + 2 * 56);
  const auto put = [&](std::size_t at, std::uint64_t value, std::size_t size) {
    if (out.size() < at + size) out.resize(at + size);
    for (std::size_t i = 0; i < size; ++i) out[at + i] = static_cast<char>(value >> (8 * i));
  };
  constexpr std::uint64_t base = 0x10000;
  const std::uint64_t dynamic = out.size();
  const std::uint64_t dynamic_size = 16 * (names.size() + 2);
  const std::uint64_t strings = dynamic + dynamic_size;
  std::string text(1, '\0');
  std::size_t at = dynamic;
  for (const std::string& name : names) {
    put(at, 1, 8); // DT_NEEDED
    put(at + 8, text.size(), 8);
    text += name + '\0';
    at += 16;
  }
  put(at, 5, 8); // DT_STRTAB
  put(at + 8, base + strings, 8);
  put(at + 16, 0, 16);
  out += text;
  put(0x20, 64, 8);   // the segments
  put(0x36, 56, 2);
  put(0x38, 2, 2);
  put(64, 1, 4);      // PT_LOAD
  put(64 + 8, 0, 8);
  put(64 + 16, base, 8);
  put(64 + 32, out.size(), 8);
  put(120, 2, 4);     // PT_DYNAMIC
  put(120 + 8, dynamic, 8);
  put(120 + 16, base + dynamic, 8);
  put(120 + 32, dynamic_size, 8);
  return out;
}

} // namespace

TEST_CASE("the names an ELF file asks the loader for") {
  const std::vector<std::string> names = {"libz.so.1", "libc.so.6"};
  const std::string file = elf(names);
  CHECK(mud::needed_libraries(file) == names);
  CHECK(mud::needed_libraries(elf({})).empty());
  CHECK(mud::needed_libraries("not one").empty());
  // A file cut short is read no further than it goes.
  for (std::size_t size = 0; size < file.size(); ++size) {
    CHECK(mud::needed_libraries(std::string_view(file).substr(0, size)).size() <= names.size());
  }
}

TEST_CASE("a shared library may load what mud built and the platform's, and nothing else" *
          test::unix_only) {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "foo";
  const fs::path other = temp.path / "store" / "zstd";
  test::put(other / "lib" / "libzstd.so.1", "elf");
  test::put(prefix / "lib" / "parts" / "libpart.so.2", elf({"libc.so.6"}));
  test::put(prefix / "lib" / "libfoo.so.1",
            elf({"libzstd.so.1", "libpart.so.2", "libX11.so.6", "libstdc++.so.6",
                 "libbrotlidec.so.1"}));
  const std::vector<std::string> files = {"lib/libfoo.so.1", "lib/parts/libpart.so.2"};
  const auto leaks = mud::check_shared_libraries(prefix, files, usr.roots, {prefix, other});
  REQUIRE(leaks);
  REQUIRE(leaks->size() == 1);
  CHECK(leaked(*leaks, "lib/libfoo.so.1", "libbrotlidec.so.1"));

  // Where everything under the platform's roots is the platform's, there is nothing to judge.
  Roots sdk = usr.roots;
  sdk.platform_contents.reset();
  const auto none = mud::check_shared_libraries(prefix, files, sdk, {prefix, other});
  REQUIRE(none);
  CHECK(none->empty());
}

TEST_CASE("the header check notes what a program links of the machine and refuses no header of it") {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  // CMake lets the linker write the dependencies of what it links.
  const fs::path library = usr.lib / "libbrotlidec.so";
  const std::string deps =
      "src/player: #deps 2, deps mtime 1 (VALID)\n    " +
      (usr.lib / "libstdc++.so.6").string() + "\n    " + library.string() +
      "\n\nsrc/player.o: #deps 1, deps mtime 1 (VALID)\n    " +
      (usr.include / "brotli/decode.h").string() + "\n";
  const mud::HeaderFindings findings = mud::check_headers(deps, temp.path / "build", usr.roots);
  CHECK(findings.programs_link ==
        std::vector<mud::PathNote>{{"src/player", library.generic_string()}});
  REQUIRE(findings.leaks.size() == 1);
  CHECK(findings.leaks[0].where == "src/player.o");
}

// Ninja has each word of such a path once, however many paths begin with it.
TEST_CASE("the header check reads a path with a space that the linker wrote as it is") {
  test::TempDir temp;
  const fs::path store = temp.path / "my home" / "store";
  const fs::path other = temp.path / "my own files" / "libother.a";
  for (const fs::path& file : {store / "a/lib/liba.a", store / "b/lib/libb.a", other}) {
    test::put(file, "");
  }
  mud::Roots roots;
  roots.allowed = {store, temp.path / "build"};
  const std::string deps = "ask: #deps 5, deps mtime 1 (VALID)\n    " +
                           (temp.path / "my").generic_string() +
                           "\n    home/store/a/lib/liba.a\n    home/store/b/lib/libb.a\n\n"
                           "other: #deps 3, deps mtime 1 (VALID)\n    " +
                           (temp.path / "my").generic_string() + "\n    own\n    files/libother.a\n";
  const mud::HeaderFindings findings = mud::check_headers(deps, temp.path / "build", roots);
  CHECK(findings.leaks.empty());
  CHECK(findings.programs_link ==
        std::vector<mud::PathNote>{{"other", other.generic_string()}});
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("the platform's libraries and headers come from the system .pc folder" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path dir = temp.path / "pkgconfig" / "system";
  test::put(dir / "x11.pc", "prefix=/usr\nlibdir=${prefix}/lib/x86_64-linux-gnu\n"
                            "includedir=${prefix}/include\n"
                            "Name: X11\nLibs: -L${libdir} -lX11\nCflags: -I${includedir}\n");
  test::put(dir / "alsa.pc", "prefix=/usr\nlibdir=${prefix}/lib\n"
                             "Name: alsa\nLibs: -L${libdir} -lasound\n"
                             "Libs.private: -lm -ldl -lpthread -lrt\n");
  test::put(dir / "dbus-1.pc", "prefix=/usr\nlibdir=${prefix}/lib/x86_64-linux-gnu\n"
                               "includedir=${prefix}/include\n"
                               "Name: dbus\nLibs: -L${libdir} -ldbus-1\n"
                               "Cflags: -I${includedir}/dbus-1.0 -I${libdir}/dbus-1.0/include "
                               "-I/usr/include/x86_64-linux-gnu\n");
  test::put(dir / "broken.pc", "Libs: -l${undefined}\n");

  const PlatformContents contents = mud::linux_platform_contents(dir);
  CHECK(has(contents.libraries, "X11"));
  CHECK(has(contents.libraries, "asound"));
  CHECK(has(contents.libraries, "dbus-1"));
  CHECK(has(contents.libraries, "rt"));
  CHECK(has(contents.libraries, "stdc++"));
  CHECK(has(contents.headers, "stdio.h"));
  CHECK(has(contents.headers, "libio.h")); // <stdio.h> of glibc before 2.28 includes it
  CHECK(has(contents.headers, "_G_config.h"));
  CHECK(contents.include_dirs ==
        std::vector<fs::path>{"/usr/include/dbus-1.0",
                              "/usr/lib/x86_64-linux-gnu/dbus-1.0/include"});
  CHECK(contents.pc_names == std::vector<std::string>{"alsa", "broken", "dbus-1", "x11"});
  CHECK(has(contents.headers, "X11"));
  CHECK(has(contents.headers, "libudev.h"));
  CHECK(has(contents.headers, "wayland-*"));
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("the cache check refuses a library under a platform root that is not the platform's" *
          test::unix_only) {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path store_link = temp.path / "store" / "e" / "lib" / "libdec.so";
  fs::create_directories(store_link.parent_path());
  fs::create_symlink(usr.lib / "libbrotlidec.so.1.1.0", store_link);

  std::string cache;
  cache += "MATH:FILEPATH=" + (usr.lib / "libm.so.6").string() + "\n";
  cache += "RT:FILEPATH=" + (usr.lib / "librt.a").string() + "\n";
  cache += "X11_X11_LIB:FILEPATH=" + (usr.lib / "libX11.so").string() + "\n";
  cache += "BROTLIDEC_LIBRARIES:FILEPATH=" + (usr.lib / "libbrotlidec.so").string() + "\n";
  cache += "LINKED:FILEPATH=" + (usr.lib / "libGL.so").string() + "\n";
  cache += "STORE_LINK:FILEPATH=" + store_link.string() + "\n";
  cache += "X11_Xft_LIB:FILEPATH=" + (usr.lib / "libXft.so.2").string() + "\n";
  cache += "X11_INCLUDE:PATH=" + usr.include.string() + "\n";
  cache += "X11_HEADER:FILEPATH=" + (usr.include / "X11/Xlib.h").string() + "\n";
  cache += "BROTLI_HEADER:FILEPATH=" + (usr.include / "brotli/decode.h").string() + "\n";
  cache += "FT_DIR:PATH=" + (usr.include / "freetype2").string() + "\n";
  cache += "GLIB_CONFIG_DIR:PATH=" + (usr.lib / "glib-2.0/include").string() + "\n";
  cache += "EIGEN:FILEPATH=" + (usr.include / "eigen3/Eigen/Dense").string() + "\n";
  cache += "PROTOCOLS:PATH=" + (usr.usr / "share/wayland-protocols").string() + "\n";

  const mud::CacheFindings findings = mud::check_cache(cache, usr.roots);
  std::vector<std::string> leaks;
  for (const Leak& leak : findings.leaks) {
    leaks.push_back(leak.where);
  }
  CHECK(leaks == std::vector<std::string>{"BROTLIDEC_LIBRARIES", "LINKED", "STORE_LINK",
                                          "X11_Xft_LIB", "BROTLI_HEADER", "FT_DIR",
                                          "GLIB_CONFIG_DIR", "EIGEN"});
  std::vector<std::string> noted;
  for (const PathNote& note : findings.system_paths) {
    noted.push_back(note.entry);
  }
  CHECK(noted == std::vector<std::string>{"MATH", "RT", "X11_X11_LIB", "X11_INCLUDE",
                                          "X11_HEADER", "PROTOCOLS"});

  // Unrestricted, as on macOS: everything under the platform root is noted.
  Roots open = usr.roots;
  open.platform_contents.reset();
  const mud::CacheFindings unrestricted = mud::check_cache(cache, open);
  CHECK(unrestricted.leaks.empty());
  // STORE_LINK too: a link in the store is classified where it leads.
  CHECK(unrestricted.system_paths.size() == 14);
}

TEST_CASE("the header check allows only the platform's headers and linker inputs under a platform root") {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  std::string deps = "obj.o: #deps 20, deps mtime 1 (VALID)\n";
  for (const fs::path& header :
       {usr.include / "stdio.h", usr.include / "x86_64-linux-gnu/bits/types.h",
        usr.include / "c++/13/vector", usr.include / "x86_64-linux-gnu/c++/13/bits/c++config.h",
        usr.include / "X11/Xlib.h", usr.usr / "lib/gcc/x86_64-linux-gnu/13/include/stddef.h",
        usr.usr / "lib/linux/uapi/x86/asm/errno.h", usr.lib / "dbus-1.0/include/dbus/dbus-arch-deps.h", usr.include / "brotli/decode.h",
        usr.include / "zlib.h", usr.lib / "glib-2.0/include/glibconfig.h",
        // Linker inputs, which CMake records too when the linker writes dependencies.
        usr.lib / "Scrt1.o", usr.usr / "lib/gcc/x86_64-linux-gnu/13/crtbeginS.o",
        usr.lib / "libstdc++.so.6", usr.lib / "libbrotlidec.so",
        // Clang's own headers and libc++, and LLVM's libraries beside them.
        usr.usr / "lib/llvm-18/lib/clang/18/include/stddef.h",
        usr.usr / "lib/llvm-18/include/c++/v1/vector",
        usr.usr / "lib/llvm-18/include/x86_64-pc-linux-gnu/c++/v1/__config_site",
        usr.usr / "lib/llvm-18/include/clang/AST/Decl.h",
        // What the configure read, which AUTOMOC's step depends on.
        usr.lib / "cmake/PulseAudio/PulseAudioConfig.cmake"}) {
    deps += "    " + header.string() + "\n";
  }
  const auto leaks = mud::check_headers(deps, temp.path / "build", usr.roots).leaks;
  REQUIRE(leaks.size() == 5);
  CHECK(leaks[0].path == usr.include / "brotli/decode.h");
  CHECK(leaks[1].path == usr.include / "zlib.h");
  CHECK(leaks[2].path == usr.lib / "glib-2.0/include/glibconfig.h");
  CHECK(leaks[3].path == usr.lib / "libbrotlidec.so");
  CHECK(leaks[4].path == usr.usr / "lib/llvm-18/include/clang/AST/Decl.h");
  CHECK(leaks[0].where == "obj.o");
}

TEST_CASE("a folder is not another one whose name goes on after a blank") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "ann lee" / "store" / "foo";
  fs::create_directories(temp.path / "ann" / "lib");
  fs::create_directories(prefix / "include");
  test::put(prefix / "lib/libfoo.a", "archive");
  const std::string own = prefix.generic_string();
  test::put(prefix / "lib/pkgconfig/foo.pc",
            "prefix=" + own + "\nlibdir=" + own + "/lib\nName: foo\n"
            "Libs: -L${libdir} -lfoo\nCflags: -I${prefix}/include\n");
  test::put(prefix / "lib/cmake/foo/foo-config.cmake", "set(foo_dir " + own + "/gone)\n");
  Roots roots;
  roots.allowed = {prefix};
  const auto clean = mud::check_installed_files(prefix, roots, {});
  REQUIRE(clean.has_value());
  CHECK(clean->leaks.empty());

  // The neighbour itself is still refused, with another word after it.
  const fs::path neighbour = temp.path / "ann" / "lib";
  test::put(prefix / "lib/cmake/foo/foo-config.cmake",
            "set(foo_dir " + neighbour.generic_string() + " lee)\n");
  const auto found = mud::check_installed_files(prefix, roots, {});
  REQUIRE(found.has_value());
  REQUIRE(found->leaks.size() == 1);
  CHECK(found->leaks[0].path == neighbour);
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("the installed-files check refuses what a package exports from the machine" *
          test::unix_only) {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "foo";
  const fs::path zlib = temp.path / "store" / "zlib";
  test::put(prefix / "lib/libfoo.a", "archive");
  test::put(zlib / "lib/libz.a", "archive");
  test::put(zlib / "lib/pkgconfig/zlib.pc", "Name: zlib\n");
  test::put(prefix / "lib/cmake/Foo/FooTargets.cmake",
            "set_target_properties(Foo::foo PROPERTIES INTERFACE_LINK_LIBRARIES \"" +
                (usr.lib / "libX11.so").string() + ";$<LINK_ONLY:" +
                (usr.lib / "libbrotlidec.so").string() + ">\")\n");
  test::put(prefix / "lib/pkgconfig/foo.pc",
            "prefix=" + prefix.string() +
                "\nlibdir=${prefix}/lib\n"
                "Name: foo\nLibs: -L${libdir} -lfoo\n"
                "Libs.private: -lbrotlidec -lm -lz -lX11\n"
                "Requires.private: libbrotlidec, x11 >= 1.6, zlib\n");

  const auto leaks = mud::check_installed_files(prefix, usr.roots, {zlib});
  REQUIRE(leaks.has_value());
  CHECK(leaks->leaks.size() == 2);
  CHECK(leaked(leaks->leaks, "lib/cmake/Foo/FooTargets.cmake", usr.lib / "libbrotlidec.so"));
  CHECK(leaked(leaks->leaks, "lib/pkgconfig/foo.pc", "-lbrotlidec"));
  // A required module nothing provides is recorded, not refused.
  CHECK(leaks->unresolved ==
        std::vector<UnresolvedRequire>{UnresolvedRequire{"lib/pkgconfig/foo.pc", "libbrotlidec"}});

  // Unrestricted, as on macOS: nothing under the platform root is refused.
  Roots open = usr.roots;
  open.platform_contents.reset();
  const auto unrestricted = mud::check_installed_files(prefix, open, {zlib});
  REQUIRE(unrestricted.has_value());
  CHECK(unrestricted->leaks.empty());
  // Without the platform's .pc files, x11 is provided by nothing either.
  CHECK(unrestricted->unresolved ==
        std::vector<UnresolvedRequire>{{"lib/pkgconfig/foo.pc", "libbrotlidec"},
                                       {"lib/pkgconfig/foo.pc", "x11"}});
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("a .pc file cannot bring a library or headers of the machine through what it spells" *
          test::unix_only) {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "foo";
  test::put(prefix / "lib/libfoo.a", "archive");
  fs::create_symlink(usr.lib / "libzstd.so", prefix / "lib/libzstd.so");
  const std::string head = "prefix=" + prefix.string() + "\nplatform=" + usr.usr.string() +
                           "\nmachine=" + usr.lib.string() + "\nName: foo\n";
  const auto refused = [&](const std::string& fields) {
    test::put(prefix / "lib/pkgconfig/foo.pc", head + fields + "\n");
    const auto found = mud::check_installed_files(prefix, usr.roots);
    REQUIRE(found.has_value());
    std::vector<std::string> paths;
    for (const Leak& leak : found->leaks) {
      paths.push_back(leak.path.string());
    }
    return paths;
  };
  using Paths = std::vector<std::string>;

  // The folder of the machine's libraries does not make them the entry's; nor does a link.
  CHECK(refused("Libs: -L${prefix}/lib -L${machine} -lfoo -lbrotlidec") == Paths{"-lbrotlidec"});
  CHECK(refused("Libs: -L${prefix}/lib -lfoo -lzstd") == Paths{"-lzstd"});
  CHECK(refused("Libs: -L${machine} -lX11 -lm") == Paths{});
  // A library with its version before the extension, by either name.
  test::put(prefix / "lib/libtern.1.dylib", "library");
  CHECK(refused("Libs: -L${prefix}/lib -ltern") == Paths{});
  CHECK(refused("Libs: -L${prefix}/lib -ltern.1") == Paths{});
  CHECK(refused("Libs: -L${prefix}/lib -ltern.2") == Paths{"-ltern.2"});
  // Other spellings of `-l`.
  CHECK(refused("Libs: -l brotlidec") == Paths{"-lbrotlidec"});
  CHECK(refused("Libs: -Wl,-Bstatic,-lbrotlidec,-Bdynamic") == Paths{"-lbrotlidec"});
  // Paths that exist only once the variables are filled in.
  CHECK(refused("Libs: ${machine}/libbrotlidec.so") == Paths{(usr.lib / "libbrotlidec.so").string()});
  CHECK(refused("Cflags: -I${platform}/include/freetype2") ==
        Paths{(usr.include / "freetype2").string()});
  // A package's include folder that is not under include/.
  CHECK(refused("Cflags: -I${machine}/glib-2.0/include") ==
        Paths{(usr.lib / "glib-2.0/include").string()});
  CHECK(refused("Cflags: -I${machine}/dbus-1.0/include -I${platform}/include") == Paths{});
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("a .pc file that looks for its own library in the wrong folder is reported, not refused" *
          test::unix_only) {
  // As mimalloc 3.4 writes mimalloc.pc: `lib`, with the static library in `lib/mimalloc-3.4`.
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "mimalloc";
  test::put(prefix / "lib/mimalloc-3.4/libmimalloc.a", "archive");
  test::put(prefix / "lib/pkgconfig/mimalloc.pc",
            "prefix=" + prefix.string() +
                "\nlibdir=${prefix}/lib\nName: mimalloc\nLibs: -L${libdir} -lmimalloc\n"
                "Libs.private: -lpthread -lbrotlidec\n");

  const auto found = mud::check_installed_files(prefix, usr.roots);
  REQUIRE(found.has_value());
  REQUIRE(found->misplaced.size() == 1);
  CHECK(found->misplaced.front().file == "lib/pkgconfig/mimalloc.pc");
  CHECK(found->misplaced.front().flag == "-lmimalloc");
  CHECK(found->misplaced.front().library == "lib/mimalloc-3.4/libmimalloc.a");
  // A library the entry does not hold is still the machine's.
  REQUIRE(found->leaks.size() == 1);
  CHECK(leaked(found->leaks, "lib/pkgconfig/mimalloc.pc", "-lbrotlidec"));

  // In the folder the file names, there is nothing to say.
  test::put(prefix / "lib/libmimalloc.a", "archive");
  const auto placed = mud::check_installed_files(prefix, usr.roots);
  REQUIRE(placed.has_value());
  CHECK(placed->misplaced.empty());
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("a .pc flag that holds a CMake list is reported, not refused, on every machine" *
          test::unix_only) {
  // As assimp writes assimp.pc on Linux: FindZLIB's `optimized;<lib>;debug;<lib>` after `-l`.
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "assimp";
  const fs::path zlib = temp.path / "store" / "zlib";
  test::put(prefix / "lib/libassimp.a", "archive");
  test::put(zlib / "lib/libz.a", "archive");
  test::put(zlib / "lib/pkgconfig/zlib.pc", "Name: zlib\n");
  const std::string list = "-loptimized;" + (zlib / "lib/libz.a").string() + ";debug;" +
                           (zlib / "lib/libz.a").string();
  test::put(prefix / "lib/pkgconfig/assimp.pc",
            "prefix=" + prefix.string() +
                "\nlibdir=${prefix}/lib\nName: assimp\nLibs: -L${libdir} -lassimp\n"
                "Libs.private: " + list + "\n");

  Roots open = usr.roots;
  open.platform_contents.reset();
  for (const Roots* roots : std::initializer_list<const Roots*>{&usr.roots, &open}) {
    const auto found = mud::check_installed_files(prefix, *roots, {zlib});
    REQUIRE(found.has_value());
    CHECK(found->leaks.empty());
    REQUIRE(found->list_flags.size() == 1);
    CHECK(found->list_flags.front().file == "lib/pkgconfig/assimp.pc");
    CHECK(found->list_flags.front().flag == list);
  }

  // A path from the machine inside such a list is still a leak.
  test::put(prefix / "lib/pkgconfig/assimp.pc",
            "prefix=" + prefix.string() + "\nName: assimp\nLibs: -L${prefix}/lib -lassimp\n"
            "Libs.private: -loptimized;" + (usr.lib / "libbrotlidec.so").string() + "\n");
  const auto machine = mud::check_installed_files(prefix, usr.roots, {zlib});
  REQUIRE(machine.has_value());
  CHECK(leaked(machine->leaks, "lib/pkgconfig/assimp.pc", usr.lib / "libbrotlidec.so"));
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("a required module nothing provides gets the same answer with and without the "
          "machine's .pc file" * test::unix_only) {
  // As gRPC installs grpc++.pc: `openssl` is required whatever its SSL provider is, and it is
  // built with its own copy. A loaded machine has an openssl.pc under /usr, a minimal one not.
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "grpc";
  const fs::path zlib = temp.path / "store" / "zlib";
  test::put(prefix / "lib/libgrpc++.a", "archive");
  test::put(zlib / "lib/pkgconfig/zlib.pc", "Name: zlib\n");
  test::put(prefix / "lib/pkgconfig/grpc++.pc",
            "prefix=" + prefix.string() +
                "\nName: gRPC++\nLibs: -L${prefix}/lib -lgrpc++\n"
                "Requires: x11\n"
                "Requires.private: openssl, zlib\n");

  const auto minimal = mud::check_installed_files(prefix, usr.roots, {zlib});
  test::put(usr.lib / "pkgconfig/openssl.pc", "Name: OpenSSL\nLibs: -lssl\n");
  test::put(usr.usr / "lib/pkgconfig/openssl.pc", "Name: OpenSSL\nLibs: -lssl\n");
  const auto loaded = mud::check_installed_files(prefix, usr.roots, {zlib});
  REQUIRE(minimal.has_value());
  REQUIRE(loaded.has_value());
  CHECK(minimal->leaks.empty());
  CHECK(loaded->leaks.empty());
  const std::vector<UnresolvedRequire> expected = {{"lib/pkgconfig/grpc++.pc", "openssl"}};
  CHECK(minimal->unresolved == expected);
  CHECK(loaded->unresolved == expected);

  // A path from the machine inside a .pc file stays a leak.
  const fs::path opt = temp.path / "opt/lib";
  fs::create_directories(opt);
  test::put(prefix / "lib/pkgconfig/grpc.pc",
            "Name: gRPC\nLibs: -L" + opt.string() + " -L${pcfiledir}/.. -lgrpc\n");
  test::put(prefix / "lib/libgrpc.a", "archive");
  const auto leaking = mud::check_installed_files(prefix, usr.roots, {zlib});
  REQUIRE(leaking.has_value());
  CHECK(leaking->leaks.size() == 1);
  CHECK(leaked(leaking->leaks, "lib/pkgconfig/grpc.pc", opt));
}

// Windows: a Linux platform root, with `.so` names and POSIX paths.
TEST_CASE("the link check refuses what a target would link from the machine" *
          test::unix_only) {
  test::TempDir temp;
  const FakeUsr usr(temp.path);
  const fs::path prefix = temp.path / "store" / "foo";
  test::put(prefix / "lib/libfoo.a", "archive");
  const fs::path object = temp.path / "machine" / "mach.o";
  test::put(object, "object");

  const std::vector<LinkItem> links = {
      {"Foo::foo", (prefix / "lib/libfoo.a").string()},
      {"Foo::foo", (usr.lib / "libX11.so").string()},
      {"Foo::foo", (usr.lib / "libbrotlidec.so").string()},
      {"Foo::foo", (usr.lib / "libGL.so").string()},
      {"Foo::foo", "-lm"},
      {"Foo::foo", "-lbrotlidec"},
      {"Foo::foo", "-ladvapi32"}, // not on this platform at all: cannot have been picked up
      {"Foo::foo", "backtrace"},  // the compiler's own
      {"Foo::foo", "pthread"},
      {"Foo::foo", "$<LINK_ONLY:brotlienc>"},
      {"Foo::foo", "$<$<CONFIG:Debug>:zstd>"},
      {"Foo::foo", "$<BUILD_INTERFACE:ignored>"},
      {"Foo::foo", "foo"},
      {"Foo::foo", "-pthread"},
      {"Foo::foo", "Missing::target"},
      {"Foo::bar", "-l:libbrotlidec.a"},
      // Several flags in one item, and flags inside one.
      {"Foo::baz", "-lm -lbrotlidec"},
      {"Foo::baz", "SHELL:-Wl,--whole-archive -lbrotlienc -Wl,--no-whole-archive"},
      {"Foo::baz", "LINKER:-Bstatic,-lzstd"},
      {"Foo::baz", "-Wl,-Bstatic," + (usr.lib / "libbrotlidec.a").string()},
      {"Foo::baz", "-Wl,-u,zstd"},
      // An object of another folder of the machine; one of the platform's is the toolchain's.
      {"Foo::baz", object.string()},
      {"Foo::baz", (usr.lib / "Scrt1.o").string()},
  };
  const std::vector<Leak> leaks = mud::check_links(links, usr.roots, {prefix});
  std::vector<std::string> refused;
  for (const Leak& leak : leaks) {
    refused.push_back(leak.where + " " + leak.path.string());
  }
  CHECK(refused == std::vector<std::string>{"Foo::foo " + (usr.lib / "libbrotlidec.so").string(),
                                            "Foo::foo " + (usr.lib / "libGL.so").string(),
                                            "Foo::foo -lbrotlidec", "Foo::foo brotlienc",
                                            "Foo::foo zstd", "Foo::bar -l:libbrotlidec.a",
                                            "Foo::baz -lbrotlidec", "Foo::baz -lbrotlienc",
                                            "Foo::baz -lzstd",
                                            "Foo::baz " + (usr.lib / "libbrotlidec.a").string(),
                                            "Foo::baz " + object.string()});

  // In the variables a package gives its users, folders too.
  refused.clear();
  for (const Leak& leak : mud::check_variables(
           {{"FOO_LIBRARIES", (prefix / "lib/libfoo.a").string()},
            {"FOO_LIBRARIES", "-lbrotlidec"},
            {"FOO_LIBRARIES", "optimized"},
            {"foo_libs", "-lfoo -lzstd -lm"},
            {"FOO_LIBRARY", (usr.lib / "libbrotlidec.so").string()},
            {"FOO_LIBRARY_DIRS", usr.lib.string()},
            {"FOO_INCLUDE_DIRS", (prefix / "include").string()},
            {"FOO_INCLUDE_DIRS", usr.include.string()},
            {"FOO_INCLUDE_DIRS", (usr.include / "X11").string()},
            {"FOO_INCLUDE_DIRS", (usr.include / "freetype2").string()},
            {"FOO_INCLUDE_DIR", object.parent_path().string()}},
           usr.roots, {prefix})) {
    refused.push_back(leak.where + " " + leak.path.string());
  }
  CHECK(refused == std::vector<std::string>{
                       "FOO_INCLUDE_DIRS " + (usr.include / "freetype2").string(),
                       "FOO_INCLUDE_DIR " + object.parent_path().string(),
                       "FOO_LIBRARIES -lbrotlidec", "foo_libs -lzstd",
                       "FOO_LIBRARY " + (usr.lib / "libbrotlidec.so").string()});

  Roots open = usr.roots;
  open.platform_contents.reset();
  const std::vector<Leak> outside = mud::check_links(links, open, {prefix});
  REQUIRE(outside.size() == 1);
  CHECK(outside[0].path == object);
}

#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"
#include "store/store.hpp"

namespace fs = std::filesystem;
using mud::CacheFindings;
using mud::Leak;
using mud::PathNote;
using mud::Roots;

namespace {

fs::path make_executable(const fs::path& file, const std::string& content = "#!/bin/sh\n") {
  test::put(file, content);
  fs::permissions(file, fs::perms::owner_all);
  return file;
}

} // namespace

TEST_CASE("check_cache classifies paths by the four-row rule and skips false positives") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  const fs::path toolchain_file = temp.path / "toolchain.cmake";
  const fs::path platform = temp.path / "sdk";
  const fs::path outside = temp.path / "outside";
  fs::create_directories(store);
  fs::create_directories(platform / "usr/lib");
  fs::create_directories(platform / "usr/include");
  fs::create_directories(outside / "lib");
  fs::create_directories(outside / "include");
  fs::create_directories(outside / "bin");
  fs::create_directories(outside / "Frameworks/Bad.framework");

  test::put(toolchain_file, "# tc\n");
  const fs::path store_lib = store / "zlib/lib/libz.a";
  test::put(store_lib, "archive");
  const fs::path linked_to_store = outside / "link_to_store.a";
  fs::create_symlink(store_lib, linked_to_store);

  // Windows knows a program by its extension.
  const std::string exe = test::on_windows ? ".exe" : "";
  const fs::path tool_prog = make_executable(outside / ("bin/my-awk" + exe));
  const fs::path platform_tool = make_executable(platform / ("usr/bin/awk" + exe));
  const fs::path platform_lib = platform / "usr/lib/libz.tbd";
  test::put(platform_lib, "tbd");
  const fs::path platform_so_exec = make_executable(platform / "usr/lib/libm.so.6", "elf");

  const fs::path leaked_a = outside / "lib/libpng.a";
  test::put(leaked_a, "archive");
  const fs::path leaked_a_exec = make_executable(outside / "lib/libexec.a", "archive");
  const fs::path leaked_tbd_exec = make_executable(outside / "lib/libexec.tbd", "tbd");
  const fs::path leaked_lib_exec = make_executable(outside / "lib/exec.lib", "lib");
  const fs::path leaked_so_exec = make_executable(outside / "lib/libfoo.so.1.2.3", "elf");
  const fs::path leaked_dylib_exec = make_executable(outside / "lib/libbar.16.dylib", "macho");
  const fs::path leaked_dll_exec = make_executable(outside / "lib/baz.dll", "pe");
  const fs::path leaked_inc_dir = outside / "include";
  const fs::path leaked_fw_dir = outside / "Frameworks/Bad.framework";
  const fs::path missing_path = outside / "lib/does-not-exist.a";

  Roots roots;
  roots.allowed = {store, toolchain_file};
  roots.platform = {platform};

  std::string cache;
  cache += "# CMakeCache comment\n";
  cache += "// Description comment\n";
  cache += "CMAKE_TOOLCHAIN_FILE:FILEPATH=" + toolchain_file.string() + "\n";
  cache += "ZLIB_LIBRARY:FILEPATH=" + store_lib.string() + "\n";
  cache += "SYMLINK_ALLOWED:FILEPATH=" + linked_to_store.string() + "\n";
  cache += "AWK_EXECUTABLE:FILEPATH=" + tool_prog.string() + "\n";
  cache += "PLATFORM_AWK:FILEPATH=" + platform_tool.string() + "\n";
  cache += "SYS_ZLIB:FILEPATH=" + platform_lib.string() + "\n";
  cache += "SYS_LIBM:FILEPATH=" + platform_so_exec.string() + "\n";
  cache += "MULTI:FILEPATH=" + store_lib.string() + ";" + leaked_a.string() + ";" +
           missing_path.string() + ";relative/path.a;FOO-NOTFOUND\n";
  cache += "EXEC_A:FILEPATH=" + leaked_a_exec.string() + "\n";
  cache += "EXEC_TBD:FILEPATH=" + leaked_tbd_exec.string() + "\n";
  cache += "EXEC_LIB:FILEPATH=" + leaked_lib_exec.string() + "\n";
  cache += "EXEC_SO:FILEPATH=" + leaked_so_exec.string() + "\n";
  cache += "EXEC_DYLIB:FILEPATH=" + leaked_dylib_exec.string() + "\n";
  cache += "EXEC_DLL:FILEPATH=" + leaked_dll_exec.string() + "\n";
  cache += "LEAK_INC:PATH=" + leaked_inc_dir.string() + "\r\n";
  cache += "LEAK_FW:PATH=" + leaked_fw_dir.string() + "\n";
  // Non-FILEPATH/PATH entries must be ignored even when pointing outside the roots.
  cache += "IGNORED_INTERNAL:INTERNAL=" + leaked_a.string() + "\n";
  cache += "IGNORED_STRING:STRING=" + leaked_a.string() + "\n";
  cache += "IGNORED_STATIC:STATIC=" + leaked_a.string() + "\n";
  cache += "IGNORED_UNINITIALIZED:UNINITIALIZED=" + leaked_a.string() + "\n";
  cache += "IGNORED_UNTYPED=" + leaked_a.string() + "\n";
  // Where a build writes, not what it took: CMake's default prefix of a nested build.
  cache += "CMAKE_INSTALL_PREFIX:PATH=" + outside.string() + "\n";
  cache += "CMAKE_STAGING_PREFIX:PATH=" + outside.string() + "\n";
  cache += "CMAKE_INSTALL_LIBDIR:PATH=" + leaked_inc_dir.string() + "\n";

  const CacheFindings findings = mud::check_cache(cache, roots);

  REQUIRE(findings.tools_used.size() == 2);
  CHECK(findings.tools_used[0] == PathNote{"AWK_EXECUTABLE", tool_prog.string()});
  CHECK(findings.tools_used[1] == PathNote{"PLATFORM_AWK", platform_tool.string()});

  REQUIRE(findings.system_paths.size() == 2);
  CHECK(findings.system_paths[0] == PathNote{"SYS_ZLIB", platform_lib.string()});
  CHECK(findings.system_paths[1] == PathNote{"SYS_LIBM", platform_so_exec.string()});

  REQUIRE(findings.leaks.size() == 9);
  CHECK(findings.leaks[0].where == "MULTI");
  CHECK(findings.leaks[0].path == leaked_a);
  CHECK(findings.leaks[1].where == "EXEC_A");
  CHECK(findings.leaks[1].path == leaked_a_exec);
  CHECK(findings.leaks[2].where == "EXEC_TBD");
  CHECK(findings.leaks[2].path == leaked_tbd_exec);
  CHECK(findings.leaks[3].where == "EXEC_LIB");
  CHECK(findings.leaks[3].path == leaked_lib_exec);
  CHECK(findings.leaks[4].where == "EXEC_SO");
  CHECK(findings.leaks[4].path == leaked_so_exec);
  CHECK(findings.leaks[5].where == "EXEC_DYLIB");
  CHECK(findings.leaks[5].path == leaked_dylib_exec);
  CHECK(findings.leaks[6].where == "EXEC_DLL");
  CHECK(findings.leaks[6].path == leaked_dll_exec);
  CHECK(findings.leaks[7].where == "LEAK_INC");
  CHECK(findings.leaks[7].path == leaked_inc_dir);
  CHECK(findings.leaks[8].where == "LEAK_FW");
  CHECK(findings.leaks[8].path == leaked_fw_dir);
}

// Windows: the POSIX platform roots /usr and /lib, and /usr/bin/env.
TEST_CASE("check_cache does not flag programs in /usr/bin and subtracts ignored prefixes" *
          test::unix_only) {
  Roots roots;
  roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};

  SUBCASE("real program in /usr/bin is recorded as a tool, not a leak or system path") {
    const fs::path env_prog = "/usr/bin/env";
    REQUIRE(fs::exists(env_prog));
    const CacheFindings findings =
        mud::check_cache("ENV_PROG:FILEPATH=" + env_prog.string() + "\n", roots);
    CHECK(findings.leaks.empty());
    CHECK(findings.system_paths.empty());
    REQUIRE(findings.tools_used.size() == 1);
    CHECK(findings.tools_used[0] == PathNote{"ENV_PROG", env_prog.string()});
  }

  SUBCASE("/usr/local is subtracted from /usr platform root") {
    if (fs::exists("/usr/local")) {
      const CacheFindings findings =
          mud::check_cache("BAD_DIR:PATH=/usr/local\n", roots);
      CHECK(findings.system_paths.empty());
      CHECK(findings.tools_used.empty());
      REQUIRE(findings.leaks.size() == 1);
      CHECK(findings.leaks[0].where == "BAD_DIR");
      CHECK(findings.leaks[0].path == "/usr/local");

      // Ignored prefixes remain leaks even when a broader or matching allowed root contains them.
      Roots with_broader_allowed = roots;
      with_broader_allowed.allowed = {"/usr", "/usr/local"};
      const CacheFindings broader_findings =
          mud::check_cache("BAD_ALLOWED:PATH=/usr/local\n", with_broader_allowed);
      CHECK(broader_findings.system_paths.empty());
      CHECK(broader_findings.tools_used.empty());
      REQUIRE(broader_findings.leaks.size() == 1);
      CHECK(broader_findings.leaks[0].where == "BAD_ALLOWED");
      CHECK(broader_findings.leaks[0].path == "/usr/local");
      // A symlink inside a platform root that resolves to /usr/local is still rejected.
      test::TempDir temp;
      const fs::path fake_plat = temp.path / "plat";
      fs::create_directories(fake_plat);
      const fs::path bad_link = fake_plat / "escape";
      fs::create_directory_symlink("/usr/local", bad_link);
      Roots sym_roots;
      sym_roots.platform = {fake_plat};
      const CacheFindings sym_findings =
          mud::check_cache("ESCAPE:PATH=" + bad_link.string() + "\n", sym_roots);
      CHECK(sym_findings.system_paths.empty());
      REQUIRE(sym_findings.leaks.size() == 1);
      CHECK(sym_findings.leaks[0].where == "ESCAPE");
      CHECK(sym_findings.leaks[0].path == bad_link);
    }
  }

  SUBCASE("sibling prefix boundary is respected") {
    test::TempDir temp;
    const fs::path root = temp.path / "usr";
    const fs::path sibling = temp.path / "usr2";
    test::put(root / "ok.a", "ok");
    test::put(sibling / "bad.a", "bad");

    Roots local_roots;
    local_roots.allowed = {root};
    const CacheFindings findings = mud::check_cache(
        "OK:FILEPATH=" + (root / "ok.a").string() + "\n"
        "BAD:FILEPATH=" + (sibling / "bad.a").string() + "\n",
        local_roots);
    REQUIRE(findings.leaks.size() == 1);
    CHECK(findings.leaks[0].where == "BAD");
    CHECK(findings.leaks[0].path == sibling / "bad.a");
  }
}

TEST_CASE("check_cache treats framework binaries and non-numeric .so versions as libraries") {
  test::TempDir temp;
  const fs::path platform = temp.path / "sdk";
  const fs::path outside = temp.path / "outside";

  const fs::path leaked_fw_bin =
      make_executable(outside / "Evil.framework/Versions/A/Evil", "macho");
  const fs::path leaked_fw_link = outside / "bin/evil_link";
  fs::create_directories(outside / "bin");
  fs::create_symlink(leaked_fw_bin, leaked_fw_link);

  const fs::path platform_fw_bin =
      make_executable(platform / "System/Library/Frameworks/Core.framework/Versions/A/Core",
                      "macho");

  const fs::path leaked_zlib_ng =
      make_executable(outside / "lib/libz.so.1.3.1.zlib-ng", "elf");
  const fs::path leaked_so_alpha = make_executable(outside / "lib/libfoo.so.1a", "elf");
  const fs::path platform_so_alpha =
      make_executable(platform / "usr/lib/libbar.so.2beta", "elf");

  Roots roots;
  roots.platform = {platform};

  std::string cache;
  cache += "EVIL_FW:FILEPATH=" + leaked_fw_bin.string() + "\n";
  cache += "EVIL_FW_LINK:FILEPATH=" + leaked_fw_link.string() + "\n";
  cache += "SYS_FW:FILEPATH=" + platform_fw_bin.string() + "\n";
  cache += "ZLIB_NG:FILEPATH=" + leaked_zlib_ng.string() + "\n";
  cache += "SO_ALPHA:FILEPATH=" + leaked_so_alpha.string() + "\n";
  cache += "SYS_SO_ALPHA:FILEPATH=" + platform_so_alpha.string() + "\n";

  const CacheFindings findings = mud::check_cache(cache, roots);
  CHECK(findings.tools_used.empty());

  REQUIRE(findings.system_paths.size() == 2);
  CHECK(findings.system_paths[0] == PathNote{"SYS_FW", platform_fw_bin.string()});
  CHECK(findings.system_paths[1] == PathNote{"SYS_SO_ALPHA", platform_so_alpha.string()});

  REQUIRE(findings.leaks.size() == 4);
  CHECK(findings.leaks[0].where == "EVIL_FW");
  CHECK(findings.leaks[0].path == leaked_fw_bin);
  CHECK(findings.leaks[1].where == "EVIL_FW_LINK");
  CHECK(findings.leaks[1].path == leaked_fw_link);
  CHECK(findings.leaks[2].where == "ZLIB_NG");
  CHECK(findings.leaks[2].path == leaked_zlib_ng);
  CHECK(findings.leaks[3].where == "SO_ALPHA");
  CHECK(findings.leaks[3].path == leaked_so_alpha);
}

TEST_CASE("check_headers rejects ignored prefixes even under broader allowed roots") {
  Roots roots;
  roots.allowed = {
      "/",
      "/usr",
      "/usr/local",
      "/opt",
      "/opt/homebrew",
      "/opt/local",
      "/home/linuxbrew/.linuxbrew",
      "/opt/homebrew/bin/mud-no-such-ninja",
      "/usr/local/mud-no-such-store",
  };
  roots.platform = {"/usr"};

  const std::string deps =
      "obj.o: #deps 7, deps mtime 1 (VALID)\n"
      "    /usr/local/include/mud-no-such.h\n"
      "    /opt/homebrew/include/mud-no-such.h\n"
      "    /opt/local/include/mud-no-such.h\n"
      "    /home/linuxbrew/.linuxbrew/include/mud-no-such.h\n"
      "    /opt/homebrew/bin/mud-no-such-ninja\n"
      "    /usr/local/mud-no-such-store/include/ok.h\n"
      "    /usr/include/mud-no-such-sys.h\n";

  const std::vector<Leak> leaks = mud::check_headers(deps, "/mud-no-such/build", roots).leaks;
  REQUIRE(leaks.size() == 4);
  CHECK(leaks[0].path == "/usr/local/include/mud-no-such.h");
  CHECK(leaks[1].path == "/opt/homebrew/include/mud-no-such.h");
  CHECK(leaks[2].path == "/opt/local/include/mud-no-such.h");
  CHECK(leaks[3].path == "/home/linuxbrew/.linuxbrew/include/mud-no-such.h");
}

// Windows: POSIX header paths under the platform roots /usr and /lib.
#ifdef _WIN32
TEST_CASE("check_headers reads paths that the compiler wrote in the code page of its console") {
  test::TempDir temp;
  const fs::path store = temp.path / "store \xC3\xA9";
  test::put(store / "a.h", "");
  Roots roots;
  roots.allowed = {store};
  // In UTF-8, then with the byte that stands for the letter in every OEM code page of the West.
  const std::string folder = temp.path.string();
  const std::string deps = "a.obj: #deps 3, deps mtime 1700000000 (VALID)\n"
                           "    " + folder + "\\store \xC3\xA9\\a.h\n"
                           "    " + folder + "\\store \x82\\a.h\n"
                           "    " + folder + "\\other \x82\\b.h\n";
  const std::vector<Leak> leaks = mud::check_headers(deps, temp.path, roots).leaks;
  REQUIRE(leaks.size() == 1);
  CHECK(leaks[0].path == temp.path / "other \xC3\xA9" / "b.h");
}
#endif

TEST_CASE("check_headers validates ninja -t deps output against roots and ignored prefixes" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path allowed = temp.path / "store";
  const fs::path src_dir = temp.path / "src";
  const fs::path build_dir = temp.path / "build";
  const fs::path outside = temp.path / "outside";
  test::put(allowed / "inc/ok.h", "");
  fs::create_directories(src_dir);
  fs::create_directories(build_dir);
  fs::create_directories(outside);
  const fs::path link_to_allowed = outside / "sym.h";
  fs::create_symlink(allowed / "inc/ok.h", link_to_allowed);

  Roots roots;
  roots.allowed = {allowed, src_dir, build_dir};
  roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};

  const std::string deps =
      "CMakeFiles/mylib.dir/src/a.cpp.o: #deps 14, deps mtime 1700000000 (VALID)\n"
      "    ../src/a.cpp\n"
      "    generated/config.h\n"
      "    ../outside/relative_leak.h\n"
      "    " + (allowed / "inc/ok.h").string() + "\n"
      "    " + link_to_allowed.string() + "\n"
      "    /usr/include/stdio.h\n"
      "    /lib/x86_64-linux-gnu/foo.h\n"
      "    /lib32/bar.h\n"
      "    /lib64/baz.h\n"
      "    /usr/local/include/leaked_local.h\n"
      "    /usr/include/../local/include/traversal.h\n"
      "    /opt/homebrew/include/png.h\n"
      "    /opt/local/include/macports.h\n"
      "    /home/linuxbrew/.linuxbrew/include/brew.h\n"
      "\n"
      "CMakeFiles/mylib.dir/src/b.cpp.o: #deps 4, deps mtime 1700000001 (VALID)\r\n"
      "    /opt/homebrew/include/png.h\r\n"
      "    /usr2/include/not_usr.h\r\n"
      "    ../../../../../../../../somewhere/include/escaped.h\r\n"
      "\n"
      "CMakeFiles/mylib.dir/src/c.cpp.o: deps not found\n";

  const std::vector<Leak> leaks = mud::check_headers(deps, build_dir, roots).leaks;

  REQUIRE(leaks.size() == 8);
  CHECK(leaks[0].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[0].path == outside / "relative_leak.h");
  CHECK(leaks[1].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[1].path == "/usr/local/include/leaked_local.h");
  CHECK(leaks[2].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[2].path == "/usr/include/../local/include/traversal.h");
  // Deduplicated across a.cpp.o and b.cpp.o, reporting the first object file.
  CHECK(leaks[3].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[3].path == "/opt/homebrew/include/png.h");
  CHECK(leaks[4].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[4].path == "/opt/local/include/macports.h");
  CHECK(leaks[5].where == "CMakeFiles/mylib.dir/src/a.cpp.o");
  CHECK(leaks[5].path == "/home/linuxbrew/.linuxbrew/include/brew.h");
  CHECK(leaks[6].where == "CMakeFiles/mylib.dir/src/b.cpp.o");
  CHECK(leaks[6].path == "/usr2/include/not_usr.h");
  CHECK(leaks[7].where == "CMakeFiles/mylib.dir/src/b.cpp.o");
  CHECK(leaks[7].path == "/somewhere/include/escaped.h");
}

TEST_CASE("check_installed_files inspects .cmake, .pc and .cps files and avoids false positives") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store/pkg";
  const fs::path platform = temp.path / "sdk";
  const fs::path decoy = temp.path / "decoy";
  const fs::path spaced_decoy = temp.path / "my decoy/libfoo.a";

  test::put(prefix / "lib/libpkg.a", "a");
  test::put(platform / "usr/lib/libz.tbd", "tbd");
  test::put(decoy / "lib/libbad.a", "bad");
  test::put(decoy / "include/bad.h", "bad");
  test::put(spaced_decoy, "bad");

  // .cmake with allowed, platform, non-existent, variable-prefixed, bare "/", comment, and leaked paths
  test::put(prefix / "lib/cmake/Pkg/PkgTargets.cmake",
            "# Comment mentioning " + (decoy / "lib/libbad.a").generic_string() + "\n"
            "set(SEP \"/\")\n"
            "set(URL \"https://example.com/bin/foo\")\n"
            "set(_IMPORT_PREFIX \"" + prefix.generic_string() + "\")\n"
            "set(PKG_BIN \"${_IMPORT_PREFIX}/bin\")\n"
            "set(PKG_MISSING \"/definitely/does/not/exist/libfoo.a\")\n"
            "set_target_properties(Pkg::Pkg PROPERTIES\n"
            "  INTERFACE_LINK_LIBRARIES \"" + (prefix / "lib/libpkg.a").generic_string() + ";" +
            (platform / "usr/lib/libz.tbd").generic_string() + ";$<LINK_ONLY:" +
            (decoy / "lib/libbad.a").generic_string() + ">;" + spaced_decoy.generic_string() + ";" +
            (decoy / "lib/libbad.a").generic_string() + "\"\n"
            ")\n");

  // .pc with variable expansion, comment, flags and leaked paths
  test::put(prefix / "lib/pkgconfig/pkg.pc",
            "# prefix=" + decoy.generic_string() + "\n"
            "prefix=" + prefix.generic_string() + "\n"
            "bindir=${prefix}/bin\n"
            "Libs: -L" + (decoy / "lib").generic_string() + " -Wl,-rpath," + (decoy / "lib").generic_string() +
            " -lpkg\n"
            "Cflags: -I" + (decoy / "include").generic_string() + "\n");

  // .cps JSON file
  test::put(prefix / "lib/cps/pkg.cps",
            "{\n"
            "  \"name\": \"pkg\",\n"
            "  \"components\": {\n"
            "    \"pkg\": {\n"
            "      \"location\": \"" + (prefix / "lib/libpkg.a").generic_string() + "\",\n"
            "      \"includes\": [\"" + (decoy / "include").generic_string() + "\"],\n"
            "      \"link_flags\": [\"-L" + (decoy / "lib").generic_string() + "\"]\n"
            "    }\n"
            "  }\n"
            "}\n");

  // Unrelated files (documentation, headers) must not be scanned.
  test::put(prefix / "share/doc/README.md",
            "Installed against " + (decoy / "lib/libbad.a").generic_string() + "\n");
  test::put(prefix / "include/pkg.h",
            "// " + (decoy / "lib/libbad.a").generic_string() + "\n");

  Roots roots;
  roots.allowed = {prefix};
  roots.platform = {platform};

  const auto leaks = mud::check_installed_files(prefix, roots);
  REQUIRE(leaks.has_value());
  REQUIRE(leaks->leaks.size() == 6);

  // Sorted by relative file path: lib/cmake/Pkg/PkgTargets.cmake, lib/cps/pkg.cps, lib/pkgconfig/pkg.pc
  CHECK(leaks->leaks[0].where == "lib/cmake/Pkg/PkgTargets.cmake");
  CHECK(leaks->leaks[0].path == decoy / "lib/libbad.a");
  CHECK(leaks->leaks[1].where == "lib/cmake/Pkg/PkgTargets.cmake");
  CHECK(leaks->leaks[1].path == spaced_decoy);

  CHECK(leaks->leaks[2].where == "lib/cps/pkg.cps");
  CHECK(leaks->leaks[2].path == decoy / "include");
  CHECK(leaks->leaks[3].where == "lib/cps/pkg.cps");
  CHECK(leaks->leaks[3].path == decoy / "lib");

  CHECK(leaks->leaks[4].where == "lib/pkgconfig/pkg.pc");
  CHECK(leaks->leaks[4].path == decoy / "lib");
  CHECK(leaks->leaks[5].where == "lib/pkgconfig/pkg.pc");
  CHECK(leaks->leaks[5].path == decoy / "include");

  SUBCASE("ignored prefix under platform root is reported as a leak") {
    if (fs::exists("/usr/local")) {
      const fs::path linux_prefix = temp.path / "linux-pkg";
      test::put(linux_prefix / "lib/pkgconfig/linux.pc", "Libs: -L/usr/local -lfoo\n");
      Roots linux_roots;
      linux_roots.allowed = {linux_prefix};
      linux_roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};
      const auto linux_leaks = mud::check_installed_files(linux_prefix, linux_roots);
      REQUIRE(linux_leaks.has_value());
      REQUIRE(linux_leaks->leaks.size() == 1);
      CHECK(linux_leaks->leaks[0].where == "lib/pkgconfig/linux.pc");
      CHECK(linux_leaks->leaks[0].path == "/usr/local");
    }
  }

  SUBCASE("missing prefix returns an error") {
    const auto err = mud::check_installed_files(temp.path / "missing", roots);
    CHECK_FALSE(err.has_value());
  }
}

TEST_CASE("check_installed_files reads the places an installed CMake file searches as hints") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store/pkg";
  const fs::path hint = temp.path / "frameworks";
  const fs::path decoy = temp.path / "decoy";
  test::put(hint / "uuid.h", "h");
  test::put(decoy / "lib/libuuid.a", "a");
  test::put(decoy / "include/uuid.h", "h");

  // As drogon installs its FindUUID.cmake: search places in find_* calls, some quoted, one
  // commented out, a nested parenthesis; then results recorded in variables and properties.
  test::put(prefix / "lib/cmake/Pkg/FindUUID.cmake",
            "find_path(\n"
            "  UUID_INCLUDE_DIR NAMES uuid.h # (" + decoy.generic_string() + "/include)\n"
            "  HINTS \"$ENV{UUID_DIR}\" \"" + hint.generic_string() + "\"\n"
            "  PATHS ~/Library/Frameworks\n"
            "        " + hint.generic_string() + " [HKEY_LOCAL_MACHINE\\\\X;Y]/include)\n"
            "FIND_LIBRARY (UUID_LIBRARY NAMES uuid PATHS $<$<BOOL:1>:x> " + hint.generic_string() + ")\n"
            "set(UUID_LIBRARIES \"" + (decoy / "lib/libuuid.a").generic_string() + "\")\n"
            "set_target_properties(UUID_lib PROPERTIES INTERFACE_INCLUDE_DIRECTORIES\n"
            "  " + (decoy / "include").generic_string() + ")\n");
  // As SFMLConfig.cmake: a list of places used only in a find_* call is a search place too; a
  // variable that also reaches another command is not.
  test::put(prefix / "lib/cmake/Pkg/PkgConfig.cmake",
            "set(FIND_PKG_PATHS\n  \"${CMAKE_CURRENT_LIST_DIR}/../../..\"\n  " +
                hint.generic_string() + ")\n"
            "find_path(PKG_DOC_DIR pkg.tag PATHS ${FIND_PKG_PATHS})\n"
            "set(PKG_ROOT " + (decoy / "include").generic_string() + ")\n"
            "find_path(PKG_INCLUDE uuid.h PATHS ${PKG_ROOT})\n"
            "message(STATUS \"${PKG_ROOT}\")\n");

  Roots roots;
  roots.allowed = {prefix};
  const auto leaks = mud::check_installed_files(prefix, roots);
  REQUIRE(leaks.has_value());
  REQUIRE(leaks->leaks.size() == 3);
  CHECK(leaks->leaks[0].where == "lib/cmake/Pkg/FindUUID.cmake");
  CHECK(leaks->leaks[0].path == decoy / "lib/libuuid.a");
  CHECK(leaks->leaks[1].where == "lib/cmake/Pkg/FindUUID.cmake");
  CHECK(leaks->leaks[1].path == decoy / "include");
  CHECK(leaks->leaks[2].where == "lib/cmake/Pkg/PkgConfig.cmake");
  CHECK(leaks->leaks[2].path == decoy / "include");
}

TEST_CASE("check_installed_files excuses only folders that nothing but a search is given") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store/pkg";
  const std::string machine = (temp.path / "machine/lib").generic_string();
  const std::string library = machine + "/libmach.a";
  test::put(library, "a");
  const auto refused = [&](const std::string& config) {
    test::put(prefix / "lib/cmake/pkg/pkgConfig.cmake", config);
    Roots roots;
    roots.allowed = {prefix};
    const auto findings = mud::check_installed_files(prefix, roots);
    REQUIRE(findings.has_value());
    std::vector<std::string> paths;
    for (const Leak& leak : findings->leaks) {
      paths.push_back(leak.path.generic_string());
    }
    return paths;
  };
  using Paths = std::vector<std::string>;

  // Commands named find_... that are given what was found.
  const std::string set = "set(pkg_FOUND_LIBS pkg::pkg \"" + library + "\")\n";
  CHECK(refused(set + "find_package_message(pkg \"Found: ${pkg_FOUND_LIBS}\" \"x\")\n") ==
        Paths{library});
  CHECK(refused(set + "find_package_handle_standard_args(pkg DEFAULT_MSG ${pkg_FOUND_LIBS})\n") ==
        Paths{library});
  // A library is no place to search, whatever is given it.
  CHECK(refused(set + "find_library(M NAMES ${pkg_FOUND_LIBS})\n") == Paths{library});
  CHECK(refused("find_library(M NAMES mach \"" + library + "\")\n") == Paths{library});
  // A variable the package's users read, though its own file only searches it.
  CHECK(refused("set(PKG_LIBRARY_DIRS " + machine + ")\nfind_library(M m HINTS ${PKG_LIBRARY_DIRS})\n") ==
        Paths{machine});
  // What only looks like a search: text in a comment or in a bracket argument.
  CHECK(refused("#[[ find_library(M\n" + set + "]]\nset(PLACES " + machine + ")\n"
                "#[[\nfind_library(M m ${PLACES})\n]]\n") == (Paths{library, machine}));
  CHECK(refused("message([[find_library(]])\nset(PLACES " + machine + ")\n") == Paths{machine});

  // Places to search.
  for (const char* command : {"find_library", "find_path", "find_file", "find_program",
                              "find_package", "find_dependency", "FIND_LIBRARY"}) {
    CAPTURE(command);
    CHECK(refused("set(PLACES " + machine + ")\n" + command + "(M m PATHS ${PLACES} " + machine +
                  ")\n") == Paths{});
  }
}

TEST_CASE("check_installed_files does not report a file installed as a copy of a source file") {
  test::TempDir temp;
  const fs::path sources = temp.path / "src/pkg";
  const fs::path prefix = temp.path / "store/pkg";
  const fs::path decoy = temp.path / "decoy";
  fs::create_directories(decoy);
  Roots roots;
  roots.allowed = {prefix};

  // A default install prefix the authors wrote, installed unchanged.
  const std::string helpers = "if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)\n"
                              "  set(default_prefix \"" + decoy.string() + "/\")\n"
                              "endif()\n";
  test::put(sources / "cmake/PkgHelpers.cmake", helpers);
  test::put(prefix / "lib/cmake/Pkg/PkgHelpers.cmake", helpers);
  // The same text under another name, and a file of that name with other text, are not copies.
  test::put(prefix / "lib/cmake/Pkg/PkgOther.cmake", helpers);
  test::put(prefix / "lib/cmake/Pkg/sub/PkgHelpers.cmake", helpers + "set(x 1)\n");

  const auto leaks = mud::check_installed_files(prefix, roots, {}, sources);
  REQUIRE(leaks.has_value());
  REQUIRE(leaks->leaks.size() == 2);
  CHECK(leaks->leaks[0].where == "lib/cmake/Pkg/PkgOther.cmake");
  CHECK(leaks->leaks[1].where == "lib/cmake/Pkg/sub/PkgHelpers.cmake");

  // Without the sources every file is read.
  const auto unread = mud::check_installed_files(prefix, roots);
  REQUIRE(unread.has_value());
  CHECK(unread->leaks.size() == 3);

  SUBCASE("Qt's QtBuildPathsHelpers.cmake, which names /usr/local/ as a default prefix") {
    if (fs::exists("/usr/local")) {
      const std::string qt =
          test::get(fs::path(MUD_TEST_DATA_DIR) / "unit/inspect/data/QtBuildPathsHelpers.cmake");
      const fs::path qt_sources = temp.path / "src/qt";
      const fs::path qt_prefix = temp.path / "store/qt";
      test::put(qt_sources / "cmake/QtBuildPathsHelpers.cmake", qt);
      test::put(qt_prefix / "lib/cmake/Qt6/QtBuildPathsHelpers.cmake", qt);
      Roots linux_roots;
      linux_roots.allowed = {qt_prefix};
      linux_roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};

      const auto reported = mud::check_installed_files(qt_prefix, linux_roots);
      REQUIRE(reported.has_value());
      REQUIRE(reported->leaks.size() == 1);
      CHECK(reported->leaks[0].where == "lib/cmake/Qt6/QtBuildPathsHelpers.cmake");
      CHECK(reported->leaks[0].path == "/usr/local/");

      const auto copied = mud::check_installed_files(qt_prefix, linux_roots, {}, qt_sources);
      REQUIRE(copied.has_value());
      CHECK(copied->leaks.empty());
    }
  }
}

TEST_CASE("find_shared_libraries lists shared files and frameworks, skips symlinks and static libs") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "prefix";

  // Static libraries and non-shared files: must not be listed.
  test::put(prefix / "lib/libstatic.a", "a");
  test::put(prefix / "lib/static.lib", "lib");
  test::put(prefix / "lib/libsys.tbd", "tbd");
  test::put(prefix / "lib/not_a_dir.framework", "plain file");
  fs::create_directories(prefix / "lib/dir_named.so");

  // Real shared libraries and frameworks: must be listed, sorted.
  test::put(prefix / "lib/libfoo.dylib", "dylib");
  test::put(prefix / "lib/libbar.so", "so");
  test::put(prefix / "lib/libbaz.so.1.2.3", "so.ver");
  test::put(prefix / "bin/qux.dll", "dll");
  test::put(prefix / "lib/Png.framework/Versions/A/Png", "fw");
  test::put(prefix / "lib/Png.framework/Versions/A/inner.dylib", "inside framework");

  // Symbolic links to shared libraries and frameworks: must not be listed.
  fs::create_symlink(prefix / "lib/libfoo.dylib", prefix / "lib/libfoo.1.dylib");
  fs::create_symlink(prefix / "lib/libbaz.so.1.2.3", prefix / "lib/libbaz.so.1");
  fs::create_symlink(prefix / "lib/libbaz.so.1.2.3", prefix / "lib/libbaz.so");
  fs::create_directory_symlink(prefix / "lib/Png.framework", prefix / "lib/PngLink.framework");

  const auto found = mud::find_shared_libraries(prefix);
  REQUIRE(found.has_value());
  CHECK(*found == std::vector<std::string>{
                      "bin/qux.dll",
                      "lib/Png.framework",
                      "lib/libbar.so",
                      "lib/libbaz.so.1.2.3",
                      "lib/libfoo.dylib",
                  });

  SUBCASE("static-only prefix gives empty list") {
    const fs::path clean = temp.path / "clean";
    test::put(clean / "lib/libonly.a", "a");
    const auto none = mud::find_shared_libraries(clean);
    REQUIRE(none.has_value());
    CHECK(none->empty());
  }

  SUBCASE("ignored prefix under platform root is reported as a leak") {
    if (fs::exists("/usr/local")) {
      const fs::path linux_prefix = temp.path / "linux-pkg";
      test::put(linux_prefix / "lib/pkgconfig/linux.pc", "Libs: -L/usr/local -lfoo\n");
      Roots linux_roots;
      linux_roots.allowed = {linux_prefix};
      linux_roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};
      const auto linux_leaks = mud::check_installed_files(linux_prefix, linux_roots);
      REQUIRE(linux_leaks.has_value());
      REQUIRE(linux_leaks->leaks.size() == 1);
      CHECK(linux_leaks->leaks[0].where == "lib/pkgconfig/linux.pc");
      CHECK(linux_leaks->leaks[0].path == "/usr/local");
    }
  }

  SUBCASE("missing prefix returns an error") {
    CHECK_FALSE(mud::find_shared_libraries(temp.path / "missing").has_value());
  }
}

TEST_CASE("find_pkgconfig_dirs returns sorted unique folders holding .pc files") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "prefix";

  test::put(prefix / "lib/pkgconfig/a.pc", "Name: a\n");
  test::put(prefix / "lib/pkgconfig/b.pc", "Name: b\n");
  test::put(prefix / "share/pkgconfig/c.pc", "Name: c\n");
  fs::create_directories(prefix / "opt/pkgconfig");
  test::put(prefix / "opt/pkgconfig/README.txt", "not a pc file\n");

  const auto dirs = mud::find_pkgconfig_dirs(prefix);
  REQUIRE(dirs.has_value());
  CHECK(*dirs == std::vector<std::string>{"lib/pkgconfig", "share/pkgconfig"});

  SUBCASE("prefix with no .pc files returns empty list") {
    const fs::path empty = temp.path / "empty";
    fs::create_directories(empty / "lib/pkgconfig");
    const auto none = mud::find_pkgconfig_dirs(empty);
    REQUIRE(none.has_value());
    CHECK(none->empty());
  }

  SUBCASE("root-level .pc file reports '.'") {
    const fs::path flat = temp.path / "flat";
    test::put(flat / "root.pc", "Name: root\n");
    const auto root_dirs = mud::find_pkgconfig_dirs(flat);
    REQUIRE(root_dirs.has_value());
    CHECK(*root_dirs == std::vector<std::string>{"."});
  }

  SUBCASE("ignored prefix under platform root is reported as a leak") {
    if (fs::exists("/usr/local")) {
      const fs::path linux_prefix = temp.path / "linux-pkg";
      test::put(linux_prefix / "lib/pkgconfig/linux.pc", "Libs: -L/usr/local -lfoo\n");
      Roots linux_roots;
      linux_roots.allowed = {linux_prefix};
      linux_roots.platform = {"/usr", "/lib", "/lib32", "/lib64"};
      const auto linux_leaks = mud::check_installed_files(linux_prefix, linux_roots);
      REQUIRE(linux_leaks.has_value());
      REQUIRE(linux_leaks->leaks.size() == 1);
      CHECK(linux_leaks->leaks[0].where == "lib/pkgconfig/linux.pc");
      CHECK(linux_leaks->leaks[0].path == "/usr/local");
    }
  }

  SUBCASE("missing prefix returns an error") {
    CHECK_FALSE(mud::find_pkgconfig_dirs(temp.path / "missing").has_value());
  }
}

TEST_CASE("a link inside an allowed folder that points outside is classified where it leads") {
  test::TempDir temp;
  const fs::path build_dir = temp.path / "build";
  const fs::path secret = temp.path / "machine/secret.h";
  test::put(secret, "// secret\n");
  fs::create_directories(build_dir / "gen");
  fs::create_symlink(secret, build_dir / "gen/secret.h");

  Roots roots;
  roots.allowed = {build_dir};
  const std::string deps = "a.o: #deps 1, deps mtime 1 (VALID)\n    gen/secret.h\n";
  const std::vector<Leak> leaks = mud::check_headers(deps, build_dir, roots).leaks;
  REQUIRE(leaks.size() == 1);
  CHECK(leaks[0].path == build_dir / "gen/secret.h");

  // The installed-files check and allowed_path go by the same rule.
  CHECK_FALSE(mud::allowed_path(build_dir / "gen/secret.h", roots));
  CHECK(mud::allowed_path(build_dir / "gen", roots));
}

TEST_CASE("paths under the pinned interpreter's folders are that tool's") {
  test::TempDir temp;
  const fs::path python_home = temp.path / "tools/Python3.framework/Versions/3.9";
  const fs::path headers = python_home / "Headers";
  fs::create_directories(headers);
  const fs::path outside = temp.path / "outside/include";
  fs::create_directories(outside);

  Roots roots;
  roots.allowed = {temp.path / "store"};
  roots.platform = {temp.path / "sdk"};
  roots.tools = {python_home};
  const std::string cache = "Python_INCLUDE_DIR:PATH=" + headers.string() +
                            "\nOTHER_INCLUDE_DIR:PATH=" + outside.string() + "\n";
  const CacheFindings findings = mud::check_cache(cache, roots);
  CHECK(findings.tools_used ==
        std::vector<PathNote>{PathNote{"Python_INCLUDE_DIR", headers.string()}});
  REQUIRE(findings.leaks.size() == 1);
  CHECK(findings.leaks[0].where == "OTHER_INCLUDE_DIR");

  // A tool folder that holds a platform root takes in nothing.
  roots.tools = {temp.path};
  CHECK(mud::check_cache(cache, roots).leaks.size() == 2);
}

TEST_CASE("an SDK the build was let look in is the platform's, whole") {
  test::TempDir temp;
  const fs::path sdk = temp.path / "VulkanSDK/1.4/macOS";
  const fs::path loader = sdk / "lib/libvulkan.so";
  test::put(loader, "");
  test::put(sdk / "include/vulkan/vulkan.h", "");
  test::put(temp.path / "VulkanSDK/1.3/include/vulkan/vulkan.h", "");
#ifndef _WIN32
  make_executable(sdk / "bin/glslc", "#!/bin/sh\n");
#endif
  Roots roots;
  roots.allowed = {temp.path / "store"};
  roots.platform = {temp.path / "platform"};
  roots.platform_contents.emplace(); // as on Linux: no library there is the platform's
  std::string cache = "Vulkan_LIBRARY:FILEPATH=" + loader.generic_string() +
                      "\nVulkan_INCLUDE_DIR:PATH=" + (sdk / "include").generic_string() + "\n";
#ifndef _WIN32
  cache += "Vulkan_GLSLC_EXECUTABLE:FILEPATH=" + (sdk / "bin/glslc").generic_string() + "\n";
#endif
  CHECK(mud::check_cache(cache, roots).leaks.size() == 2); // not the program

  roots.sdks = {sdk};
  const CacheFindings findings = mud::check_cache(cache, roots);
  CHECK(findings.leaks.empty());
  CHECK(findings.system_paths ==
        std::vector<PathNote>{PathNote{"Vulkan_LIBRARY", loader.generic_string()},
                              PathNote{"Vulkan_INCLUDE_DIR", (sdk / "include").generic_string()}});
#ifndef _WIN32
  CHECK(findings.tools_used.size() == 1);
#endif
  CHECK(mud::allowed_path(loader, roots));
  // Another SDK beside it is not.
  const std::string deps = "a.o: #deps 2, deps mtime 1 (VALID)\n    " +
                           (sdk / "include/vulkan/vulkan.h").generic_string() + "\n    " +
                           (temp.path / "VulkanSDK/1.3/include/vulkan/vulkan.h").generic_string() +
                           "\n";
  const std::vector<Leak> leaks = mud::check_headers(deps, temp.path / "build", roots).leaks;
  REQUIRE(leaks.size() == 1);
  CHECK(leaks[0].path.generic_string().find("1.3") != std::string::npos);

  // What the .cmake files of the entry name.
  test::put(temp.path / "store/draw/lib/cmake/draw/drawConfig.cmake",
            "set(LINKS \"" + loader.generic_string() + "\")\n");
  const auto installed = mud::check_installed_files(temp.path / "store/draw", roots);
  REQUIRE(installed.has_value());
  CHECK(installed->leaks.empty());

  // VULKAN_SDK that names a folder of the machine at large takes in nothing.
  roots.sdks = {temp.path};
  CHECK(mud::check_cache(cache, roots).leaks.size() == 2);
}

// Windows: the interpreter is a shell script, and mud passes no Python to CMake there.
TEST_CASE("interpreter_dirs reads the folders the interpreter reports" * test::unix_only) {
  test::TempDir temp;
  const fs::path home = temp.path / "python";
  fs::create_directories(home / "include/python3.9");
  const fs::path python = make_executable(
      temp.path / "bin/python3", "#!/bin/sh\necho '" + home.string() + "'\necho '" +
                                     (home / "include/python3.9").string() +
                                     "'\necho relative\necho /mud-no-such-folder\n");
  CHECK(mud::interpreter_dirs(python) ==
        std::vector<fs::path>{home, home / "include/python3.9"});
  CHECK(mud::interpreter_dirs({}).empty());
}

TEST_CASE("include flags joined to a folder are checked like -I") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store/e";
  const fs::path machine = temp.path / "machine/include";
  fs::create_directories(machine);
  for (const std::string flag : {"-isystem", "-iquote", "-idirafter", "-iframework"}) {
    test::put(prefix / "lib/cmake/E" / (flag.substr(1) + ".cmake"),
              "set(E_FLAGS \"" + flag + machine.generic_string() + "\")\n");
  }
  Roots roots;
  roots.allowed = {temp.path / "store"};
  const auto leaks = mud::check_installed_files(prefix, roots);
  REQUIRE(leaks.has_value());
  CHECK(leaks->leaks.size() == 4);
}

TEST_CASE("the link check refuses a library file from the machine on every platform") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store/foo";
  test::put(prefix / "lib/libfoo.a", "archive");
  const fs::path machine = temp.path / "machine/lib/libssl.a";
  test::put(machine, "archive");
  const fs::path sdk = temp.path / "sdk/usr/lib/libz.tbd";
  test::put(sdk, "tbd");

  Roots roots;
  roots.allowed = {temp.path / "store"};
  roots.platform = {temp.path / "sdk"};
  const std::vector<mud::LinkItem> links = {{"Foo::foo", (prefix / "lib/libfoo.a").string()},
                                            {"Foo::foo", "$<LINK_ONLY:" + machine.string() + ">"},
                                            {"Foo::foo", sdk.string()},
                                            {"Foo::foo", "-lz"}};
  const std::vector<Leak> leaks = mud::check_links(links, roots, {prefix});
  REQUIRE(leaks.size() == 1);
  CHECK(leaks[0].path == machine);
}

#if !defined(_WIN32)
TEST_CASE("check_cache leaves a device such as /dev/urandom alone") {
  mud::Roots roots;
  roots.allowed = {"/nonexistent-store"};
  const mud::CacheFindings findings =
      mud::check_cache("RANDOM_FILE:FILEPATH=/dev/urandom\nNULL_DEVICE:PATH=/dev/null\n", roots);
  CHECK(findings.leaks.empty());
  CHECK(findings.system_paths.empty());
  CHECK(findings.tools_used.empty());
}
#endif

TEST_CASE("build_inputs reads what the statements of a build.ninja start from") {
  const std::string build_ninja =
      "# build /comment: x /not/this\n"
      "cmake_ninja_workdir = /p/build/\n"
      "rule CXX\n"
      "  command = c++ /not/this -c $in\n"
      "build all: phony lib.a\n"
      "build lib.o: CXX /p/lib.cpp | ../shared/dep.txt || cmake_object_order\n"
      "  FLAGS = -I/not/this\n"
      "build lib.a | ${cmake_ninja_workdir}lib.a: AR lib.o\n"
      "build a$ b.h | ${cmake_ninja_workdir}a$ b.h: CUSTOM /with$ space/a$:b$$.in "
      "|| ${cmake_ninja_workdir}made\n"
      "build build.ninja: RERUN_CMAKE | CMakeCache.txt $\n"
      "  /p/CMakeLists.txt $\r\n"
      "    /outside/common.cmake /p/build/CMakeFiles/x.cmake\r\n"
      "  pool = console\n"
      "build /p/CMakeLists.txt /outside/common.cmake: phony \n"
      "build only-an-output";
  std::vector<std::string> files;
  for (const fs::path& file : mud::build_inputs(build_ninja, "/p/build")) {
    files.push_back(file.generic_string());
  }
  CHECK(files == std::vector<std::string>{"/p/shared/dep.txt", "/outside/common.cmake",
                                          "/p/CMakeLists.txt", "/p/lib.cpp",
                                          "/with space/a:b$.in"});
  CHECK(mud::build_inputs("", "/p/build").empty());
}

#ifdef _WIN32
TEST_CASE("build_inputs reads drive letters and backslashes") {
  const auto files = mud::build_inputs("build x.obj: CXX C$:\\p\\x.cpp | C$:/q/y.h D$:\\z.txt\n",
                                       "C:/p/build");
  REQUIRE(files.size() == 3);
  CHECK(files[0].generic_string() == "C:/q/y.h");
  CHECK(files[1].generic_string() == "C:/p/x.cpp");
  CHECK(files[2].generic_string() == "D:/z.txt");
}
#endif

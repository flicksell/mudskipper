#include "doctest/doctest.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Compiler;
using mud::Os;
using mud::Profile;
using mud::ProfileName;
using mud::internal::compiler_roots_for;
using mud::internal::platform_roots_for;
using test::ScopedEnv;

namespace {

// The tests of the POSIX build environment. On Windows it is Visual Studio's, tested in
// msvc_test.cpp.
#ifndef _WIN32

// An executable shell script.
fs::path script(const fs::path& file, const std::string& body) {
  test::put(file, "#!/bin/sh\n" + body + "\n");
  fs::permissions(file, fs::perms::owner_all);
  return file;
}

// Finds `name` through `env_var` when set, else on PATH.
std::optional<fs::path> find_build_tool(std::string_view env_var, std::string_view name) {
  if (auto override_path = mud::get_env(env_var); override_path && !override_path->empty()) {
    return mud::find_program(*override_path);
  }
  return mud::find_program(name);
}

// Parses lines of `KEY=VALUE` printed by `/usr/bin/env`.
std::map<std::string, std::string> parse_env_output(std::string_view text) {
  std::map<std::string, std::string> result;
  while (!text.empty()) {
    std::string_view line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    const std::size_t eq = line.find('=');
    if (eq != std::string_view::npos) {
      result[std::string(line.substr(0, eq))] = std::string(line.substr(eq + 1));
    }
  }
  return result;
}

#endif

} // namespace

#ifndef _WIN32

TEST_CASE("build_environment contains only the fixed PATH and allowlisted user variables") {
  // Set every allowed pass-through variable to a known value.
  ScopedEnv home("HOME", "/test/home");
  ScopedEnv user("USER", "tester");
  ScopedEnv logname("LOGNAME", "tester");
  ScopedEnv tmpdir("TMPDIR", "/test/tmp");
  ScopedEnv term("TERM", "xterm-256color");
  ScopedEnv lang("LANG", "C.UTF-8");
  ScopedEnv lc_all("LC_ALL", "C");
  ScopedEnv lc_ctype("LC_CTYPE", "UTF-8");

  // Set a hostile PATH and every kind of variable that must never leak to CMake or the compiler.
  ScopedEnv path("PATH", "/opt/homebrew/bin:/usr/local/bin:/custom/bin");
  ScopedEnv cpath("CPATH", "/hostile/include");
  ScopedEnv c_include("C_INCLUDE_PATH", "/hostile/c-include");
  ScopedEnv cxx_include("CPLUS_INCLUDE_PATH", "/hostile/cxx-include");
  ScopedEnv lib_path("LIBRARY_PATH", "/hostile/lib");
  ScopedEnv cmake_prefix("CMAKE_PREFIX_PATH", "/hostile/prefix");
  ScopedEnv cmake_include("CMAKE_INCLUDE_PATH", "/hostile/include");
  ScopedEnv cmake_lib("CMAKE_LIBRARY_PATH", "/hostile/lib");
  ScopedEnv cmake_prog("CMAKE_PROGRAM_PATH", "/hostile/bin");
  ScopedEnv cmake_tc("CMAKE_TOOLCHAIN_FILE", "/hostile/tc.cmake");
  ScopedEnv pkg_path("PKG_CONFIG_PATH", "/hostile/pkgconfig");
  ScopedEnv pkg_libdir("PKG_CONFIG_LIBDIR", "/hostile/pkgconfig");
  ScopedEnv cflags("CFLAGS", "-I/hostile/include");
  ScopedEnv cxxflags("CXXFLAGS", "-I/hostile/include");
  ScopedEnv ldflags("LDFLAGS", "-L/hostile/lib");
  ScopedEnv sdkroot("SDKROOT", "/hostile/sdk");
  ScopedEnv deploy("MACOSX_DEPLOYMENT_TARGET", "10.9");
  ScopedEnv openssl("OPENSSL_ROOT_DIR", "/hostile/openssl");
  ScopedEnv foo_dir("Foo_DIR", "/hostile/foo");
  ScopedEnv foo_root("Foo_ROOT", "/hostile/foo");
  ScopedEnv cc("CC", "/hostile/cc");
  ScopedEnv cxx("CXX", "/hostile/cxx");
  ScopedEnv mud_home("MUD_HOME", "/hostile/mud-home");
  ScopedEnv mud_cmake("MUD_CMAKE", "/hostile/cmake");
  ScopedEnv mud_ninja("MUD_NINJA", "/hostile/ninja");
  ScopedEnv no_color("NO_COLOR", "1");
  ScopedEnv unrelated("MUD_HOSTILE_UNRELATED", "secret");

  SUBCASE("all allowlisted variables set") {
    const std::map<std::string, std::string> expected = {
        {"HOME", "/test/home"},
        {"LANG", "C.UTF-8"},
        {"LC_ALL", "C"},
        {"LC_CTYPE", "UTF-8"},
        {"LOGNAME", "tester"},
        {"PATH", "/usr/bin:/bin:/usr/sbin:/sbin"},
        {"TERM", "xterm-256color"},
        {"TMPDIR", "/test/tmp"},
        {"USER", "tester"},
    };
    const auto env = mud::build_environment();
    CHECK(env == expected);

    // Passing build_environment() as Command::base_env gives the child process nothing else.
    mud::Command probe;
    probe.program = "/usr/bin/env";
    probe.base_env = env;
    const auto captured = mud::capture(probe);
    REQUIRE(captured.has_value());
    REQUIRE(captured->exit_code == 0);
    CHECK(parse_env_output(captured->out) == expected);
  }

  SUBCASE("unset and empty pass-through variables are omitted") {
    ScopedEnv no_home("HOME", std::nullopt);
    ScopedEnv no_user("USER", std::nullopt);
    ScopedEnv empty_logname("LOGNAME", "");
    ScopedEnv no_tmpdir("TMPDIR", std::nullopt);
    ScopedEnv empty_term("TERM", "");
    ScopedEnv no_lang("LANG", std::nullopt);
    ScopedEnv no_lc_all("LC_ALL", std::nullopt);
    ScopedEnv empty_lc_ctype("LC_CTYPE", "");

    const std::map<std::string, std::string> expected = {
        {"PATH", "/usr/bin:/bin:/usr/sbin:/sbin"},
    };
    CHECK(mud::build_environment() == expected);
  }
}

#endif

TEST_CASE("nested_cmake_environment passes on the generator, the toolchain file and Ninja") {
  const std::map<std::string, std::string> env =
      mud::nested_cmake_environment(fs::path("/h/toolchain/0123456789abcdef.cmake"),
                                    fs::path("/t/ninja-1.13.2/ninja"));
  CHECK(env == std::map<std::string, std::string>{
                   {"CMAKE_GENERATOR", "Ninja"},
                   {"CMAKE_TOOLCHAIN_FILE", "/h/toolchain/0123456789abcdef.cmake"},
                   {"MUD_NINJA", "/t/ninja-1.13.2/ninja"}});
}

TEST_CASE("platform_roots returns the SDK on macOS and the base folders on Linux") {
  test::TempDir temp;
  const fs::path real_sdk = temp.path / "SDKs/MacOSX27.3.sdk";
  const fs::path link_sdk = temp.path / "SDKs/MacOSX.sdk";
  fs::create_directories(real_sdk);
  fs::create_directory_symlink(real_sdk, link_sdk);

  Compiler compiler;
  compiler.sysroot = link_sdk;
  CHECK(platform_roots_for(Os::macos, compiler) == std::vector<fs::path>{real_sdk});

  compiler.sysroot.clear();
  CHECK(platform_roots_for(Os::macos, compiler).empty());

  CHECK(platform_roots_for(Os::linux_os, compiler) ==
        std::vector<fs::path>{"/usr", "/lib", "/lib32", "/lib64"});
  CHECK(platform_roots_for(Os::windows, compiler).empty());
}

TEST_CASE("platform_roots on Windows has the DIA SDK of the compiler's Visual Studio, and no more of it") {
  Compiler msvc;
  msvc.environment = {{"VSINSTALLDIR", "/mud-no-such-vs/"},
                      {"VCToolsInstallDir", "/mud-no-such-vs/VC/Tools/MSVC/14.52/"},
                      {"WindowsSdkDir", "/mud-no-such-kits/10/"},
                      {"INCLUDE", "/mud-no-such-vs/VC/Tools/MSVC/14.52/include"}};
  CHECK(platform_roots_for(Os::windows, msvc) ==
        std::vector<fs::path>{"/mud-no-such-kits/10", "/mud-no-such-vs/DIA SDK"});
  CHECK(mud::dia_sdk(Compiler{}).empty());
}

TEST_CASE("compiler_roots resolves symlinks and omits Linux platform roots") {
  SUBCASE("the root is two levels above the compiler") {
    Compiler clt;
    clt.cc = "/mud-no-such-folder/CommandLineTools/usr/bin/clang";
    clt.cxx = "/mud-no-such-folder/CommandLineTools/usr/bin/clang++";
    CHECK(compiler_roots_for(Os::macos, clt) ==
          std::vector<fs::path>{"/mud-no-such-folder/CommandLineTools/usr"});
  }

  SUBCASE("symbolic links are resolved before taking the parent of the compiler's folder") {
    test::TempDir temp;
    const fs::path real_root = temp.path / "real-toolchain";
    const fs::path real_bin = real_root / "bin";
    const fs::path link_bin = temp.path / "wrappers/bin";
    fs::create_directories(real_bin);
    fs::create_directories(link_bin);
    test::put(real_bin / "clang", "");
    fs::create_symlink(real_bin / "clang", real_bin / "clang++");
    fs::create_symlink(real_bin / "clang", link_bin / "cc");
    fs::create_symlink(real_bin / "clang++", link_bin / "c++");

    Compiler compiler;
    compiler.cc = link_bin / "cc";
    compiler.cxx = link_bin / "c++";
    CHECK(compiler_roots_for(Os::macos, compiler) == std::vector<fs::path>{real_root});
    CHECK(compiler_roots_for(Os::linux_os, compiler) == std::vector<fs::path>{real_root});
  }

  SUBCASE("different C and C++ compiler folders both appear once each") {
    test::TempDir temp;
    const fs::path root_a = temp.path / "toolchain-a";
    const fs::path root_b = temp.path / "toolchain-b";
    test::put(root_a / "bin/gcc", "");
    test::put(root_b / "bin/clang++", "");

    Compiler compiler;
    compiler.cc = root_a / "bin/gcc";
    compiler.cxx = root_b / "bin/clang++";
    CHECK(compiler_roots_for(Os::macos, compiler) == std::vector<fs::path>{root_a, root_b});
    CHECK(compiler_roots_for(Os::linux_os, compiler) == std::vector<fs::path>{root_a, root_b});
  }

  SUBCASE("platform base folders and ignored prefixes are omitted on every platform") {
    for (const Os os : {Os::macos, Os::linux_os}) {
      CAPTURE(os);
      for (const fs::path& compiler_path : {
               fs::path("/usr/bin/mud-no-such-clang++"),
               fs::path("/lib/bin/mud-no-such-cc"),
               fs::path("/lib32/bin/mud-no-such-cc"),
               fs::path("/lib64/bin/mud-no-such-cc"),
               fs::path("/bin/mud-no-such-cc"),
               fs::path("/usr/local/bin/mud-no-such-g++"),
               fs::path("/opt/homebrew/bin/mud-no-such-clang++"),
               fs::path("/opt/local/bin/mud-no-such-g++"),
               fs::path("/home/linuxbrew/.linuxbrew/bin/mud-no-such-g++"),
           }) {
        CAPTURE(compiler_path);
        Compiler c;
        c.cc = compiler_path;
        c.cxx = compiler_path;
        CHECK(compiler_roots_for(os, c).empty());
      }

      Compiler llvm;
      llvm.cc = "/usr/lib/llvm-19/bin/mud-no-such-clang";
      llvm.cxx = "/usr/lib/llvm-19/bin/mud-no-such-clang++";
      CHECK(compiler_roots_for(os, llvm) == std::vector<fs::path>{"/usr/lib/llvm-19"});

      Compiler mixed;
      mixed.cc = "/usr/bin/mud-no-such-gcc";
      mixed.cxx = "/opt/clang-19/bin/mud-no-such-clang++";
      CHECK(compiler_roots_for(os, mixed) == std::vector<fs::path>{"/opt/clang-19"});
    }
  }

  SUBCASE("the packages that folders of a searched one are links to, as Nix's glibc has them") {
    test::TempDir temp;
    const fs::path store = fs::canonical(temp.path);
    fs::create_directories(store / "headers/include/linux");
    fs::create_directories(store / "glibc-dev/include");
    test::put(store / "glibc-dev/include/stdio.h", "");
    fs::create_directory_symlink(store / "headers/include/linux", store / "glibc-dev/include/linux");
    Compiler gcc;
    gcc.cc = "/usr/bin/mud-no-such-gcc";
    gcc.cxx = "/usr/bin/mud-no-such-g++";
    gcc.include_dirs = {store / "glibc-dev/include"};
    CHECK(compiler_roots_for(Os::linux_os, gcc) ==
          std::vector<fs::path>{store / "glibc-dev/include", store / "headers/include/linux"});
  }

  SUBCASE("the folders a compiler searches by itself, not a prefix's, multiarch or the SDK's") {
    Compiler gcc;
    gcc.cc = "/usr/local/bin/mud-no-such-gcc";
    gcc.cxx = "/usr/local/bin/mud-no-such-g++";
    gcc.include_dirs = {
        "/usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/../../../../include/c++/16.2.0",
        "/usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/include",
        "/usr/local/include",
        "/usr/include/x86_64-linux-gnu",
        "/usr/include",
    };
    CHECK(compiler_roots_for(Os::linux_os, gcc) ==
          std::vector<fs::path>{"/usr/local/include/c++/16.2.0",
                                "/usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/include"});

    test::TempDir temp;
    Compiler clang;
    clang.cc = "/mud-no-such-tools/usr/bin/clang";
    clang.cxx = "/mud-no-such-tools/usr/bin/clang++";
    clang.sysroot = temp.path;
    clang.include_dirs = {"/usr/local/include", temp.path / "usr/include",
                          "/mud-no-such-tools/usr/lib/clang/21/include",
                          "/mud-no-such-libcxx/include/c++/v1"};
    CHECK(compiler_roots_for(Os::macos, clang) ==
          std::vector<fs::path>{"/mud-no-such-tools/usr", "/mud-no-such-libcxx/include/c++/v1"});
  }

  SUBCASE("on Windows the MSVC toolset and its redistributable runtime") {
    Compiler msvc;
    msvc.environment = {{"VCToolsInstallDir", "/mud-no-such-vs/VC/Tools/MSVC/14.52/"},
                        {"VCToolsRedistDir", "/mud-no-such-vs/VC/Redist/MSVC/14.52/"}};
    const std::vector<fs::path> roots = compiler_roots_for(Os::windows, msvc);
    REQUIRE(roots.size() == 2);
    CHECK(roots[1].generic_string().find("Redist/MSVC/14.52") != std::string::npos);
  }

  SUBCASE("empty paths and filesystem root are never returned") {
    Compiler empty;
    CHECK(compiler_roots_for(Os::macos, empty).empty());
    CHECK(compiler_roots_for(Os::linux_os, empty).empty());
    CHECK(compiler_roots_for(Os::windows, empty).empty());

    Compiler shallow;
    // Paths that do not exist, so that nothing on the machine is resolved through a link.
    shallow.cc = "/mud-no-such-folder/cc";
    shallow.cxx = "/mud-no-such-c++";
    CHECK(compiler_roots_for(Os::macos, shallow).empty());
    CHECK(compiler_roots_for(Os::linux_os, shallow).empty());
  }

  SUBCASE("host compiler_roots and platform_roots match the detected compiler") {
    ScopedEnv no_cxx("CXX", std::nullopt);
    ScopedEnv no_cc("CC", std::nullopt);
    const auto detected = mud::detect_compiler();
    REQUIRE(detected.has_value());

    const auto c_roots = mud::compiler_roots(*detected);
    const auto p_roots = mud::platform_roots(*detected);
    if (mud::internal::host_os() == Os::macos) {
      CHECK(p_roots == std::vector<fs::path>{detected->sysroot});
      const fs::path expected_cxx_root = fs::canonical(detected->cxx).parent_path().parent_path();
      CHECK(c_roots == std::vector<fs::path>{expected_cxx_root});
    } else if (mud::internal::host_os() == Os::windows) {
      // The toolset is the compiler's; the SDK and the system folder are the platform's, and
      // neither list reaches into the other.
      CHECK_FALSE(c_roots.empty());
      CHECK_FALSE(p_roots.empty());
      const auto under = [](const fs::path& path, const fs::path& root) {
        const fs::path inside = path.lexically_relative(root);
        return !inside.empty() && *inside.begin() != "..";
      };
      for (const fs::path& c_root : c_roots) {
        for (const fs::path& p_root : p_roots) {
          CHECK_FALSE(under(c_root, p_root));
          CHECK_FALSE(under(p_root, c_root));
        }
      }
    } else {
      CHECK(p_roots == std::vector<fs::path>{"/usr", "/lib", "/lib32", "/lib64"});
      for (const fs::path& root : c_roots) {
        CHECK(root != "/");
        CHECK(root != "/usr");
        CHECK(root != "/lib");
        CHECK(root != "/lib32");
        CHECK(root != "/lib64");
      }
    }
  }
}

#ifndef _WIN32

TEST_CASE("toolchain_file and build_environment isolate a real CMake configure and build") {
  const auto cmake = find_build_tool(mud::names::env_cmake, "cmake");
  const auto ninja = find_build_tool(mud::names::env_ninja, "ninja");
  REQUIRE_MESSAGE(cmake.has_value(), "cmake must be in MUD_CMAKE or PATH");
  REQUIRE_MESSAGE(ninja.has_value(), "ninja must be in MUD_NINJA or PATH");

  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto compiler = mud::detect_compiler();
  REQUIRE(compiler.has_value());

  // Build a real decoy prefix containing a header, a static library, a CMake package config,
  // an executable tool, and a decoy python3.
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  const fs::path decoy_inc = decoy / "include";
  const fs::path decoy_lib = decoy / "lib";
  const fs::path decoy_bin = decoy / "bin";
  fs::create_directories(decoy_inc);
  fs::create_directories(decoy_lib);
  fs::create_directories(decoy_bin);

  test::put(decoy_inc / "muddecoy.h", "#define MUD_DECOY_INCLUDED 1\n");
  test::put(decoy_lib / "cmake/MudDecoy/MudDecoyConfig.cmake", "set(MudDecoy_FOUND TRUE)\n");
  script(decoy_bin / "mud-decoy-tool", "echo decoy");
  script(decoy_bin / "python3", "echo 'Python 3.99.0'");

  // Compile a genuine static archive libmuddecoy.a so check_library_exists can truly link it
  // if LIBRARY_PATH or LDFLAGS ever leaked through.
  const fs::path decoy_src = temp.path / "decoy.c";
  const fs::path decoy_obj = temp.path / "decoy.o";
  const fs::path decoy_archive = decoy_lib / "libmuddecoy.a";
  test::put(decoy_src, "int mud_decoy_symbol(void) { return 42; }\n");
  {
    mud::Command compile;
    compile.program = compiler->cc;
    compile.args = {"-c", decoy_src.string(), "-o", decoy_obj.string()};
    if (!compiler->sysroot.empty()) {
      compile.args.insert(compile.args.end(), {"-isysroot", compiler->sysroot.string()});
    }
    compile.base_env = mud::build_environment();
    const auto ran = mud::capture(compile);
    REQUIRE(ran.has_value());
    REQUIRE_MESSAGE(ran->exit_code == 0, ran->err);
  }
  {
    mud::Command archive;
    archive.program = "ar";
    archive.args = {"rcs", decoy_archive.string(), decoy_obj.string()};
    archive.base_env = mud::build_environment();
    const auto ran = mud::capture(archive);
    REQUIRE(ran.has_value());
    REQUIRE_MESSAGE(ran->exit_code == 0, ran->err);
  }
  REQUIRE(fs::is_regular_file(decoy_archive));

  // Poison the user's environment so every discovery route points at the decoy.
  const std::string orig_path = std::getenv("PATH") ? std::getenv("PATH") : "";
  ScopedEnv env_path("PATH", decoy_bin.string() + ":" + orig_path);
  ScopedEnv env_prefix("CMAKE_PREFIX_PATH", decoy.string());
  ScopedEnv env_inc_path("CMAKE_INCLUDE_PATH", decoy_inc.string());
  ScopedEnv env_lib_path("CMAKE_LIBRARY_PATH", decoy_lib.string());
  ScopedEnv env_prog_path("CMAKE_PROGRAM_PATH", decoy_bin.string());
  ScopedEnv env_pkg_dir("MudDecoy_DIR", (decoy_lib / "cmake/MudDecoy").string());
  ScopedEnv env_pkg_root("MudDecoy_ROOT", decoy.string());
  ScopedEnv env_cpath("CPATH", decoy_inc.string());
  ScopedEnv env_c_inc("C_INCLUDE_PATH", decoy_inc.string());
  ScopedEnv env_cxx_inc("CPLUS_INCLUDE_PATH", decoy_inc.string());
  ScopedEnv env_library("LIBRARY_PATH", decoy_lib.string());
  ScopedEnv env_pkgconfig("PKG_CONFIG_PATH", (decoy_lib / "pkgconfig").string());
  ScopedEnv env_cflags("CFLAGS", "-DMUD_HOSTILE_CFLAG=1");
  ScopedEnv env_cxxflags("CXXFLAGS", "-DMUD_HOSTILE_CXXFLAG=1");
  ScopedEnv env_ldflags("LDFLAGS", "-L" + decoy_lib.string());
  ScopedEnv env_sdkroot("SDKROOT", decoy.string());
  ScopedEnv env_deploy("MACOSX_DEPLOYMENT_TARGET", "10.9");
  ScopedEnv env_cmake("MUD_CMAKE", cmake->string());
  ScopedEnv env_ninja("MUD_NINJA", ninja->string());

  const auto tools = mud::ensure_tools();
  REQUIRE(tools.has_value());
  const auto clean_compiler = mud::detect_compiler();
  REQUIRE(clean_compiler.has_value());
  const Profile profile =
      mud::make_profile(*clean_compiler, *tools, ProfileName::dev, 20, false);
  const std::map<std::string, std::string> env = mud::build_environment();

  const fs::path tc_path = temp.path / "toolchain.cmake";
  test::put(tc_path, mud::toolchain_file(profile));

  // Sanity check + toolchain-only check (LANGUAGES NONE so it stays fast):
  // confirm the decoy really is discoverable via CMAKE_PREFIX_PATH / PATH without isolation,
  // and that the toolchain file alone blocks it even if those variables reach CMake.
  {
    const fs::path probe_src = temp.path / "probe-src";
    test::put(probe_src / "CMakeLists.txt",
              "cmake_minimum_required(VERSION 3.28)\n"
              "project(mud_decoy_probe LANGUAGES NONE)\n"
              "find_package(MudDecoy CONFIG QUIET)\n"
              "find_path(DECOY_INC muddecoy.h)\n"
              "find_program(DECOY_PROG mud-decoy-tool)\n"
              "if(EXPECT_FOUND)\n"
              "  if(NOT MudDecoy_FOUND OR NOT DECOY_INC OR NOT DECOY_PROG)\n"
              "    message(FATAL_ERROR \"decoy setup itself was not found\")\n"
              "  endif()\n"
              "else()\n"
              "  if(MudDecoy_FOUND OR DECOY_INC OR DECOY_PROG)\n"
              "    message(FATAL_ERROR \"toolchain file did not block env decoys\")\n"
              "  endif()\n"
              "endif()\n");

    mud::Command unisolated;
    unisolated.program = tools->cmake;
    unisolated.args = {"-S",
                       probe_src.string(),
                       "-B",
                       (temp.path / "probe-unisolated").string(),
                       "-G",
                       "Ninja",
                       "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.string(),
                       "-DEXPECT_FOUND=ON",
                       "--no-warn-unused-cli"};
    const auto r_unisolated = mud::capture(unisolated);
    REQUIRE(r_unisolated.has_value());
    INFO(r_unisolated->err);
    REQUIRE(r_unisolated->exit_code == 0);

    // Even without scrubbing the environment, the toolchain file's search restrictions stop
    // CMake's own find_* from reading CMAKE_PREFIX_PATH, <Name>_DIR, or PATH. (<Name>_ROOT is
    // not covered by any CMake switch and is what build_environment() stops below.)
    mud::Command tc_only;
    tc_only.program = tools->cmake;
    tc_only.args = {"-S",
                    probe_src.string(),
                    "-B",
                    (temp.path / "probe-tc-only").string(),
                    "-G",
                    "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.string(),
                    "-DCMAKE_TOOLCHAIN_FILE=" + tc_path.string(),
                    "-DEXPECT_FOUND=OFF",
                    "--no-warn-unused-cli"};
    tc_only.env["MudDecoy_ROOT"] = "";
    const auto r_tc_only = mud::capture(tc_only);
    REQUIRE(r_tc_only.has_value());
    INFO(r_tc_only->err);
    REQUIRE(r_tc_only->exit_code == 0);
  }

  // Tiny C/C++ project that fails configure if any decoy leaks in, verifies the macOS SDK,
  // $ENV{HOME} expansion in CMAKE_IGNORE_PATH, and pinned Python, and compiles a C/C++ binary
  // checking that CFLAGS/CXXFLAGS did not leak.
  const fs::path src_dir = temp.path / "src";
  const fs::path build_dir = temp.path / "build";
  std::string cmakelists =
      "cmake_minimum_required(VERSION 3.28)\n"
      "project(mud_isolation LANGUAGES C CXX)\n"
      "include(CheckIncludeFile)\n"
      "include(CheckLibraryExists)\n"
      "find_package(MudDecoy CONFIG QUIET)\n"
      "if(MudDecoy_FOUND)\n"
      "  message(FATAL_ERROR \"decoy package leaked: ${MudDecoy_DIR}\")\n"
      "endif()\n"
      "find_library(DECOY_LIB muddecoy)\n"
      "if(DECOY_LIB)\n"
      "  message(FATAL_ERROR \"decoy library leaked: ${DECOY_LIB}\")\n"
      "endif()\n"
      "find_path(DECOY_INC muddecoy.h)\n"
      "if(DECOY_INC)\n"
      "  message(FATAL_ERROR \"decoy header leaked: ${DECOY_INC}\")\n"
      "endif()\n"
      "find_program(DECOY_PROG mud-decoy-tool)\n"
      "if(DECOY_PROG)\n"
      "  message(FATAL_ERROR \"decoy program leaked: ${DECOY_PROG}\")\n"
      "endif()\n"
      "check_include_file(muddecoy.h HAS_DECOY_HEADER)\n"
      "if(HAS_DECOY_HEADER)\n"
      "  message(FATAL_ERROR \"CPATH leaked muddecoy.h to the compiler\")\n"
      "endif()\n"
      "check_library_exists(muddecoy mud_decoy_symbol \"\" HAS_DECOY_SYMBOL)\n"
      "if(HAS_DECOY_SYMBOL)\n"
      "  message(FATAL_ERROR \"LIBRARY_PATH leaked libmuddecoy.a to the linker\")\n"
      "endif()\n";
  if (profile.os == Os::macos) {
    cmakelists +=
        "if(NOT CMAKE_OSX_SYSROOT STREQUAL \"" + clean_compiler->sysroot.generic_string() +
        "\")\n"
        "  message(FATAL_ERROR \"unexpected CMAKE_OSX_SYSROOT: ${CMAKE_OSX_SYSROOT}\")\n"
        "endif()\n";
    if (const auto it = env.find("HOME"); it != env.end()) {
      cmakelists +=
          "list(FIND CMAKE_IGNORE_PATH \"" + it->second +
          "/Library/Frameworks\" HOME_FW_INDEX)\n"
          "if(HOME_FW_INDEX EQUAL -1)\n"
          "  message(FATAL_ERROR \"HOME did not expand in CMAKE_IGNORE_PATH: "
          "${CMAKE_IGNORE_PATH}\")\n"
          "endif()\n";
    }
  }
  if (!tools->python.empty()) {
    cmakelists +=
        "find_package(Python3 REQUIRED COMPONENTS Interpreter)\n"
        "if(NOT Python3_EXECUTABLE STREQUAL \"" +
        tools->python.generic_string() +
        "\")\n"
        "  message(FATAL_ERROR \"Python3 not pinned: ${Python3_EXECUTABLE}\")\n"
        "endif()\n";
  }
  cmakelists += "add_executable(probe_app main.cpp helper.c)\n";

  test::put(src_dir / "CMakeLists.txt", cmakelists);
  test::put(src_dir / "helper.c",
            "#ifdef MUD_HOSTILE_CFLAG\n"
            "#error CFLAGS leaked into the build\n"
            "#endif\n"
            "int mud_helper(void) { return 0; }\n");
  test::put(src_dir / "main.cpp",
            "#include <vector>\n"
            "#ifdef MUD_HOSTILE_CXXFLAG\n"
            "#error CXXFLAGS leaked into the build\n"
            "#endif\n"
            "#ifdef MUD_HOSTILE_CFLAG\n"
            "#error CFLAGS leaked into C++ compilation\n"
            "#endif\n"
            "extern \"C\" int mud_helper(void);\n"
            "int main() {\n"
            "  std::vector<int> values = {mud_helper()};\n"
            "  return values.front();\n"
            "}\n");

  mud::Command configure;
  configure.program = tools->cmake;
  configure.args = {"-S",
                    src_dir.string(),
                    "-B",
                    build_dir.string(),
                    "-G",
                    "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.string(),
                    "-DCMAKE_TOOLCHAIN_FILE=" + tc_path.string(),
                    "-DCMAKE_BUILD_TYPE=" + profile.build_type,
                    "--no-warn-unused-cli"};
  if (!tools->python.empty()) {
    const std::string py = tools->python.generic_string();
    configure.args.push_back("-DPython3_EXECUTABLE=" + py);
    configure.args.push_back("-DPython_EXECUTABLE=" + py);
    configure.args.push_back("-DPYTHON_EXECUTABLE=" + py);
  }
  configure.base_env = env;

  const auto configured = mud::capture(configure);
  REQUIRE(configured.has_value());
  INFO("configure stdout:\n" << configured->out);
  INFO("configure stderr:\n" << configured->err);
  REQUIRE(configured->exit_code == 0);

  mud::Command build;
  build.program = tools->cmake;
  build.args = {"--build", build_dir.string()};
  build.base_env = env;

  const auto built = mud::capture(build);
  REQUIRE(built.has_value());
  INFO("build stdout:\n" << built->out);
  INFO("build stderr:\n" << built->err);
  REQUIRE(built->exit_code == 0);

  mud::Command run_app;
  run_app.program = build_dir / "probe_app";
  const auto ran = mud::capture(run_app);
  REQUIRE(ran.has_value());
  CHECK(ran->exit_code == 0);
}

#endif

#ifndef _WIN32
TEST_CASE("open_environment is the user's own, with mud's tools last on PATH") {
  const ScopedEnv path("PATH", "/first:/usr/bin");
  const ScopedEnv prefix("CMAKE_PREFIX_PATH", "/opt/qt");
  const ScopedEnv cxx("CXX", std::nullopt);
  const ScopedEnv policy("CMAKE_POLICY_VERSION_MINIMUM", std::nullopt);
  mud::Tools tools;
  tools.ninja = "/m/ninja/ninja";
  tools.cmake = "/m/cmake/bin/cmake";
  auto env = mud::open_environment({}, tools);
  CHECK(env["PATH"] == "/first:/usr/bin:/m/ninja:/m/cmake/bin");
  CHECK(env["CMAKE_PREFIX_PATH"] == "/opt/qt");
  CHECK(env["CMAKE_POLICY_VERSION_MINIMUM"] == "3.5");
  CHECK_FALSE(env.contains("CXX"));

  const ScopedEnv given("CMAKE_POLICY_VERSION_MINIMUM", "3.10");
  CHECK(mud::open_environment({}, tools)["CMAKE_POLICY_VERSION_MINIMUM"] == "3.10");
}
#endif

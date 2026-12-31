#include "doctest/doctest.h"

#include <cstddef>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/hash.hpp"
#include "util/names.hpp"

using mud::Arch;
using mud::Os;
using mud::Profile;
using mud::ProfileName;

namespace {

Profile macos_profile() {
  Profile profile;
  profile.os = Os::macos;
  profile.arch = Arch::arm64;
  profile.compiler = {"/usr/bin/clang",
                      "/usr/bin/clang++",
                      "AppleClang",
                      "21.0.0",
                      "gnu",
                      "libc++",
                      "/Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk",
                      "27.3",
                      "AppleClang",
                      "21.0.0",
                      "gnu",
                      {}};
  profile.cpp = 23;
  profile.build_type = "Debug";
  profile.macos_deployment_target = "27.0";
  profile.macos_sdk = "27.3";
  profile.cmake_version = "4.5.1";
  return profile;
}

Profile linux_profile() {
  Profile profile;
  profile.os = Os::linux_os;
  profile.arch = Arch::x86_64;
  profile.compiler = {"/usr/bin/gcc", "/usr/bin/g++", "GNU", "13.2.0", "gnu", "libstdc++", {}, {},
                      "GNU",          "13.2.0",       "gnu",       {}};
  profile.cpp = 20;
  profile.build_type = "Release";
  profile.cmake_version = "4.5.1";
  return profile;
}

Profile windows_profile() {
  Profile profile;
  profile.os = Os::windows;
  profile.arch = Arch::x86_64;
  profile.compiler = {"C:/VS/cl.exe", "C:/VS/cl.exe", "MSVC", "19.44.35207", "msvc", "msvc", {},
                      {},             "MSVC",         "19.44.35207", "msvc", {}};
  profile.cpp = 23;
  profile.build_type = "Debug";
  profile.msvc_runtime = "MDd";
  profile.windows_sdk = "10.0.26100.0";
  profile.cmake_version = "4.5.1";
  return profile;
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("names of platforms and profiles") {
  CHECK(mud::to_string(Os::macos) == "macos");
  CHECK(mud::to_string(Os::linux_os) == "linux");
  CHECK(mud::to_string(Os::windows) == "windows");
  CHECK(mud::to_string(Arch::arm64) == "arm64");
  CHECK(mud::to_string(Arch::x86_64) == "x86_64");
  CHECK(mud::to_string(ProfileName::dev) == "dev");
  CHECK(mud::to_string(ProfileName::release) == "release");
}

TEST_CASE("make_profile follows the build-type table") {
  mud::Compiler gnu_style;
  gnu_style.stdlib = "libc++";
  mud::Compiler msvc;
  msvc.stdlib = "msvc";
  mud::Compiler clang_cl = msvc; // a different compiler on the same runtime
  clang_cl.id = "Clang";
  const mud::Tools tools{"cmake", "ninja", "4.5.1", {}};
  const auto build_type = [&](const mud::Compiler& compiler, ProfileName name, bool dependency) {
    return mud::make_profile(compiler, tools, name, 23, dependency).build_type;
  };
  const auto for_debugging = [&](const mud::Compiler& compiler, ProfileName name) {
    return mud::make_profile(compiler, tools, name, 23, true, {}, true).build_type;
  };
  CHECK(for_debugging(gnu_style, ProfileName::dev) == "Debug");
  CHECK(for_debugging(gnu_style, ProfileName::release) == "Release");

  CHECK(build_type(gnu_style, ProfileName::dev, false) == "Debug");
  CHECK(build_type(gnu_style, ProfileName::dev, true) == "RelWithDebInfo");
  CHECK(build_type(gnu_style, ProfileName::release, false) == "Release");
  CHECK(build_type(gnu_style, ProfileName::release, true) == "Release");

  for (const mud::Compiler& compiler : {msvc, clang_cl}) {
    CHECK(build_type(compiler, ProfileName::dev, false) == "Debug");
    CHECK(build_type(compiler, ProfileName::dev, true) == "Debug");
    CHECK(build_type(compiler, ProfileName::release, false) == "Release");
    CHECK(build_type(compiler, ProfileName::release, true) == "Release");
  }
}

TEST_CASE("a dependency has debug information only when the project asks, in dev") {
  mud::Compiler gnu_style;
  gnu_style.stdlib = "libc++";
  mud::Compiler msvc;
  msvc.stdlib = "msvc";
  msvc.frontend = "msvc";
  const mud::Tools tools{"cmake", "ninja", "4.5.1", {}};
  for (const mud::Compiler& compiler : {gnu_style, msvc}) {
    const auto profile = [&](ProfileName name, bool dependency, bool asked) {
      return mud::make_profile(compiler, tools, name, 23, dependency, {}, asked);
    };
    CHECK(profile(ProfileName::dev, true, false).debug_info == false);
    CHECK(profile(ProfileName::dev, true, true).debug_info == true);
    CHECK(profile(ProfileName::release, true, true).debug_info == false);
    // The project's own flags are its build type's, whatever its dependencies have.
    CHECK_FALSE(profile(ProfileName::dev, false, true).debug_info.has_value());
    CHECK(mud::profile_key(profile(ProfileName::dev, true, false)) !=
          mud::profile_key(profile(ProfileName::dev, true, true)));
    CHECK(mud::profile_key(profile(ProfileName::release, true, false)) ==
          mud::profile_key(profile(ProfileName::release, true, true)));
  }
}

TEST_CASE("toolchain_file: a dependency of a dev build is optimised, with its assertions") {
  Profile gnu = linux_profile();
  const std::string release = mud::toolchain_file(gnu);
  gnu.debug_info = false;
  CHECK(mud::toolchain_file(gnu) == release);
  gnu.build_type = "RelWithDebInfo";
  CHECK(contains(mud::toolchain_file(gnu),
                 "set(CMAKE_CXX_FLAGS_RELWITHDEBINFO \"-O2\" CACHE STRING \"\")\n"));
  gnu.build_type = "Debug";
  gnu.debug_info = true;
  CHECK_FALSE(contains(mud::toolchain_file(gnu), "_FLAGS_"));

  Profile msvc = windows_profile();
  CHECK_FALSE(contains(mud::toolchain_file(msvc), "DEBUG_INFORMATION"));
  CHECK_FALSE(contains(mud::toolchain_file(msvc), "_FLAGS_DEBUG"));
  msvc.debug_info = false;
  CHECK(contains(mud::toolchain_file(msvc), "set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT \"\")\n"));
  CHECK(contains(mud::toolchain_file(msvc),
                 "set(CMAKE_EXE_LINKER_FLAGS_DEBUG \"/INCREMENTAL:NO\" CACHE STRING \"\")\n"));
  for (const std::string language : {"C", "CXX"}) {
    CHECK(contains(mud::toolchain_file(msvc),
                   "set(CMAKE_" + language + "_FLAGS_DEBUG \"/O2 /Ob2\" CACHE STRING \"\")\n"));
  }
  CHECK(contains(mud::toolchain_file(msvc), "set(CMAKE_MSVC_RUNTIME_CHECKS \"\")\n"));
  msvc.debug_info = true;
  CHECK_FALSE(contains(mud::toolchain_file(msvc), "RUNTIME_CHECKS"));
  CHECK(contains(mud::toolchain_file(msvc),
                 "set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT \"Embedded\")\n"));
  CHECK_FALSE(contains(mud::toolchain_file(msvc), "_FLAGS_DEBUG"));
}

TEST_CASE("make_profile describes this machine") {
  const mud::Compiler compiler{"/bin/cc", "/bin/c++", "Clang", "17.0.1", "gnu",
                               "libstdc++", "/sdk/MacOSX27.3.sdk", "27.3", "Clang", "17.0.1",
                               "gnu",       {}};
  const mud::Tools tools{"/bin/cmake", "/bin/ninja", "4.5.1", "/usr/bin/python3"};
  const Profile profile = mud::make_profile(compiler, tools, ProfileName::dev, 20, false);

  CHECK(profile.os == mud::internal::host_os());
  CHECK(profile.arch == mud::internal::host_arch());
  CHECK(profile.compiler.cxx == "/bin/c++");
  CHECK(profile.compiler.id == "Clang");
  CHECK(profile.cpp == 20);
  CHECK(profile.link == "static");
  CHECK(profile.sanitizers.empty());
  CHECK_FALSE(profile.libstdcxx_debug);
  CHECK(profile.cmake_version == "4.5.1");
  CHECK_FALSE(profile.msvc_runtime.has_value());
  CHECK_FALSE(profile.windows_sdk.has_value());
  if (profile.os == Os::macos) {
    // The major version of the running system, then ".0".
    REQUIRE(profile.macos_deployment_target.has_value());
    const std::string target = *profile.macos_deployment_target;
    REQUIRE(target.size() > 2);
    CHECK(target.ends_with(".0"));
    CHECK(target.find_first_not_of("0123456789") == target.size() - 2);
    CHECK(profile.macos_sdk == std::optional<std::string>("27.3"));

    mud::Compiler without_sdk = compiler;
    without_sdk.sdk_version.clear();
    CHECK_FALSE(mud::make_profile(without_sdk, tools, ProfileName::dev, 20, false)
                    .macos_sdk.has_value());
  } else {
    CHECK_FALSE(profile.macos_deployment_target.has_value());
    CHECK_FALSE(profile.macos_sdk.has_value());
  }
}

TEST_CASE("profile_json is canonical: sorted keys, no whitespace, absent fields omitted") {
  CHECK(mud::profile_json(macos_profile()) ==
        R"({"arch":"arm64","build_type":"Debug",)"
        R"("c_compiler":{"frontend":"gnu","id":"AppleClang","version":"21.0.0"},)"
        R"("cmake":"4.5.1",)"
        R"("compiler":{"frontend":"gnu","id":"AppleClang","version":"21.0.0"},)"
        R"("cpp":23,"libstdcxx_debug":false,"link":"static",)"
        R"("macos_deployment_target":"27.0","macos_sdk":"27.3","os":"macos",)"
        R"("sanitizers":[],"stdlib":"libc++"})");

  CHECK(mud::profile_json(linux_profile()) ==
        R"({"arch":"x86_64","build_type":"Release",)"
        R"("c_compiler":{"frontend":"gnu","id":"GNU","version":"13.2.0"},)"
        R"("cmake":"4.5.1",)"
        R"("compiler":{"frontend":"gnu","id":"GNU","version":"13.2.0"},)"
        R"("cpp":20,"libstdcxx_debug":false,"link":"static",)"
        R"("os":"linux","sanitizers":[],"stdlib":"libstdc++"})");

  CHECK(mud::profile_json(windows_profile()) ==
        R"({"arch":"x86_64","build_type":"Debug",)"
        R"("c_compiler":{"frontend":"msvc","id":"MSVC","version":"19.44.35207"},)"
        R"("cmake":"4.5.1",)"
        R"("compiler":{"frontend":"msvc","id":"MSVC","version":"19.44.35207"},)"
        R"("cpp":23,"libstdcxx_debug":false,"link":"static","msvc_runtime":"MDd",)"
        R"("os":"windows","sanitizers":[],"stdlib":"msvc","windows_sdk":"10.0.26100.0"})");
}

TEST_CASE("profile_json writes sanitizers sorted and escapes strings") {
  Profile profile = linux_profile();
  profile.sanitizers = {"undefined", "address"};
  profile.libstdcxx_debug = true;
  profile.compiler.version = "13 \"quoted\"\\";
  const std::string json = mud::profile_json(profile);
  CHECK(contains(json, R"("sanitizers":["address","undefined"])"));
  CHECK(contains(json, R"("libstdcxx_debug":true)"));
  CHECK(contains(json, R"("version":"13 \"quoted\"\\")"));

  // Bytes that are not UTF-8 do not throw.
  profile.compiler.version = "\xff";
  CHECK_FALSE(mud::profile_json(profile).empty());
}

TEST_CASE("profile_key is the SHA-256 of the JSON and is stable") {
  const Profile profile = macos_profile();
  CHECK(mud::profile_key(profile) == mud::sha256_hex(mud::profile_json(profile)));
  CHECK(mud::profile_key(profile) == mud::profile_key(macos_profile()));
  // Fixed for all time: store entries are found by this value.
  CHECK(mud::profile_key(profile) ==
        "eb6d8a47b1f698eb5e3766562ab412ae7c77da141b71b5fdc56cfa5eb34db1a3");
  CHECK(mud::profile_key(linux_profile()) ==
        "f63370b582ee111c31b34486b0f1b1f68ac717300e544d03ae7a1da897401e1d");
  CHECK(mud::profile_key(windows_profile()) ==
        "d8b967bfe025703650d9d8a95a0e1a32fe7b8bc06d7c4cb7535879c9cd818994");
}

TEST_CASE("profile_key changes when any field of the profile changes") {
  const std::vector<std::function<void(Profile&)>> changes = {
      [](Profile& p) { p.os = Os::linux_os; },
      [](Profile& p) { p.arch = Arch::x86_64; },
      [](Profile& p) { p.compiler.id = "Clang"; },
      [](Profile& p) { p.compiler.version = "21.0.1"; },
      [](Profile& p) { p.compiler.frontend = "msvc"; },
      [](Profile& p) { p.compiler.c_id = "GNU"; },
      [](Profile& p) { p.compiler.c_version = "21.0.1"; },
      [](Profile& p) { p.compiler.c_frontend = "msvc"; },
      [](Profile& p) { p.compiler.stdlib = "libstdc++"; },
      [](Profile& p) { p.cpp = 20; },
      [](Profile& p) { p.build_type = "RelWithDebInfo"; },
      [](Profile& p) { p.link = "shared"; },
      [](Profile& p) { p.sanitizers = {"address"}; },
      [](Profile& p) { p.sanitizers = {"address", "undefined"}; },
      [](Profile& p) { p.libstdcxx_debug = true; },
      [](Profile& p) { p.msvc_runtime = "MD"; },
      [](Profile& p) { p.msvc_runtime = "MDd"; },
      [](Profile& p) { p.macos_deployment_target = "26.0"; },
      [](Profile& p) { p.macos_deployment_target.reset(); },
      [](Profile& p) { p.macos_sdk = "27.2"; },
      [](Profile& p) { p.macos_sdk.reset(); },
      [](Profile& p) { p.macos_architectures = {"x86_64"}; },
      [](Profile& p) { p.macos_architectures = {"arm64", "x86_64"}; },
      [](Profile& p) { p.windows_sdk = "10.0.26100.0"; },
      [](Profile& p) { p.cmake_version = "4.5.0"; },
  };
  std::set<std::string> keys = {mud::profile_key(macos_profile())};
  for (const auto& change : changes) {
    Profile profile = macos_profile();
    change(profile);
    keys.insert(mud::profile_key(profile));
  }
  CHECK(keys.size() == changes.size() + 1); // every key differs from every other
}

TEST_CASE("profile_key tells apart compilers that report the same id and version") {
  Profile plain = macos_profile();
  plain.compiler.macros = std::string(64, 'a');
  plain.compiler.c_macros = std::string(64, 'b');
  plain.compiler.file_hash = std::string(64, 'c');
  plain.compiler.c_file_hash = std::string(64, 'd');
  CHECK(contains(mud::profile_json(plain), R"("macros":")" + std::string(64, 'a') + "\""));
  CHECK(contains(mud::profile_json(plain), R"("file":")" + std::string(64, 'd') + "\""));
  const std::vector<std::function<void(Profile&)>> changes = {
      [](Profile& p) { p.compiler.macros = std::string(64, 'e'); },   // -march, -D, -fsanitize=address
      [](Profile& p) { p.compiler.c_macros = std::string(64, 'e'); },
      [](Profile& p) { p.compiler.file_hash = std::string(64, 'e'); }, // a wrapper script
      [](Profile& p) { p.compiler.c_file_hash = std::string(64, 'e'); },
  };
  std::set<std::string> keys = {mud::profile_key(plain)};
  for (const auto& change : changes) {
    Profile profile = plain;
    change(profile);
    keys.insert(mud::profile_key(profile));
  }
  CHECK(keys.size() == changes.size() + 1);
  // Where the compiler is does not count: the same compiler elsewhere builds the same.
  Profile moved = plain;
  moved.compiler.cxx = "/home/alice/toolchains/clang++";
  CHECK(mud::profile_key(moved) == mud::profile_key(plain));
}

TEST_CASE("macros_hash ignores the order and the blank lines of what a compiler printed") {
  using mud::internal::macros_hash;
  CHECK(macros_hash("#define A 1\n#define B 2\n") == macros_hash("#define B 2\r\n\n#define A 1"));
  CHECK(macros_hash("#define A 1\n") != macros_hash("#define A 2\n"));
  CHECK(macros_hash("#define A 1\n#define __SANITIZE_ADDRESS__ 1\n") != macros_hash("#define A 1\n"));
}

TEST_CASE("compiler_file_hash hashes the file once for its size and time") {
  test::TempDir temp;
  const std::filesystem::path compiler = temp.path / "cc";
  const std::filesystem::path cache = temp.path / "compilers.json";
  test::put(compiler, "#!/bin/sh\nexec clang \"$@\"\n");
  const std::string first = mud::internal::compiler_file_hash(compiler, cache);
  CHECK(first == mud::sha256_hex("#!/bin/sh\nexec clang \"$@\"\n"));
  CHECK(std::filesystem::is_regular_file(cache));
  // A link is the file it names.
  std::error_code no_links;
  std::filesystem::create_symlink(compiler, temp.path / "link", no_links);
  if (!no_links) {
    CHECK(mud::internal::compiler_file_hash(temp.path / "link", cache) == first);
  }
  // From the cache while size and time stay: a forged entry shows it is read.
  const std::string text = test::get(cache);
  const std::size_t at = text.find(first);
  REQUIRE(at != std::string::npos);
  test::put(cache, text.substr(0, at) + std::string(64, 'f') + text.substr(at + 64));
  CHECK(mud::internal::compiler_file_hash(compiler, cache) == std::string(64, 'f'));
  // A changed file is hashed again.
  test::put(compiler, "#!/bin/sh\nexec clang -fsanitize=undefined \"$@\"\n");
  CHECK(mud::internal::compiler_file_hash(compiler, cache) ==
        mud::sha256_hex("#!/bin/sh\nexec clang -fsanitize=undefined \"$@\"\n"));
  CHECK(mud::internal::compiler_file_hash(temp.path / "missing", cache).empty());
}

TEST_CASE("profile_key ignores what does not affect the binaries") {
  Profile moved = macos_profile();
  moved.compiler.cc = "/opt/toolchain/bin/clang";
  moved.compiler.cxx = "/opt/toolchain/bin/clang++";
  moved.compiler.sysroot = "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/"
                           "Developer/SDKs/MacOSX27.3.sdk";
  CHECK(mud::profile_key(moved) == mud::profile_key(macos_profile()));

  Profile one = macos_profile();
  one.sanitizers = {"address", "undefined"};
  Profile other = macos_profile();
  other.sanitizers = {"undefined", "address"};
  CHECK(mud::profile_key(one) == mud::profile_key(other));
}

TEST_CASE("toolchain_file on macOS") {
  const std::string expected =
      "# Generated by mud. Do not edit: changes are overwritten.\n"
      "set(CMAKE_C_COMPILER \"/usr/bin/clang\")\n"
      "set(CMAKE_CXX_COMPILER \"/usr/bin/clang++\")\n"
      "set(CMAKE_OBJC_COMPILER \"/usr/bin/clang\")\n"
      "set(CMAKE_OBJCXX_COMPILER \"/usr/bin/clang++\")\n"
      "if(NOT DEFINED CMAKE_CXX_STANDARD)\n"
      "  set(CMAKE_CXX_STANDARD 23)\n"
      "endif()\n"
      "if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)\n"
      "  set(CMAKE_CXX_SCAN_FOR_MODULES OFF)\n"
      "endif()\n"
      "set(CMAKE_POSITION_INDEPENDENT_CODE ON)\n"
      "if(CMAKE_GENERATOR MATCHES \"Ninja\" AND NOT CMAKE_MAKE_PROGRAM AND NOT "
      "\"$ENV{MUD_NINJA}\" STREQUAL \"\")\n"
      "  set(CMAKE_MAKE_PROGRAM \"$ENV{MUD_NINJA}\" CACHE FILEPATH \"\")\n"
      "endif()\n"
      "if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)\n"
      "  set(CMAKE_OSX_DEPLOYMENT_TARGET \"27.0\" CACHE STRING \"\")\n"
      "endif()\n"
      "set(CMAKE_OSX_SYSROOT \"/Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk\" CACHE "
      "PATH \"\" FORCE)\n"
      "set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)\n"
      "set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)\n"
      "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)\n"
      "set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)\n"
      "set(CMAKE_IGNORE_PREFIX_PATH "
      "\"/usr/local;/opt/homebrew;/opt/local;/home/linuxbrew/.linuxbrew\")\n"
      "set(CMAKE_SYSTEM_PROGRAM_PATH \"/usr/bin;/bin\")\n"
      "set(CMAKE_IGNORE_PATH "
      "\"/Library/Frameworks;$ENV{HOME}/Library/Frameworks;/opt/homebrew/Frameworks\")\n";
  CHECK(mud::toolchain_file(macos_profile()) == expected);

  // Pure: changing HOME does not change the generated text ($ENV{HOME} is left for CMake).
  test::ScopedEnv home("HOME", "/some/other/home");
  CHECK(mud::toolchain_file(macos_profile()) == expected);

}

TEST_CASE("toolchain_file without a C++ standard sets no CMAKE_CXX_STANDARD") {
  const std::string with = mud::toolchain_file(linux_profile());
  const std::string without = mud::toolchain_file(linux_profile(), false);
  CHECK(with.find("CMAKE_CXX_STANDARD") != std::string::npos);
  CHECK(without.find("CMAKE_CXX_STANDARD") == std::string::npos);
  std::string expected = with;
  const std::string block = "if(NOT DEFINED CMAKE_CXX_STANDARD)\n"
                            "  set(CMAKE_CXX_STANDARD 20)\n"
                            "endif()\n";
  expected.erase(expected.find(block), block.size());
  CHECK(without == expected);
}

TEST_CASE("toolchain_file on Linux has nothing platform-specific") {
  CHECK(mud::toolchain_file(linux_profile()) ==
        "# Generated by mud. Do not edit: changes are overwritten.\n"
        "set(CMAKE_C_COMPILER \"/usr/bin/gcc\")\n"
        "set(CMAKE_CXX_COMPILER \"/usr/bin/g++\")\n"
        "if(NOT DEFINED CMAKE_CXX_STANDARD)\n"
        "  set(CMAKE_CXX_STANDARD 20)\n"
        "endif()\n"
        "if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)\n"
        "  set(CMAKE_CXX_SCAN_FOR_MODULES OFF)\n"
        "endif()\n"
        "set(CMAKE_POSITION_INDEPENDENT_CODE ON)\n"
        "if(CMAKE_GENERATOR MATCHES \"Ninja\" AND NOT CMAKE_MAKE_PROGRAM AND NOT "
        "\"$ENV{MUD_NINJA}\" STREQUAL \"\")\n"
        "  set(CMAKE_MAKE_PROGRAM \"$ENV{MUD_NINJA}\" CACHE FILEPATH \"\")\n"
        "endif()\n"
        "set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)\n"
        "set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)\n"
        "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)\n"
        "set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)\n"
        "set(CMAKE_IGNORE_PREFIX_PATH "
        "\"/usr/local;/opt/homebrew;/opt/local;/home/linuxbrew/.linuxbrew\")\n"
        "set(CMAKE_SYSTEM_PROGRAM_PATH \"/usr/bin;/bin\")\n");
}

TEST_CASE("toolchain_file names the archiver and ranlib detection found") {
  mud::Profile profile = linux_profile();
  profile.compiler.ar = "/usr/lib/llvm-22/bin/llvm-ar";
  profile.compiler.ranlib = "/usr/lib/llvm-22/bin/llvm-ranlib";
  const std::string text = mud::toolchain_file(profile);
  CHECK(text.ends_with("set(CMAKE_AR \"/usr/lib/llvm-22/bin/llvm-ar\")\n"
                       "set(CMAKE_RANLIB \"/usr/lib/llvm-22/bin/llvm-ranlib\")\n"
                       "set(CMAKE_SYSTEM_PROGRAM_PATH \"/usr/bin;/bin\")\n"));
}

TEST_CASE("toolchain_file on Windows reads the program folders from the environment") {
  // The same text whatever is on PATH: the folders come from MUD_PROGRAM_PATH at configure time.
  const std::string text = mud::toolchain_file(windows_profile());
  CHECK(text.find("file(TO_CMAKE_PATH \"$ENV{MUD_PROGRAM_PATH}\" CMAKE_SYSTEM_PROGRAM_PATH)\n") !=
        std::string::npos);
  CHECK(text.find("/usr/bin;/bin") == std::string::npos);
  test::ScopedEnv path("PATH", "C:/somewhere/else");
  CHECK(mud::toolchain_file(windows_profile()) == text);
}

TEST_CASE("toolchain_file leaves module scanning on with MSVC") {
  CHECK(mud::toolchain_file(linux_profile()).find("CMAKE_CXX_SCAN_FOR_MODULES") !=
        std::string::npos);
  CHECK(mud::toolchain_file(windows_profile()).find("CMAKE_CXX_SCAN_FOR_MODULES") ==
        std::string::npos);
}

TEST_CASE("toolchain_file names the MSVC runtime on Windows") {
  Profile profile = windows_profile();
  const auto runtime_line = [&](const std::string& runtime) {
    profile.msvc_runtime = runtime;
    const std::string text = mud::toolchain_file(profile);
    const std::size_t begin = text.find("set(CMAKE_MSVC_RUNTIME_LIBRARY");
    REQUIRE(begin != std::string::npos);
    return text.substr(begin, text.find('\n', begin) - begin);
  };
  CHECK(runtime_line("MD") == "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreadedDLL\")");
  CHECK(runtime_line("MDd") == "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreadedDebugDLL\")");
  CHECK(runtime_line("MT") == "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreaded\")");
  CHECK(runtime_line("MTd") == "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreadedDebug\")");

  const std::string text = mud::toolchain_file(profile);
  CHECK(contains(text, "set(CMAKE_C_COMPILER \"C:/VS/cl.exe\")\n"));
  CHECK_FALSE(contains(text, "CMAKE_OSX_DEPLOYMENT_TARGET"));
  CHECK_FALSE(contains(text, "CMAKE_OSX_SYSROOT"));
  CHECK_FALSE(contains(text, "CMAKE_IGNORE_PATH"));
  CHECK(contains(text, "set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)\n"));
}

TEST_CASE("toolchain_file adds sanitizer flags only when requested") {
  CHECK_FALSE(contains(mud::toolchain_file(linux_profile()), "sanitize"));

  Profile profile = linux_profile();
  profile.sanitizers = {"undefined", "address"};
  const std::string text = mud::toolchain_file(profile);
  for (const std::string variable :
       {"CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT", "CMAKE_EXE_LINKER_FLAGS_INIT",
        "CMAKE_SHARED_LINKER_FLAGS_INIT", "CMAKE_MODULE_LINKER_FLAGS_INIT"}) {
    CHECK(contains(text, "set(" + variable + " \"-fsanitize=address,undefined\")\n"));
  }

  Profile msvc = windows_profile();
  msvc.sanitizers = {"address"};
  const std::string msvc_text = mud::toolchain_file(msvc);
  CHECK(contains(msvc_text, "set(CMAKE_C_FLAGS_INIT \"/fsanitize=address\")\n"));
  CHECK(contains(msvc_text, "set(CMAKE_CXX_FLAGS_INIT \"/fsanitize=address\")\n"));
  CHECK_FALSE(contains(msvc_text, "LINKER_FLAGS"));
}

TEST_CASE("toolchain_file escapes paths and gives the same result when read again") {
  Profile profile = linux_profile();
  profile.compiler.cc = "/opt/my \"tools\"/$HOME/gcc";
  profile.compiler.cxx = "/opt/back\\slash/g++";
  profile.sanitizers = {"address"};
  profile.macos_deployment_target = "27.0";
  profile.msvc_runtime = "MD";
  const std::string text = mud::toolchain_file(profile);
  CHECK(contains(text, "set(CMAKE_C_COMPILER \"/opt/my \\\"tools\\\"/\\$HOME/gcc\")\n"));
#ifdef _WIN32
  // A backslash separates folders on Windows, and CMake is given '/'.
  CHECK(contains(text, "set(CMAKE_CXX_COMPILER \"/opt/back/slash/g++\")\n"));
#else
  CHECK(contains(text, "set(CMAKE_CXX_COMPILER \"/opt/back\\\\slash/g++\")\n"));
#endif

  Profile mac = macos_profile();
  mac.compiler.sysroot = "/SDKs/Mac \"1\"/$VER/MacOSX.sdk";
  const std::string mac_text = mud::toolchain_file(mac);
  CHECK(contains(mac_text, "set(CMAKE_OSX_SYSROOT \"/SDKs/Mac \\\"1\\\"/\\$VER/MacOSX.sdk\" "
                           "CACHE PATH \"\" FORCE)\n"));

  // CMake reads the file for every compiler check: nothing in it may accumulate.
  CHECK_FALSE(contains(text, "APPEND"));
  CHECK_FALSE(contains(text, "PREPEND"));
  // And it leaves alone what belongs on the command line. Ninja is named only for a nested
  // CMake that was given none, from the environment mud gives every build.
  for (const std::string absent : {"CMAKE_BUILD_TYPE", "CMAKE_PREFIX_PATH"}) {
    CHECK_FALSE(contains(text, absent));
    CHECK_FALSE(contains(mac_text, absent));
  }
  CHECK(contains(text, "AND NOT CMAKE_MAKE_PROGRAM AND"));
  CHECK_FALSE(contains(text, "set(CMAKE_GENERATOR"));
}

TEST_CASE("macos_target_used takes what serves every compile command") {
  const auto used = [](std::vector<std::string> commands) {
    std::string json = "[";
    for (const std::string& command : commands) {
      json += (json.size() > 1 ? "," : "") + ("{\"command\":\"" + command + "\"}");
    }
    return mud::internal::macos_target_used(json + "]", "27.0", "arm64");
  };
  // Nothing that differs from the default: no flag, the default's, or a newer macOS.
  CHECK(used({}) == mud::MacosTarget{});
  CHECK(used({"cc -c a.c"}) == mud::MacosTarget{});
  CHECK(used({"cc -arch arm64 -mmacosx-version-min=27.0 -c a.c"}) == mud::MacosTarget{});
  CHECK(used({"cc -mmacosx-version-min=27.2 -c a.c"}) == mud::MacosTarget{});
  // The lowest of the project, by number, where the last flag of a command counts.
  CHECK(used({"cc -mmacosx-version-min=13.0 -c a.c", "cc -mmacos-version-min=9.4 -c b.c"}) ==
        mud::MacosTarget{"9.4", {}});
  CHECK(used({"cc -mmacosx-version-min=11 -mmacosx-version-min=14.0 -c a.c"}) ==
        mud::MacosTarget{"14.0", {}});
  // All the architectures together.
  CHECK(used({"cc -arch x86_64 -arch arm64 -c a.c"}) == mud::MacosTarget{"", {"arm64", "x86_64"}});
  CHECK(used({"cc -arch x86_64 -c a.c", "cc -arch arm64 -c b.c"}) ==
        mud::MacosTarget{"", {"arm64", "x86_64"}});
  CHECK(used({"cc -arch x86_64 -c a.c"}) == mud::MacosTarget{"", {"x86_64"}});
  CHECK(mud::internal::macos_target_used("not json", "27.0", "arm64") == mud::MacosTarget{});
}

TEST_CASE("a dependency's toolchain file sets the macOS target of the project") {
  Profile profile = macos_profile();
  profile.debug_info = false; // a dependency
  profile.macos_deployment_target = "13.0";
  CHECK_FALSE(contains(mud::toolchain_file(profile), "CMAKE_OSX_ARCHITECTURES"));
  profile.macos_architectures = {"arm64", "x86_64"};
  const std::string text = mud::toolchain_file(profile);
  CHECK(contains(text, "\nset(CMAKE_OSX_DEPLOYMENT_TARGET \"13.0\" CACHE STRING \"\" FORCE)\n"));
  CHECK(contains(text, "set(CMAKE_OSX_ARCHITECTURES \"arm64;x86_64\" CACHE STRING \"\" FORCE)\n"));
}

TEST_CASE("the profiles that mud.toml may name are those there are") {
  CHECK(std::size(mud::names::profiles) == 2);
  CHECK(mud::to_string(ProfileName::dev) == "dev");
  CHECK(mud::to_string(ProfileName::release) == "release");
}

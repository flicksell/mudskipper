// A project's toolchain file that names a target (toolchain.md, "A toolchain file that names a
// target"): what is read out of CMake's report, the build key, and mud's own toolchain file.
#include "doctest/doctest.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Arch;
using mud::Os;
using mud::Profile;
using mud::ToolchainTarget;

namespace {

bool has(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

const char* const cross_report = "named-system=Linux\n"
                                 "named-cc=aarch64-linux-gnu-gcc\n"
                                 "named-cxx=/usr/bin/aarch64-linux-gnu-g++\n"
                                 "processor=aarch64\n"
                                 "target=TRUE\n"
                                 "system=Linux\n"
                                 "pointer=8\n"
                                 "emulator=qemu-aarch64;-L;/usr/aarch64-linux-gnu\n"
                                 "shared=TRUE\n"
                                 "CXX-FLAGS=-mcpu=cortex-a72\n"
                                 "roots=;/usr/aarch64-linux-gnu;/usr/include;/usr/lib/../lib;/;"
                                 "/opt/homebrew;/home/linuxbrew/.linuxbrew/;"
                                 "/usr/lib/gcc-cross/aarch64-linux-gnu/13/include\n";

mud::Compiler compiler_of(const char* id, const char* version, const char* frontend = "gnu",
                          const char* stdlib = "libstdc++") {
  mud::Compiler compiler;
  compiler.id = id;
  compiler.version = version;
  compiler.frontend = frontend;
  compiler.stdlib = stdlib;
  return compiler;
}

ToolchainTarget cross() {
  ToolchainTarget target = mud::internal::parse_target(
      cross_report, "#define __aarch64__ 1\n", Os::linux_os, Arch::x86_64);
  target.file = "/project/arm64.cmake";
  target.files = {{"/project/arm64.cmake", "aa"}, {"/project/flags.cmake", "bb"}};
  target.environment = {{"SDK", "/opt/sdk"}};
  target.options = {{"ABI", "v8"}};
  return target;
}

Profile profile_for(const ToolchainTarget& target) {
  Profile profile;
  profile.os = Os::linux_os;
  profile.arch = Arch::x86_64;
  profile.compiler.cc = "/usr/bin/aarch64-linux-gnu-gcc";
  profile.compiler.cxx = "/usr/bin/aarch64-linux-gnu-g++";
  profile.compiler.id = "GNU";
  profile.build_type = "RelWithDebInfo";
  profile.debug_info = false;
  profile.compiler.target = target;
  return profile;
}

} // namespace

TEST_CASE("the flag of a C++ standard is CMake's for the compiler and its version") {
  test::TempDir temp;
  const test::ScopedEnv home("MUD_HOME", temp.path.string());
  mud::Tools tools;
  tools.cmake = MUD_TEST_CMAKE;
  const auto flag = [&](const mud::Compiler& compiler, int cpp) {
    const auto found = mud::cxx_standard_flag(compiler, cpp, tools);
    return found ? *found : "error: " + found.error().message;
  };
  // Ubuntu 20.04's GCC knows C++20 by its working name alone.
  CHECK(flag(compiler_of("GNU", "9.4.0"), 20) == "-std=c++2a");
  CHECK(flag(compiler_of("GNU", "9.4.0"), 17) == "-std=c++17");
  CHECK(flag(compiler_of("GNU", "13.2.0"), 20) == "-std=c++20");
  CHECK(flag(compiler_of("GNU", "13.2.0"), 11) == "-std=c++11");
  CHECK(flag(compiler_of("Clang", "10.0.0"), 20) == "-std=c++2a");
  CHECK(flag(compiler_of("Clang", "18.1.3"), 23) == "-std=c++23");
  CHECK(flag(compiler_of("AppleClang", "12.0.5"), 20) == "-std=c++2a");
  CHECK(flag(compiler_of("AppleClang", "17.0.0"), 20) == "-std=c++20");
  const mud::Compiler cl = compiler_of("MSVC", "19.44.35211", "msvc", "msvc");
  CHECK(flag(cl, 11).empty());
  CHECK(flag(cl, 17) == "-std:c++17");
  CHECK(flag(cl, 20) == "-std:c++20");
  CHECK(flag(cl, 23) == "-std:c++latest");
  CHECK(flag(compiler_of("Clang", "19.1.0", "msvc", "msvc"), 20) == "-std:c++20");
  // A standard newer than all it knows is the newest, as with CMAKE_CXX_STANDARD.
  CHECK(flag(compiler_of("GNU", "9.4.0"), 23) == "-std=c++2a");
  CHECK(flag(compiler_of("Unheard", "1.0"), 20).empty());
  tools.cmake = temp.path / "no-cmake";
  CHECK(flag(cl, 20).starts_with("error: "));
}

TEST_CASE("target: what CMake reported of a cross compiler") {
  const ToolchainTarget target = cross();
  CHECK(target.name == "Linux arm64");
  CHECK(mud::system_of(target) == "linux");
  CHECK(target.foreign);
  CHECK(target.shared_libraries);
  CHECK_FALSE(target.own_compiler);
  CHECK(target.resolve_cc); // the other has its folder
  CHECK_FALSE(target.resolve_cxx);
  CHECK(target.emulator ==
        std::vector<std::string>{"qemu-aarch64", "-L", "/usr/aarch64-linux-gnu"});
  // The machine's own folders are no part of the platform, also where the compiler lists them.
  CHECK(target.platform ==
        std::vector<fs::path>{"/usr/aarch64-linux-gnu",
                              "/usr/lib/gcc-cross/aarch64-linux-gnu/13/include"});
  CHECK(target.commands.crosses);
  CHECK(target.commands.processor == "arm64");
  mud::Compiler compiler;
  compiler.target = target;
  CHECK(mud::platform_roots(compiler) == target.platform);
}

TEST_CASE("target: whether the project decides what a Mac's libraries are built for") {
  const bool mac = mud::internal::host_os() == mud::Os::macos;
  mud::Compiler compiler;
  CHECK(mud::follows_macos_target(compiler) == mac); // no file that names a target
  compiler.target = cross();
  CHECK_FALSE(mud::follows_macos_target(compiler)); // another system
  if (!mac) {
    return;
  }
  // As CMake reports a file that only says `Darwin`: with mud's default deployment target.
  ToolchainTarget darwin;
  darwin.system = "Darwin";
  darwin.facts["osx-deployment-target"] = mud::internal::deployment_target().value_or("");
  compiler.target = darwin;
  CHECK(mud::follows_macos_target(compiler));
  compiler.target->facts["architectures"] =
      std::string(mud::to_string(mud::internal::host_arch()));
  CHECK(mud::follows_macos_target(compiler));
  compiler.target->facts["architectures"] = "arm64;x86_64";
  CHECK_FALSE(mud::follows_macos_target(compiler));
  compiler.target = darwin;
  compiler.target->facts["osx-deployment-target"] = "10.15";
  CHECK_FALSE(mud::follows_macos_target(compiler));
}

TEST_CASE("target: whether it is this machine's system") {
  const auto foreign = [](const std::string& report, const std::string& macros, Os os, Arch arch) {
    return mud::internal::parse_target(report, macros, os, arch).foreign;
  };
  const std::string x64 = "#define __x86_64__ 1\n";
  CHECK_FALSE(foreign("system=Linux\n", x64, Os::linux_os, Arch::x86_64));
  CHECK_FALSE(foreign("system=Linux\n", "#define __i386__ 1\n", Os::linux_os, Arch::x86_64));
  CHECK(foreign("system=Linux\n", x64, Os::linux_os, Arch::arm64));
  CHECK(foreign("system=Linux\nsysroot=/opt/root\n", x64, Os::linux_os, Arch::x86_64));
  CHECK_FALSE(foreign("system=Darwin\n", x64, Os::macos, Arch::arm64)); // the SDK has both
  CHECK(foreign("system=iOS\n", "#define __aarch64__ 1\n", Os::macos, Arch::arm64));

  const ToolchainTarget mac =
      mud::internal::parse_target("system=Darwin\n", x64, Os::macos, Arch::arm64);
  CHECK(mac.name == "macOS x86_64");
  CHECK(mac.own_compiler);
  CHECK(mac.commands.crosses); // which its programs are for all the same
  CHECK(mud::internal::canonical_triple("arm64-apple-darwin27.2.0", "arm64") == "aarch64-apple-darwin27.2.0");
  CHECK(mud::internal::canonical_triple("x86_64-linux-gnu", "x86") == "i686-linux-gnu"); // gcc -m32
  CHECK_FALSE(mud::internal::parse_target("system=Linux\n", x64, Os::linux_os, Arch::x86_64).commands.crosses);
  CHECK(mud::system_of(mac) == "macos");
  const ToolchainTarget wasm = mud::internal::parse_target(
      "named-system=Emscripten\nsystem=Emscripten\nprocessor=x86\nshared=FALSE\n",
      "#define __wasm32__ 1\n", Os::linux_os, Arch::x86_64);
  CHECK(wasm.name == "Emscripten wasm32");
  CHECK(mud::system_of(wasm) == "emscripten");
  CHECK_FALSE(wasm.own_compiler);
  CHECK_FALSE(wasm.shared_libraries);
}

TEST_CASE("target: Windows for another processor") {
  // cl is not asked for its macros by CMake, and says what it compiles for in its own words.
  const auto parse = [](const std::string& architecture, Arch arch) {
    return mud::internal::parse_target("named-system=Windows\nnamed-processor=ARM64\n"
                                       "system=Windows\nprocessor=ARM64\nshared=TRUE\n"
                                       "roots=;C:/;C:/an sdk/root\narchitecture=" + architecture + "\n",
                                       "", Os::windows, arch);
  };
  const ToolchainTarget arm = parse("ARM64", Arch::x86_64);
  CHECK(arm.name == "Windows arm64");
  CHECK(mud::system_of(arm) == "windows");
  CHECK(arm.foreign);
  CHECK(arm.own_compiler); // the file names none
#ifdef _WIN32
  CHECK(arm.platform == std::vector<fs::path>{"C:/an sdk/root"}); // and not the drive
#endif
  CHECK_FALSE(parse("ARM64", Arch::arm64).foreign);
  CHECK(parse("x64", Arch::x86_64).name == "Windows x86_64");
  CHECK_FALSE(parse("X86", Arch::x86_64).foreign); // which x86-64 runs

  Profile profile = profile_for(arm);
  profile.os = Os::windows;
  profile.compiler.cc = profile.compiler.cxx = "C:/vs/bin/Hostx64/arm64/cl.exe";
  profile.compiler.id = "MSVC";
  profile.compiler.environment = {{"WindowsSdkVerBinPath", "C:\\kits\\bin\\10.0\\"}};
  const std::string text = mud::toolchain_file(profile);
  CHECK(has(text, "set(CMAKE_CXX_COMPILER \"C:/vs/bin/Hostx64/arm64/cl.exe\")"));
  CHECK(has(text, "set(CMAKE_RC_COMPILER \"C:/kits/bin/10.0/x64/rc.exe\")")); // it runs here
  profile.compiler.environment.clear();
  CHECK_FALSE(has(mud::toolchain_file(profile), "CMAKE_RC_COMPILER"));
}

TEST_CASE("target: the processors of Windows by any of their names") {
  using mud::internal::msvc_target;
  for (const char* name : {"ARM64", "aarch64"}) CHECK(msvc_target(name) == "arm64");
  for (const char* name : {"AMD64", "x86_64", "x64"}) CHECK(msvc_target(name) == "x64");
  for (const char* name : {"x86", "i686", "Win32"}) CHECK(msvc_target(name) == "x86");
  for (const char* name : {"", "mips", "arm"}) CHECK(msvc_target(name).empty());
  // Each has an environment of its own, and this machine's keeps the name it had.
  const mud::internal::VisualStudio studio{"C:/vs", "17.1"};
  const auto id = [&](const std::string& target) {
    return mud::internal::msvc_environment_id(studio, "", {"10.0"}, target);
  };
  const std::string own = mud::internal::host_arch() == Arch::arm64 ? "arm64" : "x64";
  CHECK(id("") == id(own));
  CHECK(id("x86") != id(""));
}

TEST_CASE("target: every fact of it is in the build key, and no path of a file is") {
  const std::vector<std::function<void(ToolchainTarget&)>> changes = {
      [](ToolchainTarget& t) { t.facts["system"] = "Generic"; },
      [](ToolchainTarget& t) { t.facts["CXX-FLAGS"] = "-mcpu=cortex-a53"; },
      [](ToolchainTarget& t) { t.facts["sysroot"] = "/opt/root"; },
      [](ToolchainTarget& t) { t.files["/project/flags.cmake"] = "cc"; },
      [](ToolchainTarget& t) { t.files.erase("/project/flags.cmake"); },
      [](ToolchainTarget& t) { t.environment["SDK"] = "/opt/sdk-2"; },
      [](ToolchainTarget& t) { t.options["ABI"] = "v7"; },
  };
  const std::string key = mud::profile_key(profile_for(cross()));
  std::set<std::string> keys = {key};
  for (const auto& change : changes) {
    ToolchainTarget target = cross();
    change(target);
    keys.insert(mud::profile_key(profile_for(target)));
  }
  CHECK(keys.size() == changes.size() + 1);

  ToolchainTarget elsewhere = cross();
  elsewhere.file = "/copy/arm64.cmake";
  elsewhere.files = {{"/copy/arm64.cmake", "aa"}, {"/copy/flags.cmake", "bb"}};
  CHECK(mud::profile_key(profile_for(elsewhere)) == key);

  Profile native = profile_for(cross());
  native.compiler.target.reset();
  CHECK(mud::profile_key(native) != key);
  CHECK_FALSE(has(mud::profile_json(native), "target"));
}

TEST_CASE("target: the toolchain file of a dependency includes the project's") {
  const std::string text = mud::toolchain_file(profile_for(cross()));
  CHECK(has(text, "# For Linux arm64, "));
  const std::size_t option = text.find("set(ABI \"v8\" CACHE STRING \"\")");
  const std::size_t include = text.find("include(\"/project/arm64.cmake\")");
  const std::size_t compiler =
      text.find("set(CMAKE_C_COMPILER \"/usr/bin/aarch64-linux-gnu-gcc\")");
  const std::size_t packages = text.find("unset(CMAKE_PREFIX_PATH)");
  const std::size_t restrictions = text.find("set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)");
  REQUIRE(restrictions != std::string::npos);
  CHECK(option < include);
  CHECK(include < compiler);
  CHECK(compiler < packages);
  CHECK(packages < restrictions);
  CHECK_FALSE(has(text, "set(CMAKE_CXX_COMPILER ")); // the file has it whole
  CHECK(has(text, "set(CMAKE_CROSSCOMPILING_EMULATOR \"qemu-aarch64;-L;/usr/aarch64-linux-gnu\")"));
  CHECK(text.find("set(CMAKE_POSITION_INDEPENDENT_CODE ON)") < include);

  // The project's own keeps the folders of its packages.
  Profile project = profile_for(cross());
  project.debug_info.reset();
  CHECK_FALSE(has(mud::toolchain_file(project), "unset(CMAKE_PREFIX_PATH)"));
  CHECK(has(text, "set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)"));

  // A changed file is another text, so that a build folder made with the old one is not used.
  ToolchainTarget edited = cross();
  edited.files["/project/flags.cmake"] = "cc";
  CHECK(mud::toolchain_file(profile_for(edited)) != text);

  ToolchainTarget wasm = cross();
  wasm.shared_libraries = false;
  CHECK_FALSE(has(mud::toolchain_file(profile_for(wasm)), "POSITION_INDEPENDENT"));
}

TEST_CASE("target: the variables and options a toolchain file mentions") {
  const std::string text = "set(ROOT \"$ENV{VENDOR_SDK}\")\nif(DEFINED ENV{Other_1})\nendif()\n"
                           "$ENV{PATH} $ENV{HOME} $ENV{CMAKE_PREFIX_PATH} $ENV{PKG_CONFIG_PATH} "
                           "$ENV{${name}} ENV{open\nif(NOT ANDROID_ABI)\n${ANDROID_ABI_LEVEL}";
  CHECK(mud::internal::environment_names(text) ==
        std::set<std::string>{"Other_1", "VENDOR_SDK"});
  CHECK(mud::internal::mentions(text, "ANDROID_ABI"));
  CHECK(mud::internal::mentions(text, "ANDROID_ABI_LEVEL"));
  CHECK_FALSE(mud::internal::mentions(text, "ANDROID"));
  CHECK_FALSE(mud::internal::mentions(text, ""));
}

TEST_CASE("target: a file of a package manager names none") {
  const test::TempDir temp;
  const test::ScopedEnv home("MUD_HOME", (temp.path / "home").string());
  const fs::path file = temp.path / "packages.cmake";
  test::put(file, "set(CMAKE_PREFIX_PATH /packages)\nset(CMAKE_CXX_FLAGS_INIT -DX)\n");
  mud::Compiler host;
  host.cc = "/usr/bin/mud-cc";
  host.cxx = "/usr/bin/mud-c++";
  mud::Tools tools;
  tools.cmake = MUD_TEST_CMAKE;
  tools.ninja = MUD_TEST_NINJA;
  const auto none = mud::target_compiler(file, {}, &host, tools);
  REQUIRE(none.has_value());
  CHECK_FALSE(none->has_value());
  // mud's own compiler by its bare name is no other one, as Conan writes it.
  test::put(file, "set(CMAKE_C_COMPILER mud-cc)\nset(CMAKE_CXX_COMPILER mud-c++)\n");
  const auto same = mud::target_compiler(file, {}, &host, tools);
  REQUIRE(same.has_value());
  CHECK_FALSE(same->has_value());
  // A package manager's may need the project; one that sets the system is a target's, and an
  // error, not a build for this machine.
  test::put(file, "message(FATAL_ERROR \"no project\")\n");
  const auto manager = mud::target_compiler(file, {}, &host, tools);
  REQUIRE(manager.has_value());
  CHECK_FALSE(manager->has_value());
  test::put(file, "message(FATAL_ERROR \"no SDK\")\nset(CMAKE_SYSTEM_NAME Vendor)\n");
  const auto broken = mud::target_compiler(file, {}, &host, tools);
  REQUIRE_FALSE(broken.has_value());
  CHECK(has(broken.error().message, "does not work: no SDK"));
}

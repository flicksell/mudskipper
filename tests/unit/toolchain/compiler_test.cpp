#include "doctest/doctest.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Os;
using mud::internal::install_help;
using mud::internal::parse_c_compiler_macros;
using mud::internal::parse_compiler_macros;
using test::ScopedEnv;

namespace {

// What a real compiler printed for `-x c++ -dM -E -include cstddef`, unedited. The Apple Clang
// file is from the machine this module was written on; the others are from Compiler Explorer.
std::string sample(const std::string& name) {
  const std::string text = test::get(fs::path(MUD_TEST_DATA_DIR) / "unit/toolchain/data" / name);
  REQUIRE_FALSE(text.empty());
  return text;
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// An executable shell script.
fs::path script(const fs::path& file, const std::string& body) {
  test::put(file, "#!/bin/sh\n" + body + "\n");
  fs::permissions(file, fs::perms::owner_all);
  return file;
}

// Three numbers separated by full stops.
bool is_version(const std::string& text) {
  int numbers = 0;
  std::size_t begin = 0;
  while (begin <= text.size()) {
    const std::size_t end = std::min(text.find('.', begin), text.size());
    if (end == begin || text.find_first_not_of("0123456789", begin) < end) {
      return false;
    }
    ++numbers;
    begin = end + 1;
  }
  return numbers == 3;
}

} // namespace

TEST_CASE("compiler identification reads real compiler output") {
  struct Case {
    std::string file;
    std::string id;
    std::string version;
    std::string stdlib;
  };
  for (const Case& expected : {
           Case{"apple-clang-21.0.0-arm64-macos.txt", "AppleClang", "21.0.0", "libc++"},
           Case{"clang-17.0.1-x86_64-linux-libstdcxx.txt", "Clang", "17.0.1", "libstdc++"},
           Case{"clang-21.1.0-x86_64-linux-libcxx.txt", "Clang", "21.1.0", "libc++"},
           Case{"gcc-13.2-x86_64-linux.txt", "GNU", "13.2.0", "libstdc++"},
       }) {
    CAPTURE(expected.file);
    const auto compiler = parse_compiler_macros(sample(expected.file));
    REQUIRE(compiler.has_value());
    CHECK(compiler->id == expected.id);
    CHECK(compiler->version == expected.version);
    CHECK(compiler->stdlib == expected.stdlib);
    CHECK(compiler->frontend == "gnu");
    CHECK(compiler->cc.empty());
    CHECK(compiler->cxx.empty());
    CHECK(compiler->sysroot.empty());
    CHECK(compiler->sdk_version.empty());

    const auto c_info = parse_c_compiler_macros(sample(expected.file));
    REQUIRE(c_info.has_value());
    CHECK(c_info->id == expected.id);
    CHECK(c_info->version == expected.version);
    CHECK(c_info->frontend == "gnu");
  }

  SUBCASE("C compiler macro parsing does not require C++ standard library macros") {
    const auto gcc_c = parse_c_compiler_macros("#define __GNUC__ 13\n"
                                               "#define __GNUC_MINOR__ 2\n"
                                               "#define __GNUC_PATCHLEVEL__ 0\n");
    REQUIRE(gcc_c.has_value());
    CHECK(gcc_c->id == "GNU");
    CHECK(gcc_c->version == "13.2.0");
    CHECK(gcc_c->frontend == "gnu");

    const auto clang_c = parse_c_compiler_macros("#define __clang__ 1\n"
                                                 "#define __clang_major__ 19\n"
                                                 "#define __clang_minor__ 1\n"
                                                 "#define __clang_patchlevel__ 0\n");
    REQUIRE(clang_c.has_value());
    CHECK(clang_c->id == "Clang");
    CHECK(clang_c->version == "19.1.0");
    CHECK(clang_c->frontend == "gnu");
  }
}

TEST_CASE("compiler identification goes by the macros that are defined") {
  const std::string clang = "#define __clang__ 1\n"
                            "#define __clang_major__ 19\n"
                            "#define __clang_minor__ 1\n"
                            "#define __clang_patchlevel__ 7\n"
                            "#define __GNUC__ 4\n"
                            "#define __GNUC_MINOR__ 2\n"
                            "#define __GNUC_PATCHLEVEL__ 1\n";

  SUBCASE("Clang is not mistaken for the GCC it claims compatibility with") {
    const auto compiler = parse_compiler_macros(clang + "#define __GLIBCXX__ 20240904\n");
    REQUIRE(compiler.has_value());
    CHECK(compiler->id == "Clang");
    CHECK(compiler->version == "19.1.7");
    CHECK(compiler->stdlib == "libstdc++");
  }
  SUBCASE("Windows line endings") {
    const auto compiler = parse_compiler_macros("#define __GNUC__ 14\r\n"
                                                "#define __GNUC_MINOR__ 2\r\n"
                                                "#define __GNUC_PATCHLEVEL__ 0\r\n"
                                                "#define __GLIBCXX__ 20240801\r\n");
    REQUIRE(compiler.has_value());
    CHECK(compiler->id == "GNU");
    CHECK(compiler->version == "14.2.0");
  }
  SUBCASE("a name inside another macro's value or parameter list does not count") {
    const std::string noise = "#define _LIBCPP_ODR_SIGNATURE _LIBCPP_VERSION\n"
                              "#define __GLIBCXX__(x) x\n"
                              "#define NOTE __apple_build_version__\n";
    const auto no_library = parse_compiler_macros(clang + noise);
    REQUIRE_FALSE(no_library.has_value());
    CHECK(contains(no_library.error().message, "standard library"));

    const auto compiler = parse_compiler_macros(clang + noise + "#define _LIBCPP_VERSION 190107\n");
    REQUIRE(compiler.has_value());
    CHECK(compiler->id == "Clang");
    CHECK(compiler->stdlib == "libc++");
  }
  SUBCASE("Clang's own driver targeting MSVC uses MSVC's library") {
    const auto compiler = parse_compiler_macros(clang + "#define _MSC_VER 1944\n"
                                                        "#define _MSVC_STL_VERSION 143\n");
    REQUIRE(compiler.has_value());
    CHECK(compiler->id == "Clang");
    CHECK(compiler->frontend == "gnu");
    CHECK(compiler->stdlib == "msvc");
  }
  SUBCASE("neither Clang nor GCC") {
    for (const std::string text : {"", "hello", "#define _MSC_VER 1944\n"}) {
      const auto compiler = parse_compiler_macros(text);
      REQUIRE_FALSE(compiler.has_value());
      CHECK(contains(compiler.error().message, "neither Clang nor GCC"));
    }
  }
  SUBCASE("a version that is missing or not a number") {
    for (const std::string text : {
             "#define __GNUC__ 14\n#define __GNUC_MINOR__ 2\n#define __GLIBCXX__ 1\n",
             "#define __GNUC__ 14\n#define __GNUC_MINOR__ x\n#define __GNUC_PATCHLEVEL__ 0\n",
             "#define __GNUC__\n#define __GNUC_MINOR__ 2\n#define __GNUC_PATCHLEVEL__ 0\n",
         }) {
      const auto compiler = parse_compiler_macros(text);
      REQUIRE_FALSE(compiler.has_value());
      CHECK(contains(compiler.error().message, "version"));
    }
  }
}

TEST_CASE("install help gives the platform's one command") {
  CHECK(install_help(Os::macos, "") == "install one with `xcode-select --install`");
  CHECK(install_help(Os::macos, "ID=ubuntu\n") == "install one with `xcode-select --install`");
  CHECK(install_help(Os::windows, "") ==
        "install one with `winget install Microsoft.VisualStudio.2022.BuildTools --override "
        "\"--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended\"`");

  const std::string apt = "install one with `sudo apt install build-essential`";
  const std::string dnf = "install one with `sudo dnf install gcc-c++`";
  const std::string pacman = "install one with `sudo pacman -S base-devel`";
  CHECK(install_help(Os::linux_os, "PRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\nNAME=\"Ubuntu\"\n"
                                "VERSION_ID=\"24.04\"\nID=ubuntu\nID_LIKE=debian\n") == apt);
  CHECK(install_help(Os::linux_os, "PRETTY_NAME=\"Debian GNU/Linux 12 (bookworm)\"\n"
                                "NAME=\"Debian GNU/Linux\"\nID=debian\n") == apt);
  CHECK(install_help(Os::linux_os, "NAME=\"Linux Mint\"\nID=linuxmint\n"
                                "ID_LIKE=\"ubuntu debian\"\n") == apt);
  CHECK(install_help(Os::linux_os, "NAME=\"Fedora Linux\"\nVERSION_ID=41\nID=fedora\n") == dnf);
  CHECK(install_help(Os::linux_os, "NAME=\"Rocky Linux\"\nID=\"rocky\"\n"
                                "ID_LIKE=\"rhel centos fedora\"\n") == dnf);
  CHECK(install_help(Os::linux_os, "NAME=\"Arch Linux\"\nID=arch\nBUILD_ID=rolling\n") == pacman);
  CHECK(install_help(Os::linux_os, "NAME=\"Manjaro Linux\"\r\nID=manjaro\r\nID_LIKE=arch\r\n") ==
        pacman);

  // Other variables that mention a distribution do not decide.
  const std::string generic = install_help(Os::linux_os, "");
  CHECK(contains(generic, "C++ compiler"));
  CHECK(install_help(Os::linux_os, "NAME=\"Alpine Linux\"\nID=alpine\n") ==
        "install one with `apk add build-base`");
  CHECK(install_help(Os::linux_os, "ID=\"opensuse-leap\"\nID_LIKE=\"suse opensuse\"\n") ==
        "install one with `sudo zypper install gcc-c++`");
  CHECK(install_help(Os::linux_os, "NAME=\"Gentoo\"\nID=gentoo\n"
                                "HOME_URL=\"https://debian.example/\"\nVERSION_ID=arch\n"
                                "VARIANT_ID=fedora\n") == generic);
  CHECK(install_help(Os::linux_os, "ID=archlinuxarm-ish\n") == generic);
}

#ifndef _WIN32

TEST_CASE("detect_compiler finds and identifies this machine's compiler") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto compiler = mud::detect_compiler();
  REQUIRE(compiler.has_value());
  CHECK(compiler->cxx.is_absolute());
  CHECK(compiler->cc.is_absolute());
  CHECK(fs::is_regular_file(compiler->cxx));
  CHECK(fs::is_regular_file(compiler->cc));
  CHECK(compiler->cxx != compiler->cc);
  CHECK(compiler->frontend == "gnu");
  CHECK(is_version(compiler->version));
  CHECK((compiler->stdlib == "libc++" || compiler->stdlib == "libstdc++"));
  CHECK(compiler->c_frontend == "gnu");
  CHECK(is_version(compiler->c_version));
  if (mud::internal::host_os() == Os::macos) {
    CHECK(compiler->id == "AppleClang");
    CHECK(compiler->c_id == "AppleClang");
    CHECK(compiler->stdlib == "libc++");
    CHECK(compiler->cxx.filename() == "clang++");
    CHECK(compiler->cc.filename() == "clang");
    CHECK(compiler->sysroot.is_absolute());
    CHECK(fs::is_directory(compiler->sysroot));
    CHECK(fs::canonical(compiler->sysroot) == compiler->sysroot);
    CHECK_FALSE(compiler->sdk_version.empty());
  } else {
    CHECK(compiler->sysroot.empty());
  }
  // What the toolchain file names as the archiver, and the folders the compiler lists.
  CHECK(fs::is_regular_file(compiler->ar));
  CHECK(fs::is_regular_file(compiler->ranlib));
  CHECK_FALSE(compiler->include_dirs.empty());
  if (mud::internal::host_os() != Os::macos) {
    CHECK((compiler->id == "GNU" || compiler->id == "Clang"));
    CHECK((compiler->c_id == "GNU" || compiler->c_id == "Clang"));
    CHECK(compiler->cxx == mud::find_program("c++").value_or(""));
    CHECK(compiler->cc == mud::find_program("cc").value_or(""));
    CHECK(compiler->sysroot.empty());
    CHECK(compiler->sdk_version.empty());
  }
}

TEST_CASE("parse_verbose reads the real compiler's folder and the folders it searches") {
  SUBCASE("GCC") {
    const auto info = mud::internal::parse_verbose(
        "Using built-in specs.\n"
        "COLLECT_GCC=/usr/local/bin/g++\n"
        "gcc version 16.2.0 (GCC) \n"
        "ignoring nonexistent directory \"/usr/local/include/x86_64-linux-gnu\"\n"
        "#include \"...\" search starts here:\n"
        "#include <...> search starts here:\n"
        " /usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/../../../../include/c++/16.2.0\n"
        " /usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/include\n"
        " /usr/local/include\n"
        " /usr/include\n"
        "End of search list.\n");
    CHECK(info.installed_dir.empty());
    CHECK(info.include_dirs ==
          std::vector<fs::path>{
              "/usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/../../../../include/c++/16.2.0",
              "/usr/local/lib/gcc/x86_64-linux-gnu/16.2.0/include", "/usr/local/include",
              "/usr/include"});
  }
  SUBCASE("Clang, with Windows line ends and framework folders") {
    const auto info = mud::internal::parse_verbose(
        "Homebrew clang version 23.1.5\r\n"
        "InstalledDir: /opt/homebrew/Cellar/llvm/23.1.5_1/bin\r\n"
        "#include <...> search starts here:\r\n"
        " /opt/homebrew/Cellar/llvm/23.1.5_1/lib/clang/23/include\r\n"
        " /SDK/System/Library/Frameworks (framework directory)\r\n"
        "End of search list.\r\n");
    CHECK(info.installed_dir == "/opt/homebrew/Cellar/llvm/23.1.5_1/bin");
    CHECK(info.include_dirs ==
          std::vector<fs::path>{"/opt/homebrew/Cellar/llvm/23.1.5_1/lib/clang/23/include",
                                "/SDK/System/Library/Frameworks"});
  }
}

TEST_CASE("archiver_tool takes the real compiler's tools, by CMake's names") {
  test::TempDir temp;
  const fs::path real = temp.path / "llvm-22/bin";
  const fs::path wrapper = temp.path / "wrapper/bin";
  const fs::path system = temp.path / "usr/bin";
  for (const fs::path& tool :
       {real / "clang++", real / "llvm-ar", real / "llvm-ranlib", wrapper / "clang++",
        system / "ar", system / "ranlib", system / "llvm-ar-22"}) {
    test::put(tool, "");
  }
  mud::Compiler clang;
  clang.id = "Clang";
  clang.version = "22.1.8";
  clang.cxx = wrapper / "clang++";
  const std::map<std::string, std::string> environment = {{"PATH", system.string() + ":/bin"}};
  using mud::internal::archiver_tool;

  // The folder the real compiler reports comes first, ahead of an LLVM tool on PATH.
  CHECK(archiver_tool("ar", Os::linux_os, clang, real, environment) == real / "llvm-ar");
  CHECK(archiver_tool("ranlib", Os::linux_os, clang, real, environment) == real / "llvm-ranlib");
  // On macOS CMake never takes llvm-ar: Apple's linker refuses its symbol table.
  CHECK(archiver_tool("ar", Os::macos, clang, real, environment) == system / "ar");
  CHECK(archiver_tool("ranlib", Os::macos, clang, real, environment) == real / "llvm-ranlib");
  // Not told where the real compiler is: the versioned name on PATH.
  CHECK(archiver_tool("ar", Os::linux_os, clang, {}, environment) == system / "llvm-ar-22");

  mud::Compiler gcc;
  gcc.id = "GNU";
  gcc.version = "16.2.0";
  gcc.cxx = real / "clang++";
  CHECK(archiver_tool("ar", Os::linux_os, gcc, {}, environment) == system / "ar");
  CHECK(archiver_tool("ar", Os::linux_os, gcc, {}, {}).empty());
}

TEST_CASE("detect_compiler uses CXX and CC, and identifies by running, not by name") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;
  const fs::path cxx = script(temp.path / "cl.exe", "exec '" + system->cxx.string() + "' \"$@\"");
  const fs::path cc = script(temp.path / "tool", "exec '" + system->cc.string() + "' \"$@\"");

  SUBCASE("both") {
    ScopedEnv set_cxx("CXX", cxx.string());
    ScopedEnv set_cc("CC", cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == cxx);
    CHECK(compiler->cc == cc);
    CHECK(compiler->id == system->id);
    CHECK(compiler->version == system->version);
    CHECK(compiler->frontend == "gnu");
    CHECK(compiler->stdlib == system->stdlib);
    CHECK(compiler->c_id == system->c_id);
    CHECK(compiler->c_version == system->c_version);
    CHECK(compiler->c_frontend == "gnu");
  }
  SUBCASE("each overrides only its own compiler") {
    {
      ScopedEnv set_cxx("CXX", cxx.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE(compiler.has_value());
      CHECK(compiler->cxx == cxx);
      CHECK(compiler->cc == system->cc);
    }
    ScopedEnv set_cc("CC", cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == system->cxx);
    CHECK(compiler->cc == cc);
  }
  SUBCASE("a bare name is looked up on PATH and made absolute") {
    ScopedEnv path("PATH", temp.path.string() + ":" + std::string(std::getenv("PATH")));
    ScopedEnv set_cxx("CXX", "cl.exe");
    ScopedEnv set_cc("CC", "tool");
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == cxx);
    CHECK(compiler->cc == cc);
  }
  SUBCASE("an empty variable counts as unset") {
    ScopedEnv set_cxx("CXX", "");
    ScopedEnv set_cc("CC", "");
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == system->cxx);
    CHECK(compiler->cc == system->cc);
  }
}

TEST_CASE("detect_compiler takes a command from CXX and CC when arguments are allowed") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;
  const fs::path cc = script(temp.path / "my cc", "exec '" + system->cc.string() + "' \"$@\"");
  const fs::path cache = script(temp.path / "ccache", "exec \"$@\"");
  const std::string quoted = "\"" + cc.string() + "\"";
  for (const std::string& value :
       {cc.string(), quoted + " -m32", cache.string() + " " + quoted,
        cache.string() + "  '" + cc.string() + "' -m32"}) {
    INFO(value);
    ScopedEnv set_cc("CC", value);
    const auto compiler = mud::detect_compiler(true);
    REQUIRE(compiler.has_value());
    CHECK(compiler->cc == cc);
    CHECK(compiler->c_version == system->c_version);
    CHECK(mud::detect_compiler().has_value() == (value == cc.string()));
  }
  ScopedEnv set_cc("CC", "no-such-compiler-anywhere -m32");
  CHECK_FALSE(mud::detect_compiler(true).has_value());
}

TEST_CASE("an empty SDKROOT counts as unset when identifying a compiler on macOS") {
  if (mud::internal::host_os() != Os::macos) {
    return; // only Apple's compilers need an SDK named
  }
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  // Stands for a compiler that finds the standard library only when it is told the SDK.
  test::TempDir temp;
  const fs::path cxx = script(temp.path / "c++", "[ -n \"$SDKROOT\" ] || exit 1\nexec '" +
                                                     system->cxx.string() + "' \"$@\"");
  ScopedEnv set_cxx("CXX", cxx.string());
  ScopedEnv empty_sdk("SDKROOT", "");
  const auto compiler = mud::detect_compiler();
  REQUIRE_MESSAGE(compiler.has_value(), (compiler ? std::string() : compiler.error().message));
  CHECK(compiler->cxx == cxx);
}

TEST_CASE("detect_compiler reports a CXX or CC that cannot be used") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  test::TempDir temp;

  SUBCASE("CXX is not an executable file") {
    test::put(temp.path / "plain-file", "not a program");
    for (const fs::path& bad : {temp.path / "missing", temp.path / "plain-file", temp.path}) {
      ScopedEnv set_cxx("CXX", bad.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE_FALSE(compiler.has_value());
      // cli.md: a message starts lower-case, so the variable's name cannot come first.
      CHECK(compiler.error().message.starts_with("environment variable CXX is set to " +
                                                 bad.string()));
      CHECK(contains(compiler.error().help, "CXX"));
    }
  }
  SUBCASE("CC is not an executable file") {
    ScopedEnv set_cc("CC", "no-such-compiler-anywhere");
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(compiler.error().message.starts_with(
        "environment variable CC is set to no-such-compiler-anywhere"));
  }
  SUBCASE("a compiler behind a launcher, as a command") {
    const fs::path program = script(temp.path / "real", "exit 0");
    ScopedEnv set_cxx("CXX", "ccache " + program.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().help, "name a script that runs it"));
  }
  SUBCASE("CXX runs but fails") {
    const fs::path bad = script(temp.path / "g++", "echo 'this is not a compiler' >&2\nexit 3");
    ScopedEnv set_cxx("CXX", bad.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + bad.string()));
    CHECK(contains(compiler.error().message, "this is not a compiler"));
  }
  SUBCASE("CXX runs but is no compiler, whatever it is called") {
    const fs::path bad = script(temp.path / "clang++", "echo hello");
    ScopedEnv set_cxx("CXX", bad.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + bad.string()));
    CHECK(contains(compiler.error().message, "neither Clang nor GCC"));
  }
  SUBCASE("CC runs but fails or is no compiler") {
    const fs::path failing = script(temp.path / "gcc", "echo 'broken cc' >&2\nexit 2");
    {
      ScopedEnv set_cc("CC", failing.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE_FALSE(compiler.has_value());
      CHECK(contains(compiler.error().message, "cannot identify the compiler " + failing.string()));
      CHECK(contains(compiler.error().message, "broken cc"));
    }
    const fs::path not_cc = script(temp.path / "clang", "echo hello");
    ScopedEnv set_cc("CC", not_cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + not_cc.string()));
    CHECK(contains(compiler.error().message, "neither Clang nor GCC"));
  }
}

TEST_CASE("detect_compiler runs probes in build_environment and identifies CC separately") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;

  SUBCASE("hostile CPLUS_INCLUDE_PATH and CPATH cannot break or redirect compiler detection") {
    const fs::path poison = temp.path / "poison";
    test::put(poison / "cstddef", "#error poisoned cstddef from user environment\n");
    ScopedEnv cplus("CPLUS_INCLUDE_PATH", poison.string());
    ScopedEnv cpath("CPATH", poison.string());
    ScopedEnv c_inc("C_INCLUDE_PATH", poison.string());

    const auto detected = mud::detect_compiler();
    REQUIRE_MESSAGE(detected.has_value(),
                    (detected ? std::string{} : detected.error().message));
    CHECK(detected->id == system->id);
    CHECK(detected->version == system->version);
    CHECK(detected->stdlib == system->stdlib);
    CHECK(detected->c_id == system->c_id);
    CHECK(detected->c_version == system->c_version);
  }

  SUBCASE("different CC compilers with the same CXX give different profile keys") {
    const fs::path fake_gcc = script(temp.path / "fake-gcc",
                                     "printf '#define __GNUC__ 13\\n"
                                     "#define __GNUC_MINOR__ 2\\n"
                                     "#define __GNUC_PATCHLEVEL__ 0\\n'");
    const fs::path fake_clang = script(temp.path / "fake-clang",
                                       "printf '#define __clang__ 1\\n"
                                       "#define __clang_major__ 19\\n"
                                       "#define __clang_minor__ 1\\n"
                                       "#define __clang_patchlevel__ 0\\n'");

    mud::Tools tools;
    tools.cmake_version = "4.5.1";

    ScopedEnv set_cxx("CXX", system->cxx.string());

    mud::Compiler with_gcc;
    {
      ScopedEnv set_cc("CC", fake_gcc.string());
      const auto detected = mud::detect_compiler();
      REQUIRE_MESSAGE(detected.has_value(),
                      (detected ? std::string{} : detected.error().message));
      with_gcc = *detected;
    }
    mud::Compiler with_clang;
    {
      ScopedEnv set_cc("CC", fake_clang.string());
      const auto detected = mud::detect_compiler();
      REQUIRE_MESSAGE(detected.has_value(),
                      (detected ? std::string{} : detected.error().message));
      with_clang = *detected;
    }

    CHECK(with_gcc.id == with_clang.id);
    CHECK(with_gcc.version == with_clang.version);
    CHECK(with_gcc.c_id == "GNU");
    CHECK(with_gcc.c_version == "13.2.0");
    CHECK(with_clang.c_id == "Clang");
    CHECK(with_clang.c_version == "19.1.0");

    const mud::Profile p_gcc =
        mud::make_profile(with_gcc, tools, mud::ProfileName::dev, 20, true);
    const mud::Profile p_clang =
        mud::make_profile(with_clang, tools, mud::ProfileName::dev, 20, true);
    CHECK(mud::profile_key(p_gcc) != mud::profile_key(p_clang));
  }
}

TEST_CASE("detect_compiler with no compiler to be found gives the install command") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  test::TempDir empty;
  ScopedEnv path("PATH", empty.path.string());

  const auto compiler = mud::detect_compiler();
  REQUIRE_FALSE(compiler.has_value());
  CHECK(compiler.error().message == "no C++ compiler found");
  CHECK_FALSE(compiler.error().help.empty());
  if (mud::internal::host_os() == Os::macos) {
    CHECK(compiler.error().help == "install one with `xcode-select --install`");
  } else {
    CHECK(compiler.error().help == install_help(Os::linux_os, test::get("/etc/os-release")));
  }
}

#else

// On Windows the compiler is MSVC's, found through vswhere (msvc_test.cpp checks the real one).
// The stand-ins print what the MSVC probe prints, or fail.

// A stand-in compiler that prints `out` for the probe, then exits with `code`.
fs::path fake_compiler(const fs::path& file, const std::string& out, int code = 0) {
  return test::stand_in(file, "run_actions", {"out=" + out, "exit=" + std::to_string(code)});
}

TEST_CASE("detect_compiler uses CXX and CC, and identifies by running, not by name") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;
  const fs::path cxx = fake_compiler(temp.path / "cl.exe", "mud_clang 19 1 5");
  const fs::path cc = fake_compiler(temp.path / "tool.exe", "mud_msvc 194435207 1");

  SUBCASE("both") {
    ScopedEnv set_cxx("CXX", cxx.string());
    ScopedEnv set_cc("CC", cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_MESSAGE(compiler.has_value(), (compiler ? std::string() : compiler.error().message));
    CHECK(compiler->cxx == cxx);
    CHECK(compiler->cc == cc);
    CHECK(compiler->id == "Clang");
    CHECK(compiler->version == "19.1.5");
    CHECK(compiler->frontend == "msvc");
    CHECK(compiler->stdlib == "msvc");
    CHECK(compiler->c_id == "MSVC");
    CHECK(compiler->c_version == "19.44.35207.1");
    CHECK(compiler->c_frontend == "msvc");
  }
  SUBCASE("each overrides only its own compiler") {
    {
      ScopedEnv set_cxx("CXX", cxx.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE(compiler.has_value());
      CHECK(compiler->cxx == cxx);
      CHECK(compiler->cc == system->cc);
    }
    ScopedEnv set_cc("CC", cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == system->cxx);
    CHECK(compiler->cc == cc);
  }
  SUBCASE("a bare name is looked up on PATH, .exe added, and made absolute") {
    ScopedEnv path("PATH", temp.path.string() + ";" + mud::get_env("PATH").value_or(""));
    ScopedEnv set_cxx("CXX", "cl.exe");
    ScopedEnv set_cc("CC", "tool");
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == cxx);
    CHECK(compiler->cc == cc);
  }
  SUBCASE("an empty variable counts as unset") {
    ScopedEnv set_cxx("CXX", "");
    ScopedEnv set_cc("CC", "");
    const auto compiler = mud::detect_compiler();
    REQUIRE(compiler.has_value());
    CHECK(compiler->cxx == system->cxx);
    CHECK(compiler->cc == system->cc);
  }
}

TEST_CASE("detect_compiler reports a CXX or CC that cannot be used") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  test::TempDir temp;

  SUBCASE("CXX is not an executable file") {
    test::put(temp.path / "plain-file", "not a program");
    test::put(temp.path / "script.cmd", "@echo off\n");
    for (const fs::path& bad : {temp.path / "missing", temp.path / "plain-file",
                                temp.path / "script.cmd", temp.path}) {
      ScopedEnv set_cxx("CXX", bad.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE_FALSE(compiler.has_value());
      CHECK(compiler.error().message.starts_with("environment variable CXX is set to " +
                                                 bad.string()));
      CHECK(contains(compiler.error().help, "CXX"));
    }
  }
  SUBCASE("CC is not an executable file") {
    ScopedEnv set_cc("CC", "no-such-compiler-anywhere");
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(compiler.error().message.starts_with(
        "environment variable CC is set to no-such-compiler-anywhere"));
  }
  SUBCASE("CXX runs but fails") {
    const fs::path bad = test::stand_in(temp.path / "cl.exe", "run_actions",
                                        {"err=this is not a compiler", "exit=3"});
    ScopedEnv set_cxx("CXX", bad.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + bad.string()));
    CHECK(contains(compiler.error().message, "this is not a compiler"));
  }
  SUBCASE("CXX runs but is no compiler, whatever it is called") {
    const fs::path bad = fake_compiler(temp.path / "clang-cl.exe", "hello");
    ScopedEnv set_cxx("CXX", bad.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + bad.string()));
    CHECK(contains(compiler.error().message, "neither MSVC nor clang-cl"));
  }
  SUBCASE("CC runs but fails or is no compiler") {
    const fs::path failing =
        test::stand_in(temp.path / "cc.exe", "run_actions", {"err=broken cc", "exit=2"});
    {
      ScopedEnv set_cc("CC", failing.string());
      const auto compiler = mud::detect_compiler();
      REQUIRE_FALSE(compiler.has_value());
      CHECK(contains(compiler.error().message, "cannot identify the compiler " + failing.string()));
      CHECK(contains(compiler.error().message, "broken cc"));
    }
    const fs::path not_cc = fake_compiler(temp.path / "c.exe", "hello");
    ScopedEnv set_cc("CC", not_cc.string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "cannot identify the compiler " + not_cc.string()));
    CHECK(contains(compiler.error().message, "neither MSVC nor clang-cl"));
  }
}

TEST_CASE("detect_compiler runs probes in Visual Studio's environment and identifies CC "
          "separately") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;

  SUBCASE("hostile INCLUDE and CL cannot break or redirect compiler detection") {
    const fs::path poison = temp.path / "poison";
    test::put(poison / "stddef.h", "#error poisoned stddef.h from user environment\n");
    ScopedEnv include("INCLUDE", poison.string());
    ScopedEnv cl("CL", "/I" + poison.string() + " /FIstddef.h");

    const auto detected = mud::detect_compiler();
    REQUIRE_MESSAGE(detected.has_value(),
                    (detected ? std::string{} : detected.error().message));
    CHECK(detected->id == system->id);
    CHECK(detected->version == system->version);
    CHECK(detected->c_id == system->c_id);
    CHECK(detected->c_version == system->c_version);
  }

  SUBCASE("different CC compilers with the same CXX give different profile keys") {
    const fs::path fake_msvc = fake_compiler(temp.path / "fake-msvc.exe", "mud_msvc 193933523 0");
    const fs::path fake_clang = fake_compiler(temp.path / "fake-clang.exe", "mud_clang 19 1 0");

    mud::Tools tools;
    tools.cmake_version = "4.5.1";

    ScopedEnv set_cxx("CXX", system->cxx.string());

    mud::Compiler with_msvc;
    {
      ScopedEnv set_cc("CC", fake_msvc.string());
      const auto detected = mud::detect_compiler();
      REQUIRE_MESSAGE(detected.has_value(),
                      (detected ? std::string{} : detected.error().message));
      with_msvc = *detected;
    }
    mud::Compiler with_clang;
    {
      ScopedEnv set_cc("CC", fake_clang.string());
      const auto detected = mud::detect_compiler();
      REQUIRE_MESSAGE(detected.has_value(),
                      (detected ? std::string{} : detected.error().message));
      with_clang = *detected;
    }

    CHECK(with_msvc.id == with_clang.id);
    CHECK(with_msvc.version == with_clang.version);
    CHECK(with_msvc.c_id == "MSVC");
    CHECK(with_msvc.c_version == "19.39.33523.0");
    CHECK(with_clang.c_id == "Clang");
    CHECK(with_clang.c_version == "19.1.0");

    const mud::Profile p_msvc =
        mud::make_profile(with_msvc, tools, mud::ProfileName::dev, 20, true);
    const mud::Profile p_clang =
        mud::make_profile(with_clang, tools, mud::ProfileName::dev, 20, true);
    CHECK(mud::profile_key(p_msvc) != mud::profile_key(p_clang));
  }
}

TEST_CASE("detect_compiler with no Visual Studio to be found gives the install command") {
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  test::TempDir empty;
  ScopedEnv program_files("ProgramFiles(x86)", empty.path.string());

  const auto compiler = mud::detect_compiler();
  REQUIRE_FALSE(compiler.has_value());
  CHECK(compiler.error().message.starts_with("no C++ compiler found"));
  CHECK(compiler.error().help.starts_with(install_help(Os::windows, "")));
  // A g++ that is there is named beside it.
  CHECK((compiler.error().help.find("set CC to gcc and CXX to g++") != std::string::npos) ==
        mud::find_program("g++").has_value());
  CHECK_FALSE(compiler.error().help.empty());
}

#endif

TEST_CASE("detect_compiler resolves the macOS SDK and rejects a missing one") {
  if (mud::internal::host_os() != Os::macos) {
    return;
  }
  ScopedEnv no_cxx("CXX", std::nullopt);
  ScopedEnv no_cc("CC", std::nullopt);
  const auto system = mud::detect_compiler();
  REQUIRE(system.has_value());

  test::TempDir temp;
  const fs::path bin = temp.path / "bin";
  fs::create_directories(bin);
  const std::string orig_path = std::getenv("PATH") ? std::getenv("PATH") : "";

  SUBCASE("resolves symbolic links on the SDK path and reads its version") {
    const fs::path sdk_link = temp.path / "MacOSX.sdk";
    fs::create_directory_symlink(system->sysroot, sdk_link);
    script(bin / "xcrun",
           "case \"$*\" in\n"
           "  '--show-sdk-path') echo '" +
               sdk_link.string() +
               "' ;;\n"
               "  '--show-sdk-version') echo '27.9' ;;\n"
               "  *) exit 1 ;;\n"
               "esac");
    ScopedEnv set_cxx("CXX", system->cxx.string());
    ScopedEnv set_cc("CC", system->cc.string());
    ScopedEnv path("PATH", bin.string() + ":" + orig_path);

    const auto compiler = mud::detect_compiler();
    REQUIRE_MESSAGE(compiler.has_value(), (compiler ? std::string() : compiler.error().message));
    CHECK(compiler->sysroot == system->sysroot);
    CHECK(compiler->sdk_version == "27.9");
  }
  SUBCASE("missing SDK path is reported as no compiler found") {
    script(bin / "xcrun", "exit 1");
    ScopedEnv set_cxx("CXX", system->cxx.string());
    ScopedEnv set_cc("CC", system->cc.string());
    ScopedEnv path("PATH", bin.string());

    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "no compiler found"));
    CHECK(compiler.error().help == "install one with `xcode-select --install`");
  }
  SUBCASE("missing SDK version is reported as no compiler found") {
    script(bin / "xcrun",
           "case \"$*\" in\n"
           "  '--show-sdk-path') echo '" +
               system->sysroot.string() +
               "' ;;\n"
               "  *) exit 1 ;;\n"
               "esac");
    ScopedEnv set_cxx("CXX", system->cxx.string());
    ScopedEnv set_cc("CC", system->cc.string());
    ScopedEnv path("PATH", bin.string());

    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "no compiler found"));
    CHECK(compiler.error().help == "install one with `xcode-select --install`");
  }
  SUBCASE("non-existent SDK path is reported as no compiler found") {
    script(bin / "xcrun",
           "case \"$*\" in\n"
           "  '--show-sdk-path') echo '" +
               (temp.path / "missing.sdk").string() +
               "' ;;\n"
               "  '--show-sdk-version') echo '27.3' ;;\n"
               "  *) exit 1 ;;\n"
               "esac");
    ScopedEnv set_cxx("CXX", system->cxx.string());
    ScopedEnv set_cc("CC", system->cc.string());
    ScopedEnv path("PATH", bin.string());

    const auto compiler = mud::detect_compiler();
    REQUIRE_FALSE(compiler.has_value());
    CHECK(contains(compiler.error().message, "no compiler found"));
    CHECK(compiler.error().help == "install one with `xcode-select --install`");
  }
  SUBCASE("what xcrun says is in the error, with what to do about it") {
    const auto error = [&](const std::string& says) {
      script(bin / "xcrun", "echo '" + says + "' >&2; exit 1");
      ScopedEnv path("PATH", bin.string());
      ScopedEnv no_folder("DEVELOPER_DIR", std::nullopt);
      const auto compiler = mud::detect_compiler();
      REQUIRE_FALSE(compiler.has_value());
      return compiler.error();
    };
    const auto gone = error("xcrun: error: invalid active developer path "
                            "(/Applications/Xcode.app/Contents/Developer), missing xcrun");
    CHECK(gone.message == "no C++ compiler found: invalid active developer path "
                          "(/Applications/Xcode.app/Contents/Developer), missing xcrun");
    if (fs::exists("/Library/Developer/CommandLineTools/usr/bin/clang")) {
      CHECK(contains(gone.help, "sudo xcode-select --reset"));
    } else {
      CHECK(contains(gone.help, "xcode-select --install"));
    }
    CHECK(contains(error("You have not agreed to the Xcode license agreements.").help,
                   "sudo xcodebuild -license"));
    ScopedEnv folder("DEVELOPER_DIR", "/nowhere");
    CHECK(contains(mud::developer_tools_help(""), "DEVELOPER_DIR is set to /nowhere"));
  }
  SUBCASE("a hostile SDKROOT in the user's environment does not redirect detection") {
    ScopedEnv hostile_sdk("SDKROOT", (temp.path / "bogus.sdk").string());
    const auto compiler = mud::detect_compiler();
    REQUIRE_MESSAGE(compiler.has_value(), (compiler ? std::string() : compiler.error().message));
    CHECK(compiler->sysroot == system->sysroot);
    CHECK(compiler->sdk_version == system->sdk_version);
  }
}

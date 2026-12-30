// Compiler detection and the toolchain on Windows: the parsing everywhere, the real thing on
// Windows (toolchain.md, "Compiler detection" and "Build environment").
#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Arch;
using mud::Os;
using mud::Profile;
using mud::ProfileName;

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("parse_vswhere reads the first install") {
  const auto studio = mud::internal::parse_vswhere(R"([
    {"instanceId": "a1", "installationPath": "C:\\Program Files\\Microsoft Visual Studio\\2022\\Enterprise",
     "installationVersion": "17.14.36310.24", "displayName": "Visual Studio Enterprise 2022"},
    {"instanceId": "b2", "installationPath": "C:\\BuildTools", "installationVersion": "17.0.0"}
  ])");
  REQUIRE(studio.has_value());
  CHECK(studio->path.string() == "C:\\Program Files\\Microsoft Visual Studio\\2022\\Enterprise");
  CHECK(studio->version == "17.14.36310.24");

  CHECK_FALSE(mud::internal::parse_vswhere("[]").has_value());
  CHECK_FALSE(mud::internal::parse_vswhere("not json").has_value());
  CHECK_FALSE(mud::internal::parse_vswhere(R"([{"installationVersion": "17"}])").has_value());
}

TEST_CASE("parse_vswhere_all reads every install in order") {
  const auto all = mud::internal::parse_vswhere_all(R"([
    {"installationPath": "C:\\VS\\2026", "installationVersion": "18.0.1"},
    {"installationVersion": "17"},
    {"installationPath": "C:\\VS\\2022", "installationVersion": "17.14.0"}
  ])");
  REQUIRE(all.size() == 2);
  CHECK(all[0].path.string() == "C:\\VS\\2026");
  CHECK(all[1].version == "17.14.0");
  CHECK(mud::internal::parse_vswhere_all("{}").empty());
}

TEST_CASE("msvc_toolset_of finds the install and toolset of a cl.exe inside Visual Studio") {
  const auto toolset = mud::internal::msvc_toolset_of(
      "C:/Program Files/Microsoft Visual Studio/2022/Enterprise/VC/Tools/MSVC/14.29.30133/bin/"
      "Hostx64/x64/cl.exe");
  REQUIRE(toolset.has_value());
  CHECK(toolset->version == "14.29.30133");
  CHECK(mud::internal::same_folder(toolset->studio,
                                   "C:/Program Files/Microsoft Visual Studio/2022/Enterprise/"));
  const auto upper =
      mud::internal::msvc_toolset_of("D:/BuildTools/vc/TOOLS/msvc/14.44.35207/BIN/HostX64/x64/cl.exe");
  REQUIRE(upper.has_value());
  CHECK(upper->version == "14.44.35207");

  CHECK_FALSE(mud::internal::msvc_toolset_of("C:/Program Files/LLVM/bin/clang-cl.exe"));
  CHECK_FALSE(mud::internal::msvc_toolset_of("C:/VS/VC/Tools/Llvm/x64/bin/clang-cl.exe"));
  CHECK_FALSE(mud::internal::msvc_toolset_of("cl.exe"));
}

TEST_CASE("c_driver_beside names the C driver of a GCC-style C++ driver") {
  const auto beside = [](const fs::path& cxx) {
    return mud::internal::c_driver_beside(cxx).value_or("").generic_string();
  };
  CHECK(beside("C:/msys64/ucrt64/bin/g++.exe") == "C:/msys64/ucrt64/bin/gcc.exe");
  CHECK(beside("C:/LLVM/bin/clang++.exe") == "C:/LLVM/bin/clang.exe");
  CHECK(beside("/opt/x86_64-w64-mingw32-g++-14") == "/opt/x86_64-w64-mingw32-gcc-14");
  CHECK(beside("/usr/bin/c++") == "/usr/bin/cc");
  CHECK(beside("C:/VS/cl.exe").empty());
}

TEST_CASE("parse_set_output reads NAME=VALUE lines") {
  const auto environment = mud::internal::parse_set_output(
      "INCLUDE=C:\\VS\\include;C:\\Kits\\include\r\n"
      "Path=C:\\VS\\bin;C:\\Windows\\System32\r\n"
      "ProgramFiles(x86)=C:\\Program Files (x86)\r\n"
      "EQUALS=a=b\r\n"
      "=C:=C:\\hidden\r\n"
      "not a variable\r\n"
      "EMPTY=\r\n");
  CHECK(environment == std::map<std::string, std::string>{
                           {"EMPTY", ""},
                           {"EQUALS", "a=b"},
                           {"INCLUDE", "C:\\VS\\include;C:\\Kits\\include"},
                           {"Path", "C:\\VS\\bin;C:\\Windows\\System32"},
                           {"ProgramFiles(x86)", "C:\\Program Files (x86)"}});
}

TEST_CASE("msvc_environment_stands asks for the toolset and the Windows SDK it names") {
  test::TempDir temp;
  const fs::path tools = temp.path / "VC/Tools/MSVC/14.44.35207";
  const fs::path kits = temp.path / "Windows Kits/10";
  fs::create_directories(tools);
  test::put(kits / "Include/10.0.26100.0/um/Windows.h", "");
  const std::map<std::string, std::string> environment = {
      {"VCToolsInstallDir", tools.string() + "/"},
      {"WindowsSdkDir", kits.string() + "/"},
      {"WindowsSDKVersion", "10.0.26100.0\\"},
  };
  CHECK(mud::internal::msvc_environment_stands(environment));
  // Another SDK put in its place, no SDK at all, and another toolset.
  auto other = environment;
  other["WindowsSDKVersion"] = "10.0.22621.0\\";
  CHECK_FALSE(mud::internal::msvc_environment_stands(other));
  other.erase("WindowsSDKVersion");
  CHECK_FALSE(mud::internal::msvc_environment_stands(other));
  fs::remove_all(tools);
  CHECK_FALSE(mud::internal::msvc_environment_stands(environment));
}

TEST_CASE("an environment of Visual Studio is named by the Windows SDKs installed") {
  test::TempDir temp;
  const fs::path kits = temp.path / "Windows Kits" / "10";
  CHECK(mud::internal::windows_sdks(kits).empty());
  test::put(kits / "Include/10.0.22621.0/um/Windows.h", "");
  test::put(kits / "Include/10.0.19041.0/ucrt/stdio.h", ""); // only a part of one
  const mud::internal::VisualStudio studio{"C:\\VS", "17.14.0"};
  const auto id = [&](const std::string& toolset) {
    return mud::internal::msvc_environment_id(studio, toolset, mud::internal::windows_sdks(kits));
  };
  const std::string before = id("");
  CHECK(before == id(""));
  CHECK(before != id("14.44.35207"));
  // A newer one beside it, and then without it again.
  test::put(kits / "Include/10.0.26100.0/um/Windows.h", "");
  CHECK(mud::internal::windows_sdks(kits) ==
        std::vector<std::string>{"10.0.22621.0", "10.0.26100.0"});
  CHECK(before != id(""));
  fs::remove_all(kits / "Include/10.0.26100.0");
  CHECK(before == id(""));
}

TEST_CASE("utf16le_to_utf8 converts what cmd /u writes") {
  const auto utf16 = [](std::u16string_view text) {
    std::string bytes;
    for (const char16_t c : text) {
      bytes += static_cast<char>(c & 0xff);
      bytes += static_cast<char>(c >> 8);
    }
    return bytes;
  };
  CHECK(mud::internal::utf16le_to_utf8(utf16(u"PATH=C:\\x\r\n")) == "PATH=C:\\x\r\n");
  CHECK(mud::internal::utf16le_to_utf8(utf16(u"\u00e9\u65e5\U0001F600")) ==
        "\xc3\xa9\xe6\x97\xa5\xf0\x9f\x98\x80");
  CHECK(mud::internal::utf16le_to_utf8(utf16(u"a\xd800z")) == "a\xef\xbf\xbdz"); // unpaired
  CHECK(mud::internal::utf16le_to_utf8("").empty());
}

TEST_CASE("parse_msvc_probe reads MSVC and clang-cl") {
  // What `cl /nologo /EP` prints: blank lines for the directives, then the probe line.
  const auto msvc = mud::internal::parse_msvc_probe("\r\n\r\nmud_msvc 194435207 1\r\n\r\n");
  REQUIRE(msvc.has_value());
  CHECK(msvc->id == "MSVC");
  CHECK(msvc->version == "19.44.35207.1");
  CHECK(msvc->frontend == "msvc");

  const auto older = mud::internal::parse_msvc_probe("mud_msvc 193833135 0\n");
  REQUIRE(older.has_value());
  CHECK(older->version == "19.38.33135.0");

  const auto clang_cl = mud::internal::parse_msvc_probe("\nmud_clang 19 1 5\n");
  REQUIRE(clang_cl.has_value());
  CHECK(clang_cl->id == "Clang");
  CHECK(clang_cl->version == "19.1.5");
  CHECK(clang_cl->frontend == "msvc");

  CHECK_FALSE(mud::internal::parse_msvc_probe("").has_value());
  CHECK_FALSE(mud::internal::parse_msvc_probe("mud_msvc _MSC_FULL_VER _MSC_BUILD\n").has_value());
  CHECK_FALSE(mud::internal::parse_msvc_probe("mud_clang 19 1\n").has_value());
}

TEST_CASE("make_profile fills the MSVC runtime and the Windows SDK for an MSVC compiler") {
  mud::Compiler msvc;
  msvc.id = "MSVC";
  msvc.frontend = "msvc";
  msvc.stdlib = "msvc";
  msvc.sdk_version = "10.0.26100.0";
  const mud::Tools tools{"cmake", "ninja", "4.5.1", {}};

  const Profile dev = mud::make_profile(msvc, tools, ProfileName::dev, 23, false);
  CHECK(dev.msvc_runtime == std::optional<std::string>("MDd"));
  CHECK(dev.windows_sdk == std::optional<std::string>("10.0.26100.0"));
  CHECK(mud::make_profile(msvc, tools, ProfileName::dev, 23, true).msvc_runtime ==
        std::optional<std::string>("MDd"));
  CHECK(mud::make_profile(msvc, tools, ProfileName::release, 23, true).msvc_runtime ==
        std::optional<std::string>("MD"));
  CHECK(contains(mud::profile_json(dev), R"("msvc_runtime":"MDd")"));
  CHECK(contains(mud::profile_json(dev), R"("windows_sdk":"10.0.26100.0")"));

  msvc.sdk_version.clear();
  CHECK_FALSE(mud::make_profile(msvc, tools, ProfileName::dev, 23, false).windows_sdk.has_value());
}

TEST_CASE("make_profile takes the MSVC runtime library it is given") {
  mud::Compiler msvc;
  msvc.id = "MSVC";
  msvc.frontend = "msvc";
  msvc.stdlib = "msvc";
  const mud::Tools tools{"cmake", "ninja", "4.5.1", {}};
  const auto runtime = [&](ProfileName name, bool dependency, mud::MsvcRuntime chosen) {
    return mud::make_profile(msvc, tools, name, 23, dependency, chosen).msvc_runtime.value_or("");
  };
  // The static runtime follows the build type unless the variant is given.
  CHECK(runtime(ProfileName::dev, false, {true}) == "MTd");
  CHECK(runtime(ProfileName::dev, true, {true}) == "MTd");
  CHECK(runtime(ProfileName::release, true, {true}) == "MT");
  CHECK(runtime(ProfileName::dev, true, {true, false}) == "MT");
  CHECK(runtime(ProfileName::release, true, {false, true}) == "MDd");
  // The default is the one every key had before: the DLL runtime.
  CHECK(runtime(ProfileName::dev, true, {}) == "MDd");
  CHECK(runtime(ProfileName::release, false, {}) == "MD");

  // Each is another profile, and so another build key.
  const Profile dll = mud::make_profile(msvc, tools, ProfileName::dev, 23, true);
  const Profile static_runtime = mud::make_profile(msvc, tools, ProfileName::dev, 23, true, {true});
  CHECK(mud::profile_key(dll) != mud::profile_key(static_runtime));
  CHECK(contains(mud::toolchain_file(static_runtime),
                 "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreadedDebug\")\n"));

  // Not read without the MSVC runtime: Linux and macOS profiles and keys stay as they were.
  mud::Compiler clang;
  clang.id = "Clang";
  clang.frontend = "gnu";
  clang.stdlib = "libc++";
  const Profile plain = mud::make_profile(clang, tools, ProfileName::dev, 23, true);
  const Profile asked = mud::make_profile(clang, tools, ProfileName::dev, 23, true, {true, true});
  CHECK_FALSE(asked.msvc_runtime.has_value());
  CHECK(mud::profile_json(plain) == mud::profile_json(asked));
}

TEST_CASE("parse_msvc_runtime and msvc_runtime_flag read and write the four runtimes") {
  for (const char* flag : {"MD", "MDd", "MT", "MTd"}) {
    CAPTURE(flag);
    const auto parsed = mud::parse_msvc_runtime(flag);
    REQUIRE(parsed.has_value());
    CHECK(mud::msvc_runtime_flag(*parsed, "Release") == flag);
    CHECK(mud::msvc_runtime_flag(*parsed, "Debug") == flag);
  }
  for (const char* other : {"", "md", "MP", "MDD", "/MD", "MTd "}) {
    CAPTURE(other);
    CHECK_FALSE(mud::parse_msvc_runtime(other).has_value());
  }
}

TEST_CASE("msvc_runtimes_used counts the runtime of each compile command") {
  // Ninja's compile_commands.json with cl: CMake's -MDd, a project's own /MT after it (cl takes
  // the last), the static runtime of CMAKE_MSVC_RUNTIME_LIBRARY, and a command with none.
  const std::string json = R"([
{ "directory": "C:/p/build", "file": "C:/p/a.c", "output": "a.c.obj",
  "command": "C:\\PROGRA~1\\cl.exe  /nologo -DWIN32 /Zi /Ob0 /Od /RTC1 -MDd /showIncludes /FoCMakeFiles\\a.c.obj /FdTARGET_COMPILE_PDB /FS -c C:\\p\\a.c" },
{ "directory": "C:/p/build", "file": "C:/p/b.c",
  "command": "cl.exe /nologo -MDd /MT /c C:\\p\\b.c" },
{ "directory": "C:/p/build", "file": "C:/p/c.cpp",
  "command": "\"C:/Program Files/cl.exe\" /nologo /TP -MTd /MP /EHsc /c C:\\p\\c.cpp" },
{ "directory": "C:/p/build", "file": "C:/p/d.cpp",
  "arguments": ["clang-cl.exe", "/nologo", "-MTd", "-c", "C:/p/d.cpp"] },
{ "directory": "C:/p/build", "file": "C:/p/e.rc",
  "command": "rc.exe /nologo -DWIN32 /fo e.res C:\\p\\e.rc" }
])";
  const auto used = mud::msvc_runtimes_used(json);
  CHECK(used == std::map<std::string, std::size_t>{{"MDd", 1}, {"MT", 1}, {"MTd", 2}});
  CHECK(mud::msvc_runtimes_used("").empty());
  CHECK(mud::msvc_runtimes_used("{\"not\": \"a list\"}").empty());
  CHECK(mud::msvc_runtimes_used("[{\"command\": \"cc -O2 -c x.c\"}]").empty());
}

TEST_CASE("toolchain_file on Windows names the resource compiler and the manifest tool") {
  Profile profile;
  profile.os = Os::windows;
  profile.arch = Arch::x86_64;
  profile.compiler.cc = "C:\\VS\\bin\\cl.exe";
  profile.compiler.cxx = "C:\\VS\\bin\\cl.exe";
  profile.compiler.frontend = "msvc";
  profile.compiler.stdlib = "msvc";
  profile.compiler.environment = {
      {"WindowsSdkVerBinPath", "C:\\Program Files (x86)\\Windows Kits\\10\\bin\\10.0.26100.0\\"}};
  profile.cpp = 23;
  profile.build_type = "Debug";
  profile.msvc_runtime = "MDd";
  const std::string text = mud::toolchain_file(profile);
  CHECK(contains(text, "set(CMAKE_RC_COMPILER \"C:/Program Files (x86)/Windows "
                       "Kits/10/bin/10.0.26100.0/x64/rc.exe\")\n"));
  CHECK(contains(text, "set(CMAKE_MT \"C:/Program Files (x86)/Windows "
                       "Kits/10/bin/10.0.26100.0/x64/mt.exe\")\n"));
  CHECK(contains(text, "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreadedDebugDLL\")\n"
                       "set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)\n"));

  profile.arch = Arch::arm64;
  CHECK(contains(mud::toolchain_file(profile), "/10.0.26100.0/arm64/rc.exe\")\n"));

  profile.compiler.environment.clear();
  CHECK_FALSE(contains(mud::toolchain_file(profile), "CMAKE_RC_COMPILER"));
}

TEST_CASE("build_environment for a compiler is its captured environment on Windows only") {
  mud::Compiler compiler;
  compiler.environment = {{"INCLUDE", "C:\\VS\\include"}, {"PATH", "C:\\VS\\bin"}};
  if (mud::internal::host_os() == Os::windows) {
    // With Python in UTF-8 mode, as on Linux and macOS, and the folders find_program searches:
    // Visual Studio's.
    auto expected = compiler.environment;
    expected["PYTHONUTF8"] = "1";
    expected["MUD_PROGRAM_PATH"] = "C:/VS/bin";
    CHECK(mud::build_environment(compiler) == expected);
  } else {
    CHECK(mud::build_environment(compiler) == mud::build_environment());
  }
  CHECK(mud::build_environment(mud::Compiler{}) == mud::build_environment());
}

#ifdef _WIN32

TEST_CASE("what was captured for one user is given to another with that one's own folders") {
  test::ScopedEnv temp("TEMP", "C:\\Users\\bob\\Temp");
  test::ScopedEnv profile("USERPROFILE", "C:\\Users\\bob");
  const auto environment = mud::internal::for_this_user({{"TEMP", "C:\\Users\\ada\\Temp"},
                                                         {"USERPROFILE", "C:\\Users\\ada"},
                                                         {"PATH", "C:\\VS\\bin"},
                                                         {"INCLUDE", "C:\\VS\\include"}});
  CHECK(environment.at("TEMP") == "C:\\Users\\bob\\Temp");
  CHECK(environment.at("USERPROFILE") == "C:\\Users\\bob");
  CHECK(environment.at("PATH") == "C:\\VS\\bin");
  CHECK(environment.at("INCLUDE") == "C:\\VS\\include");
}

TEST_CASE("build_environment on Windows holds the system folders and none of the user's tools") {
  test::ScopedEnv cflags("CFLAGS", "-DHOSTILE");
  test::ScopedEnv include("INCLUDE", "C:\\hostile\\include");
  test::ScopedEnv path("PATH", "C:\\hostile\\bin;" + mud::get_env("PATH").value_or(""));
  const auto environment = mud::build_environment();
  CHECK_FALSE(environment.contains("CFLAGS"));
  CHECK_FALSE(environment.contains("INCLUDE"));
  REQUIRE(environment.contains("PATH"));
  CHECK_FALSE(contains(environment.at("PATH"), "hostile"));
  CHECK(contains(environment.at("PATH"), "System32"));
  CHECK(environment.contains("SystemRoot"));
  CHECK(environment.contains("TEMP"));
  CHECK(environment.at("PYTHONUTF8") == "1");
  // find_program reaches the build environment's folders only; the project's own configure adds
  // the user's after them.
  REQUIRE(environment.contains("MUD_PROGRAM_PATH"));
  CHECK_FALSE(contains(environment.at("MUD_PROGRAM_PATH"), "hostile"));
  auto project = environment;
  mud::add_user_programs(project);
  const std::string programs = project.at("MUD_PROGRAM_PATH");
  CHECK(contains(programs, "C:/hostile/bin"));
  CHECK(programs == mud::user_program_folders(environment));
  CHECK(programs.find("System32") < programs.find("C:/hostile/bin"));
}

TEST_CASE("add_git lets find_program find the user's git, and nothing else of their PATH") {
  test::TempDir temp;
  test::put(temp.path / "Git" / "usr" / "bin" / "msys-2.0.dll", "");
  for (const char* folder : {"usr/bin", "bin", "ucrt64/bin", "cmd"}) {
    test::put(temp.path / "Git" / folder / "git.exe", "");
  }
  test::put(temp.path / "tools" / "other.exe", "");
  const std::string base = temp.path.string();
  // As its installer sets PATH, and as in its own shell, whose folder with git holds more.
  for (const char* folder : {"cmd", "ucrt64\\bin"}) {
    test::ScopedEnv path("PATH", base + "\\tools;" + base + "\\Git\\usr\\bin;" + base +
                                     "\\Git\\bin;" + base + "\\Git\\" + folder);
    std::map<std::string, std::string> env = {{"MUD_PROGRAM_PATH", "C:/VS/bin"}};
    mud::add_git(env);
    CHECK(env.at("MUD_PROGRAM_PATH") ==
          "C:/VS/bin;" + (temp.path / "Git" / "cmd").generic_string());
  }
}

TEST_CASE("detect_compiler finds Visual Studio and captures its environment once") {
  test::TempDir temp;
  test::ScopedEnv home("MUD_HOME", (temp.path / "home").string());
  test::ScopedEnv no_cxx("CXX", std::nullopt);
  test::ScopedEnv no_cc("CC", std::nullopt);
  // What the user's own developer prompt set up stays out of what is captured.
  test::ScopedEnv include("INCLUDE", "C:\\hostile\\include");

  const auto compiler = mud::detect_compiler();
  REQUIRE_MESSAGE(compiler.has_value(), compiler.error().message);
  CHECK(compiler->id == "MSVC");
  CHECK(compiler->c_id == "MSVC");
  CHECK(compiler->frontend == "msvc");
  CHECK(compiler->c_frontend == "msvc");
  CHECK(compiler->stdlib == "msvc");
  CHECK(compiler->version.starts_with("19."));
  CHECK(compiler->cxx.filename() == "cl.exe");
  CHECK(compiler->cxx.is_absolute());
  CHECK(fs::is_regular_file(compiler->cxx));
  CHECK(compiler->sdk_version.starts_with("10.0."));
  // The SDKs its environment is named by are those vcvarsall.bat chooses from.
  const auto sdks = mud::internal::windows_sdks(mud::internal::windows_kits());
  CHECK(std::ranges::find(sdks, compiler->sdk_version) != sdks.end());
  CHECK(compiler->sysroot.empty());
  REQUIRE(compiler->environment.contains("INCLUDE"));
  CHECK_FALSE(contains(compiler->environment.at("INCLUDE"), "hostile"));
  CHECK(compiler->environment.contains("LIB"));
  // PowerShell is off PATH while vcvarsall.bat runs, and back in its place afterwards.
  const std::string root = mud::get_env("SystemRoot").value_or("C:\\Windows");
  CHECK(contains(compiler->environment.at("PATH"),
                 root + "\\System32\\Wbem;" + root + "\\System32\\WindowsPowerShell\\v1.0\\"));

  // Cached per Visual Studio install: the second time reads the file.
  std::vector<std::string> cached;
  for (const std::string& name : test::names_in(temp.path / "home" / "toolchain")) {
    if (name.starts_with("msvc-") && name.ends_with(".json")) {
      cached.push_back(name);
    }
  }
  REQUIRE(cached.size() == 1);
  const fs::path cache = temp.path / "home" / "toolchain" / cached[0];
  const auto again = mud::detect_compiler();
  REQUIRE(again.has_value());
  CHECK(again->environment == compiler->environment);
  CHECK(again->version == compiler->version);

  // A configured build folder needs no more than its name.
  REQUIRE(cached[0] == "msvc-" + compiler->environment_id + ".json");
  const auto known = mud::compiler_in_environment(compiler->environment_id);
  REQUIRE(known.has_value());
  CHECK(known->environment == compiler->environment);
  CHECK(known->cxx == compiler->cxx);
  CHECK(known->cc == compiler->cc);
  CHECK(known->stdlib == "msvc");
  CHECK_FALSE(mud::compiler_in_environment("").has_value());
  CHECK_FALSE(mud::compiler_in_environment("0123456789abcdef").has_value());
  CHECK_FALSE(mud::compiler_in_environment("..\\msvc-" + compiler->environment_id).has_value());

  // A cache whose compiler folder is gone is captured again.
  test::put(cache, R"({"VCToolsInstallDir": "C:\\nowhere\\"})");
  CHECK_FALSE(mud::compiler_in_environment(compiler->environment_id).has_value());
  const auto recaptured = mud::detect_compiler();
  REQUIRE(recaptured.has_value());
  CHECK(recaptured->environment == compiler->environment);

  // So is one whose Windows SDK is gone, as when the installer put another in its place.
  std::string replaced = test::get(cache);
  const std::string gone = "10.0.1.0";
  for (std::size_t at = replaced.find(compiler->sdk_version); at != std::string::npos;
       at = replaced.find(compiler->sdk_version, at + gone.size())) {
    replaced.replace(at, compiler->sdk_version.size(), gone);
  }
  REQUIRE(contains(replaced, gone));
  test::put(cache, replaced);
  CHECK_FALSE(mud::compiler_in_environment(compiler->environment_id).has_value());
  const auto with_sdk = mud::detect_compiler();
  REQUIRE(with_sdk.has_value());
  CHECK(with_sdk->sdk_version == compiler->sdk_version);
  CHECK(with_sdk->environment == compiler->environment);

  const Profile profile = mud::make_profile(*compiler, mud::Tools{}, ProfileName::dev, 23, false);
  CHECK(profile.os == Os::windows);
  CHECK(profile.msvc_runtime == std::optional<std::string>("MDd"));
  CHECK(profile.windows_sdk == std::optional<std::string>(compiler->sdk_version));
}

TEST_CASE("toolchain_file and the captured environment configure and build with CMake") {
  test::TempDir temp;
  test::ScopedEnv home("MUD_HOME", (temp.path / "home").string());
  test::ScopedEnv no_cxx("CXX", std::nullopt);
  test::ScopedEnv no_cc("CC", std::nullopt);
  // Neither the developer prompt's environment nor anything else of the user's reaches CMake.
  test::ScopedEnv include("INCLUDE", "C:\\hostile\\include");
  const auto compiler = mud::detect_compiler();
  REQUIRE(compiler.has_value());
  const Profile profile =
      mud::make_profile(*compiler, mud::Tools{}, ProfileName::dev, 23, false);

  const fs::path source = temp.path / "src";
  test::put(source / "CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.28)\n"
            "project(probe LANGUAGES C CXX)\n"
            "add_executable(probe main.cpp)\n"
            "add_library(shared_probe SHARED lib.c)\n"
            "file(WRITE \"${CMAKE_BINARY_DIR}/runtime.txt\" \"${CMAKE_MSVC_RUNTIME_LIBRARY}\")\n");
  test::put(source / "main.cpp", "#include <string>\nint main() { return std::string(\"ok\").size() == 2 ? 0 : 1; }\n");
  test::put(source / "lib.c", "__declspec(dllexport) int probe(void) { return 1; }\n");
  test::put(temp.path / "toolchain.cmake", mud::toolchain_file(profile));

  mud::Command configure;
  configure.program = MUD_TEST_CMAKE;
  configure.args = {"-S", source.string(), "-B", (temp.path / "build").string(), "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + std::string(MUD_TEST_NINJA),
                    "-DCMAKE_TOOLCHAIN_FILE=" + (temp.path / "toolchain.cmake").string(),
                    "-DCMAKE_BUILD_TYPE=" + profile.build_type};
  configure.base_env = mud::build_environment(*compiler);
  const auto configured = mud::capture(configure);
  REQUIRE(configured.has_value());
  REQUIRE_MESSAGE(configured->exit_code == 0, (configured->out + configured->err));
  CHECK(test::get(temp.path / "build" / "runtime.txt") == "MultiThreadedDebugDLL");

  mud::Command build;
  build.program = MUD_TEST_CMAKE;
  build.args = {"--build", (temp.path / "build").string()};
  build.base_env = mud::build_environment(*compiler);
  const auto built = mud::capture(build);
  REQUIRE(built.has_value());
  REQUIRE_MESSAGE(built->exit_code == 0, (built->out + built->err));

  mud::Command probe;
  probe.program = temp.path / "build" / "probe";
  const auto ran = mud::capture(probe);
  REQUIRE(ran.has_value());
  CHECK(ran->exit_code == 0);
}

#endif // _WIN32

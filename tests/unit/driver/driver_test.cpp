// The driver against stand-ins for CMake and CTest that record how they were called, so that
// what is generated, when configure runs and where output goes can be checked exactly. Real
// builds are the business of the end-to-end tests. The compiler is the machine's own.
#include "doctest/doctest.h"

// On Windows the stand-ins are copies of this test binary (test::stand_in), and the bodies
// they run are below; elsewhere they are shell scripts.

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../util/test_support.hpp"
#include "driver/driver.hpp"
#include "gen/gen.hpp"
#include "intercept/intercept.hpp"
#include "toolchain/toolchain.hpp"
#include "util/filelock.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using test::ScopedEnv;

namespace {

using Call = std::vector<std::string>;

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

struct ScopedVerbosity {
  explicit ScopedVerbosity(mud::Verbosity verbosity) { mud::set_verbosity(verbosity); }
  ~ScopedVerbosity() { mud::set_verbosity(mud::Verbosity::normal); }
};

// Sends stderr nowhere for as long as it lives: status lines and the stand-ins' chatter would
// otherwise fill the test log. Tests that look at the output capture it inside this.
#ifdef _WIN32
struct SilentStderr {
  int saved = _dup(STDERR_FILENO);
  SilentStderr() {
    std::fflush(stderr);
    const int nowhere = _open("NUL", _O_WRONLY);
    _dup2(nowhere, STDERR_FILENO);
    _close(nowhere);
  }
  ~SilentStderr() {
    std::fflush(stderr);
    _dup2(saved, STDERR_FILENO);
    _close(saved);
  }
};
#else
struct SilentStderr {
  int saved = dup(STDERR_FILENO);
  SilentStderr() {
    std::fflush(stderr);
    const int nowhere = open("/dev/null", O_WRONLY);
    dup2(nowhere, STDERR_FILENO);
    close(nowhere);
  }
  ~SilentStderr() {
    std::fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);
  }
};

fs::path script(const fs::path& file, const std::string& body) {
  test::put(file, "#!/bin/sh\n" + body);
  fs::permissions(file, fs::perms::owner_all);
  return file;
}
#endif

// What CMake says of a project in its File API: that it has no programs.
constexpr const char* reply_index =
    R"({"reply":{"client-mud":{"codemodel-v2":{"jsonFile":"codemodel.json"}}}})";
constexpr const char* reply_model = R"({"configurations":[{"targets":[]}]})";

#ifdef _WIN32

// The stand-ins of the Fixture below, as on POSIX. Each is given the log and the test's folder
// first, then the arguments it was called with.

void record(const fs::path& log, const std::vector<std::string>& call) {
  std::string lines;
  for (const std::string& arg : call) {
    lines += arg + "\n";
  }
  std::ofstream(log, std::ios::binary | std::ios::app) << lines << "--\n";
}

// Copies the stand-in `from` (with its .child file) to `to`.
void copy_stand_in(const fs::path& from, const fs::path& to) {
  fs::copy_file(from, to, fs::copy_options::overwrite_existing);
  fs::copy_file(fs::path(from).replace_extension(".child"),
                fs::path(to).replace_extension(".child"), fs::copy_options::overwrite_existing);
}

TEST_CHILD(fake_cmake) {
  const fs::path log = args.at(0);
  const fs::path dir = args.at(1);
  const std::vector<std::string> call(args.begin() + 2, args.end());
  if (!call.empty() && call[0] == "--version") {
    std::printf("cmake version 9.9.9\n");
    return 0;
  }
  record(log, call);
  std::printf("CONFIGURE-OUT\n");
  std::fprintf(stderr, "CONFIGURE-ERR\n");
  if (fs::exists(dir / "fail-configure")) {
    return 1;
  }
  const fs::path build = call.at(3);
  fs::create_directories(build);
  test::put(build / "build.ninja", "");
  test::put(build / "compile_commands.json", "[\"" + build.generic_string() + "\"]\n");
  const fs::path reply = build / ".cmake" / "api" / "v1" / "reply";
  fs::create_directories(reply);
  test::put(reply / "index-1.json", reply_index);
  test::put(reply / "codemodel.json", reply_model);
  return 0;
}

TEST_CHILD(fake_ninja) {
  const fs::path log = args.at(0);
  const fs::path dir = args.at(1);
  std::vector<std::string> call = {"ninja", fs::current_path().string()};
  call.insert(call.end(), args.begin() + 2, args.end());
  record(log, call);
  std::printf("BUILD-OUT\n");
  std::fprintf(stderr, "BUILD-ERR\n");
  if (fs::exists(dir / "fail-build")) {
    return 1;
  }
  fs::create_directories("bin");
  copy_stand_in(dir / "program.exe", fs::path("bin") / "app.exe");
  return 0;
}

TEST_CHILD(fake_ctest) {
  const fs::path log = args.at(0);
  const fs::path dir = args.at(1);
  std::vector<std::string> call = {"ctest"};
  call.insert(call.end(), args.begin() + 2, args.end());
  record(log, call);
  std::printf("CTEST-OUT\n");
  std::fprintf(stderr, "CTEST-ERR\n");
  return fs::exists(dir / "fail-ctest") ? 1 : 0;
}

// The program `run` starts: it leaves its folder and its arguments behind.
TEST_CHILD(fake_program) {
  std::string lines = fs::current_path().string() + "\n";
  for (auto arg = args.begin() + 1; arg != args.end(); ++arg) {
    lines += *arg + "\n";
  }
  test::put(fs::path(args.at(0)) / "ran", lines);
  return 7;
}

#endif

// A project in a temporary folder, and tools that do nothing but leave a trace:
//   - every call is appended to `log`, one argument a line, closed by a line "--";
//   - configure creates build.ninja, compile_commands.json and a File API reply, as CMake would;
//   - Ninja, whose calls begin with `ninja` and its folder, copies `program` to bin/app;
//   - a file named fail-configure, fail-build or fail-ctest makes that step exit with 1.
struct Fixture {
  test::TempDir temp;
  fs::path root = temp.path / "project";
  fs::path tools = temp.path / "tools";
  fs::path log = temp.path / "log";
  fs::path cmake;
  fs::path ninja;
  ScopedEnv home{"MUD_HOME", (temp.path / "home").string()};
  ScopedEnv no_cmake{"MUD_CMAKE", std::nullopt};
  ScopedEnv no_ninja{"MUD_NINJA", std::nullopt};
  SilentStderr silent;

  Fixture() {
#ifdef _WIN32
    const std::vector<std::string> trace = {log.string(), temp.path.string()};
    cmake = test::stand_in(tools / "cmake.exe", "fake_cmake", trace);
    test::stand_in(tools / "ctest.exe", "fake_ctest", trace);
    ninja = test::stand_in(tools / "ninja.exe", "fake_ninja", trace);
    test::stand_in(temp.path / "program.exe", "fake_program", {temp.path.string()});
    SetEnvironmentVariableW(L"MUD_CMAKE", cmake.wstring().c_str());
    SetEnvironmentVariableW(L"MUD_NINJA", ninja.wstring().c_str());
#else
    const std::string dir = temp.path.string();
    const std::string record =
        "for arg in \"$@\"; do printf '%s\\n' \"$arg\" >> '" + log.string() + "'; done\n"
        "echo -- >> '" + log.string() + "'\n";
    cmake = script(tools / "cmake",
                   "if [ \"$1\" = --version ]; then echo 'cmake version 9.9.9'; exit 0; fi\n" +
                       record +
                       "echo CONFIGURE-OUT; echo CONFIGURE-ERR >&2\n"
                       "if [ -f '" + dir + "/fail-configure' ]; then exit 1; fi\n"
                       "mkdir -p \"$4\" && : > \"$4/build.ninja\" &&\n"
                       "  echo \"[\\\"$4\\\"]\" > \"$4/compile_commands.json\" &&\n"
                       "  mkdir -p \"$4/.cmake/api/v1/reply\" && cd \"$4/.cmake/api/v1/reply\" &&\n"
                       "  echo '" + std::string(reply_index) + "' > index-1.json &&\n"
                       "  echo '" + std::string(reply_model) + "' > codemodel.json\n");
    script(tools / "ctest", "echo ctest >> '" + log.string() + "'\n" + record +
                                "echo CTEST-OUT; echo CTEST-ERR >&2\n"
                                "if [ -f '" + dir + "/fail-ctest' ]; then exit 1; fi\n");
    ninja = script(tools / "ninja", "echo ninja >> '" + log.string() + "'\npwd >> '" +
                                        log.string() + "'\n" + record +
                                        "echo BUILD-OUT; echo BUILD-ERR >&2\n"
                                        "if [ -f '" + dir + "/fail-build' ]; then exit 1; fi\n"
                                        "mkdir -p bin && cp '" + dir + "/program' bin/app\n");
    // The program `run` starts: it leaves its folder and its arguments behind.
    script(temp.path / "program", "pwd > '" + dir + "/ran'\n"
                                  "for arg in \"$@\"; do echo \"$arg\" >> '" + dir + "/ran'; done\n"
                                  "exit 7\n");
    setenv("MUD_CMAKE", cmake.c_str(), 1);
    setenv("MUD_NINJA", ninja.c_str(), 1);
#endif

    manifest();
    test::put(root / "src/main.cpp", "int main() {}\n");
  }

  void manifest(const std::string& rest = "") {
    test::put(root / "mud.toml", "[package]\nname = \"app\"\nversion = \"1.2.3\"\n" + rest);
  }

  mud::BuildOptions options(mud::ProfileName profile = mud::ProfileName::dev) const {
    mud::BuildOptions options;
    options.project_root = root;
    options.profile = profile;
    return options;
  }

  // The calls made since the last time this was asked.
  std::vector<Call> calls() const {
    std::vector<Call> all(1);
    std::istringstream lines(test::get(log));
    for (std::string line; std::getline(lines, line);) {
      if (line == "--") {
        all.emplace_back();
      } else {
        all.back().push_back(line);
      }
    }
    all.pop_back();
    fs::remove(log);
    return all;
  }

  fs::path build_dir(const std::string& profile = "dev") const {
    return root / ".mud" / "build" / profile;
  }

  Call configure_call(const std::string& profile, const std::string& build_type,
                      const Call& options = {}, const Call& unsets = {}) const {
    Call call = {"-S", (root / ".mud" / "gen").generic_string(), "-B",
                 build_dir(profile).generic_string(), "-G", "Ninja"};
    call.insert(call.end(), unsets.begin(), unsets.end());
    call.insert(call.end(), options.begin(), options.end());
    call.insert(
        call.end(),
        {"-DCMAKE_MAKE_PROGRAM=" + ninja.generic_string(),
         "-DCMAKE_TOOLCHAIN_FILE=" +
             (root / ".mud" / "toolchain" / (profile + ".cmake")).generic_string(),
         "-DCMAKE_BUILD_TYPE=" + build_type, "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
         "-DMUD_PROFILE=" + profile, "-DMUD_INSTALL=OFF",
         "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=" + hook_file().generic_string(),
         "-DMUD_HOOK_DIR=" + (build_dir(profile) / ".mud-hook").generic_string()});
    // The chosen interpreter, as ensure_tools picks it.
    const auto ensured = mud::ensure_tools();
    REQUIRE(ensured.has_value());
    if (!ensured->python.empty()) {
      for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
        call.push_back("-D" + std::string(name) + "=" + ensured->python.generic_string());
      }
    }
    call.push_back("-DCPM_USE_LOCAL_PACKAGES=ON");
    call.push_back("-DFETCHCONTENT_FULLY_DISCONNECTED=ON");
    call.push_back("--no-warn-unused-cli");
    return call;
  }
  // The hook every configure is given: written once into the home folder.
  fs::path hook_file() const {
    const auto hook = mud::install_hook(temp.path / "home");
    REQUIRE(hook.has_value());
    return *hook;
  }
  Call build_call(const std::string& profile = "dev") const {
    return {"ninja", build_dir(profile).string()};
  }
};

// What tells a file from any other on this machine: its device and inode, or on Windows its
// volume and file index. Nothing for a file that cannot be opened.
std::optional<std::pair<std::uint64_t, std::uint64_t>> file_identity(const fs::path& path) {
#ifdef _WIN32
  const HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return std::nullopt;
  }
  BY_HANDLE_FILE_INFORMATION info{};
  const BOOL got = GetFileInformationByHandle(file, &info);
  CloseHandle(file);
  if (!got) {
    return std::nullopt;
  }
  return std::pair{std::uint64_t{info.dwVolumeSerialNumber},
                   (std::uint64_t{info.nFileIndexHigh} << 32) | info.nFileIndexLow};
#else
  struct stat st {};
  if (stat(path.c_str(), &st) != 0) {
    return std::nullopt;
  }
  return std::pair{static_cast<std::uint64_t>(st.st_dev), static_cast<std::uint64_t>(st.st_ino)};
#endif
}

// Runs `body`, returning what it wrote to stdout and to stderr.
template <class Body> std::pair<std::string, std::string> output_of(Body&& body) {
  std::string out;
  std::string err = test::capture_fd(STDERR_FILENO, [&] {
    out = test::capture_fd(STDOUT_FILENO, body);
  });
  return {out, err};
}

} // namespace

TEST_CASE("build generates, configures with the contract's command line, and builds") {
  Fixture f;
  f.manifest("[cmake]\n"
             "options = { FLAG = true, LEVEL = 3, OFF_FLAG = false, TEXT = \"two words\" }\n");

  const auto built = mud::build(f.options());
  REQUIRE_MESSAGE(built.has_value(), (built ? "" : built.error().message));
  CHECK(built->build_dir == f.build_dir());
  CHECK(built->package.manifest.name == "app");

  Call configure = f.configure_call(
      "dev", "Debug", {"-DFLAG=ON", "-DLEVEL=3", "-DOFF_FLAG=OFF", "-DTEXT=two words"});
  CHECK(f.calls() == std::vector<Call>{configure, f.build_call()});

  // The generated file is exactly what gen produces for the package on disk.
  const auto package = mud::load_package(f.root);
  REQUIRE(package.has_value());
  CHECK(test::get(f.root / ".mud/gen/CMakeLists.txt") ==
        mud::generate(*package).files.at("CMakeLists.txt"));
  CHECK(contains(test::get(f.root / ".mud/toolchain/dev.cmake"), "CMAKE_CXX_COMPILER"));
  CHECK(fs::is_regular_file(f.root / ".mud/state.json"));
  // Nothing but .mud/ and compile_commands.json appears in the project.
  CHECK(test::names_in(f.root) ==
        std::vector<std::string>{".mud", "compile_commands.json", "mud.toml", "src"});
  CHECK(test::names_in(f.root / ".mud") ==
        std::vector<std::string>{".gitignore", "build", "gen", "lock", "state.json",
                                 "toolchain"});
  CHECK(test::get(f.root / "compile_commands.json") ==
        test::get(f.build_dir() / "compile_commands.json"));
}

TEST_CASE("an unchanged project is neither regenerated nor configured again") {
  Fixture f;
  REQUIRE(mud::build(f.options()).has_value());
  f.calls();
  const fs::path generated = f.root / ".mud/gen/CMakeLists.txt";
  const fs::path toolchain = f.root / ".mud/toolchain/dev.cmake";
  // Were either file written again, its time would move off this old one.
  const auto long_ago = fs::file_time_type::clock::now() - std::chrono::hours(1);
  fs::last_write_time(generated, long_ago);
  fs::last_write_time(toolchain, long_ago);
  const auto generated_time = fs::last_write_time(generated);
  const auto toolchain_time = fs::last_write_time(toolchain);

  SUBCASE("nothing changed") {
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.build_call()});
    CHECK(fs::last_write_time(generated) == generated_time);
  }
  SUBCASE("a change that leaves the generated files as they were") {
    f.manifest("# only a comment\n");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.build_call()});
    CHECK(fs::last_write_time(generated) == generated_time);
    CHECK(fs::last_write_time(toolchain) == toolchain_time);
  }
  SUBCASE("a new source file") {
    test::put(f.root / "src/extra.cpp", "int extra() { return 1; }\n");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK(contains(test::get(generated), "src/extra.cpp"));
    CHECK(fs::last_write_time(toolchain) == toolchain_time);

    fs::remove(f.root / "src/extra.cpp");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK_FALSE(contains(test::get(generated), "src/extra.cpp"));
  }
  SUBCASE("a new include folder") {
    test::put(f.root / "include/app/app.hpp", "");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK(contains(test::get(generated), "${MUD_PROJECT_DIR}/include"));
  }
  SUBCASE("a new build.cmake") {
    test::put(f.root / "build.cmake", "");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK(contains(test::get(generated), "build.cmake"));
  }
  SUBCASE("a changed [cmake] option") {
    f.manifest("[cmake]\noptions = { FLAG = true }\n");
    REQUIRE(mud::build(f.options()).has_value());
    Call configure = f.configure_call("dev", "Debug", {"-DFLAG=ON"});
    CHECK(f.calls() == std::vector<Call>{configure, f.build_call()});
    CHECK(fs::last_write_time(generated) == generated_time);
  }
  SUBCASE("a build directory that is gone") {
    fs::remove_all(f.build_dir());
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  }
  SUBCASE("a state file that cannot be read") {
    test::put(f.root / ".mud/state.json", "not json");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.build_call()});
  }
}

TEST_CASE("removing a [cmake] option unsets it for both profiles without wiping the build dir") {
  Fixture f;
  f.manifest("[cmake]\noptions = { KEEP = true, DROP = \"yes\", ALSO_DROP = 2 }\n");
  REQUIRE(mud::build(f.options()).has_value());
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  f.calls();

  // Left in the build directories to prove neither is deleted on option removal.
  test::put(f.build_dir() / "kept", "");
  test::put(f.build_dir("release") / "kept", "");

  const auto with_unsets = [&](const std::string& profile, const std::string& build_type,
                               const Call& unsets, const Call& defines) {
    return f.configure_call(profile, build_type, defines, unsets);
  };

  f.manifest("[cmake]\noptions = { KEEP = true }\n");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{
                         with_unsets("dev", "Debug", {"-UALSO_DROP", "-UDROP"}, {"-DKEEP=ON"}),
                         f.build_call()});
  CHECK(fs::exists(f.build_dir() / "kept"));

  // A later harmless manifest edit must not trigger another reconfigure.
  f.manifest("# comment\n[cmake]\noptions = { KEEP = true }\n");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.build_call()});

  // The release profile still has the removed options cached until it is built too.
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  CHECK(f.calls() ==
        std::vector<Call>{
            with_unsets("release", "Release", {"-UALSO_DROP", "-UDROP"}, {"-DKEEP=ON"}),
            f.build_call("release")});
  CHECK(fs::exists(f.build_dir("release") / "kept"));

  // If configure fails while changing options, neither removed nor added options are forgotten.
  f.manifest("[cmake]\noptions = { ADDED = 1 }\n");
  test::put(f.temp.path / "fail-configure", "");
  REQUIRE_FALSE(mud::build(f.options()).has_value());
  CHECK(f.calls() ==
        std::vector<Call>{with_unsets("dev", "Debug", {"-UKEEP"}, {"-DADDED=1"})});

  fs::remove(f.temp.path / "fail-configure");
  f.manifest("");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() ==
        std::vector<Call>{with_unsets("dev", "Debug", {"-UADDED", "-UKEEP"}, {}), f.build_call()});
  CHECK(fs::exists(f.build_dir() / "kept"));
}

TEST_CASE("each profile has its own build directory and toolchain file") {
  Fixture f;
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(contains(test::get(f.root / "compile_commands.json"), "build/dev"));
  f.calls();

  const auto release = mud::build(f.options(mud::ProfileName::release));
  REQUIRE(release.has_value());
  CHECK(release->build_dir == f.build_dir("release"));
  CHECK(f.calls() ==
        std::vector<Call>{f.configure_call("release", "Release"), f.build_call("release")});
  CHECK(fs::is_regular_file(f.root / ".mud/toolchain/release.cmake"));
  // The root copy follows the profile built last.
  CHECK(contains(test::get(f.root / "compile_commands.json"), "build/release"));

  // Going back and forth configures nothing again.
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.build_call()});
  CHECK(contains(test::get(f.root / "compile_commands.json"), "build/dev"));
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  CHECK(f.calls() == std::vector<Call>{f.build_call("release")});

  // A change made while on one profile still reaches the other.
  test::put(f.root / "src/extra.cpp", "int extra() { return 1; }\n");
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  CHECK(f.calls() ==
        std::vector<Call>{f.configure_call("release", "Release"), f.build_call("release")});
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
}

TEST_CASE("a build directory made with another compiler is started afresh") {
  Fixture f;
  ScopedEnv no_cxx("CXX", std::nullopt);
  REQUIRE(mud::build(f.options()).has_value());
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  f.calls();
  const std::string system_toolchain = test::get(f.root / ".mud/toolchain/dev.cmake");
  // Stands for everything the old compiler left in the build directory.
  test::put(f.build_dir() / "left-over", "");
  test::put(f.build_dir("release") / "left-over", "");

  // The same compiler under another path. Nothing in the project changes.
#ifdef _WIN32
  // (On Windows one that answers the probe as MSVC does: nothing is compiled here.)
  const fs::path other =
      test::stand_in(f.temp.path / "other/cl.exe", "run_actions", {"out=mud_msvc 194435207 1"});
#else
  const fs::path other = script(f.temp.path / "other/c++", "exec c++ \"$@\"\n");
#endif
  {
    ScopedEnv set_cxx("CXX", other.string());
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK(contains(test::get(f.root / ".mud/toolchain/dev.cmake"), other.generic_string()));
    CHECK_FALSE(fs::exists(f.build_dir() / "left-over"));
    // The other profile is untouched until it is built.
    CHECK(fs::exists(f.build_dir("release") / "left-over"));

    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.build_call()});

    REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
    CHECK(f.calls() ==
          std::vector<Call>{f.configure_call("release", "Release"), f.build_call("release")});
    CHECK_FALSE(fs::exists(f.build_dir("release") / "left-over"));
  }

  // And back again.
  test::put(f.build_dir() / "left-over", "");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  CHECK(test::get(f.root / ".mud/toolchain/dev.cmake") == system_toolchain);
  CHECK_FALSE(fs::exists(f.build_dir() / "left-over"));
}

TEST_CASE("a moved project folder starts each build directory afresh") {
  Fixture f;
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  REQUIRE(mud::build(f.options()).has_value());
  f.calls();

  test::put(f.build_dir() / "left-over", "");
  test::put(f.build_dir("release") / "left-over", "");

  const fs::path moved = f.temp.path / "moved-project";
  fs::rename(f.root, moved);
  f.root = moved;

  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  CHECK_FALSE(fs::exists(f.build_dir() / "left-over"));
  CHECK(contains(test::get(f.root / "compile_commands.json"), "moved-project"));
  // What is in .mud was made for the folder's old path: the other profile's build goes too.
  CHECK_FALSE(fs::exists(f.build_dir("release")));

  // A second build at the new path does not reconfigure.
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.build_call()});

  // Building release detects the move for its build directory too.
  REQUIRE(mud::build(f.options(mud::ProfileName::release)).has_value());
  CHECK(f.calls() ==
        std::vector<Call>{f.configure_call("release", "Release"), f.build_call("release")});
  CHECK_FALSE(fs::exists(f.build_dir("release") / "left-over"));

  // Even without state.json, a stale CMakeCache.txt triggers a fresh reconfigure.
  test::put(f.build_dir() / "left-over", "");
  test::put(f.build_dir() / "CMakeCache.txt",
            "CMAKE_HOME_DIRECTORY:INTERNAL=/somewhere/else/.mud/gen\n");
  fs::remove(f.root / ".mud/state.json");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  CHECK_FALSE(fs::exists(f.build_dir() / "left-over"));
}

TEST_CASE("a failed configure is an error and is not remembered as done") {
  Fixture f;
  REQUIRE(mud::build(f.options()).has_value());
  f.calls();
  const std::string good = test::get(f.root / ".mud/gen/CMakeLists.txt");

  test::put(f.root / "src/extra.cpp", "int extra() { return 1; }\n");
  test::put(f.temp.path / "fail-configure", "");
  mud::Result<mud::BuildResult> failed = mud::fail("not run");
  const auto [out, err] = output_of([&] { failed = mud::build(f.options()); });
  REQUIRE_FALSE(failed.has_value());
  CHECK(failed.error().exit_code == mud::exit_failure);
  CHECK(contains(failed.error().message, "configuring `app` failed"));
  // What CMake said is shown, on stderr, because it failed.
  CHECK(out == "");
  CHECK(contains(err, "CONFIGURE-OUT"));
  CHECK(contains(err, "CONFIGURE-ERR"));
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug")});

  SUBCASE("the next build configures again") {
    fs::remove(f.temp.path / "fail-configure");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  }
  SUBCASE("so does one after the project is put back as it was") {
    fs::remove(f.temp.path / "fail-configure");
    fs::remove(f.root / "src/extra.cpp");
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
    CHECK(test::get(f.root / ".mud/gen/CMakeLists.txt") == good);
  }
}

TEST_CASE("comparing with what the state file lacks adds nothing to it") {
  Fixture f;
  REQUIRE(mud::build(f.options()).has_value());
  const fs::path file = f.root / ".mud/state.json";
  const std::string recorded = ",\n  \"modules\": {\n    \"dev\": \"\"\n  }";
  std::string state = test::get(file);
  REQUIRE(contains(state, recorded));
  // As a mud wrote it that did not record them. The cache is what they are compared for.
  test::put(file, state.erase(state.find(recorded), recorded.size()));
  test::put(f.build_dir() / "CMakeCache.txt", "");

  test::put(f.root / "src/extra.cpp", "int extra() { return 1; }\n");
  test::put(f.temp.path / "fail-configure", "");
  REQUIRE_FALSE(mud::build(f.options()).has_value());
  CHECK_FALSE(contains(test::get(file), "\"modules\""));
  // None is the same as an empty one: the cache was not dropped for it.
  CHECK(fs::exists(f.build_dir() / "CMakeCache.txt"));

  // And it is read as before.
  fs::remove(f.temp.path / "fail-configure");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK(contains(test::get(file), recorded));
}

TEST_CASE("build tools write to stderr, never to stdout") {
  Fixture f;
  mud::Result<mud::BuildResult> built = mud::fail("not run");
  const auto build = [&] { built = mud::build(f.options()); };

  SUBCASE("normally: status lines and the build's output, configure hidden") {
    const auto [out, err] = output_of(build);
    REQUIRE(built.has_value());
    CHECK(out == "");
    CHECK(contains(err, " Configuring app v1.2.3 (dev)\n"));
    CHECK(contains(err, "    Building app v1.2.3 (dev)\n"));
    CHECK(contains(err, "    Finished dev in "));
    CHECK_FALSE(contains(err, "CONFIGURE-"));
    CHECK(contains(err, "BUILD-OUT"));
    CHECK(contains(err, "BUILD-ERR"));

    // The second time there is nothing to configure.
    const auto [out2, err2] = output_of(build);
    CHECK(out2 == "");
    CHECK_FALSE(contains(err2, "Configuring"));
    CHECK(contains(err2, "    Building app v1.2.3 (dev)\n"));
  }
  SUBCASE("verbose: configure output and the commands too") {
    ScopedVerbosity verbose(mud::Verbosity::verbose);
    const auto [out, err] = output_of(build);
    REQUIRE(built.has_value());
    CHECK(out == "");
    CHECK(contains(err, "CONFIGURE-OUT"));
    CHECK(contains(err, "CONFIGURE-ERR"));
    CHECK(contains(err, "BUILD-OUT"));
    mud::Command cmake;
    cmake.program = f.cmake;
    CHECK(contains(err, mud::display(cmake) + " -S "));
    Call verbose_build = f.build_call();
    verbose_build.push_back("-v");
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), verbose_build});
  }
  SUBCASE("quiet: nothing at all") {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    const auto [out, err] = output_of(build);
    REQUIRE(built.has_value());
    CHECK(out == "");
    CHECK(err == "");
  }
  SUBCASE("quiet: a failing build is still shown") {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    test::put(f.temp.path / "fail-build", "");
    const auto [out, err] = output_of(build);
    REQUIRE_FALSE(built.has_value());
    CHECK(out == "");
    CHECK(contains(err, "BUILD-OUT"));
    CHECK(contains(err, "BUILD-ERR"));
    CHECK_FALSE(contains(err, "CONFIGURE-"));
  }
}

TEST_CASE("a build that did not find a header or a library says which package has it") {
  Fixture f;
#ifdef _WIN32
  test::stand_in(f.ninja, "run_actions",
                 {"out=a.cpp: fatal error C1083: Cannot open include file: 'fmt/format.h': "
                  "No such file or directory\n",
                  "exit=1"});
#else
  script(f.ninja, "echo \"a.cpp:1:10: fatal error: 'fmt/format.h' file not found\"; exit 1\n");
#endif
  auto built = mud::build(f.options());
  REQUIRE_FALSE(built.has_value());
  CHECK(built.error().help == "`fmt/format.h` belongs to `fmt`: mud add fmt");
}

TEST_CASE("a failed build is an error with the failure exit code") {
  Fixture f;
  test::put(f.temp.path / "fail-build", "");
  const auto built = mud::build(f.options());
  REQUIRE_FALSE(built.has_value());
  CHECK(built.error().exit_code == mud::exit_failure);
  CHECK(contains(built.error().message, "building `app` failed"));
  // compile_commands.json is refreshed all the same: editors need it most when code is broken.
  CHECK(fs::is_regular_file(f.root / "compile_commands.json"));
}

TEST_CASE("build passes the number of jobs on") {
  Fixture f;
  mud::BuildOptions options = f.options();
  options.jobs = 3;
  REQUIRE(mud::build(options).has_value());
  Call build = f.build_call();
  build.insert(build.end(), {"-j", "3"});
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), build});
}

TEST_CASE("a project that cannot be loaded gives the loader's error") {
  Fixture f;
  f.manifest("bogus = 1\n");
  const auto built = mud::build(f.options());
  REQUIRE_FALSE(built.has_value());
  CHECK(built.error().exit_code == mud::exit_usage);
  CHECK(contains(built.error().message, "bogus"));
  CHECK(f.calls().empty());
}

TEST_CASE("run builds, then starts the executable where the user is") {
  Fixture f;
  const fs::path elsewhere = f.temp.path / "elsewhere";
  fs::create_directories(elsewhere);

  mud::Result<int> code = mud::fail("not run");
  const auto [out, err] = output_of(
      [&] { code = mud::run(f.options(), "", {"one", "two words", "--release"}, elsewhere); });
  REQUIRE_MESSAGE(code.has_value(), (code ? "" : code.error().message));
  CHECK(*code == 7); // the program's own exit code
  CHECK(test::get(f.temp.path / "ran") == elsewhere.string() + "\none\ntwo words\n--release\n");
  CHECK(out == "");
  CHECK(contains(err, "     Running .mud/build/dev/bin/app\n"));
  CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});

  SUBCASE("chosen by name, from the release profile") {
    fs::remove(f.temp.path / "ran");
    const auto named = mud::run(f.options(mud::ProfileName::release), "app", {}, f.root);
    REQUIRE(named.has_value());
    CHECK(*named == 7);
    CHECK(test::get(f.temp.path / "ran") == f.root.string() + "\n");
    CHECK(fs::is_regular_file(f.build_dir("release") / (test::on_windows ? "bin/app.exe" : "bin/app")));
  }
}

TEST_CASE("run refuses, before building, when there is no one executable to run") {
  Fixture f;
  const auto refused = [&](const std::string& bin) {
    const auto code = mud::run(f.options(), bin, {}, f.root);
    REQUIRE_FALSE(code.has_value());
    CHECK(code.error().exit_code == mud::exit_usage);
    CHECK(f.calls().empty());
    return code.error();
  };

  SUBCASE("an unknown name") {
    const mud::Error error = refused("nope");
    CHECK(contains(error.message, "`nope`"));
    CHECK(contains(error.help, "app"));
  }
  SUBCASE("several executables and none chosen") {
    test::put(f.root / "src/bin/alpha.cpp", "int main() {}\n");
    test::put(f.root / "src/bin/beta.cpp", "int main() {}\n");
    const mud::Error error = refused("");
    CHECK(contains(error.message, "several executables"));
    CHECK(contains(error.help, "--bin"));
    CHECK(contains(error.help, "alpha, app, beta"));
  }
  SUBCASE("no executable at all") {
    fs::remove(f.root / "src/main.cpp");
    test::put(f.root / "src/lib.cpp", "int f() { return 1; }\n");
    CHECK(contains(refused("").message, "no executable"));
    CHECK(contains(refused("app").message, "no executable"));
  }
}

TEST_CASE("test builds, then runs CTest in the build directory") {
  Fixture f;
  mud::Result<int> code = mud::fail("not run");
  const auto ctest_call = [&](Call extra = {}) {
    Call call = {"ctest", "--test-dir", f.build_dir().generic_string(), "--output-on-failure"};
#ifdef _WIN32
    call.insert(call.end(), {"--output-junit", (f.build_dir() / "mud-tests.xml").generic_string(),
                             "--interactive-debug-mode", "0"});
#endif
    call.insert(call.end(), extra.begin(), extra.end());
    return call;
  };

  SUBCASE("a package with no tests succeeds without CTest") {
    const auto [out, err] = output_of([&] { code = mud::test(f.options(), {}); });
    REQUIRE(code.has_value());
    CHECK(*code == 0);
    CHECK(out == "");
    CHECK(contains(err, "     Testing no tests\n"));
    CHECK(f.calls() == std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call()});
  }

  test::put(f.root / "tests/alpha.cpp", "int main() {}\n");
  test::put(f.root / "tests/v1.0.cpp", "int main() {}\n");
  test::put(f.root / "tests/c++.cpp", "int main() {}\n");

  SUBCASE("all tests, with the results on stdout") {
    const auto [out, err] = output_of([&] { code = mud::test(f.options(), {}); });
    REQUIRE(code.has_value());
    CHECK(*code == 0);
    CHECK(out == "CTEST-OUT\n");
    CHECK(contains(err, "     Testing 3 tests\n"));
    CHECK(contains(err, "CTEST-ERR"));
    CHECK(f.calls() ==
          std::vector<Call>{f.configure_call("dev", "Debug"), f.build_call(), ctest_call()});
  }
  SUBCASE("named tests are matched exactly") {
    const auto [out, err] =
        output_of([&] { code = mud::test(f.options(), {"v1.0", "c++", "v1.0"}); });
    REQUIRE(code.has_value());
    CHECK(*code == 0);
    CHECK(contains(err, "     Testing 2 tests\n"));
    CHECK(f.calls().back() == ctest_call({"-R", "^(c\\+\\+|v1\\.0)$"}));

    output_of([&] { code = mud::test(f.options(), {"alpha"}); });
    REQUIRE(code.has_value());
    CHECK(f.calls().back() == ctest_call({"-R", "^(alpha)$"}));
  }
  SUBCASE("a failing test gives 1, not an error") {
    test::put(f.temp.path / "fail-ctest", "");
    output_of([&] { code = mud::test(f.options(), {}); });
    REQUIRE(code.has_value());
    CHECK(*code == 1);
  }
  SUBCASE("quiet shows the results only when a test fails") {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    const auto [out, err] = output_of([&] { code = mud::test(f.options(), {}); });
    REQUIRE(code.has_value());
    CHECK(*code == 0);
    CHECK(out == "");
    CHECK(err == "");

    test::put(f.temp.path / "fail-ctest", "");
    const auto [out2, err2] = output_of([&] { code = mud::test(f.options(), {}); });
    REQUIRE(code.has_value());
    CHECK(*code == 1);
    CHECK(out2 == "CTEST-OUT\n");
    CHECK(err2 == "CTEST-ERR\n");
  }
  SUBCASE("an unknown name is refused before building, and the help lists the tests") {
    for (const std::string name : {"nope", "alph", "v1x0"}) {
      CAPTURE(name);
      code = mud::test(f.options(), {"alpha", name});
      REQUIRE_FALSE(code.has_value());
      CHECK(code.error().exit_code == mud::exit_usage);
      CHECK(contains(code.error().message, "`" + name + "`"));
      CHECK(contains(code.error().help, "alpha, c++, v1.0"));
    }
    CHECK(f.calls().empty());
  }
}

TEST_CASE("test with a name, in a package with no tests, is refused") {
  Fixture f;
  const auto code = mud::test(f.options(), {"anything"});
  REQUIRE_FALSE(code.has_value());
  CHECK(code.error().exit_code == mud::exit_usage);
  CHECK(contains(code.error().help, "no tests"));
}

TEST_CASE("clean removes everything inside .mud/ except lock, and compile_commands.json") {
  Fixture f;
  REQUIRE(mud::build(f.options()).has_value());
  REQUIRE(fs::is_directory(f.root / ".mud"));
  REQUIRE(fs::is_regular_file(f.root / ".mud/lock"));
  REQUIRE(fs::is_regular_file(f.root / "compile_commands.json"));

  const auto before = file_identity(f.root / ".mud/lock");
  REQUIRE(before.has_value());

  mud::Result<void> cleaned = mud::fail("not run");
  const auto [out, err] = output_of([&] { cleaned = mud::clean(f.root); });
  REQUIRE(cleaned.has_value());
  CHECK(out == "");
  CHECK(err == "    Removing .mud/ and compile_commands.json\n");
  CHECK(test::names_in(f.root) == std::vector<std::string>{".mud", "mud.toml", "src"});
  CHECK(test::names_in(f.root / ".mud") == std::vector<std::string>{".gitignore", "lock"});

  // The lock file was never unlinked or recreated.
  CHECK(file_identity(f.root / ".mud/lock") == before);

  // With nothing left to delete it succeeds, says so, and leaves the lock file intact.
  const auto [out2, err2] = output_of([&] { cleaned = mud::clean(f.root); });
  CHECK(cleaned.has_value());
  CHECK(err2 == "    Removing nothing: there are no build files here\n");
  CHECK(test::names_in(f.root / ".mud") == std::vector<std::string>{".gitignore", "lock"});

  // The one file outside .mud/ alone is named once.
  test::put(f.root / "compile_commands.json", "[]\n");
  const auto [out4, err4] = output_of([&] { cleaned = mud::clean(f.root); });
  CHECK(cleaned.has_value());
  CHECK(err4 == "    Removing compile_commands.json\n");

  // Cleaning a project that has never been built creates nothing.
  Fixture fresh;
  const auto [out3, err3] = output_of([&] { cleaned = mud::clean(fresh.root); });
  CHECK(cleaned.has_value());
  CHECK(out3 == "");
  CHECK(err3 == "    Removing nothing: there are no build files here\n");
  CHECK(test::names_in(fresh.root) == std::vector<std::string>{"mud.toml", "src"});
}

#ifdef _WIN32
// Runs `build`, `run` or `test` (args[0]) for the project in args[1], in a process of its own,
// as the test below would in a forked child. Exits with 0 when it did what was expected.
TEST_CHILD(driver_command) {
  mud::BuildOptions options;
  options.project_root = args.at(1);
  if (args.at(0) == "build") {
    return mud::build(options).has_value() ? 0 : 1;
  }
  if (args.at(0) == "run") {
    auto code = mud::run(options, "", {}, options.project_root);
    return code && *code == 7 ? 0 : 1;
  }
  auto code = mud::test(options, {});
  return code && *code == 0 ? 0 : 1;
}
#endif

TEST_CASE("build, run and test wait for the project lock before reading mud.toml") {
  const auto check_waits = [](const std::string& command) {
    Fixture f;
    f.manifest("[build]\ndefines = [\"STAGE=1\"]\n");
    if (command == "test") {
      test::put(f.root / "tests/check.cpp", "int main() {}\n");
    }
    REQUIRE(mud::build(f.options()).has_value());
    f.calls();

    auto lock = mud::lock_file(f.root / ".mud/lock");
    REQUIRE(lock.has_value());

#ifdef _WIN32
    test::Child child("driver_command", {command, f.root.string()},
                      test::Child::Options{.merge_stderr = true});
    REQUIRE(child.started());

    // Wait until the child prints the Waiting status line (it is now blocked on .mud/lock).
    std::string child_err;
    while (!contains(child_err, "Waiting")) {
      const char byte = child.receive();
      REQUIRE(byte != 0);
      child_err += byte;
    }

    // Update mud.toml while still holding the lock, then release it.
    f.manifest("[build]\ndefines = [\"STAGE=2\"]\n");
    lock->release();

    // Read the rest, so that the child never blocks on a full pipe.
    child.receive_all();
    CHECK(child.wait());
    CHECK(contains(test::get(f.root / ".mud/gen/CMakeLists.txt"), "STAGE=2"));
#else
    int err_pipe[2] = {-1, -1};
    REQUIRE(pipe(err_pipe) == 0);
    std::fflush(nullptr);
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
      close(err_pipe[0]);
      dup2(err_pipe[1], STDERR_FILENO);
      close(err_pipe[1]);
      const int nowhere = open("/dev/null", O_WRONLY);
      if (nowhere >= 0) {
        dup2(nowhere, STDOUT_FILENO);
        close(nowhere);
      }
      if (command == "build") {
        _exit(mud::build(f.options()).has_value() ? 0 : 1);
      } else if (command == "run") {
        auto code = mud::run(f.options(), "", {}, f.root);
        _exit(code && *code == 7 ? 0 : 1);
      } else {
        auto code = mud::test(f.options(), {});
        _exit(code && *code == 0 ? 0 : 1);
      }
    }
    close(err_pipe[1]);

    // Wait until the child prints the Waiting status line (it is now blocked on .mud/lock).
    std::string child_err;
    char buf[256];
    while (!contains(child_err, "Waiting")) {
      pollfd pfd = {err_pipe[0], POLLIN, 0};
      REQUIRE(poll(&pfd, 1, 30000) == 1);
      const ssize_t n = read(err_pipe[0], buf, sizeof buf);
      REQUIRE(n > 0);
      child_err.append(buf, static_cast<std::size_t>(n));
    }

    // Update mud.toml while still holding the lock, then release it.
    f.manifest("[build]\ndefines = [\"STAGE=2\"]\n");
    lock->release();

    // Drain remaining stderr so the child never blocks on a full pipe.
    while (read(err_pipe[0], buf, sizeof buf) > 0) {
    }
    close(err_pipe[0]);

    int status = -1;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    REQUIRE(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    CHECK(contains(test::get(f.root / ".mud/gen/CMakeLists.txt"), "STAGE=2"));
#endif
  };

  SUBCASE("build") { check_waits("build"); }
  SUBCASE("run") { check_waits("run"); }
  SUBCASE("test") { check_waits("test"); }
}

// The stand-ins of these three are shell scripts.
#ifndef _WIN32
TEST_CASE("configure passes offline environment variables and puts mud's own arguments last") {
  Fixture f;
  const fs::path env_dump = f.temp.path / "env.txt";
  const fs::path recording_cmake = script(
      f.tools / "cmake-env",
      "if [ \"$1\" = --version ]; then echo 'cmake version 9.9.9'; exit 0; fi\n"
      "env > '" + env_dump.string() + "'\n"
      "for arg in \"$@\"; do printf '%s\\n' \"$arg\" >> '" + f.log.string() + "'; done\n"
      "echo -- >> '" + f.log.string() + "'\n"
      "mkdir -p \"$4\" && : > \"$4/build.ninja\"\n");
  ScopedEnv set_cmake("MUD_CMAKE", recording_cmake.string());
  f.manifest("[cmake]\noptions = { USER_OPT = \"val\" }\n");

  REQUIRE(mud::build(f.options()).has_value());
  const std::vector<Call> recorded = f.calls();
  REQUIRE(recorded.size() == 2); // and Ninja's
  const Call& args = recorded.front();
  const auto index_of = [&](const std::string& prefix) -> std::size_t {
    for (std::size_t i = 0; i < args.size(); ++i) {
      if (args[i].starts_with(prefix)) return i;
    }
    return args.size();
  };
  const std::size_t user_idx = index_of("-DUSER_OPT=");
  const std::size_t tc_idx = index_of("-DCMAKE_TOOLCHAIN_FILE=");
  const std::size_t hook_idx = index_of("-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=");
  const std::size_t fc_idx = index_of("-DFETCHCONTENT_FULLY_DISCONNECTED=ON");
  const std::size_t cpm_idx = index_of("-DCPM_USE_LOCAL_PACKAGES=ON");
  CHECK(user_idx < tc_idx);
  CHECK(user_idx < hook_idx);
  CHECK(tc_idx < args.size());
  CHECK(hook_idx < args.size());
  CHECK(fc_idx < args.size());
  CHECK(cpm_idx < args.size());

  const std::string env_text = test::get(env_dump);
  CHECK(contains(env_text, "HTTP_PROXY=http://mud-offline.invalid:99999"));
  CHECK(contains(env_text, "HTTPS_PROXY=http://mud-offline.invalid:99999"));
  CHECK(contains(env_text, "ALL_PROXY=http://mud-offline.invalid:99999"));
  CHECK(contains(env_text, "GIT_ALLOW_PROTOCOL=file"));
}

TEST_CASE("a failed configure forgets recorded prefixes and drops CMakeCache.txt on retry") {
  Fixture f;
  const fs::path saw_cache = f.temp.path / "saw-cache";
  const fs::path cache_cmake = script(
      f.tools / "cmake-cache",
      "if [ \"$1\" = --version ]; then echo 'cmake version 9.9.9'; exit 0; fi\n"
      "mkdir -p \"$4\"\n"
      "if [ -f \"$4/CMakeCache.txt\" ]; then echo yes > '" + saw_cache.string() + "'; fi\n"
      "echo 'STALE=1' > \"$4/CMakeCache.txt\"\n"
      "if [ -f '" + f.temp.path.string() + "/fail-configure' ]; then exit 1; fi\n"
      ": > \"$4/build.ninja\"\n");
  ScopedEnv set_cmake("MUD_CMAKE", cache_cmake.string());

  REQUIRE(mud::build(f.options()).has_value());
  CHECK_FALSE(fs::exists(saw_cache));

  // Trigger a configure that writes CMakeCache.txt and then fails.
  test::put(f.root / "src/extra.cpp", "int extra() { return 1; }\n");
  test::put(f.temp.path / "fail-configure", "");
  REQUIRE_FALSE(mud::build(f.options()).has_value());
  CHECK(fs::is_regular_file(f.build_dir() / "CMakeCache.txt"));
  // Both configured and prefixes for dev must have been forgotten.
  const std::string state_after_fail = test::get(f.root / ".mud/state.json");
  CHECK_FALSE(contains(state_after_fail, "\"configured\": {\n    \"dev\""));
  CHECK_FALSE(contains(state_after_fail, "\"prefixes\": {\n    \"dev\""));

  // Next build (even with no dependencies) must drop the stale CMakeCache.txt before configuring.
  fs::remove(saw_cache);
  fs::remove(f.temp.path / "fail-configure");
  fs::remove(f.root / "src/extra.cpp");
  REQUIRE(mud::build(f.options()).has_value());
  CHECK_FALSE(fs::exists(saw_cache));
}

TEST_CASE("changing MUD_CMAKE or MUD_NINJA changes the input hash and re-runs wrapped checks") {
  Fixture f;
  const auto read_hash = [&] {
    const std::string text = test::get(f.root / ".mud/state.json");
    const std::size_t key = text.find("\"hash\": \"");
    REQUIRE(key != std::string::npos);
    const std::size_t start = key + 9;
    const std::size_t end = text.find('"', start);
    REQUIRE(end != std::string::npos);
    return text.substr(start, end - start);
  };

  REQUIRE(mud::build(f.options()).has_value());
  f.calls();
  const std::string hash1 = read_hash();

  // Different CMake path, same version -> different hash and reconfigures.
  const fs::path cmake2 = f.tools / "cmake2";
  fs::copy_file(f.cmake, cmake2);
  fs::permissions(cmake2, fs::perms::owner_all);
  {
    ScopedEnv set_cmake("MUD_CMAKE", cmake2.string());
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls().size() == 2); // configure + build
    const std::string hash2 = read_hash();
    CHECK(hash2 != hash1);

    // Same CMake path, different version -> different hash.
    const std::string body = test::get(cmake2);
    const std::size_t pos = body.find("9.9.9");
    REQUIRE(pos != std::string::npos);
    test::put(cmake2, body.substr(0, pos) + "9.9.8" + body.substr(pos + 5));
    fs::permissions(cmake2, fs::perms::owner_all);
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls().size() == 2);
    CHECK(read_hash() != hash2);
  }

  // Different Ninja path -> different hash and reconfigures.
  const fs::path ninja2 = f.tools / "ninja2";
  fs::copy_file(f.ninja, ninja2);
  {
    ScopedEnv set_ninja("MUD_NINJA", ninja2.string());
    REQUIRE(mud::build(f.options()).has_value());
    CHECK(f.calls().size() == 2);
    CHECK(read_hash() != hash1);
  }
}
#endif


TEST_CASE("a program the configure did not find is named with what installs it") {
  using mud::MissingLookup;
  using mud::Os;
  // TDLib: find_program(GPERF_EXECUTABLE gperf), and a FATAL_ERROR that names gperf.
  const MissingLookup gperf{MissingLookup::Kind::program, "GPERF_EXECUTABLE", {"gperf"}, false, {}, true};
  CHECK(mud::missing_hint(gperf, Os::linux_os, "ID=ubuntu\n") ==
        "sudo apt install gperf; if this machine has it outside /usr/bin and "
        "/bin, add `variables-from-machine = [\"GPERF_EXECUTABLE\"]` under [cmake]");
  // Windows searches the user's PATH: only the install.
  CHECK(mud::missing_hint(gperf, Os::windows, "") ==
        "install gperf: choco install gperf, then open a new terminal");
  CHECK(mud::missing_hint(gperf, Os::macos, "").find("xcode-select --install") !=
        std::string::npos);
  CHECK(mud::missing_what(gperf) == "find_program of gperf, optional");
  // Cataclysm-DDA: an optional find_package(Gettext), then its own error.
  const MissingLookup gettext{MissingLookup::Kind::tool, "Gettext", {}, false, {}, true};
  CHECK(mud::missing_hint(gettext, Os::linux_os, "ID=ubuntu\n") ==
        "sudo apt install gettext; if this machine has it outside /usr/bin and /bin, add "
        "`from-machine = [\"Gettext\"]` under [cmake]");
  CHECK(mud::missing_what(gettext) == "find_package, optional");
  // An index package still comes first.
  MissingLookup indexed = gperf;
  indexed.package = "gperf";
  CHECK(mud::missing_hint(indexed, Os::linux_os, "") == "mud add gperf");
}

TEST_CASE("a tool and a library missing in one configure are said the same way") {
  using mud::MissingLookup;
  using mud::Os;
  const MissingLookup zlib{MissingLookup::Kind::find_package, "ZLIB", {}, false, "zlib", false};
  const MissingLookup gettext{MissingLookup::Kind::tool, "Gettext", {}, true, {}, false};
  const MissingLookup luajit{MissingLookup::Kind::program, "LUA", {"luajit"}, false, "luajit", false};
  CHECK(mud::missing_help(zlib) == "mud answered `ZLIB` \"not found\": mud add zlib");
  CHECK(mud::missing_help(gettext).starts_with("`Gettext` (find_package) found nothing: "));
  // A program the index has is mud's to give.
  CHECK(mud::missing_help(luajit) == "mud answered `LUA` \"not found\": mud add luajit");
  // The help repeats what the lookup's own line says to do.
  for (const MissingLookup& lookup : {zlib, gettext, luajit}) {
    CHECK(mud::missing_help(lookup).ends_with(mud::missing_hint(lookup)));
    CHECK(mud::missing_text(lookup).ends_with(mud::missing_hint(lookup)));
  }
  // The error for a required tool names its program, so its line is not shown again.
  const std::string error = "`app` needs `msgfmt`, which is not installed";
  CHECK(mud::names_missing(error, gettext, Os::linux_os));
  CHECK_FALSE(mud::names_missing(error, zlib, Os::linux_os));
  CHECK(mud::names_missing("`app` requires the CMake package `ZLIB`", zlib, Os::linux_os));
}

TEST_CASE("a failed command that ran macOS's bison 2.3 says how to use a newer one") {
  // thrift passes --file-prefix-map, which bison 2.3 does not take.
  const std::string output =
      "[1/9] Building C object a.o\nFAILED: [code=1] thrifty.cc\n"
      "cd /b && /usr/bin/bison \"--file-prefix-map=/b=''\" -d -o thrifty.cc thrifty.yy\n"
      "/usr/bin/bison: unrecognized option\n";
  const std::string help = mud::old_tool_help(output, mud::Os::macos);
  CHECK(help.find("bison 2.3") != std::string::npos);
  CHECK(help.find("brew install bison") != std::string::npos);
  CHECK(help.find("`from-machine = [\"BISON\"]`") != std::string::npos);
  CHECK(mud::old_tool_help(output, mud::Os::linux_os).empty());
  // Another command failed, or another bison ran.
  CHECK(mud::old_tool_help("[1/2] /usr/bin/bison -d a.yy\nFAILED: a.o\ncc -c a.c\n",
                           mud::Os::macos)
            .empty());
  CHECK(mud::old_tool_help("FAILED: a.cc\n/opt/homebrew/opt/bison/bin/bison -d a.yy\n",
                           mud::Os::macos)
            .empty());
}

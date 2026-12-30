#include "doctest/doctest.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../util/test_support.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Arch;
using mud::Os;
using mud::internal::ensure_tools_from;
using mud::internal::ToolArchive;
using test::names_in;
using test::ScopedEnv;

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// What a test that needed `result` shows when there is none.
template <class T> std::string why(const mud::Result<T>& result) {
  return result ? "" : result.error().message;
}

// The exit code of a process that installed the tools of the fixture; says on stderr what is wrong.
int installed_well(const mud::Result<mud::Tools>& tools) {
  if (tools && tools->cmake_version == "9.8.7" && fs::is_regular_file(tools->cmake) &&
      fs::is_regular_file(tools->ninja)) {
    return 0;
  }
  const std::string text = "process " + std::to_string(test::process_id()) + ": " +
                           (tools ? "CMake " + tools->cmake_version + " at " + tools->cmake.string() +
                                        ", Ninja at " + tools->ninja.string()
                                  : why(tools)) + "\n";
  std::fputs(text.c_str(), stderr);
  std::fflush(stderr);
  return 1;
}

} // namespace

namespace {

// A program's file name: with .exe on Windows.
std::string exe(const std::string& name) { return test::on_windows ? name + ".exe" : name; }

// A stand-in for a tool that prints one line, as `cmake --version` would, and exits with
// `code`: a script, or on Windows a copy of this binary (test::stand_in) at `file` with .exe.
fs::path fake_tool(const fs::path& file, const std::string& line, int code = 0) {
#ifdef _WIN32
  return test::stand_in(fs::path(file) += ".exe", "run_actions",
                        {"line=" + line, "exit=" + std::to_string(code)});
#else
  test::put(file, "#!/bin/sh\necho '" + line + "'\n" +
                      (code == 0 ? "" : "exit " + std::to_string(code) + "\n"));
  fs::permissions(file, fs::perms::owner_all);
  return file;
#endif
}

// `path` as a file:// URL. On Windows the path, which starts with a drive, gets a third '/'.
std::string file_url(const fs::path& path) {
  return std::string("file://") + (test::on_windows ? "/" : "") + path.generic_string();
}

// Packs everything in `folder` into `archive` and describes it as a file:// download.
ToolArchive pack(const std::string& tool, const std::string& version, const fs::path& folder,
                 const fs::path& archive, const std::string& executable) {
  fs::create_directories(archive.parent_path());
  mud::Command tar;
  tar.program = test::tar_program();
  tar.args = {"-czf", archive.string(), "-C", folder.string()};
  for (const std::string& name : names_in(folder)) {
    tar.args.push_back(name);
  }
  const auto packed = mud::capture(tar);
  REQUIRE_MESSAGE(packed.has_value(), why(packed));
  REQUIRE(packed->exit_code == 0);
  const auto sha256 = mud::sha256_file(archive);
  REQUIRE_MESSAGE(sha256.has_value(), why(sha256));
  return {tool, version, file_url(archive), *sha256, executable};
}

// Writes `entries` as the zip `archive`, the way Ninja is published on every platform, and
// describes it as a file:// download.
ToolArchive pack_zip(const std::string& tool, const std::string& version,
                     const std::vector<test::ZipEntry>& entries, const fs::path& archive,
                     const std::string& executable) {
  test::put(archive, test::make_zip(entries));
  const auto sha256 = mud::sha256_file(archive);
  REQUIRE_MESSAGE(sha256.has_value(), why(sha256));
  return {tool, version, file_url(archive), *sha256, executable};
}

// A private home folder, no overrides, and one archive for each tool, laid out like the real
// ones: CMake inside a top folder of a tarball, Ninja as a single file in a zip.
struct Fixture {
  test::TempDir temp;
  fs::path home = temp.path / "home";
  fs::path tools = home / "tools";
  ScopedEnv env_home{"MUD_HOME", home.string()};
  ScopedEnv env_cmake{"MUD_CMAKE", std::nullopt};
  ScopedEnv env_ninja{"MUD_NINJA", std::nullopt};
  // A member, so that it is undone when the constructor below stops at a failed REQUIRE.
  struct Quiet {
    mud::Verbosity before = mud::verbosity();
    Quiet() { mud::set_verbosity(mud::Verbosity::quiet); }
    ~Quiet() { mud::set_verbosity(before); }
  } quiet;
  ToolArchive cmake;
  ToolArchive ninja;

  Fixture() {
    fake_tool(temp.path / "cmake-content/cmake-9.8.7-test/bin/cmake", "cmake version 9.8.7");
    test::put(temp.path / "cmake-content/cmake-9.8.7-test/share/Modules/CMake.cmake", "# data");
    cmake = pack("cmake", "9.8.7", temp.path / "cmake-content",
                 temp.path / "served/cmake-9.8.7-test.tar.gz",
                 "cmake-9.8.7-test/bin/" + exe("cmake"));
    const fs::path ninja_program = fake_tool(temp.path / "ninja-content/ninja", "1.2.3");
    std::vector<test::ZipEntry> entries = {
        {exe("ninja"), test::get(ninja_program), 0100755}};
    if (test::on_windows) { // what the stand-in runs
      entries.push_back(
          {"ninja.child", test::get(fs::path(ninja_program).replace_extension(".child")), 0100644});
    }
    ninja = pack_zip("ninja", "1.2.3", entries, temp.path / "served/ninja-test.zip", exe("ninja"));
  }
};

const std::string zeros(64, '0');

// The files a managed tool unpacks to: the program, and on Windows what its stand-in runs.
std::vector<std::string> tool_files(const std::string& name) {
  if (test::on_windows) {
    return {".mud-files", name + ".child", name + ".exe"};
  }
  return {".mud-files", name};
}

} // namespace

TEST_CASE("the pinned archives cover every platform") {
  std::set<std::string> urls;
  for (const Os os : {Os::macos, Os::linux_os, Os::windows}) {
    for (const Arch arch : {Arch::arm64, Arch::x86_64}) {
      const ToolArchive cmake = mud::internal::cmake_archive(os, arch);
      const ToolArchive ninja = mud::internal::ninja_archive(os, arch);
      CAPTURE(cmake.url);
      CAPTURE(ninja.url);

      CHECK(cmake.tool == "cmake");
      CHECK(cmake.version.starts_with("4.5."));
      CHECK(cmake.url.starts_with("https://github.com/Kitware/CMake/releases/download/v" +
                                  cmake.version + "/cmake-" + cmake.version + "-"));
      CHECK(ninja.tool == "ninja");
      CHECK(ninja.url.starts_with("https://github.com/ninja-build/ninja/releases/download/v" +
                                  ninja.version + "/ninja-"));
      for (const ToolArchive& archive : {cmake, ninja}) {
        CHECK(archive.sha256.size() == 64);
        CHECK(archive.sha256.find_first_not_of("0123456789abcdef") == std::string::npos);
        // The executable carries .exe on Windows and only there.
        CHECK(archive.executable.ends_with(".exe") == (os == Os::windows));
        CHECK(fs::path(archive.executable).stem() == archive.tool);
        // Zip on Windows; CMake elsewhere is a tarball, which keeps its symbolic links.
        CHECK(archive.url.ends_with(".zip") == (os == Os::windows || archive.tool == "ninja"));
      }
      CHECK(contains(cmake.url, os == Os::macos ? "macos" : os == Os::linux_os ? "linux" : "windows"));
      CHECK(contains(ninja.url, os == Os::macos ? "mac" : os == Os::linux_os ? "linux" : "win"));
      if (os != Os::macos) {
        const bool arm = arch == Arch::arm64;
        CHECK((contains(cmake.url, "aarch64") || contains(cmake.url, "arm64")) == arm);
        CHECK((contains(ninja.url, "aarch64") || contains(ninja.url, "arm64")) == arm);
      }
      urls.insert(cmake.url);
      urls.insert(ninja.url);
    }
  }
  // macOS has one universal archive for both architectures; the rest differ.
  CHECK(mud::internal::cmake_archive(Os::macos, Arch::arm64).url ==
        mud::internal::cmake_archive(Os::macos, Arch::x86_64).url);
  CHECK(contains(mud::internal::cmake_archive(Os::macos, Arch::arm64).url, "universal"));
  CHECK(urls.size() == 10);
}

TEST_CASE("ensure_tools uses MUD_CMAKE and MUD_NINJA as they are") {
  Fixture fixture;
  const fs::path cmake = fake_tool(fixture.temp.path / "my/cmake", "cmake version 3.31.4-rc2");
  const fs::path ninja = fake_tool(fixture.temp.path / "my/n", "0.0");
  ScopedEnv set_cmake("MUD_CMAKE", cmake.string());
  ScopedEnv set_ninja("MUD_NINJA", ninja.string());

  const auto tools = mud::ensure_tools();
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->cmake == cmake);
  CHECK(tools->ninja == ninja);
  CHECK(tools->cmake_version == "3.31.4-rc2");
  CHECK_FALSE(fs::exists(fixture.home)); // nothing was downloaded
}

TEST_CASE("the archives for Linux run where glibc's loader is") {
  using mud::internal::downloads_run;
  test::TempDir root; // Alpine's: /lib64 does not exist
  CHECK_FALSE(downloads_run(Os::linux_os, Arch::x86_64, root.path));
  CHECK_FALSE(downloads_run(Os::linux_os, Arch::arm64, root.path));
  CHECK(downloads_run(Os::macos, Arch::arm64, root.path));
  CHECK(downloads_run(Os::windows, Arch::x86_64, root.path));
  test::put(root.path / "lib/ld-musl-x86_64.so.1", "");
  CHECK_FALSE(downloads_run(Os::linux_os, Arch::x86_64, root.path));
  test::put(root.path / "lib64/ld-linux-x86-64.so.2", "");
  CHECK(downloads_run(Os::linux_os, Arch::x86_64, root.path));
  CHECK_FALSE(downloads_run(Os::linux_os, Arch::arm64, root.path));
  test::put(root.path / "lib/ld-linux-aarch64.so.1", "");
  CHECK(downloads_run(Os::linux_os, Arch::arm64, root.path));
}

TEST_CASE("where the downloads cannot run, the tools are the ones on PATH" * test::unix_only) {
  Fixture fixture;
  const fs::path bin = fixture.temp.path / "bin";
  fs::create_directories(bin);
  ScopedEnv path("PATH", bin.string() + ":/usr/bin:/bin");

  fake_tool(bin / "cmake", "cmake version 4.1.2");
  fake_tool(bin / "samu", "1.9.0");
  fs::create_symlink("samu", bin / "ninja"); // as Alpine's samurai installs it
  const auto samurai = ensure_tools_from(fixture.cmake, fixture.ninja, false);
  REQUIRE_FALSE(samurai.has_value());
  CHECK(contains(samurai.error().message, "needs glibc, which this system does not have"));
  CHECK(contains(samurai.error().message, (bin / "ninja").string() + " is samurai"));
  CHECK_FALSE(samurai.error().help.empty());

  fs::remove(bin / "ninja");
  fake_tool(bin / "ninja", "1.12.1");
  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja, false);
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->cmake == bin / "cmake");
  CHECK(tools->ninja == bin / "ninja");
  CHECK(tools->cmake_version == "4.1.2"); // asked, not the archive's
  CHECK_FALSE(fs::exists(fixture.home)); // nothing was downloaded

  // The variables still come first.
  const fs::path given = fake_tool(fixture.temp.path / "given", "cmake version 3.31.0");
  ScopedEnv set_cmake("MUD_CMAKE", given.string());
  const auto named = ensure_tools_from(fixture.cmake, fixture.ninja, false);
  REQUIRE_MESSAGE(named.has_value(), why(named));
  CHECK(named->cmake == given);
}

TEST_CASE("a download that does not start is reported and not installed" * test::unix_only) {
  Fixture fixture;
  fs::remove_all(fixture.temp.path / "cmake-content");
  fake_tool(fixture.temp.path / "cmake-content/cmake-9.8.7-test/bin/cmake", "no", 3);
  const ToolArchive broken = pack("cmake", "9.8.7", fixture.temp.path / "cmake-content",
                                  fixture.temp.path / "served/broken.tar.gz",
                                  "cmake-9.8.7-test/bin/cmake");
  const auto tools = ensure_tools_from(broken, fixture.ninja);
  REQUIRE_FALSE(tools.has_value());
  CHECK(contains(tools.error().message, "does not run on this machine: exit code 3"));
  CHECK(contains(tools.error().help, "MUD_CMAKE"));
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"ninja-1.2.3"});
}

TEST_CASE("the window program of CMake's app stands for the command-line one beside it" *
          test::unix_only) {
  Fixture fixture;
  const fs::path contents = fixture.temp.path / "CMake.app/Contents";
  // Says that it was started: the real one opens a window for any arguments.
  const fs::path started = fixture.temp.path / "started";
  test::put(contents / "MacOS/CMake",
            "#!/bin/sh\necho \"$@\" >> '" + started.string() + "'\necho 'cmake version 4.0.0'\n");
  fs::permissions(contents / "MacOS/CMake", fs::perms::owner_all);
  fs::create_symlink(contents / "MacOS/CMake", fixture.temp.path / "link");
  ScopedEnv set_ninja("MUD_NINJA", fake_tool(fixture.temp.path / "ninja", "1.0").string());

  for (const fs::path& given : {contents / "MacOS/CMake", fixture.temp.path / "link"}) {
    CAPTURE(given);
    fs::remove_all(contents / "bin");
    ScopedEnv set_cmake("MUD_CMAKE", given.string());
    CHECK_FALSE(mud::ensure_tools().has_value());
    CHECK_FALSE(mud::tool_choices()->front().present);

    const fs::path cmake = fs::canonical(contents) / "bin/cmake";
    fake_tool(cmake, "cmake version 4.0.1");
    const auto tools = mud::ensure_tools();
    REQUIRE_MESSAGE(tools.has_value(), why(tools));
    CHECK(tools->cmake == cmake);
    CHECK(tools->cmake_version == "4.0.1");
    CHECK(mud::tool_choices()->front().path == cmake); // what `mud doctor` runs
  }
  CHECK_FALSE(fs::exists(started));
}

TEST_CASE("ensure_tools rejects an override that is not an executable file") {
  Fixture fixture;
  const fs::path good = fake_tool(fixture.temp.path / "good", "cmake version 4.0.0");
  test::put(fixture.temp.path / "plain-file", "not a program");
  const std::vector<fs::path> bad = {fixture.temp.path / "missing",
                                     fixture.temp.path / "plain-file", fixture.temp.path};

  for (const fs::path& path : bad) {
    CAPTURE(path);
    {
      ScopedEnv set_cmake("MUD_CMAKE", path.string());
      ScopedEnv set_ninja("MUD_NINJA", good.string());
      const auto tools = mud::ensure_tools();
      REQUIRE_FALSE(tools.has_value());
      // cli.md: a message starts lower-case, so the variable's name cannot come first.
      CHECK(tools.error().message.starts_with("environment variable MUD_CMAKE is set to " +
                                              path.string()));
      CHECK(contains(tools.error().message, "not an executable file"));
      CHECK(contains(tools.error().help, "MUD_CMAKE"));
    }
    ScopedEnv set_cmake("MUD_CMAKE", good.string());
    ScopedEnv set_ninja("MUD_NINJA", path.string());
    const auto tools = mud::ensure_tools();
    REQUIRE_FALSE(tools.has_value());
    CHECK(tools.error().message.starts_with("environment variable MUD_NINJA is set to " +
                                            path.string()));
    CHECK(contains(tools.error().help, "MUD_NINJA"));
  }
  CHECK_FALSE(fs::exists(fixture.home));
}

TEST_CASE("ensure_tools rejects a MUD_CMAKE that does not answer like CMake") {
  Fixture fixture;
  const fs::path ninja = fake_tool(fixture.temp.path / "ninja", "1.0");
  ScopedEnv set_ninja("MUD_NINJA", ninja.string());

  for (const auto& [line, code] : {std::pair{"hello", 0}, std::pair{"cmake version 4.5.1", 1}}) {
    const fs::path cmake = fake_tool(fixture.temp.path / "not-cmake", line, code);
    ScopedEnv set_cmake("MUD_CMAKE", cmake.string());
    const auto tools = mud::ensure_tools();
    REQUIRE_FALSE(tools.has_value());
    CHECK(contains(tools.error().message, "cannot read the version of " + cmake.string()));
  }
}

TEST_CASE("ensure_tools downloads, verifies and unpacks on first use only") {
  Fixture fixture;
  mud::set_verbosity(mud::Verbosity::normal);

  mud::Result<mud::Tools> tools;
  const std::string first = test::capture_fd(STDERR_FILENO, [&] {
    tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  });
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->cmake == fixture.tools / "cmake-9.8.7/cmake-9.8.7-test/bin" / exe("cmake"));
  CHECK(tools->ninja == fixture.tools / "ninja-1.2.3" / exe("ninja"));
  CHECK(tools->cmake_version == "9.8.7"); // the archive's
  CHECK(fs::is_regular_file(fixture.tools /
                            "cmake-9.8.7/cmake-9.8.7-test/share/Modules/CMake.cmake"));
  // Only the two tools: no archive and no temporary folder is left.
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
  CHECK(names_in(fixture.tools / "ninja-1.2.3") == tool_files("ninja"));
  mud::Command ninja;
  ninja.program = tools->ninja; // unpacked from the zip, and runs
  const auto ran = mud::capture(ninja);
  REQUIRE_MESSAGE(ran.has_value(), why(ran));
  CHECK(ran->out == "1.2.3\n");
  CHECK(contains(first, " Downloading cmake 9.8.7\n"));
  CHECK(contains(first, " Downloading ninja 1.2.3\n"));

  // The second time nothing is fetched: the archives are gone and it still works.
  fs::remove_all(fixture.temp.path / "served");
  mud::Result<mud::Tools> again;
  const std::string second = test::capture_fd(STDERR_FILENO, [&] {
    again = ensure_tools_from(fixture.cmake, fixture.ninja);
  });
  REQUIRE_MESSAGE(again.has_value(), why(again));
  CHECK(again->cmake == tools->cmake);
  CHECK(again->ninja == tools->ninja);
  CHECK(again->cmake_version == "9.8.7");
  CHECK(second.empty());
}

TEST_CASE("ensure_tools downloads only the tool that has no override") {
  Fixture fixture;

  SUBCASE("CMake given, Ninja downloaded") {
    const fs::path cmake = fake_tool(fixture.temp.path / "my-cmake", "cmake version 4.0.1");
    ScopedEnv set_cmake("MUD_CMAKE", cmake.string());
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_MESSAGE(tools.has_value(), why(tools));
    CHECK(tools->cmake == cmake);
    CHECK(tools->cmake_version == "4.0.1");
    CHECK(tools->ninja == fixture.tools / "ninja-1.2.3" / exe("ninja"));
    CHECK(names_in(fixture.tools) == std::vector<std::string>{"ninja-1.2.3"});
  }
  SUBCASE("Ninja given, CMake downloaded") {
    const fs::path ninja = fake_tool(fixture.temp.path / "my-ninja", "1.0");
    ScopedEnv set_ninja("MUD_NINJA", ninja.string());
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_MESSAGE(tools.has_value(), why(tools));
    CHECK(tools->ninja == ninja);
    CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7"});
  }
  SUBCASE("an empty variable counts as unset") {
    ScopedEnv set_cmake("MUD_CMAKE", "");
    ScopedEnv set_ninja("MUD_NINJA", "");
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_MESSAGE(tools.has_value(), why(tools));
    CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
  }
}

TEST_CASE("ensure_tools deletes a download whose hash does not match") {
  Fixture fixture;
  const std::string real_hash = fixture.cmake.sha256;
  fixture.cmake.sha256 = zeros;

  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_FALSE(tools.has_value());
  CHECK(contains(tools.error().message, "checksum mismatch for " + fixture.cmake.url));
  CHECK(contains(tools.error().message, "expected " + zeros));
  CHECK(contains(tools.error().message, "got " + real_hash));
  CHECK_FALSE(tools.error().help.empty());
  // Neither the archive nor anything unpacked from it; Ninja's, which was good, is there.
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"ninja-1.2.3"});

  // The same goes for the other way round.
  fs::remove_all(fixture.tools / "ninja-1.2.3");
  fixture.cmake.sha256 = real_hash;
  fixture.ninja.sha256 = zeros;
  const auto second = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_FALSE(second.has_value());
  CHECK(contains(second.error().message, "checksum mismatch for " + fixture.ninja.url));
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7"});
}

TEST_CASE("ensure_tools leaves nothing behind when a download or an archive is bad") {
  Fixture fixture;

  SUBCASE("the download fails") {
    fixture.cmake.url = file_url(fixture.temp.path / "served/absent.tar.gz");
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_FALSE(tools.has_value());
    CHECK(contains(tools.error().message, "cannot download " + fixture.cmake.url));
  }
  SUBCASE("the archive does not hold the executable") {
    fixture.cmake.executable = "cmake-9.8.7-test/bin/ccmake";
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_FALSE(tools.has_value());
    CHECK(contains(tools.error().message, "does not contain cmake-9.8.7-test/bin/ccmake"));
  }
  SUBCASE("the archive cannot be unpacked") {
    const fs::path damaged = fixture.temp.path / "served/damaged.tar.gz";
    test::put(damaged, "this is not a tarball");
    fixture.cmake.url = file_url(damaged);
    fixture.cmake.sha256 = mud::sha256_file(damaged).value();
    const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
    REQUIRE_FALSE(tools.has_value());
    CHECK(contains(tools.error().message, "cannot unpack"));
  }
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"ninja-1.2.3"});
}

#ifndef _WIN32 // Windows has no executable bit

TEST_CASE("ensure_tools rejects a managed tool that is not executable") {
  Fixture fixture;

  // The archive leaves it without its executable bit: nothing is installed.
  const ToolArchive good_ninja = fixture.ninja;
  fixture.ninja = pack_zip("ninja", "1.2.3", {{"ninja", "#!/bin/sh\necho '1.2.3'\n", 0100644}},
                           fixture.temp.path / "served/ninja-plain.zip", "ninja");
  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_FALSE(tools.has_value());
  CHECK(contains(tools.error().message, "does not contain ninja"));
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7"});

  // An installed copy that has lost it is a damaged install, not a tool to use: it is replaced.
  test::put(fixture.tools / "ninja-1.2.3/ninja", "#!/bin/sh\necho '1.2.3'\n");
  const auto replaced = ensure_tools_from(fixture.cmake, good_ninja);
  REQUIRE_MESSAGE(replaced.has_value(), why(replaced));
  CHECK(mud::find_program(replaced->ninja.string()).has_value());
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
}

#endif

TEST_CASE("ensure_tools replaces a damaged tool folder") {
  Fixture fixture;
  test::put(fixture.tools / "cmake-9.8.7/leftover", "half of something");

  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
  CHECK(names_in(fixture.tools / "cmake-9.8.7") == std::vector<std::string>{".mud-files", "cmake-9.8.7-test"});
}

TEST_CASE("ensure_tools replaces a tool whose program was cut short") {
  Fixture fixture;
  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  const std::string whole = test::get(tools->cmake);
  test::put(tools->cmake, whole.substr(0, whole.size() / 2));
  fs::permissions(tools->cmake, fs::perms::owner_all);

  const auto again = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_MESSAGE(again.has_value(), why(again));
  CHECK(again->cmake == tools->cmake);
  CHECK(test::get(again->cmake) == whole);
}

TEST_CASE("ensure_tools replaces what interrupted runs left") {
  Fixture fixture;
  test::put(fixture.tools / "cmake-9.8.7.tmp-99999999" / "cmake.tar.gz.part1", "half of a download");
  test::put(fixture.tools / ("cmake-9.8.7.tmp-" + std::to_string(test::process_id())) / "unpacked/junk",
            "from a process that died");

  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
  CHECK(names_in(fixture.tools / "cmake-9.8.7") == std::vector<std::string>{".mud-files", "cmake-9.8.7-test"});
}

#ifdef _WIN32
// Installs the tools args describes (tool, version, url, sha256 and executable, for CMake and
// then Ninja) in the home folder the test set, as a forked child would.
TEST_CHILD(install_tools) {
  const ToolArchive cmake{args.at(0), args.at(1), args.at(2), args.at(3), args.at(4)};
  const ToolArchive ninja{args.at(5), args.at(6), args.at(7), args.at(8), args.at(9)};
  return installed_well(ensure_tools_from(cmake, ninja));
}
#endif

TEST_CASE("processes that install the same tools at the same time all succeed") {
  Fixture fixture;

#ifdef _WIN32
  std::vector<std::string> archives;
  for (const ToolArchive* archive : {&fixture.cmake, &fixture.ninja}) {
    archives.insert(archives.end(), {archive->tool, archive->version, archive->url,
                                     archive->sha256, archive->executable});
  }
  std::vector<std::unique_ptr<test::Child>> children;
  for (int i = 0; i < 8; ++i) {
    children.push_back(std::make_unique<test::Child>("install_tools", archives));
    REQUIRE(children.back()->started());
  }
  for (const auto& child : children) {
    CHECK(child->wait());
  }
#else
  std::vector<pid_t> children;
  for (int i = 0; i < 8; ++i) {
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
      // Without running the test runner's own exit handlers.
      _exit(installed_well(ensure_tools_from(fixture.cmake, fixture.ninja)));
    }
    children.push_back(child);
  }
  for (const pid_t child : children) {
    int status = -1;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
  }
#endif

  // One intact copy of each, and every loser cleaned up after itself.
  CHECK(names_in(fixture.tools) == std::vector<std::string>{"cmake-9.8.7", "ninja-1.2.3"});
  CHECK(names_in(fixture.tools / "cmake-9.8.7") == std::vector<std::string>{".mud-files", "cmake-9.8.7-test"});
  const auto tools = ensure_tools_from(fixture.cmake, fixture.ninja);
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->cmake_version == "9.8.7");
}

#ifdef _WIN32

TEST_CASE("find_python takes python.exe or python3.exe from PATH in order, outside WindowsApps") {
  test::TempDir temp;
  const fs::path empty_dir = temp.path / "empty";
  const fs::path store_stub = temp.path / "Microsoft" / "WindowsApps";
  const fs::path dir_a = temp.path / "a";
  const fs::path dir_b = temp.path / "with space";
  fs::create_directories(empty_dir / "python.exe"); // a folder, not a program
  test::put(store_stub / "python.exe", "");
  test::put(store_stub / "python3.exe", "");
  test::put(dir_a / "python3.exe", "");
  test::put(dir_b / "python.exe", "");
  test::put(dir_b / "python3.exe", "");

  CHECK(mud::internal::find_python("").empty());
  CHECK(mud::internal::find_python(empty_dir.string() + ";" + store_stub.string()).empty());
  CHECK(mud::internal::find_python(store_stub.string() + "\\").empty());
  CHECK(mud::internal::find_python(";" + store_stub.string() + ";;" + empty_dir.string() + ";" +
                                   dir_a.string() + ";" + dir_b.string() + ";") ==
        dir_a / "python3.exe");
  // python.exe before python3.exe in one folder, and a quoted folder.
  CHECK(mud::internal::find_python(store_stub.string() + ";\"" + dir_b.string() + "\";" +
                                   dir_a.string()) == dir_b / "python.exe");
}

TEST_CASE("find_python asks the Python launcher when no interpreter is on PATH") {
  test::TempDir temp;
  const fs::path store_stub = temp.path / "WindowsApps";
  const fs::path installed = temp.path / "Python313" / "python.exe";
  test::put(store_stub / "python.exe", "");
  test::put(installed, "");
  const fs::path broken =
      test::stand_in(temp.path / "broken" / "py.exe", "run_actions", {"exit=103"});
  const fs::path gone = test::stand_in(temp.path / "gone" / "py.exe", "run_actions",
                                       {"line=" + (temp.path / "missing.exe").string()});
  const fs::path launcher =
      test::stand_in(temp.path / "launcher" / "py.exe", "run_actions",
                     {"line=" + installed.string()});

  CHECK(mud::internal::find_python(store_stub.string() + ";" + broken.parent_path().string() +
                                   ";" + gone.parent_path().string())
            .empty());
  CHECK(mud::internal::find_python(store_stub.string() + ";" + broken.parent_path().string() +
                                   ";" + gone.parent_path().string() + ";" +
                                   launcher.parent_path().string()) == installed);
  // An interpreter on PATH comes first, wherever the launcher is.
  const fs::path on_path = temp.path / "on-path" / "python.exe";
  test::put(on_path, "");
  CHECK(mud::internal::find_python(launcher.parent_path().string() + ";" +
                                   on_path.parent_path().string()) == on_path);
}

TEST_CASE("ensure_tools chooses python from the user's PATH on Windows") {
  Fixture fixture;
  const fs::path cmake = fake_tool(fixture.temp.path / "my/cmake", "cmake version 4.5.1");
  const fs::path ninja = fake_tool(fixture.temp.path / "my/ninja", "1.13.2");
  const fs::path python = fixture.temp.path / "py-bin" / "python.exe";
  test::put(python, "");
  const std::string orig_path = mud::get_env("PATH").value_or("");
  ScopedEnv set_path("PATH", python.parent_path().string() + ";" + orig_path);
  ScopedEnv set_cmake("MUD_CMAKE", cmake.string());
  ScopedEnv set_ninja("MUD_NINJA", ninja.string());
  const auto tools = mud::ensure_tools();
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->python == python);
}

#else

TEST_CASE("find_python searches only the given PATH in order") {
  test::TempDir temp;
  const fs::path empty_dir = temp.path / "empty";
  const fs::path bad_dir = temp.path / "bad";
  const fs::path dir_a = temp.path / "a";
  const fs::path dir_b = temp.path / "b";
  fs::create_directories(empty_dir);
  fs::create_directories(bad_dir);
  fs::create_directories(dir_a);
  fs::create_directories(dir_b);

  // Non-executable file and directory named python3 must both be skipped.
  test::put(bad_dir / "python3", "#!/bin/sh\n");
  fs::create_directories(empty_dir / "python3");

  const fs::path py_a = fake_tool(dir_a / "python3", "Python 3.11.0");
  const fs::path py_b = fake_tool(dir_b / "python3", "Python 3.12.0");

  CHECK(mud::internal::find_python("").empty());
  CHECK(mud::internal::find_python(empty_dir.string() + ":" + bad_dir.string()).empty());
  CHECK(mud::internal::find_python(":" + empty_dir.string() + "::" + bad_dir.string() + ":" +
                                   dir_a.string() + ":" + dir_b.string() + ":") == py_a);
  CHECK(mud::internal::find_python(dir_b.string() + ":" + dir_a.string()) == py_b);
}

TEST_CASE("ensure_tools chooses python3 from the build PATH, not the user's PATH") {
  Fixture fixture;
  const fs::path cmake = fake_tool(fixture.temp.path / "my/cmake", "cmake version 4.5.1");
  const fs::path ninja = fake_tool(fixture.temp.path / "my/ninja", "1.13.2");
  const fs::path decoy_dir = fixture.temp.path / "decoy-bin";
  const fs::path decoy_python = fake_tool(decoy_dir / "python3", "Python 3.99.0");

  const std::string orig_path = std::getenv("PATH") ? std::getenv("PATH") : "";
  ScopedEnv set_path("PATH", decoy_dir.string() + ":" + orig_path);
  ScopedEnv set_cmake("MUD_CMAKE", cmake.string());
  ScopedEnv set_ninja("MUD_NINJA", ninja.string());

  const auto tools = mud::ensure_tools();
  REQUIRE_MESSAGE(tools.has_value(), why(tools));
  CHECK(tools->python != decoy_python);
  if (!tools->python.empty()) {
    CHECK(tools->python.filename() == "python3");
    const fs::path parent = tools->python.parent_path();
    const bool in_build_path =
        parent == "/usr/bin" || parent == "/bin" || parent == "/usr/sbin" || parent == "/sbin";
    CHECK(in_build_path);
  }
  if (mud::internal::host_os() == Os::macos) {
    CHECK(tools->python == "/usr/bin/python3");
  }
}

#endif

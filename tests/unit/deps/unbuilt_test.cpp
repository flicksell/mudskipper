// How the libraries that mud does not build are asked for, and what is said when one is not there.
#include "deps/unbuilt.hpp"

#include <filesystem>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "helpers.hpp"
#include "../util/test_support.hpp"
#include "util/fs.hpp"

namespace {

using Strings = std::vector<std::string>;

mud::Unbuilt machine(std::string name) {
  mud::Unbuilt library;
  library.name = std::move(name);
  return library;
}

bool has(const std::string& text, std::string_view part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("unbuilt: the index says how a library is found") {
  mud::Index index;
  index.entries = {deps_test::index_entry("ffmpeg", "8.0"), deps_test::index_entry("openssl", "4.1.1", {"OpenSSL"}),
                   deps_test::index_entry("sdl3", "3.4", {"SDL"})};
  index.entries[0].settings.targets = {"ffmpeg::libavcodec", "ffmpeg::libavutil"};
  index.entries[1].settings.targets = {"OpenSSL::SSL"};
  const std::vector<mud::Installs> installs = {{"ffmpeg", "8.0", {"libavcodec", "libavutil", "libswscale"}, {}},
                                               {"openssl", "4.1.1", {"libcrypto", "libssl", "openssl"}, {}},
                                               {"sdl3", "3.4", {"sdl3"}, {}}};
  auto link = mud::plan_unbuilt(machine("openssl"), index, installs);
  REQUIRE(link.has_value());
  CHECK(link->finds == Strings{"OpenSSL", "openssl", "OPENSSL", "Openssl"});
  CHECK(link->modules == Strings{"openssl"});
  CHECK(link->known == Strings{"OpenSSL::SSL"});
  // As its own package is spelled, on a file system that tells them apart.
  link = mud::plan_unbuilt(machine("sdl3"), index, installs);
  REQUIRE(link.has_value());
  CHECK(link->finds == Strings{"SDL", "sdl3", "SDL3", "Sdl3"});
  // Targets that mud names after pkg-config modules.
  link = mud::plan_unbuilt(machine("ffmpeg"), index, installs);
  REQUIRE(link.has_value());
  CHECK(link->modules == Strings{"libavcodec", "libavutil"});

  // What mud.toml says takes the place of all that.
  mud::Unbuilt own = machine("openssl");
  own.pkg_config = {"libssl"};
  link = mud::plan_unbuilt(own, index, installs);
  REQUIRE(link.has_value());
  CHECK(link->finds.empty());
  CHECK(link->modules == Strings{"libssl"});

  link = mud::plan_unbuilt(machine("cuda"), index, installs);
  REQUIRE_FALSE(link.has_value());
  CHECK(link.error().exit_code == mud::exit_usage);
  CHECK(has(link.error().help, "`find = [\"...\"]`"));
}

TEST_CASE("unbuilt: a package of the build does not answer for one of the machine") {
  mud::ResolvedPackage package;
  package.name = "openssl";
  package.settings.find = {"OpenSSL"};
  mud::UnbuiltLink library{"ssl"};
  library.finds = {"openSSL"};
  const auto checked = mud::check_one_source({library}, {package});
  REQUIRE_FALSE(checked.has_value());
  CHECK(checked.error().exit_code == mud::exit_usage);
  CHECK(has(checked.error().message, "`ssl` is `openSSL` of this machine"));
  library.finds = {"Other"};
  CHECK(mud::check_one_source({library}, {package}).has_value());
}

TEST_CASE("unbuilt: whether mud could build it goes by the system") {
  mud::Index index;
  index.entries = {deps_test::index_entry("ffmpeg", "8.0")};
  index.entries[0].systems = {"linux", "macos"};
  CHECK(mud::version_to_build(index, "ffmpeg", "linux") == "8.0");
  CHECK(mud::version_to_build(index, "ffmpeg", "windows").empty());
  CHECK(mud::version_to_build(index, "fmod", "linux").empty());
}

TEST_CASE("unbuilt: what is said of one that is not there") {
  const std::string text = "openssl\nmissing\npackages OpenSSL openssl\nmodules openssl\n"
                           "said OpenSSL: it lacks a part\nsearched /nowhere-at-all\n";
  mud::Error error = mud::unbuilt_error(text, "4.1.1", mud::Os::linux_os, "ID=ubuntu\n");
  CHECK(error.message == "this machine has no `openssl`: CMake finds no package `OpenSSL`, "
                         "and pkg-config finds no module `openssl`; OpenSSL: it lacks a part");
  CHECK(error.help.starts_with("sudo apt install libssl-dev, or have mud build it"));
  CHECK(has(error.help, "`mud add openssl`"));
  CHECK(has(mud::unbuilt_error(text, "", mud::Os::macos, "").help, "brew install openssl"));
  CHECK_FALSE(has(mud::unbuilt_error(text, "", mud::Os::macos, "").help, "mud add"));
  // The packages of Fedora and openSUSE say which modules they hold.
  error = mud::unbuilt_error("g\nmissing\npackages \nmodules foo bar\nsearched \n", "", mud::Os::linux_os,
                             "ID=fedora\n");
  CHECK(error.help == "sudo dnf install 'pkgconfig(foo)' 'pkgconfig(bar)'");
  error = mud::unbuilt_error("s\nmissing\nlibrary foo\nsearched \n", "", mud::Os::linux_os, "");
  CHECK(error.message == "this machine has no `s`: there is no library `foo`");
}

TEST_CASE("unbuilt: targets that nothing names") {
  mud::Error error = mud::unbuilt_error("kit\ntargets\npackage Kit\nmade Kit::a|Kit::b\nsearched \n", "",
                                        mud::Os::linux_os, "");
  CHECK(has(error.message, "which targets of the CMake package `Kit` to link is not known"));
  CHECK(has(error.help, "it has `Kit::a` and `Kit::b`"));
  error = mud::unbuilt_error("kit\ntargets\npackage Kit\nmade \nsearched \n", "", mud::Os::linux_os, "");
  CHECK(has(error.message, "gives nothing to link"));
}

TEST_CASE("unbuilt: where the DLLs of a library of this machine are") {
  namespace fs = std::filesystem;
  test::TempDir temp;
  const auto file = [&](const char* name) {
    REQUIRE(mud::write_file(temp.path / name, ""));
    return (temp.path / name).generic_string();
  };
  using Origin = mud::FoundUnbuilt::Origin;
  const std::string ssl = file("OpenSSL/lib/VC/x64/MD/libssl.lib");
  const fs::path ssl_dll = file("OpenSSL/bin/libssl-3-x64.dll");
  const std::string python = file("Python/libs/python3.lib");
  const fs::path python_dll = file("Python/python3.DLL");
  const std::string alone = file("a/b/c/d/e/f/static.lib");
  const auto found = [&](Origin origin, std::string one) {
    return mud::FoundUnbuilt{"x", origin, "", "", {std::move(one)}};
  };
  CHECK(mud::machine_dlls({found(Origin::machine, ssl)}) == std::vector<fs::path>{ssl_dll});
  CHECK(mud::machine_dlls({found(Origin::machine, python), found(Origin::machine, python)}) ==
        std::vector<fs::path>{python_dll});
  CHECK(mud::machine_dlls({found(Origin::machine, alone)}).empty());
  CHECK(mud::machine_dlls({found(Origin::prebuilt, ssl), found(Origin::platform, ssl)}).empty());
}

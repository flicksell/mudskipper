// The hook inside real configures: one configure per test, against stand-in packages written
// into a temporary store. Rules: docs/contracts/interception.md.
#include "doctest/doctest.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "deps/plan.hpp"
#include "helpers.hpp"
#include "index/index.hpp"
#include "intercept/intercept.hpp"

namespace fs = std::filesystem;
using itest::config_package;
using itest::configure;
using itest::contains;
using itest::defines;
using itest::known;
using itest::printed;
using Answer = mud::Request::Answer;
using Kind = mud::Request::Kind;

namespace {

std::vector<std::string> targets(const mud::Request& request) { return request.targets; }

// The Alpha package of most tests: one interface target, version 1.2.0.
mud::KnownPackage alpha(const fs::path& store) {
  const fs::path prefix = store / "alpha";
  return known("alpha", prefix, "Alpha",
               config_package(prefix, "Alpha", "1.2.0", defines("Alpha::alpha")));
}

} // namespace

TEST_CASE("a known name is answered from its config file, without regard to case") {
  test::TempDir temp;
  mud::HookState state;
  state.known.push_back(alpha(temp.path / "store"));

  const itest::Run run = configure(temp.path, "store_config", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "alpha_FOUND=1"));
  CHECK(printed(run, "alpha_DIR=" + state.known[0].names[0].config_dir.generic_string()));
  CHECK(printed(run, "alpha_ROOT=" + state.known[0].prefix.generic_string()));
  CHECK(printed(run, "target=yes"));

  REQUIRE(run.requests.size() == 1);
  const mud::Request& request = run.requests[0];
  CHECK(request.kind == Kind::find_package);
  CHECK(request.name == "alpha");
  CHECK_FALSE(request.required);
  CHECK(request.quiet);
  CHECK(request.mode == "config");
  CHECK(request.version == "1.0");
  CHECK(request.url.empty());
  CHECK(request.answer == Answer::store);
  CHECK(request.found);
  CHECK(targets(request) == std::vector<std::string>{"Alpha::alpha"});
  CHECK(request.from == (itest::case_dir("store_config") / "CMakeLists.txt").generic_string());
}

TEST_CASE("a target whose namespace is one letter is no path on a drive of Windows") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "alpha";
  mud::HookState state;
  state.known.push_back(
      known("alpha", prefix, "Alpha",
            config_package(prefix, "Alpha", "1.2.0",
                           defines("B::b") + defines("Alpha::alpha") +
                               "set_property(TARGET Alpha::alpha PROPERTY INTERFACE_LINK_LIBRARIES "
                               "\"B::b;$<LINK_ONLY:B::b>\")\n")));

  const itest::Run run = configure(temp.path, "store_config", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "alpha_FOUND=1"));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].reason.empty());
}

TEST_CASE("a Find module is pointed at the store by <Name>_ROOT") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "beta";
  test::put(prefix / "include" / "beta.h", "");
  test::put(temp.path / "decoy" / "include" / "beta.h", "");
  mud::HookState state;
  state.known.push_back(known("beta", prefix, "Beta"));

  const itest::Run run = configure(temp.path, "store_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Beta_INCLUDE_DIR=" + (prefix / "include").generic_string()));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].required);
  CHECK(run.requests[0].mode == "default");
  CHECK(run.requests[0].found);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Beta::Beta"});
}

TEST_CASE("a file outside the store in a Find module's variables does not stop the answer") {
  // vcpkg's find_package looks some libraries up in its own folders before the lookup itself.
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "beta";
  const fs::path decoy = temp.path / "decoy" / "include";
  test::put(prefix / "include" / "beta.h", "");
  test::put(decoy / "beta.h", "");
  mud::HookState state;
  state.known.push_back(known("beta", prefix, "Beta"));
  for (const std::string set : {"-DBeta_INCLUDE_DIR:PATH=", "-DPRESET="}) { // cached, and plain
    const itest::Run run = configure(temp.path / set.substr(2, 4), "store_module", state,
                                     {set + decoy.generic_string()});
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(printed(run, "Beta_INCLUDE_DIR=" + (prefix / "include").generic_string()));
    REQUIRE(run.requests.size() == 1);
    CHECK(run.requests[0].answer == Answer::store);
  }
}

TEST_CASE("an open configure leaves a lookup that the project points at its own copy alone") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "beta";
  test::put(prefix / "include" / "beta.h", "");
  mud::HookState state;
  state.open = true;
  state.machine = {"*"};
  state.known.push_back(known("beta", prefix, "Beta"));
  const auto answer = [&](const std::string& folder, const std::string& preset) {
    const itest::Run run =
        configure(temp.path / folder, "store_module", state, {"-DPRESET=" + preset});
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    REQUIRE(run.requests.size() == 1);
    return run.requests[0].answer;
  };
  const std::string build = (temp.path / "own" / "build").generic_string();
  CHECK(answer("own", build + "/zlib;" + build + "/other") == Answer::machine);
  CHECK(answer("vcpkg", (temp.path / "vcpkg" / "build").generic_string() +
                            "/vcpkg_installed/x/include") == Answer::store);
  CHECK(answer("none", "") == Answer::store);
}

TEST_CASE("an entry's dependencies are loaded first, and nested lookups own their targets") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  mud::KnownPackage a = alpha(store);
  mud::KnownPackage delta =
      known("delta", store / "delta", "Delta",
            config_package(store / "delta", "Delta", "1.0",
                           "if(NOT TARGET Alpha::alpha)\n"
                           "  message(FATAL_ERROR \"Alpha::alpha is not loaded\")\n"
                           "endif()\n" +
                               defines("Delta::delta")));
  delta.built_against = {"Alpha"};
  mud::KnownPackage epsilon =
      known("epsilon", store / "epsilon", "Epsilon",
            config_package(store / "epsilon", "Epsilon", "1.0",
                           defines("Epsilon::epsilon", "include(CMakeFindDependencyMacro)\n"
                                                       "find_dependency(Alpha)\n")));
  mud::HookState state;
  state.known = {a, delta, epsilon};

  const itest::Run run = configure(temp.path, "store_closure", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Delta_FOUND=1"));

  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[0].name == "Epsilon");
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Epsilon::epsilon"});
  CHECK(run.requests[1].name == "Alpha");
  CHECK(contains(run.requests[1].from, "epsilon-config.cmake"));
  CHECK(targets(run.requests[1]) == std::vector<std::string>{"Alpha::alpha"});
  CHECK(run.requests[2].name == "Delta");
  CHECK(targets(run.requests[2]) == std::vector<std::string>{"Delta::delta"});
  // Loaded by the hook before Delta, in Delta's directory.
  CHECK(run.requests[3].name == "Alpha");
  CHECK(contains(run.requests[3].from, "mud-hook-"));
  CHECK(targets(run.requests[3]) == std::vector<std::string>{"Alpha::alpha"});
  for (const mud::Request& request : run.requests) {
    CHECK(request.answer == Answer::store);
    CHECK(request.found);
  }
}

TEST_CASE("a Module-only name skips the config file; find-variables are set first") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  mud::KnownPackage gamma =
      known("gamma", store / "gamma", "Gamma",
            config_package(store / "gamma", "Gamma", "1.0",
                           "message(FATAL_ERROR \"the broken config was read\")\n"));
  gamma.names[0].module_only = true;
  test::put(store / "gamma" / "include" / "gamma.h", "");
  mud::KnownPackage zeta =
      known("zeta", store / "zeta", "Zeta",
            config_package(store / "zeta", "Zeta", "1.0",
                           "if(NOT ZETA_FLAVOUR STREQUAL \"store\")\n"
                           "  message(FATAL_ERROR \"ZETA_FLAVOUR is not set\")\n"
                           "endif()\n"));
  zeta.find_variables = {{"ZETA_FLAVOUR", "store"}};
  mud::HookState state;
  state.known = {gamma, zeta};

  const itest::Run run = configure(temp.path, "store_module_only", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Gamma_INCLUDE_DIR=" + (store / "gamma" / "include").generic_string()));
  CHECK(printed(run, "Zeta_FOUND=1"));
  CHECK(printed(run, "Gamma again=TRUE"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].mode == "config");
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Gamma::Gamma"});
  CHECK(run.requests[1].answer == Answer::store);
  CHECK(run.requests[2].answer == Answer::store);
  CHECK(run.requests[2].found);
}

TEST_CASE("a version the store's copy does not satisfy is not found, never the machine's") {
  test::TempDir temp;
  mud::HookState state;
  state.known.push_back(alpha(temp.path / "store"));
  config_package(temp.path / "decoy", "Alpha", "9.0", defines("Alpha::alpha"));

  const itest::Run run = configure(temp.path, "store_rejected", state);
  INFO(run.output);
  CHECK(run.exit_code != 0);
  CHECK(printed(run, "first Alpha_FOUND=0"));
  CHECK(printed(run, "second Alpha_FOUND=1"));
  CHECK(printed(run, "control Alpha_FOUND=1"));
  CHECK_FALSE(contains(run.output, "R not reached"));

  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].answer == Answer::store_rejected);
  CHECK(run.requests[0].version == "9.0");
  CHECK_FALSE(run.requests[0].found);
  CHECK(run.requests[0].targets.empty());
  CHECK(run.requests[1].answer == Answer::store);
  CHECK(run.requests[1].found);
  // REQUIRED: the configure stops inside the lookup, which is logged as it stood.
  CHECK(run.requests[2].answer == Answer::store_rejected);
  CHECK(run.requests[2].required);
  CHECK_FALSE(run.requests[2].found);
}

TEST_CASE("allowlisted names go to CMake's own search") {
  test::TempDir temp;
  mud::HookState state;
  state.system_allowlist = {"SysLib", "SysMissing"};
  state.tool_allowlist = mud::tool_allowlist(false);
  state.tool_allowlist.push_back("HelperTool");

  const itest::Run run = configure(temp.path, "allowlists", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "SysLib_FOUND=TRUE"));
  CHECK(printed(run, "HelperTool_FOUND=TRUE"));
  CHECK(printed(run, "SysMissing_FOUND=0"));
  CHECK(printed(run, "syslib_FOUND=TRUE"));
  CHECK(printed(run, "Python3_FOUND=0"));

  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].answer == Answer::system);
  CHECK(run.requests[0].found);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"SysLib::SysLib"});
  CHECK(run.requests[1].answer == Answer::tool);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].answer == Answer::system);
  CHECK_FALSE(run.requests[2].found);
  CHECK(run.requests[3].answer == Answer::system);
  CHECK(run.requests[3].found);
  CHECK(run.requests[4].name == "Python3");
  CHECK(run.requests[4].answer == Answer::not_found);
}

TEST_CASE("a dependency gets a tool that makes extras only when it requires it") {
  test::TempDir temp;
  const fs::path tools = temp.path / "tools";
  for (const char* name : {"wget", "cvs"}) {
#ifdef _WIN32
    test::put(tools / (std::string(name) + ".exe"), "MZ");
#else
    test::put(tools / name, "#!/bin/sh\n");
    fs::permissions(tools / name, fs::perms::owner_all);
#endif
  }
  mud::HookState state;
  state.tool_allowlist = mud::tool_allowlist(false);
  state.tools_when_required = mud::tools_when_required();
  state.program_folders = tools.generic_string();
  const itest::Run run = configure(temp.path, "dependency_tools", state,
                                   {"-DMUD_CASE_TOOLS=" + tools.generic_string()});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  // Optional: not found though the program is there, and the library's own module does not run.
  CHECK(printed(run, "optional Wget_FOUND=0"));
  CHECK(printed(run, "optional Doxygen_FOUND=0"));
  CHECK_FALSE(contains(run.output, "own FindDoxygen ran"));
  // Required, by the lookup or by CMAKE_REQUIRE_FIND_PACKAGE_<Name>: from the program folders.
  CHECK(contains(run.output, "required Wget " + tools.generic_string() + "/wget"));
  CHECK(contains(run.output, "asked for CVS " + tools.generic_string() + "/cvs"));
  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].answer == Answer::not_found);
  CHECK(run.requests[1].answer == Answer::not_found);
  CHECK(run.requests[2].name == "Git"); // a tool of the build itself, optional or not
  CHECK(run.requests[2].answer == Answer::tool);
  CHECK(run.requests[3].answer == Answer::tool);
  CHECK(run.requests[3].found);
  CHECK(run.requests[4].required);
  CHECK(run.requests[4].found);
}

TEST_CASE("an unknown name is not found in every mode, with a copy within reach") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "cmake" / "FindGhostMod.cmake", "set(GhostMod_FOUND TRUE)\n");
  for (const char* name : {"Ghost", "Ghost2", "Ghost3", "GhostA", "GhostB"}) {
    config_package(decoy, name, "1.0", defines(std::string(name) + "::lib"));
  }

  const itest::Run run = configure(temp.path, "not_found", mud::HookState{});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  for (const char* name : {"Ghost", "Ghost2", "Ghost3", "GhostMod", "Ghost4"}) {
    CHECK(printed(run, std::string(name) + "_FOUND=0"));
  }
  CHECK(contains(run.output, "mud: package Ghost is not a dependency of this build"));
  const fs::path redirects = run.build / "CMakeFiles" / "pkgRedirects";
  CHECK(fs::exists(redirects / "GhostAConfig.cmake"));
  CHECK(fs::exists(redirects / "GhostBConfigVersion.cmake"));
  // The variables of the name looked up, whatever spelling found the file. (CMake's
  // file(WRITE) ends lines with \r\n on Windows.)
  std::string stub = test::get(redirects / "GhostAConfig.cmake");
  std::erase(stub, '\r');
  CHECK(contains(stub, "set(${CMAKE_FIND_PACKAGE_NAME}_FOUND FALSE)\n"));

  REQUIRE(run.requests.size() == 5);
  const std::vector<std::string> modes = {"default", "default", "config", "module", "config"};
  for (std::size_t i = 0; i < run.requests.size(); ++i) {
    CHECK(run.requests[i].answer == Answer::not_found);
    CHECK_FALSE(run.requests[i].found);
    CHECK(run.requests[i].mode == modes[i]);
  }
  CHECK_FALSE(run.requests[0].quiet);
  CHECK(run.requests[1].quiet);
  CHECK(run.requests[2].version == "1.0");
}

TEST_CASE("an unknown REQUIRED name stops the configure with mud's message") {
  test::TempDir temp;
  test::put(temp.path / "decoy" / "cmake" / "FindGhostMod.cmake", "set(GhostMod_FOUND TRUE)\n");
  const itest::Run run =
      configure(temp.path, "not_found", mud::HookState{}, {"-DMUD_CASE_REQUIRED=ON"});
  INFO(run.output);
  CHECK(run.exit_code != 0);
  CHECK(contains(run.output, "mud: package GhostMod is not a dependency of this build"));
  CHECK_FALSE(contains(run.output, "R not reached"));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].required);
  CHECK(run.requests[0].mode == "module");
  CHECK(run.requests[0].answer == Answer::not_found);
}

TEST_CASE("FetchContent by URL loads the entry globally, with short names and aliases") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  mud::KnownPackage base =
      known("base", store / "base", "Base",
            config_package(store / "base", "Base", "1.0", defines("Base::base")));
  mud::KnownPackage a = known(
      "alpha", store / "alpha", "Alpha",
      config_package(store / "alpha", "Alpha", "1.0",
                     "if(NOT TARGET Base::base)\n"
                     "  message(FATAL_ERROR \"Base::base is not loaded\")\n"
                     "endif()\n" +
                         defines("Alpha::alpha")));
  a.built_against = {"Base"};
  a.urls = {{"github.com/example/alpha"}};
  a.aliases = {{"alpha_static", "Alpha::alpha"}};
  mud::HookState state;
  state.known = {base, a};

  const itest::Run run = configure(temp.path, "fetch_store", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "alpha_lib_SOURCE_DIR=" + a.source_dir.generic_string()));
  CHECK(printed(run, "base_SOURCE_DIR=" + base.source_dir.generic_string()));
  for (const char* target : {"Alpha::alpha", "alpha", "alpha_static", "Base::base"}) {
    CHECK(printed(run, std::string("target ") + target));
  }

  REQUIRE(run.requests.size() == 3);
  const mud::Request& fetch = run.requests[0];
  CHECK(fetch.kind == Kind::fetch_content);
  CHECK(fetch.name == "alpha_lib");
  CHECK(fetch.url == "git@github.com:Example/Alpha.git");
  CHECK(fetch.required);
  CHECK(fetch.mode.empty());
  CHECK(fetch.answer == Answer::store);
  CHECK(fetch.found);
  CHECK(targets(fetch) == std::vector<std::string>{"Alpha::alpha"});
  CHECK(run.requests[1].kind == Kind::find_package);
  CHECK(run.requests[1].name == "Base");
  CHECK(targets(run.requests[1]) == std::vector<std::string>{"Base::base"});
  CHECK(run.requests[2].kind == Kind::fetch_content);
  CHECK(run.requests[2].name == "Base");
  CHECK(run.requests[2].url.empty());
  CHECK(run.requests[2].answer == Answer::store);
}

TEST_CASE("FetchContent of a URL that matches nothing stops, whatever its name") {
  test::TempDir temp;
  mud::HookState state;
  state.known.push_back(alpha(temp.path / "store"));
  state.known[0].urls = {{"github.com/example/alpha"}};

  const itest::Run run = configure(temp.path, "fetch_unknown", state);
  INFO(run.output);
  CHECK(run.exit_code != 0);
  CHECK(contains(run.output, "mud: FetchContent request alpha"));
  CHECK_FALSE(contains(run.output, "R not reached"));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].kind == Kind::fetch_content);
  CHECK(run.requests[0].url == "https://github.com/other/alpha-ng/archive/1.0.tar.gz");
  CHECK(run.requests[0].answer == Answer::not_found);
  CHECK(run.requests[0].required);
}

// The project's own configure: declarations the store does not answer stand in as populated
// until the end of the top-level directory, so that one configure logs all of them.
TEST_CASE("the project's declarations are all logged, with their sources, before it stops") {
  test::TempDir temp;
  mud::HookState state;
  state.project = true;
  state.known.push_back(alpha(temp.path / "store"));
  state.known[0].urls = {{"github.com/example/alpha"}};

  SUBCASE("an entry built for the same declaration answers it") {
    state.known[0].declared = mud::KnownPackage::Declared{"https://github.com/example/alpha", "v2", ""};
    const itest::Run run = configure(temp.path, "fetch_declared", state);
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(printed(run, "alpha_lib 1 " + state.known[0].source_dir.generic_string() + " " +
                           state.known[0].prefix.generic_string()));
    CHECK(contains(run.output, "-- R other 1 "));
    CHECK(contains(run.output, "mud: FetchContent declarations that are not built yet: other"));
    REQUIRE(run.requests.size() == 2);
    CHECK(run.requests[0].answer == Answer::store);
    CHECK(run.requests[0].package == "alpha");
    CHECK(run.requests[0].git);
    CHECK(run.requests[0].ref == "v2");
    CHECK(run.requests[1].name == "other");
    CHECK(run.requests[1].answer == Answer::not_found);
    CHECK_FALSE(run.requests[1].git);
    CHECK(run.requests[1].url == "https://example.com/other-1.0.tar.gz");
    CHECK(run.requests[1].hash ==
          "SHA256=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
    CHECK(run.requests[1].package.empty());
  }

  SUBCASE("an entry built for another GIT_TAG does not") {
    state.known[0].declared = mud::KnownPackage::Declared{"https://github.com/example/alpha", "v1", ""};
    const itest::Run run = configure(temp.path, "fetch_declared", state);
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "-- R other 1 "));
    CHECK(contains(run.output, "not built yet: alpha_lib, other"));
    REQUIRE(run.requests.size() == 2);
    CHECK(run.requests[0].answer == Answer::not_found);
    CHECK(run.requests[0].ref == "v2");
    CHECK(run.requests[0].from == (itest::case_dir("fetch_declared") / "CMakeLists.txt").generic_string());
  }

  SUBCASE("a mud.toml entry answers whatever was declared") {
    const itest::Run run = configure(temp.path, "fetch_declared", state);
    INFO(run.output);
    REQUIRE(run.requests.size() == 2);
    CHECK(run.requests[0].answer == Answer::store);
  }

  SUBCASE("in a dependency's configure the first unknown one stops it") {
    state.project = false;
    const itest::Run run = configure(temp.path, "fetch_declared", state);
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "mud: FetchContent request other"));
    CHECK_FALSE(contains(run.output, "-- R other"));
  }
}

TEST_CASE("a vendored request named on the command line never reaches the hook") {
  test::TempDir temp;
  const fs::path vendored = temp.path / "src" / "imgui";
  test::put(vendored / "CMakeLists.txt", "add_library(imgui INTERFACE)\n");

  const itest::Run run = configure(temp.path, "fetch_vendored", mud::HookState{},
                                   {"-DFETCHCONTENT_SOURCE_DIR_IMGUI=" + vendored.generic_string()});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "imgui_SOURCE_DIR=" + vendored.generic_string()));
  CHECK(run.requests.empty());
}

TEST_CASE("the hook normalises declared URLs as index.md's table does") {
  test::TempDir temp;
  mud::HookState state;
  const std::vector<std::pair<std::string, std::string>> packages = {
      {"fmt", "github.com/fmtlib/fmt"},      {"lib", "git.example.com/team/lib"},
      {"ogg", "gitlab.xiph.org/xiph/ogg"},   {"zlib", "zlib.net/zlib-1.3.2.tar.gz"},
      {"alpha", "file:/tmp/libs/alpha"},     {"drive", "file:/c:/libs/alpha"},
      {"gcrypt", "gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2"},
      {"gpgerror", "gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-1.62.tar.bz2"},
      {"xlib", "gitlab.freedesktop.org/xorg/lib"},
  };
  for (const auto& [name, url] : packages) {
    const fs::path prefix = temp.path / "store" / name;
    mud::KnownPackage package =
        known(name, prefix, name + "_cmake", config_package(prefix, name + "_cmake", "1.0", ""));
    package.urls = {{url}};
    state.known.push_back(package);
  }

  const itest::Run run = configure(temp.path, "fetch_urls", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  const auto source = [&](const std::string& name) {
    return (temp.path / "store" / "src" / name).generic_string();
  };
  const std::vector<std::pair<std::string, std::string>> table = {
      {"https://github.com/fmtlib/fmt", "fmt"},
      {"https://github.com/fmtlib/fmt.git", "fmt"},
      {"HTTPS://GitHub.com/FmtLib/FMT", "fmt"},
      {"git@github.com:fmtlib/fmt.git", "fmt"},
      {"ssh://git@github.com/fmtlib/fmt", "fmt"},
      {"https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz", "fmt"},
      {"https://github.com/fmtlib/fmt/releases/download/12.2.1/fmt-12.2.1.zip", "fmt"},
      {"https://git.example.com:8443/team/lib.git", "lib"},
      {"https://gitlab.xiph.org/xiph/ogg.git", "ogg"},
      {"https://zlib.net/zlib-1.3.2.tar.gz", "zlib"},
      {"file:///tmp/Libs/Alpha.git/", "alpha"},
      {"/tmp/Libs/Alpha", "alpha"},
      {"C:/Libs/Alpha", "drive"},
      {"https://gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2", "gcrypt"},
      {"https://gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-1.62.tar.bz2", "gpgerror"},
      {"https://gitlab.freedesktop.org/xorg/lib/libx11/-/archive/1.8/libx11-1.8.tar.gz", "xlib"},
  };
  for (const auto& [url, package] : table) {
    CHECK(printed(run, url + " -> " + source(package)));
  }
  REQUIRE(run.requests.size() == table.size());
  for (const mud::Request& request : run.requests) {
    CHECK(request.answer == Answer::store);
  }
}

TEST_CASE("the hook tells packages that share a URL apart by GIT_TAG, then by name") {
  test::TempDir temp;
  mud::HookState state;
  const std::vector<std::tuple<std::string, std::string, std::string, std::string>> packages = {
      {"c", "MsgC", "github.com/example/msg", "c-"},
      {"cxx", "MsgCxx", "github.com/example/msg", "cpp-"},
      {"alone", "Alone", "github.com/example/alone", ""},
  };
  for (const auto& [name, find, url, ref_prefix] : packages) {
    const fs::path prefix = temp.path / "store" / name;
    mud::KnownPackage package = known(name, prefix, find, config_package(prefix, find, "1.0", ""));
    package.urls = {{url, ref_prefix}};
    state.known.push_back(package);
  }
  const auto source = [&](const std::string& name) {
    return (temp.path / "store" / "src" / name).generic_string();
  };

  const itest::Run run = configure(temp.path, "fetch_shared", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "anything -> " + source("c")));
  CHECK(printed(run, "other -> " + source("cxx")));
  CHECK(printed(run, "MsgCxx -> " + source("cxx")));
  CHECK(printed(run, "Alone -> " + source("alone")));
  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[0].ref == "c-6.1.0");

  const itest::Run refused = configure(temp.path, "fetch_shared", state, {"-DREFUSE=ON"});
  INFO(refused.output);
  CHECK(refused.exit_code != 0);
  REQUIRE(refused.requests.size() == 5);
  CHECK(refused.requests[4].answer == Answer::not_found);
  CHECK(refused.requests[4].ref == "v2.0");
  CHECK(contains(refused.requests[4].reason, "packages share"));
}

TEST_CASE("a name spelled otherwise than the store's files finds the files as they are spelled") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  // Only MUConfig.cmake: a search for muConfig.cmake or mu-config.cmake finds nothing on a file
  // system that compares case.
  const fs::path mu_dir = store / "mu" / "lib" / "cmake" / "MU";
  test::put(mu_dir / "MUConfig.cmake", defines("MU::mu"));
  test::put(mu_dir / "MUConfigVersion.cmake", "set(PACKAGE_VERSION 8.0)\n"
                                              "set(PACKAGE_VERSION_COMPATIBLE TRUE)\n");
  test::put(store / "kappa" / "include" / "kappa.h", "");
  mud::KnownPackage kappa = known("kappa", store / "kappa", "Kappa");
  kappa.names[0].module_only = true;
  mud::HookState state;
  state.known = {known("mu", store / "mu", "MU", mu_dir), kappa};

  // A file system that ignores case finds the file under any spelling; CMake's debug log of the
  // file it found (indented by four spaces) names the spelling it asked for.
  const itest::Run run =
      configure(temp.path, "store_spelling", state, {"--debug-find-pkg=mu,Mu,MU"});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  const std::string found_at = "\n    " + mu_dir.generic_string() + "/";
  CHECK(contains(run.output, found_at + "MUConfig.cmake\n"));
  CHECK_FALSE(contains(run.output, found_at + "muConfig.cmake\n"));
  CHECK_FALSE(contains(run.output, found_at + "mu-config.cmake\n"));
  CHECK_FALSE(contains(run.output, found_at + "MuConfig.cmake\n"));
  // Looked up as Kappa, through FindKappa.cmake, and reported under the caller's spelling.
  CHECK(printed(run, "kappa_FOUND=TRUE"));
  CHECK(printed(run, "kappa_MODULE=" +
                         (itest::case_dir("store_spelling") / "cmake" / "FindKappa.cmake")
                             .generic_string()));
  CHECK(printed(run, "kappa_INCLUDE_DIR=" + (store / "kappa" / "include").generic_string()));
  CHECK(printed(run, "KAPPA_FOUND=TRUE"));
  REQUIRE(run.requests.size() == 4);
  for (const mud::Request& request : run.requests) {
    CHECK(request.answer == Answer::store);
    CHECK(request.found);
  }
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"MU::mu"});
}

TEST_CASE("a lookup answered from the store searches the entry and its dependencies only") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  const fs::path decoy = temp.path / "decoy";
  // What the machine has: every library and header the Find modules look for.
  for (const char* name : {"bzz", "escape", "omega", "alpha"}) {
    test::put(decoy / "include" / (std::string(name) + ".h"), "");
    test::put(decoy / "lib" / ("lib" + std::string(name) + ".a"), "");
  }
  config_package(decoy, "Sys", "1.0", "");
  // What the store has: a Bzz and an Escape that provide nothing, an Omega that needs Alpha.
  test::put(store / "bzz" / "share" / "doc" / "bzz.txt", "");
  test::put(store / "omega" / "include" / "omega.h", "");
  mud::KnownPackage a = alpha(store);
  test::put(store / "alpha" / "include" / "alpha.h", "");
  mud::KnownPackage omega = known("omega", store / "omega", "Omega");
  omega.built_against = {"Alpha"};
  mud::HookState state;
  state.known = {a, known("bzz", store / "bzz", "Bzz"), known("escape", store / "escape", "Escape"),
                 omega};
  state.system_allowlist = {"Sys"};

  const itest::Run run = configure(temp.path, "store_confined", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Bzz_FOUND=0"));
  CHECK(printed(run, "Bzz_LIBRARY=Bzz_LIBRARY-NOTFOUND"));
  CHECK(printed(run, "Escape_FOUND=0"));
  CHECK(printed(run, "Omega_FOUND=TRUE"));
  CHECK(printed(run, "Sys_DIR=" + (decoy / "lib" / "cmake" / "Sys").generic_string()));
  CHECK(printed(run, "CMAKE_FIND_ROOT_PATH="));

  // Omega's own Find module answers it, so Alpha is not loaded before: Omega's search reaches
  // Alpha's prefix all the same.
  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[0].name == "Bzz");
  CHECK(run.requests[0].answer == Answer::store_rejected);
  CHECK_FALSE(run.requests[0].found);
  CHECK(run.requests[0].reason == "the store's copy of bzz does not satisfy find_package(Bzz)");
  CHECK(run.requests[1].name == "Escape");
  CHECK(run.requests[1].answer == Answer::store_rejected);
  CHECK_FALSE(run.requests[1].found);
  CHECK(run.requests[1].reason ==
        "the store's copy of escape does not provide Escape: Escape::Escape uses " +
            (decoy / "lib" / "libescape.a").generic_string() + ", which is outside the store");
  CHECK(run.requests[2].name == "Omega");
  CHECK(run.requests[2].answer == Answer::store);
  CHECK(run.requests[2].found);
  CHECK(run.requests[3].name == "Sys");
  CHECK(run.requests[3].answer == Answer::system);
  CHECK(run.requests[3].found);

  // Asked again, with the rejected target still defined: refused without a search.
  fs::remove_all(run.build);
  const itest::Run required =
      configure(temp.path, "store_confined", state, {"-DMUD_CASE_REQUIRED=ON"});
  INFO(required.output);
  CHECK(required.exit_code != 0);
  CHECK(contains(required.output, "mud: the store's copy of escape does not provide Escape"));
  CHECK_FALSE(contains(required.output, "R not reached"));
  REQUIRE(required.requests.size() == 5);
  CHECK(required.requests[4].answer == Answer::store_rejected);
  CHECK(required.requests[4].required);
  CHECK(required.requests[4].reason == run.requests[1].reason);
}

TEST_CASE("a system allowlist name is compared without regard to case") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "win";
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "include" / "libudev.h", "");
  test::put(decoy / "lib" / "libudev.a", "");
  mud::HookState state;
  state.known.push_back(known(
      "win", prefix, "Win",
      config_package(prefix, "Win", "1.0",
                     "list(APPEND CMAKE_MODULE_PATH \"${CMAKE_CURRENT_LIST_DIR}\")\n"
                     "include(CMakeFindDependencyMacro)\n"
                     "find_dependency(UDev)\n" +
                         defines("Win::Win"))));
  test::put(prefix / "lib/cmake/Win/FindUDev.cmake",
            "find_path(UDEV_INCLUDE_DIR libudev.h)\n"
            "find_library(UDEV_LIBRARIES NAMES udev)\n"
            "include(FindPackageHandleStandardArgs)\n"
            "find_package_handle_standard_args(UDev DEFAULT_MSG UDEV_INCLUDE_DIR UDEV_LIBRARIES)\n"
            "if(UDev_FOUND AND NOT TARGET UDev::UDev)\n"
            "  add_library(UDev::UDev UNKNOWN IMPORTED)\n"
            "  set_target_properties(UDev::UDev PROPERTIES IMPORTED_LOCATION \"${UDEV_LIBRARIES}\")\n"
            "endif()\n");
  state.system_allowlist = {"udev", "SysLib"};

  const itest::Run run = configure(temp.path, "system_spelling", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  // Its own module, of the caller's spelling, searched the machine.
  CHECK(printed(run, "UDev::UDev=yes"));
  CHECK(printed(run, "SYSLIB_FOUND=TRUE"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].name == "Win");
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
  CHECK(run.requests[1].name == "UDev");
  CHECK(run.requests[1].answer == Answer::system);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].name == "SYSLIB");
  CHECK(run.requests[2].answer == Answer::system);
  CHECK(run.requests[2].found);
}

TEST_CASE("a name that could reach a file name or a command is refused") {
  test::TempDir temp;
  {
    const itest::Run run = configure(temp.path / "a", "unsafe_names", mud::HookState{},
                                     {"-DMUD_CASE=names"});
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "refusing find_package(Ghost) name \"../escaped\""));
    CHECK_FALSE(fs::exists(run.build / "CMakeFiles" / "escapedConfig.cmake"));
    CHECK_FALSE(contains(run.output, "R reached"));
  }
  {
    // A name from the manifest that would close a command in a generated file and start another.
    const fs::path pwned = temp.path / "pwned";
    mud::HookState state;
    state.known.push_back(alpha(temp.path / "store"));
    state.known[0].built_against = {"x)\nfile(WRITE \"" + pwned.generic_string() +
                                    "\" \"\")\nset(y"};
    const itest::Run run =
        configure(temp.path / "b", "unsafe_names", state, {"-DMUD_CASE=store"});
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "refusing CMake package name"));
    CHECK_FALSE(fs::exists(pwned));
  }
  {
    mud::HookState state;
    state.known.push_back(alpha(temp.path / "store"));
    state.known[0].urls = {{"github.com/example/alpha"}};
    state.known[0].aliases = {{"alpha static", "Alpha::alpha"}};
    const itest::Run run =
        configure(temp.path / "c", "unsafe_names", state, {"-DMUD_CASE=fetch"});
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "refusing alias \"alpha static\""));
  }
  {
    mud::HookState state;
    state.known.push_back(known("alpha", temp.path / "store" / "alpha", "Al pha"));
    const itest::Run run =
        configure(temp.path / "d", "unsafe_names", state, {"-DMUD_CASE=store"});
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, "refusing CMake package name \"Al pha\""));
  }
}

TEST_CASE("a dependency's targets get the MSVC runtime library it is built for") {
  test::TempDir temp;
  mud::HookState state;
  const auto runtime = [&](const std::string& folder, const std::vector<std::string>& args) {
    const itest::Run run = configure(temp.path / folder, "msvc_runtime", state, args);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    const bool same = printed(run, "top=MultiThreadedDebug") && printed(run, "below=MultiThreadedDebug");
    const bool own = printed(run, "top=MultiThreadedDLL") && printed(run, "below=MultiThreadedDLL");
    REQUIRE(same != own);
    return same;
  };
  const std::string asked = "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDebug";
  CHECK(runtime("asked", {asked}));
  CHECK_FALSE(runtime("other-systems", {}));
  state.project = true; // its choice is its own
  CHECK_FALSE(runtime("project", {asked}));
}

TEST_CASE("an unknown name the library ships its own Find module for goes to that module") {
  test::TempDir temp;
  test::put(temp.path / "decoy" / "cmake" / "FindOutside.cmake", "set(Outside_FOUND TRUE)\n");

  std::vector<std::string> args;
  SUBCASE("a module that says it found its package") { args = {"-DEXTENDS_FOUND=TRUE"}; }
  SUBCASE("a module that does not") {}
  const itest::Run run = configure(temp.path, "library_module", mud::HookState{}, args);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "module path=cmake/first;before;cmake/extra"));
  CHECK(printed(run, "extra module read"));
  CHECK(printed(run, "CMathX_FOUND=TRUE"));
  CHECK(printed(run, "OwnMissing_FOUND=FALSE"));
  CHECK(printed(run, "Outside_FOUND=0"));
  CHECK(printed(run, "cmathx_FOUND=0"));

  // Logged as the library's; to the rest of mud, the machine's answer or a refusal.
  const std::string log = test::get(temp.path / "hook" / "requests.jsonl");
  CHECK(contains(log, R"("name":"CMathX","required":true)"));
  CHECK(contains(log, R"("answer":"library","found":true,"targets":["CMathX::CMathX"])"));
  CHECK(contains(log, R"("answer":"library","found":false)"));
  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].answer == Answer::library);
  CHECK(run.requests[0].found);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"CMathX::CMathX"});
  CHECK(run.requests[1].answer == Answer::not_found);
  CHECK_FALSE(run.requests[1].found);
  CHECK(run.requests[2].answer == Answer::not_found);
  CHECK(run.requests[3].answer == Answer::not_found);
}

TEST_CASE("a Find module a store entry installed answers while that entry is loaded, confined") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "web";
  const fs::path dir = config_package(prefix, "Web", "1.0",
                                      defines("Web::web", "list(APPEND CMAKE_MODULE_PATH "
                                                          "\"${CMAKE_CURRENT_LIST_DIR}\")\n"
                                                          "find_package(Helper REQUIRED)\n"));
  // As drogon's FindUUID.cmake: it names places on the machine to search.
  test::put(dir / "FindHelper.cmake",
            "find_path(Helper_INCLUDE_DIR helper.h PATHS \"${DECOY}/include\")\n"
            "if(Helper_INCLUDE_DIR)\n"
            "  set(Helper_FOUND TRUE)\n"
            "endif()\n");
  test::put(prefix / "include" / "helper.h", "");
  test::put(temp.path / "decoy" / "include" / "helper.h", "");
  mud::HookState state;
  state.known.push_back(known("web", prefix, "Web"));

  const itest::Run run = configure(temp.path, "store_find_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Web_FOUND=1"));
  CHECK(printed(run, "Helper_INCLUDE_DIR=" + (prefix / "include").generic_string()));
  CHECK(printed(run, "Helper_FOUND=0"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].name == "Web");
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[1].name == "Helper");
  CHECK(run.requests[1].answer == Answer::library);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].name == "Helper");
  CHECK(run.requests[2].answer == Answer::not_found);
}

TEST_CASE("a config package nested in a store entry's loading is answered from its prefix") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "qt";
  const fs::path decoy = temp.path / "decoy";
  test::put(prefix / "include" / "QtZlib" / "zlib.h", "");
  // Qt6Core's config file defines the helpers its other packages need, then looks up what it
  // links: a Find module of its own, a config package beside it named in no place (as Qt's tool
  // packages), one whose target reaches outside the store, and one only the machine holds.
  const fs::path core = config_package(
      prefix, "Qt6Core", "6.0",
      "function(_qt_helper)\nendfunction()\n"
      "list(APPEND CMAKE_MODULE_PATH \"${CMAKE_CURRENT_LIST_DIR}/../Qt6\")\n"
      "find_package(WrapZLIB)\n"
      "find_package(Qt6Tools QUIET)\n"
      "find_package(Qt6Escape QUIET PATHS \"${CMAKE_CURRENT_LIST_DIR}/..\")\n"
      "find_package(Qt6Decoy QUIET PATHS \"" + (decoy / "lib/cmake").generic_string() +
          "\" NO_DEFAULT_PATH)\n" +
          defines("Qt6::Core"));
  test::put(prefix / "lib/cmake/Qt6/FindWrapZLIB.cmake",
            "find_package(Qt6BundledZLIB PATHS \"${CMAKE_CURRENT_LIST_DIR}/..\" NO_DEFAULT_PATH)\n"
            "if(TARGET Qt6::BundledZLIB)\n"
            "  set(WrapZLIB_FOUND TRUE)\n"
            "endif()\n");
  test::put(prefix / "lib/cmake/Qt6BundledZLIB/Qt6BundledZLIBConfig.cmake",
            "if(NOT COMMAND _qt_helper)\n"
            "  message(FATAL_ERROR \"Qt6BundledZLIB cannot be loaded alone\")\n"
            "endif()\n"
            "add_library(Qt6::BundledZLIB INTERFACE IMPORTED)\n"
            "set_target_properties(Qt6::BundledZLIB PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "
            "\"${CMAKE_CURRENT_LIST_DIR}/../../../include/QtZlib\")\n");
  test::put(prefix / "lib/cmake/Qt6Tools/Qt6ToolsConfig.cmake", defines("Qt6::Tools"));
  test::put(decoy / "include" / "escape.h", "");
  test::put(prefix / "lib/cmake/Qt6Escape/Qt6EscapeConfig.cmake",
            "add_library(Qt6::Escape INTERFACE IMPORTED)\n"
            "set_target_properties(Qt6::Escape PROPERTIES INTERFACE_INCLUDE_DIRECTORIES \"" +
                (decoy / "include").generic_string() + "\")\n");
  config_package(decoy, "Qt6Decoy", "1.0", "set(Qt6Decoy_WHERE decoy)\n");
  mud::HookState state;
  state.known.push_back(known("qt", prefix, "Qt6Core", core));

  const itest::Run run = configure(temp.path, "store_nested_config", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Qt6Core_FOUND=1"));
  CHECK(printed(run, "WrapZLIB_FOUND=TRUE"));
  CHECK(printed(run, "Qt6BundledZLIB_FOUND=1"));
  CHECK(printed(run, "bundled=yes"));
  CHECK(printed(run, "Qt6Tools_FOUND=1"));
  CHECK(printed(run, "Qt6Escape_FOUND=0"));
  CHECK(printed(run, "Qt6Decoy_FOUND=0 "));
  CHECK(printed(run, "top Qt6BundledZLIB_FOUND=0"));

  REQUIRE(run.requests.size() == 7);
  const std::vector<std::tuple<std::string, Answer, bool>> expected = {
      {"Qt6Core", Answer::store, true},          {"WrapZLIB", Answer::library, true},
      {"Qt6BundledZLIB", Answer::library, true}, {"Qt6Tools", Answer::library, true},
      {"Qt6Escape", Answer::not_found, false},   {"Qt6Decoy", Answer::not_found, false},
      {"Qt6BundledZLIB", Answer::not_found, false}};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    CAPTURE(i);
    CHECK(run.requests[i].name == std::get<0>(expected[i]));
    CHECK(run.requests[i].answer == std::get<1>(expected[i]));
    CHECK(run.requests[i].found == std::get<2>(expected[i]));
  }
  CHECK(targets(run.requests[2]) == std::vector<std::string>{"Qt6::BundledZLIB"});
  // Looked up as the library's, confined to the store; a target outside it is refused.
  CHECK_FALSE(contains(run.output, "Qt6BundledZLIB cannot be loaded alone"));
  CHECK(contains(run.requests[4].reason, "the store's copy of qt does not provide Qt6Escape"));
  CHECK(contains(run.requests[4].reason, "outside the store"));

  // Configured again, with what the first configure left in the cache: the same answers.
  const itest::Run again = configure(temp.path, "store_nested_config", state);
  INFO(again.output);
  REQUIRE(again.exit_code == 0);
  REQUIRE(again.requests.size() == run.requests.size());
  for (std::size_t i = 0; i < again.requests.size(); ++i) {
    CAPTURE(i);
    CHECK(again.requests[i].answer == run.requests[i].answer);
    CHECK(again.requests[i].found == run.requests[i].found);
  }
}

// As SFML's FindVorbis, which defines Ogg::ogg, and FindHarfBuzz, whose HarfBuzz::HarfBuzz the
// installed config file does not define: the library's own module answers, and the entry's
// dependencies are not loaded before it.
TEST_CASE("the library's own Find module answers for an entry with dependencies, loaded after") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  const mud::KnownPackage ogg =
      known("ogg", store / "ogg", "Ogg",
            config_package(store / "ogg", "Ogg", "1.0", defines("Ogg::ogg")));
  mud::KnownPackage vorbis =
      known("vorbis", store / "vorbis", "Vorbis",
            config_package(store / "vorbis", "Vorbis", "1.0", defines("Vorbis::vorbis")));
  vorbis.built_against = {"Ogg"};
  const mud::KnownPackage shaper =
      known("shaper", store / "shaper", "Shaper",
            config_package(store / "shaper", "Shaper", "1.0", defines("shaper::shaper")));
  mud::HookState state;
  state.known = {ogg, vorbis, shaper};

  const itest::Run run = configure(temp.path, "store_own_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Vorbis=TRUE module=TRUE"));
  CHECK(printed(run, "Shaper=TRUE module=TRUE"));
  CHECK(printed(run, "Ogg=1"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].name == "Vorbis");
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Ogg::ogg", "Vorbis::vorbis"});
  CHECK(run.requests[1].name == "Shaper");
  CHECK(run.requests[1].answer == Answer::store);
  CHECK(targets(run.requests[1]) == std::vector<std::string>{"Shaper::Shaper"});
  CHECK(run.requests[2].name == "Ogg");
  CHECK(run.requests[2].answer == Answer::store);
  CHECK(run.requests[2].found);
}

TEST_CASE("a Find module of the library's that sets no <Name>_FOUND found the package") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  test::put(temp.path / "decoy" / "include" / "barb.h", "");
  mud::HookState state;
  for (const char* name : {"Quill", "Vane", "Barb"}) {
    fs::create_directories(store / name);
    state.known.push_back(known(itest::lower(name), store / name, name));
  }

  const itest::Run run = configure(temp.path, "store_silent_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  // REQUIRED and not stopped, run once, and nothing set that the module did not set.
  CHECK(printed(run, "Quill=[] ran 1"));
  CHECK(printed(run, "Quill is as the module left it"));
  CHECK(printed(run, "Plume=[] ran 1"));
  CHECK(printed(run, "Vane=[0]"));
  CHECK(printed(run, "Barb=[0]"));
  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Quill::quill"});
  CHECK(run.requests[1].answer == Answer::library);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].answer == Answer::store_rejected);
  CHECK_FALSE(run.requests[2].found);
  CHECK(run.requests[3].answer == Answer::store_rejected);
  CHECK(contains(run.requests[3].reason, "which is outside the store"));
}

TEST_CASE("the linker looks in the lib folders of the store before the machine's") {
  test::TempDir temp;
  const fs::path plain = temp.path / "store" / "plain";
  const fs::path spaced = temp.path / "a store" / "spaced";
  fs::create_directories(plain / "lib");
  fs::create_directories(spaced / "lib64");
  fs::create_directories(temp.path / "store" / "headers" / "include");
  mud::HookState state;
  state.known = {known("plain", plain, "Plain"), known("spaced", spaced, "Spaced"),
                 known("headers", temp.path / "store" / "headers", "Headers")};
  const std::string first = "-L" + (plain / "lib").generic_string();
  const std::string second = (spaced / "lib64").generic_string();
  const std::string options = first + ";-L" + second;
  const std::string flags = " " + first + " -L\"" + second + "\"";
  {
    const itest::Run run = configure(temp.path / "isolated", "link_folders", state);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    // Windows' linker searches no folder of the machine's by itself.
    CHECK(printed(run, "options=" + (test::on_windows ? "" : options)));
    CHECK(printed(run, "flags=" + (test::on_windows ? "" : flags)));
  }
  state.open = true; // mud-targets.cmake has the flags of an open build
  const itest::Run run = configure(temp.path / "open", "link_folders", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "options="));
  CHECK(printed(run, "flags="));
}

// Candle's package names wax and wick, which it was built against, without saying where they are.
TEST_CASE("a store package's libraries without a folder are the store's files") {
  test::TempDir temp;
  const fs::path candle = temp.path / "a store" / "candle";
  const fs::path wax = temp.path / "a store" / "wax";
  const fs::path wick = temp.path / "a store" / "wick";
  const auto library = [](const fs::path& prefix, const std::string& name) {
    return prefix / "lib" / (test::on_windows ? name + ".lib" : "lib" + name + ".a");
  };
  const std::string wax_file = library(wax, "wax").generic_string();
  const std::string wick_file = library(wick, "wick").generic_string();
  test::put(wax_file, "");
  test::put(wick_file, "");
  mud::HookState state;
  state.project = true;
  state.known = {
      known("wax", wax, "Wax", config_package(wax, "Wax", "1.0", defines("Wax::melted"))),
      known("wick", wick, "Wick", config_package(wick, "Wick", "1.0", defines("Wick::wick"))),
      known("candle", candle, "Candle",
            config_package(candle, "Candle", "1.0",
                           defines("Candle::candle") +
                               "set_property(TARGET Candle::candle PROPERTY INTERFACE_LINK_LIBRARIES\n"
                               "  wax m -lwax \"-lm -lwax -pthread -lwick\" \"$<LINK_ONLY:-lwax>\"\n"
                               "  \"$<$<CONFIG:Debug>:wax>\" \"$<$<CONFIG:Release>:wax;m>\" wick)\n"
                               "set(CANDLE_LIBRARIES debug wax optimized -lwax)\n"))};
  state.known[2].built_against = {"Wax", "Wick"};
  for (const bool open : {false, true}) {
    state.open = open;
    const itest::Run run = configure(temp.path / (open ? "open" : "isolated"), "named_files", state);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    const std::vector<std::string> expected = {
        "link=" + wax_file, "link=m", "link=" + wax_file, "link=-lm", "link=" + wax_file,
        "link=-pthread \"" + wick_file + "\"", "link=$<LINK_ONLY:" + wax_file + ">",
        "link=$<$<CONFIG:Debug>:" + wax_file + ">", "link=$<$<CONFIG:Release>:" + wax_file,
        "link=m>",
        // The short name of a target of the store: the project's own link of it stays as it is.
        open ? "link=Wick::wick" : "link=wick",
        "libraries=debug;" + wax_file + ";optimized;" + wax_file};
    std::vector<std::string> printed_lines = itest::results(run.output);
    if (!open) {
      REQUIRE(!printed_lines.empty());
      CHECK(printed_lines.back() == "wick is a target");
      printed_lines.pop_back();
    }
    CHECK(printed_lines == expected);
  }
}

// On Windows zstd installs zstd_static.lib, SDL2 SDL2-static.lib, and hiredis built for the dev
// profile hiredisd.lib. A Find module that looks for zstd, SDL2 and hiredis finds them there.
TEST_CASE("a search confined to the store finds a static library by its name on other systems") {
  std::string mark; // before "static"
  SUBCASE("zstd") { mark = "_"; }
  SUBCASE("SDL2") { mark = "-"; }
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "squash";
  const fs::path library =
      prefix / "lib" / (test::on_windows ? "squash" + mark + "static.lib" : std::string("libsquash.a"));
  const fs::path extra =
      prefix / "lib" / (test::on_windows ? "squashextrad.lib" : "libsquashextra.a");
  test::put(library, "");
  test::put(extra, "");
  mud::HookState state;
  state.known.push_back(known("squash", prefix, "Squash"));

  const itest::Run run = configure(temp.path, "store_static_name", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "SQUASH_LIBRARY=" + library.generic_string()));
  CHECK(printed(run, "SQUASH_EXTRA_LIBRARY=" + extra.generic_string()));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
  // Only inside the lookup: the project's own searches keep CMake's names.
  const std::size_t before = run.output.find("R before=");
  const std::size_t after = run.output.find("R after=");
  REQUIRE(before != std::string::npos);
  REQUIRE(after != std::string::npos);
  const auto line = [&](std::size_t at, std::size_t skip) {
    return run.output.substr(at + skip, run.output.find('\n', at) - at - skip);
  };
  CHECK(line(before, 9) == line(after, 8));
}

// CMake's own FindBoost stops with an error under CMP0167, which the hook's policies set; under
// them CMake skips it and reads Boost's config file.
TEST_CASE("a package whose CMake module a policy removes is answered from its config file") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "boost";
  mud::HookState state;
  state.known.push_back(known("boost", prefix, "Boost",
                              config_package(prefix, "Boost", "1.93.0",
                                             "set(Boost_atomic_FOUND TRUE)\n" +
                                                 defines("Boost::atomic"))));

  const itest::Run run = configure(temp.path, "store_removed_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Boost_FOUND=1 atomic=TRUE"));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
}

TEST_CASE("a name that means a mud package is refused even when the library ships a module") {
  test::TempDir temp;
  mud::HookState state;
  state.package_names = {"brotli", "zstd"};

  const itest::Run run = configure(temp.path, "package_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Brotli_FOUND=0"));
  CHECK(printed(run, "BROTLI_LIBRARY="));
  CHECK(printed(run, "LibM_FOUND=TRUE"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].name == "Brotli");
  CHECK(run.requests[0].answer == Answer::not_found);
  CHECK_FALSE(run.requests[0].found);
  CHECK(run.requests[1].name == "LibM");
  CHECK(run.requests[1].answer == Answer::library);
  CHECK(run.requests[1].found);
}

// Windows: a Linux platform root, with `.so` names that find_library does not look for there.
TEST_CASE("a find command that finds what is not the platform's under a platform root fails" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path usr = temp.path / "usr";
  for (const char* name : {"libm.so.6", "libX11.so", "libbrotlidec.so.1"}) {
    test::put(usr / "lib" / name, "elf");
  }
  fs::create_symlink("libm.so.6", usr / "lib" / "libm.so");
  fs::create_symlink("libbrotlidec.so.1", usr / "lib" / "libbrotlidec.so");
  fs::create_symlink("libbrotlidec.so.1", usr / "lib" / "libGL.so"); // the platform's name only
  test::put(temp.path / "other" / "libother.so", "elf");
  for (const char* header :
       {"X11/Xlib.h", "brotli/decode.h", "zlib.h", "x86_64-linux-gnu/bits/types.h"}) {
    test::put(usr / "include" / header, "/* */");
  }
  mud::HookState state;
  state.platform_roots = {usr};
  state.platform_libraries = {"m", "X11", "GL"};
  state.platform_headers = {"X11", "bits", "stdio.h"};

  const itest::Run run = configure(temp.path, "platform_finds", state,
                                   {"-DROOT=" + usr.string(),
                                    "-DOTHER=" + (temp.path / "other").string()});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  for (const char* var : {"PRESET_m", "M_LIB", "X11_LIB", "OTHER_LIB", "X11_DIR", "BITS_DIR"}) {
    CHECK(printed(run, std::string(var) + "=found"));
  }
  for (const char* var :
       {"PRESET_brotlidec", "BROTLI_LIB", "GL_LIB", "NOCACHE_LIB", "BROTLI_DIR", "ZLIB_H"}) {
    CHECK(printed(run, std::string(var) + "=not found"));
  }
  CHECK(printed(run, "doc=with; a semicolon"));
  CHECK(contains(run.output, "mud: BROTLI_LIB is not found"));

  // Without platform roots, as on macOS, the commands are CMake's own.
  test::TempDir open;
  const itest::Run unrestricted = configure(open.path, "platform_finds", mud::HookState{},
                                            {"-DROOT=" + usr.string(),
                                             "-DOTHER=" + (temp.path / "other").string()});
  INFO(unrestricted.output);
  REQUIRE(unrestricted.exit_code == 0);
  CHECK(printed(unrestricted, "BROTLI_LIB=found"));
  CHECK(printed(unrestricted, "ZLIB_H=found"));
}

// Windows: as above.
TEST_CASE("a dependency's own finds of a platform's library that end not found are recorded" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path usr = temp.path / "usr";
  test::put(usr / "lib" / "libxcb-later.so", "elf");
  test::put(temp.path / "other" / "module.cmake",
            "find_library(XPM_LIB NAMES Xpm PATHS \"${ROOT}/lib\" NO_DEFAULT_PATH)\n");
  mud::HookState state;
  state.platform_roots = {usr};
  state.platform_libraries = {"xcb-later"};
  const std::vector<std::string> folders = {"-DROOT=" + usr.string(),
                                            "-DOTHER=" + (temp.path / "other").string()};

  const itest::Run run = configure(temp.path, "platform_lacks", state, folders);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  const auto missing = mud::read_missing_finds(temp.path / "hook");
  REQUIRE(missing.size() == 2); // the caller looks at the cache for what was found later
  CHECK(missing[0].kind == "library");
  CHECK(missing[0].variable == "XCB_CURSOR_LIB");
  CHECK(missing[0].names == std::vector<std::string>{"cursor", "xcb-cursor"});
  CHECK(missing[1].variable == "LATER_LIB");

  // Elsewhere the platform is an SDK: nothing is recorded.
  test::TempDir sdk;
  const itest::Run without = configure(sdk.path, "platform_lacks", mud::HookState{}, folders);
  REQUIRE(without.exit_code == 0);
  CHECK(mud::read_missing_finds(sdk.path / "hook").empty());
}

TEST_CASE("an unknown name the library's own trees hold a config file for is searched there only") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  config_package(decoy, "Both", "1.0", "set(Both_WHERE decoy)\n");
  config_package(decoy, "Outside", "1.0", "set(Outside_WHERE decoy)\n");
  config_package(decoy, "Ghost", "1.0", "set(Ghost_WHERE decoy)\n");
  config_package(decoy, "OutDir", "1.0", "set(OutDir_WHERE decoy)\n");
  config_package(decoy, "OwnOld", "2.0", "set(OwnOld_WHERE decoy)\n");
  config_package(decoy, "OwnMissing", "1.0", "set(OwnMissing_WHERE decoy)\n");
  mud::HookState state;
  state.system_allowlist = {"Threads"};

  const itest::Run run = configure(temp.path, "library_config", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "OwnBuild_FOUND=1"));
  CHECK(printed(run, "OwnPaths_FOUND=1"));
  CHECK(printed(run, "OwnGen_FOUND=1 generated"));
  CHECK(printed(run, "Both_FOUND=1 tree"));
  for (const char* name : {"Outside", "Ghost", "OutDir", "OwnOld", "OwnMissing"}) {
    CHECK(printed(run, std::string(name) + "_FOUND=0"));
  }
  CHECK_FALSE(contains(run.output, "decoy"));

  // Logged as the library's; to the rest of mud, the machine's answer or a refusal.
  const std::string log = test::get(temp.path / "hook" / "requests.jsonl");
  CHECK(contains(log, R"("answer":"library","found":true,"targets":["OwnBuild::OwnBuild"])"));
  REQUIRE(run.requests.size() == 9);
  const std::vector<std::string> names = {"OwnBuild", "OwnPaths", "OwnGen", "Both", "Outside",
                                          "Ghost", "OutDir", "OwnOld", "OwnMissing"};
  for (std::size_t i = 0; i < run.requests.size(); ++i) {
    CHECK(run.requests[i].name == names[i]);
    const bool own = i < 4;
    CHECK(run.requests[i].answer == (own ? Answer::library : Answer::not_found));
    CHECK(run.requests[i].found == own);
  }
  CHECK(contains(log, R"("name":"OwnOld","required":false,"quiet":true,"mode":"config","version":"2.0")"));
  CHECK(contains(log, R"("answer":"library","found":false)"));
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"OwnBuild::OwnBuild"});
}

TEST_CASE("Threads is looked up before a store package whose targets link it") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "harf";
  mud::KnownPackage harf =
      known("harf", prefix, "Harf",
            config_package(prefix, "Harf", "1.0",
                           defines("Harf::harf") +
                               "set_property(TARGET Harf::harf PROPERTY INTERFACE_LINK_LIBRARIES "
                               "Threads::Threads)\n"));
  harf.urls = {{"github.com/example/harf"}};
  mud::HookState state;
  state.known.push_back(harf);
  state.system_allowlist = {"Threads"};

  for (const char* mode : {"find", "fetch"}) {
    CAPTURE(mode);
    const itest::Run run = configure(temp.path / mode, "store_threads", state,
                                     {std::string("-DMUD_CASE=") + mode});
    INFO(run.output);
    CHECK(run.exit_code == 0);
    REQUIRE(run.requests.size() == 2);
    CHECK(run.requests[0].name == (std::string(mode) == "find" ? "Harf" : "harf"));
    CHECK(run.requests[0].answer == Answer::store);
    CHECK(targets(run.requests[0]) == std::vector<std::string>{"Harf::harf"});
    CHECK(run.requests[1].name == "Threads");
    CHECK(run.requests[1].answer == Answer::system);
    CHECK(run.requests[1].quiet);
    CHECK(contains(run.requests[1].from, "mud-hook-"));
    CHECK(targets(run.requests[1]) == std::vector<std::string>{"Threads::Threads"});
  }
}

TEST_CASE("Threads is not looked up when no language is enabled or it is not allowlisted") {
  test::TempDir temp;
  mud::HookState state;
  state.known.push_back(alpha(temp.path / "store"));
  state.system_allowlist = {"Threads"};
  const itest::Run run = configure(temp.path, "store_config", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].name == "alpha");
}

TEST_CASE("PythonInterp passed to a tool is the deprecated module") {
  const auto python = mud::find_program("python3");
  if (!python) {
    MESSAGE("no python3 on PATH");
    return;
  }
  test::TempDir temp;
  mud::HookState state;
  state.tool_allowlist = mud::tool_allowlist(true);
  const itest::Run run = configure(temp.path, "tool_pythoninterp", state,
                                   {"-DPYTHON_EXECUTABLE=" + python->generic_string()});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "PYTHONINTERP_FOUND=TRUE"));
  // Whether CMake also prints a policy note depends on its version; it is not checked.
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].answer == Answer::tool);
  CHECK(run.requests[0].found);
}

TEST_CASE("a library's own Find module for a mud package's name is refused, then the store's") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "include" / "zlib.h", "");
  test::put(decoy / "lib" / "libz.a", "");
  mud::HookState state;
  state.package_names = {"zlib"};

  // First pass: no zlib in the store. Neither the SDK's nor the machine's zlib is found.
  const itest::Run first = configure(temp.path / "1", "own_zlib", state);
  INFO(first.output);
  CHECK(first.exit_code != 0);
  CHECK(contains(first.output, "mud: package ZLIB is not a dependency of this build"));
  CHECK_FALSE(contains(first.output, "R ZLIB_INCLUDE_DIR="));
  REQUIRE(first.requests.size() == 1);
  CHECK(first.requests[0].answer == Answer::not_found);
  CHECK(first.requests[0].required);

  // Discovery adds the package the name means.
  mud::deps::PassInput input;
  input.self = "lib";
  input.configure_failed = true;
  mud::NameMap map;
  map.by_find["zlib"] = "zlib";
  for (const mud::Request& request : first.requests) {
    input.lookups.push_back(
        mud::deps::Lookup{request, "", mud::deps::package_for(request, "", map)});
  }
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision.has_value());
  REQUIRE(decision->added.size() == 1);
  CHECK(decision->added[0].package == "zlib");

  // Next pass: answered from the store, through the library's module, confined to the entry.
  const fs::path prefix = temp.path / "store" / "zlib";
  test::put(prefix / "include" / "zlib.h", "");
  test::put(prefix / "lib" / "libz.a", "");
  state.known.push_back(known("zlib", prefix, "ZLIB"));
  const itest::Run second = configure(temp.path / "2", "own_zlib", state);
  INFO(second.output);
  REQUIRE(second.exit_code == 0);
  CHECK(printed(second, "ZLIB_INCLUDE_DIR=" + (prefix / "include").generic_string()));
  CHECK(printed(second, "ZLIB_LIBRARY=" + (prefix / "lib" / "libz.a").generic_string()));
  REQUIRE(second.requests.size() == 1);
  CHECK(second.requests[0].answer == Answer::store);
}

TEST_CASE("a library's own Find module is its tree's, and stays confined inside a store lookup") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "cmake" / "FindOwnMod.cmake", "set(OwnMod_WHERE decoy)\nset(OwnMod_FOUND 1)\n");
  test::put(decoy / "include" / "libonly.h", "");
  const fs::path store = temp.path / "store";
  mud::HookState state;
  state.known.push_back(known(
      "alpha", store / "alpha", "Alpha",
      config_package(store / "alpha", "Alpha", "1.0",
                     defines("Alpha::alpha", "find_package(LibOnly QUIET)\n"))));

  const itest::Run run = configure(temp.path, "library_module_confined", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "OwnMod_WHERE=tree"));
  // The module path is the library's again after the lookup, behind the hook's own folder.
  CHECK(printed(run, "CMAKE_MODULE_PATH=" + (temp.path / "hook" / "modules").generic_string() +
                         ";" + (decoy / "cmake").generic_string() + ";" +
                         (itest::case_dir("library_module_confined") / "cmake").generic_string()));
  CHECK(printed(run, "LibOnly_FOUND=FALSE"));
  CHECK(printed(run, "LibOnly_INCLUDE_DIR=LibOnly_INCLUDE_DIR-NOTFOUND"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].answer == Answer::library);
  CHECK(run.requests[1].name == "Alpha");
  CHECK(run.requests[2].name == "LibOnly");
  CHECK(run.requests[2].answer == Answer::not_found);
}

TEST_CASE("a Find module that reaches out of the library's tree by a link is not its own") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "mods" / "FindLinkedDir.cmake", "set(LinkedDir_FOUND TRUE)\n");
  test::put(decoy / "FindLinkedFile.cmake", "set(LinkedFile_FOUND TRUE)\n");
  const fs::path source = temp.path / "src";
  test::put(source / "CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.28)\n"
            "project(linked LANGUAGES NONE)\n"
            "list(APPEND CMAKE_MODULE_PATH \"${CMAKE_CURRENT_SOURCE_DIR}/cmake\" "
            "\"${CMAKE_CURRENT_SOURCE_DIR}/linked\")\n"
            "find_package(LinkedDir QUIET)\n"
            "message(STATUS \"R LinkedDir_FOUND=${LinkedDir_FOUND}\")\n"
            "find_package(LinkedFile QUIET)\n"
            "message(STATUS \"R LinkedFile_FOUND=${LinkedFile_FOUND}\")\n");
  fs::create_directories(source / "cmake");
  fs::create_symlink(decoy / "FindLinkedFile.cmake", source / "cmake" / "FindLinkedFile.cmake");
  fs::create_directory_symlink(decoy / "mods", source / "linked");

  const itest::Run run = itest::configure_source(temp.path, source, mud::HookState{});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "LinkedDir_FOUND=0"));
  CHECK(printed(run, "LinkedFile_FOUND=0"));
  REQUIRE(run.requests.size() == 2);
  for (const mud::Request& request : run.requests) {
    CHECK(request.answer == Answer::not_found);
  }
}

TEST_CASE("find-variables may not name the hook's state or a search restriction") {
  for (const char* variable : {"MUD_SYSTEM_ALLOWLIST", "CMAKE_IGNORE_PREFIX_PATH", "_mud_args",
                               "CMAKE_FIND_ROOT_PATH_MODE_PACKAGE", "CMAKE_PREFIX_PATH",
                               "CMAKE_MODULE_PATH", "CMAKE_SYSTEM_PREFIX_PATH"}) {
    CAPTURE(variable);
    test::TempDir temp;
    mud::HookState state;
    state.known.push_back(alpha(temp.path / "store"));
    state.known[0].find_variables = {{variable, ""}};
    const itest::Run run = configure(temp.path, "store_config", state);
    INFO(run.output);
    CHECK(run.exit_code != 0);
    CHECK(contains(run.output, std::string("refusing find-variable \"") + variable + "\""));
    CHECK_FALSE(contains(run.output, "R alpha_FOUND"));
  }
}

TEST_CASE("the library's variables cannot change what the hook was told") {
  test::TempDir temp;
  config_package(temp.path / "decoy", "Snappy", "1.0", defines("Snappy::snappy"));
  const itest::Run run = configure(temp.path, "state_overwritten", mud::HookState{});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Snappy_FOUND=0"));
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].answer == Answer::not_found);
}

TEST_CASE("FetchContent aliases a package loaded earlier; a copy that is not found is rejected") {
  test::TempDir temp;
  mud::HookState state;
  // Two targets: every short alias is made, not only every other one.
  const fs::path prefix = temp.path / "store" / "alpha";
  state.known.push_back(known(
      "alpha", prefix, "Alpha",
      config_package(prefix, "Alpha", "1.2.0",
                     defines("Alpha::alpha_main", defines("Alpha::alpha")))));
  state.known[0].urls = {{"github.com/example/alpha"}};
  mud::KnownPackage ghost = known("ghost", temp.path / "store" / "ghost", "Ghost");
  ghost.urls = {{"github.com/example/ghost"}};
  state.known.push_back(ghost);

  const itest::Run loaded = configure(temp.path / "a", "fetch_loaded", state, {"-DMUD_CASE=loaded"});
  INFO(loaded.output);
  REQUIRE(loaded.exit_code == 0);
  CHECK(printed(loaded, "alias alpha"));
  CHECK(printed(loaded, "alias alpha_main"));
  REQUIRE(loaded.requests.size() == 2);
  CHECK(loaded.requests[1].kind == Kind::fetch_content);
  CHECK(loaded.requests[1].answer == Answer::store);

  const itest::Run missing = configure(temp.path / "b", "fetch_loaded", state);
  INFO(missing.output);
  CHECK(missing.exit_code != 0);
  CHECK_FALSE(contains(missing.output, "R not reached"));
  CHECK(contains(missing.output, "mud: FetchContent request ghost: the store's copy of ghost"));
  REQUIRE(missing.requests.size() == 1);
  CHECK(missing.requests[0].answer == Answer::store_rejected);
  CHECK_FALSE(missing.requests[0].found);
  CHECK(missing.requests[0].reason ==
        "the store's copy of ghost does not provide it: no lookup of Ghost found it");
}

TEST_CASE("a store answer gives the result variables it left unset, and the entry's aliases") {
  test::TempDir temp;
  mud::HookState state;
  const fs::path gamma = temp.path / "store" / "gamma";
  test::put(gamma / "include" / "gamma.h", "");
  test::put(gamma / "include" / "base" / "base.h", "");
  const std::string root = gamma.generic_string();
  state.known.push_back(known(
      "gamma", gamma, "Gamma",
      config_package(gamma, "Gamma", "2.5.0",
                     "if(NOT TARGET Gamma::base)\n"
                     "  add_library(Gamma::base INTERFACE IMPORTED)\n"
                     "  set_target_properties(Gamma::base PROPERTIES INTERFACE_INCLUDE_DIRECTORIES"
                     " \"" + root + "/include/base\")\n"
                     "endif()\n"
                     "if(NOT TARGET Gamma::gamma)\n"
                     "  add_library(Gamma::gamma INTERFACE IMPORTED)\n"
                     "  set_target_properties(Gamma::gamma PROPERTIES INTERFACE_INCLUDE_DIRECTORIES"
                     " \"" + root + "/include\" INTERFACE_LINK_LIBRARIES"
                     " \"$<LINK_ONLY:Gamma::base>\")\n"
                     "endif()\n"
                     "set(Gamma_INCLUDE_DIRS \"from-config\")\n")));
  state.known[0].link_targets = {"Gamma::gamma"};
  state.known[0].aliases = {{"gamma", "Gamma::gamma"}};
  state.known[0].built_against = {"delta"};
  const fs::path gtest = temp.path / "store" / "googletest";
  test::put(gtest / "include" / "gtest" / "gtest.h", "");
  state.known.push_back(known(
      "googletest", gtest, "GTest",
      config_package(gtest, "GTest", "1.17.0",
                     "if(NOT TARGET GTest::gtest)\n"
                     "  add_library(GTest::gtest INTERFACE IMPORTED)\n"
                     "  set_target_properties(GTest::gtest PROPERTIES INTERFACE_INCLUDE_DIRECTORIES"
                     " \"" + gtest.generic_string() + "/include\")\n"
                     "endif()\n")));
  state.known[1].link_targets = {"GTest::gtest"};
  const fs::path delta = temp.path / "store" / "delta";
  state.known.push_back(
      known("delta", delta, "delta", config_package(delta, "delta", "1.0", defines("delta::delta"))));
  state.known[2].link_targets = {"delta::delta"};
  state.known[2].aliases = {{"Delta::Delta", "delta::delta"}};

  const itest::Run run = configure(temp.path, "store_results", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  // What the config file set stays; so does what the project set before the lookup.
  CHECK(printed(run, "Gamma_INCLUDE_DIRS=from-config"));
  CHECK(printed(run, "Gamma_LIBRARY=set-by-project"));
  CHECK(printed(run, "Gamma_FOUND=1"));
  CHECK(printed(run, "Gamma_INCLUDE_DIR=" + root + "/include"));
  CHECK(printed(run, "Gamma_LIBRARIES=Gamma::gamma"));
  CHECK(printed(run, "Gamma_VERSION_STRING=2.5.0"));
  // CMake ships no FindGamma.cmake: no upper-case names.
  CHECK(printed(run, "GAMMA_LIBRARIES="));
  CHECK(printed(run, "GAMMA_INCLUDE_DIR="));
  // An alias without `::` is never a target, which the project may want for its own; a link
  // of it reaches the target it names.
  CHECK_FALSE(printed(run, "alias gamma is a target"));
  CHECK(printed(run, "user links Gamma::gamma"));

  CHECK(printed(run, "GTest_LIBRARIES=GTest::gtest"));
  CHECK(printed(run, "GTEST_LIBRARIES=GTest::gtest"));
  CHECK(printed(run, "GTEST_INCLUDE_DIRS=" + gtest.generic_string() + "/include"));
  CHECK(printed(run, "GTEST_FOUND=TRUE"));
  CHECK(printed(run, "GTEST_VERSION_STRING=1.17.0"));

  CHECK(printed(run, "closure loaded without aliases"));
  CHECK(printed(run, "sub sees Delta::Delta"));
  CHECK_FALSE(printed(run, "top sees Delta::Delta"));
  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[0].name == "Gamma");
  CHECK(std::ranges::find(run.requests[0].targets, "gamma") == run.requests[0].targets.end());
}

TEST_CASE("a store answer whose links or Find-module results leave the store is rejected") {
  test::TempDir temp;
  const fs::path store = temp.path / "store";
  const std::string decoy = (temp.path / "decoy").generic_string();
  const auto package = [&](const std::string& name, const std::string& properties) {
    const fs::path prefix = store / itest::lower(name);
    const std::string target = name + "::" + itest::lower(name);
    return known(itest::lower(name), prefix, name,
                 config_package(prefix, name, "1.0",
                                defines(target) + "set_target_properties(" + target +
                                    " PROPERTIES " + properties + ")\n"));
  };
  mud::HookState state;
  state.known.push_back(package(
      "LinkOut", "INTERFACE_LINK_LIBRARIES \"$<LINK_ONLY:" + decoy + "/lib/liblinkout.a>\""));
  state.known.push_back(package(
      "GenOut", "INTERFACE_INCLUDE_DIRECTORIES \"$<BUILD_INTERFACE:" + decoy + "/include>\""));
  mud::KnownPackage modout = known("modout", store / "modout", "ModOut");
  modout.names[0].module_only = true;
  state.known.push_back(modout);
  state.known.push_back(package(
      "LinkIn", "INTERFACE_LINK_LIBRARIES \"$<LINK_ONLY:" +
                    (store / "linkin" / "lib" / "liblinkin.a").generic_string() + ">;m\""));

  const itest::Run run = configure(temp.path, "store_outside", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  for (const char* name : {"LinkOut", "GenOut", "ModOut"}) {
    CHECK(printed(run, std::string(name) + "_FOUND=0"));
  }
  CHECK(printed(run, "LinkIn_FOUND=1"));
  REQUIRE(run.requests.size() == 4);
  const std::vector<std::string> reasons = {
      "the store's copy of linkout does not provide LinkOut: LinkOut::linkout uses " + decoy +
          "/lib/liblinkout.a, which is outside the store",
      "the store's copy of genout does not provide GenOut: GenOut::genout uses " + decoy +
          "/include, which is outside the store",
      "the store's copy of modout does not provide ModOut: ModOut_LIBRARIES names " + decoy +
          "/lib/libmodout.a, which is outside the store",
  };
  for (std::size_t i = 0; i < reasons.size(); ++i) {
    CHECK(run.requests[i].answer == Answer::store_rejected);
    CHECK(run.requests[i].reason == reasons[i]);
  }
  CHECK(run.requests[3].answer == Answer::store);
}

TEST_CASE("a stub left for one spelling of a name is not read for another") {
  test::TempDir temp;
  config_package(temp.path / "decoy", "LibEvent", "1.0", "set(LibEvent_WHERE decoy)\n");
  mud::HookState state;
  state.tool_allowlist = {"LibEvent"};
  const itest::Run run = configure(temp.path, "stub_spelling", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Libevent_FOUND=0"));
  CHECK(printed(run, "LibEvent_FOUND=1 decoy"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].answer == Answer::not_found);
  CHECK(run.requests[1].answer == Answer::tool);
  CHECK(run.requests[1].found);
}

// Adoption: a name in from-machine, and every lookup nested in it, searches the machine as CMake
// does without mud; nothing else does, and the restrictions are back after it.
TEST_CASE("a from-machine name searches the machine, with its nested lookups, and nothing else") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  config_package(decoy, "Listed", "1.0",
                 "find_package(Inner QUIET)\n"
                 "set(LISTED_SAW_INNER \"${Inner_FOUND}\")\n"
                 "find_library(LISTED_LIBRARY NAMES decoylib)\n"
                 "if(LISTED_LIBRARY)\n  set(LISTED_LIBRARY_FOUND TRUE)\nendif()\n" +
                     defines("Listed::Listed"));
  config_package(decoy, "Inner", "1.0", defines("Inner::Inner"));
  config_package(decoy, "Unlisted", "1.0", defines("Unlisted::Unlisted"));
  config_package(decoy, "Wild2", "1.0", defines("Wild2::Wild2"));
  test::put(decoy / "lib" / "libdecoylib.a", "");

  mud::HookState state;
  state.machine = {"Listed", "Wild*"};
  state.machine_environment_names = {"CMAKE_PREFIX_PATH"};
  state.machine_environment = {{"CMAKE_PREFIX_PATH", decoy.generic_string()}};

  const itest::Run run = configure(temp.path, "machine", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Listed_FOUND=1"));
  CHECK(printed(run, "nested Inner_FOUND=1"));
  CHECK(printed(run, "nested library=TRUE"));
  CHECK(printed(run, "Inner_FOUND=0"));
  CHECK(printed(run, "Unlisted_FOUND=0"));
  CHECK(printed(run, "Wild2_FOUND=1"));
  CHECK(printed(run, "after: library not found"));
  CHECK(printed(run, "after: ignored=" + decoy.generic_string()));
  CHECK(printed(run, "after: environment restored"));

  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].name == "Listed");
  CHECK(run.requests[0].answer == Answer::machine);
  CHECK(run.requests[0].found);
  CHECK(run.requests[0].depth == 0);
  CHECK(itest::contains(run.requests[0].where, "Listed"));
  CHECK(run.requests[1].name == "Inner");
  CHECK(run.requests[1].answer == Answer::machine);
  CHECK(run.requests[1].found);
  CHECK(run.requests[1].depth == 1);
  CHECK(run.requests[2].name == "Inner");
  CHECK(run.requests[2].answer == Answer::not_found);
  CHECK(run.requests[3].answer == Answer::not_found);
  CHECK(run.requests[4].answer == Answer::machine);
  CHECK(run.requests[4].found);
}

TEST_CASE("an open configure answers from the store, logs the rest and leaves it to CMake") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  config_package(decoy, "Listed", "1.0",
                 "find_package(Inner QUIET)\nset(LISTED_SAW_INNER \"${Inner_FOUND}\")\n" +
                     defines("Listed::Listed"));
  config_package(decoy, "Inner", "1.0", defines("Inner::Inner"));
  config_package(decoy, "Alpha", "9.0", "message(FATAL_ERROR \"the machine's Alpha\")\n");
  test::put(decoy / "lib" / "libdecoylib.a", "");
  mud::HookState state;
  state.open = true;
  state.known.push_back(alpha(temp.path / "store"));
  const std::string prefix = "-DCMAKE_PREFIX_PATH=" + decoy.generic_string();

  const itest::Run run = configure(temp.path, "open", state, {prefix});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Listed_FOUND=1"));
  CHECK(printed(run, "from the config file=1"));
  CHECK(printed(run, "again from the config file=1"));
  CHECK(printed(run, "Cached is found twice"));
  CHECK(printed(run, "Guarded is found twice"));
  CHECK(printed(run, "Cached has a true value"));
  CHECK(printed(run, "Guarded has a true value"));
  CHECK(printed(run, "alpha=" + state.known[0].prefix.generic_string()));
  CHECK(printed(run, "Absent_FOUND=0"));
  CHECK(printed(run, "library found"));

  REQUIRE(run.requests.size() == 10);
  CHECK(run.requests[0].name == "Listed");
  CHECK(run.requests[0].answer == Answer::machine);
  CHECK(run.requests[0].quiet);
  CHECK(run.requests[1].name == "Inner");
  CHECK(run.requests[1].answer == Answer::machine);
  CHECK(run.requests[2].name == "Listed");
  CHECK(run.requests[2].components == std::vector<std::string>{"more"});
  CHECK(run.requests[8].name == "Alpha");
  CHECK(run.requests[8].answer == Answer::store);
  CHECK(run.requests[8].found);
  CHECK(run.requests[9].name == "Absent");
  CHECK(run.requests[9].answer == Answer::machine);
  CHECK_FALSE(run.requests[9].required);
  CHECK(run.requests[9].version == "2.1");
  CHECK(run.requests[9].components == std::vector<std::string>{"part"});

  // Each line of the log is a file opened and closed, which a configure of thousands of lookups
  // waits for: one line for a lookup left to CMake, and two for one that loads a store entry's
  // files, which may stop the configure.
  const std::string log = test::get(temp.path / "hook" / "requests.jsonl");
  CHECK(std::ranges::count(log, '\n') == 11);

  // What CMake found, written when the configure is over.
  const mud::FoundPackages found = mud::read_found_packages(temp.path / "hook");
  CHECK(found.open);
  CHECK(found.complete);
  const auto has = [&](const char* name) {
    return std::ranges::find(found.names, name) != found.names.end();
  };
  CHECK(has("Listed"));
  CHECK(has("Inner"));
  CHECK_FALSE(has("Absent"));
}

TEST_CASE("an open configure's own finds look in the dependencies' folders first") {
  test::TempDir temp;
  const fs::path machine = temp.path / "machine";
#ifdef _WIN32
  const std::string before;
  const std::string after = ".lib";
#else
  const std::string before = "lib";
  const std::string after = ".a";
#endif
  const std::string only = before + "machine_only" + after;
  const std::string shared = before + "shared_name" + after;
  test::put(machine / "lib" / only, "");
  test::put(machine / "lib" / shared, "");
  test::put(machine / "include" / "sub" / "shared.h", "");
  test::put(machine / "include" / "shared.h", "");
  mud::HookState state;
  state.open = true;
  state.known.push_back(alpha(temp.path / "store"));
  const fs::path store = state.known[0].prefix;
  test::put(store / "lib" / shared, "");
  test::put(store / "include" / "shared.h", "");
  const std::vector<std::string> args = {"-DMACHINE=" + machine.generic_string(),
                                         "-DSTORE=" + store.generic_string()};
  itest::Run run = configure(temp.path, "open_finds", state, args);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "SEVERAL=store:/lib/" + shared));
  CHECK(printed(run, "SHORT=store:/lib/" + shared));
  CHECK(printed(run, "FOLDER=store:/include"));
  CHECK(printed(run, "HEADER=store:/include/shared.h"));
  CHECK(printed(run, "PLAIN=store:/lib/" + shared));
  CHECK(printed(run, "OWN=machine:/lib/" + shared));
  CHECK(printed(run, "ELSEWHERE=machine:/lib/" + only));
  CHECK(printed(run, "NOWHERE=NOWHERE-NOTFOUND"));
  CHECK(printed(run, "doc=one; [two"));
  CHECK(printed(run, "BROUGHT=project:/vendor"));
  CHECK(printed(run, "BROUGHT_RELATIVE=project:/vendor"));
  CHECK(printed(run, "BROUGHT_LAST=project:/vendor/shared.h"));
  CHECK(printed(run, "NOT_BROUGHT=store:/lib/" + shared));

  // Without a dependency no command is replaced.
  test::TempDir plain;
  state.known.clear();
  run = configure(plain.path, "open_finds", state, args);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "SEVERAL=machine:/lib/" + only));
  CHECK(printed(run, "FOLDER=machine:/include/sub"));
}

TEST_CASE("the hook's folder of Find modules is made only where the module path has it") {
  for (const bool project : {true, false}) {
    test::TempDir temp;
    mud::HookState state;
    state.project = project;
    state.known.push_back(alpha(temp.path / "store"));
    const itest::Run run = configure(temp.path, "store_config", state);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(fs::exists(temp.path / "hook" / "modules" / "FindZLIB.cmake") == !project);
  }
}

TEST_CASE("an open configure that stops keeps its log, and is not called complete") {
  test::TempDir temp;
  mud::HookState state;
  state.open = true;
  state.known.push_back(alpha(temp.path / "store"));
  const itest::Run run = configure(temp.path, "open", state, {"-DSTOP=ON"});
  INFO(run.output);
  REQUIRE(run.exit_code != 0);
  CHECK(run.requests.size() == 8);
  const mud::FoundPackages found = mud::read_found_packages(temp.path / "hook");
  CHECK(found.open);
  CHECK_FALSE(found.complete);
}

TEST_CASE("a from-machine name the machine lacks is not found, with mud's reason") {
  test::TempDir temp;
  mud::HookState state;
  state.machine = {"Unlisted"};
  const itest::Run run = configure(temp.path, "machine", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Unlisted_FOUND=0"));
  REQUIRE(run.requests.size() == 4);
  CHECK(run.requests[2].answer == Answer::machine);
  CHECK_FALSE(run.requests[2].found);
  CHECK(fs::exists(run.build / "CMakeFiles" / "pkgRedirects" / "UnlistedConfig.cmake"));
}

TEST_CASE("a from-machine name's Find module decides, as without mud") {
  test::TempDir temp;
  mud::HookState state;
  state.machine = {"Silent", "Missing"};
  const itest::Run run = configure(temp.path, "machine_module", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  // The module ran once, and its REQUIRED lookup went on.
  CHECK(printed(run, "Silent_RAN=1"));
  CHECK(printed(run, "Missing_FOUND=FALSE"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].answer == Answer::machine);
  CHECK(run.requests[0].found);
  CHECK_FALSE(run.requests[1].found);
}

TEST_CASE("a build tool left to the machine is the machine's, but never PkgConfig") {
  test::TempDir temp;
  mud::HookState state;
  state.tool_allowlist = mud::tool_allowlist(false);
  state.tool_allowlist.push_back("HelperTool");
  state.machine = {"*"};
  const itest::Run run = configure(temp.path, "machine_tools", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "HelperTool_FOUND=TRUE"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].name == "PkgConfig");
  CHECK(run.requests[0].answer == Answer::tool);
  CHECK(run.requests[1].answer == Answer::machine);
}

TEST_CASE("a listed variable of the project's own find_path searches the machine, no other") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "include" / "listed.h", "");
  mud::HookState state;
  state.machine_variables = {"LISTED_*"};
  state.machine_environment_names = {"CMAKE_PREFIX_PATH"};
  state.machine_environment = {{"CMAKE_PREFIX_PATH", decoy.generic_string()}};
  const itest::Run run = configure(temp.path, "machine_variables", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "LISTED_INCLUDE_DIR=" + (decoy / "include").generic_string()));
  CHECK(printed(run, "OTHER_INCLUDE_DIR=OTHER_INCLUDE_DIR-NOTFOUND"));
  CHECK(printed(run, "ignored=" + decoy.generic_string()));
}

TEST_CASE("every variable listed leaves out FindPkgConfig's and CMake's own") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  test::put(decoy / "include" / "listed.h", "");
  mud::HookState state;
  state.machine_variables = {"*"};
  state.observe = true;
  state.machine_environment_names = {"CMAKE_PREFIX_PATH"};
  state.machine_environment = {{"CMAKE_PREFIX_PATH", decoy.generic_string()}};
  const itest::Run run = configure(temp.path, "machine_variables", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "OTHER_INCLUDE_DIR=" + (decoy / "include").generic_string()));
  CHECK(printed(run, "pkgcfg=pkgcfg_lib_X_x-NOTFOUND"));
  CHECK(printed(run, "cmake=CMAKE_MUD_TEST_DIR-NOTFOUND"));
  const auto recorded = mud::read_machine_variables(temp.path / "hook");
  REQUIRE(recorded.size() == 2);
  CHECK(recorded[0].first == "LISTED_INCLUDE_DIR");
  CHECK(recorded[1].first == "OTHER_INCLUDE_DIR");
}

namespace {

// The "-- R " lines of a configure's output, in order.
std::vector<std::string> result_lines(const std::string& output) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start < output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos) {
      end = output.size();
    }
    const std::string line = output.substr(start, end - start);
    if (line.starts_with("-- R ")) {
      lines.push_back(line);
    }
    start = end + 1;
  }
  return lines;
}

} // namespace

// The provider is a function, so arguments reach it as written; a macro's would be read again,
// and C:\Users would hold the escape \U. What the lookup sets reaches the caller as it would
// without the hook, which the same project configured without it shows.
TEST_CASE("arguments pass through the hook as written, and results reach the caller") {
  test::TempDir temp;
  const itest::Run run = configure(temp.path, "arguments", mud::HookState{});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "components=<C:\\Users\\nobody\\sdk><a><b><><x\"y><$<CONFIG:Debug>>"
                     "<${NOT_EXPANDED}><]=];[[><%5C%25><trailing\\>"));
  CHECK(printed(run, "OwnArgs_PATH=C:\\Users\\nobody\\sdk"));
  CHECK(printed(run, "OwnArgs_LIST=x;y\\;z (2)"));
  CHECK(printed(run, "OwnArgs_EMPTY is defined"));
  CHECK(printed(run, "OwnArgs_CHANGED=after"));
  CHECK(printed(run, "OwnArgs_GONE is unset"));
  CHECK(printed(run, "OwnArgs_LINES=one|@OwnArgs_CHANGED@;[three\\"));
  CHECK(printed(run, "odd name=after"));
  CHECK(printed(run, "OwnArgs_CACHED after FORCE=forced"));
  CHECK(printed(run, "hello from the module"));
  CHECK(printed(run, "OwnConfig_VALUE=D:\\sdk\\$<CONFIG>"));
  CHECK(printed(run, "in a function: look_up ARGC=2 ARGV0=given ARGN=extra first=given"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].answer == Answer::library);
  // Logged as written, one item per argument.
  CHECK(run.requests[0].components ==
        std::vector<std::string>{"C:\\Users\\nobody\\sdk", "a;b", "", "x\"y", "$<CONFIG:Debug>",
                                 "${NOT_EXPANDED}", "]=]", "[[", "%5C%25", "trailing\\"});
  CHECK(run.requests[1].answer == Answer::library);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].components == std::vector<std::string>{"D:\\x"});

  mud::Command plain;
  plain.program = MUD_TEST_CMAKE;
  plain.args = {"-S", itest::case_dir("arguments").string(), "-B", (temp.path / "plain").string(),
                "-G", "Ninja", std::string("-DCMAKE_MAKE_PROGRAM=") + MUD_TEST_NINJA};
  const auto without = mud::capture(plain);
  REQUIRE(without.has_value());
  REQUIRE(without->exit_code == 0);
  CHECK(result_lines(run.output) == result_lines(without->out + without->err));
}

TEST_CASE("arguments with backslashes reach store, refused and FetchContent requests") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "alpha";
  mud::HookState state;
  state.known.push_back(known(
      "alpha", prefix, "Alpha",
      config_package(prefix, "Alpha", "1.2.0",
                     "foreach(c IN LISTS ${CMAKE_FIND_PACKAGE_NAME}_FIND_COMPONENTS)\n"
                     "  message(STATUS \"R component <${c}>\")\n"
                     "endforeach()\n" +
                         defines("Alpha::alpha"))));

  const itest::Run run = configure(temp.path, "arguments_store", state);
  INFO(run.output);
  CHECK(run.exit_code != 0);
  CHECK(printed(run, "component <C:\\Program Files\\x>"));
  CHECK(printed(run, "component <$<CONFIG:Debug>>"));
  CHECK(printed(run, "alpha_FOUND=1"));
  CHECK(printed(run, "Nothing_FOUND=0"));
  CHECK_FALSE(contains(run.output, "R not reached"));
  CHECK_FALSE(contains(run.output, "Invalid character escape"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
  CHECK(run.requests[0].version == "1.0");
  CHECK(run.requests[0].components ==
        std::vector<std::string>{"C:\\Program Files\\x", "$<CONFIG:Debug>"});
  CHECK(run.requests[1].answer == Answer::not_found);
  CHECK(run.requests[2].kind == Kind::fetch_content);
  CHECK(run.requests[2].url == "C:\\Users\\nobody\\gamma.zip");
  CHECK(run.requests[2].answer == Answer::not_found);
}

// With platform roots the hook replaces find_library, find_path and find_file. Their arguments
// reach CMake's own commands as written and are never read as code, as the same project
// configured without the hook shows.
TEST_CASE("a library's own debug flags do not undo the optimisation of a dependency with MSVC") {
  test::TempDir temp;
  mud::HookState state;
  // As mud's toolchain file has them.
  std::vector<std::string> args = {
      "-DCMAKE_BUILD_TYPE=Debug", "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDebugDLL",
      "-DCMAKE_C_FLAGS_DEBUG=/O2 /Ob2", "-DCMAKE_CXX_FLAGS_DEBUG=/O2 /Ob2"};
  SUBCASE("optimised") {
    args.push_back("-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=");
    const itest::Run run = configure(temp.path, "msvc_debug_flags", state, args);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(printed(run, "c=</O2 /Ob2 /Zi /D_DEBUG /MDd>"));
    CHECK(printed(run, "below=</O2 /Ob2>"));
    CHECK(printed(run, "cxx=</O2 /Ob2  /Zi>"));
    CHECK(printed(run, "chosen=</O1 /Zi>"));
    CHECK(printed(run, "checks=<>"));
  }
  SUBCASE("left alone with debug-dependencies, and in the project itself") {
    args.push_back("-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded");
    SUBCASE("a dependency") {}
    SUBCASE("the project") {
      state.project = true;
      args.back() = "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=";
    }
    const itest::Run run = configure(temp.path, "msvc_debug_flags", state, args);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(printed(run, "cxx=</Od /Ob0 /RTCsu /Zi>"));
    CHECK(printed(run, "checks=<$<$<CONFIG:Debug>:StackFrameErrorCheck>>"));
  }
}

TEST_CASE("arguments of the replaced find commands are passed on, never run") {
  test::TempDir temp;
  const fs::path usr = temp.path / "usr";
  test::put(usr / "include" / "found.h", "/* */");
  test::put(usr / "lib" / "keep", "");
  mud::HookState state;
  state.platform_roots = {usr};
  state.platform_headers = {"found.h"};
  const std::string root = "-DROOT=" + usr.generic_string();

  const itest::Run run = configure(temp.path, "platform_arguments", state, {root});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK_FALSE(contains(run.output, "INJECTED"));
  CHECK(printed(run, "FOUND_H=found"));
  CHECK(printed(run, "FOUND_DIR=found"));
  CHECK(printed(run, "NOSUCH_LIB=not found"));
  CHECK_FALSE(printed(run, "FOUND_DIR is cached"));
  CHECK(printed(run, "doc=doc ]==] ${NOT_EXPANDED} $<CONFIG> \"q\" C:\\U ;"));

  mud::Command plain;
  plain.program = MUD_TEST_CMAKE;
  plain.args = {"-S", itest::case_dir("platform_arguments").string(),
                "-B", (temp.path / "plain").string(),
                "-G", "Ninja",
                std::string("-DCMAKE_MAKE_PROGRAM=") + MUD_TEST_NINJA,
                root};
  const auto without = mud::capture(plain);
  REQUIRE(without.has_value());
  REQUIRE(without->exit_code == 0);
  CHECK(result_lines(run.output) == result_lines(without->out + without->err));
}

namespace {

// A stand-in FreeType under `prefix`, as CMake's FindFreetype looks for it.
void freetype_files(const fs::path& prefix, const std::string& minor) {
  test::put(prefix / "include" / "freetype2" / "ft2build.h", "");
  test::put(prefix / "include" / "freetype2" / "freetype" / "config" / "ftheader.h", "");
  test::put(prefix / "include" / "freetype2" / "freetype" / "freetype.h",
            "#define FREETYPE_MAJOR 2\n#define FREETYPE_MINOR " + minor +
                "\n#define FREETYPE_PATCH 0\n");
  test::put(prefix / "lib" / "libfreetype.a", "");
  test::put(prefix / "lib" / "freetype.lib", "");
}

} // namespace

// include(FindFreetype) bypasses the provider. The hook's folder, first on CMAKE_MODULE_PATH,
// answers it as find_package(Freetype) would be answered.
TEST_CASE("a Find module included by name is answered as find_package would be") {
  test::TempDir temp;
  freetype_files(temp.path / "decoy", "1");
  mud::HookState state;
  state.tool_allowlist = {"PkgConfig"};
  state.system_allowlist = {"Pike", "Icotool"};
  const fs::path cases = itest::case_dir("include_find") / "CMakeLists.txt";

  SUBCASE("a package of this build, from the store") {
    const fs::path prefix = temp.path / "store" / "freetype";
    freetype_files(prefix, "13");
    state.known.push_back(known("freetype", prefix, "Freetype"));

    const itest::Run run = configure(temp.path, "include_find", state);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(printed(run, "FREETYPE_FOUND=TRUE"));
    CHECK(contains(run.output, "R FREETYPE_INCLUDE_DIRS=" +
                                   (prefix / "include" / "freetype2").generic_string()));
#ifdef _WIN32
    const char* const library = "freetype.lib";
#else
    const char* const library = "libfreetype.a";
#endif
    CHECK(printed(run, "FREETYPE_LIBRARIES=" + (prefix / "lib" / library).generic_string()));
    CHECK(printed(run, "target=yes"));
    CHECK(printed(run, "helper=yes"));
    CHECK(printed(run, "pkg-config module=yes"));
    CHECK(printed(run, "PIKE_FOUND="));
    CHECK(printed(run, "PIKE_FOUND after include="));
    REQUIRE(run.requests.size() == 6);
    const bool silent = printed(run, "Pike says nothing");
    for (std::size_t i : {2, 3, 4, 5}) {
      CHECK(run.requests[i].name == (i < 4 ? "Pike" : "Icotool"));
      CHECK(run.requests[i].answer == Answer::system);
      CHECK(run.requests[i].found == (i < 4 && silent));
    }
    CHECK(run.requests[0].name == "Freetype");
    CHECK(run.requests[0].answer == Answer::store);
    CHECK(run.requests[0].found);
    CHECK_FALSE(run.requests[0].required);
    CHECK(run.requests[0].from == cases.generic_string());
    CHECK(targets(run.requests[0]) == std::vector<std::string>{"Freetype::Freetype"});
    CHECK(run.requests[1].name == "PkgConfig");
    CHECK(run.requests[1].answer == Answer::tool);
  }

  SUBCASE("a name that means nothing in this build is refused, and logged for mud") {
    const itest::Run run = configure(temp.path, "include_find", state);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(printed(run, "FREETYPE_FOUND="));
    CHECK_FALSE(contains(run.output, "decoy"));
    CHECK(printed(run, "helper=yes"));
    CHECK(printed(run, "pkg-config module=yes"));
    REQUIRE(run.requests.size() == 6);
    CHECK(run.requests[0].name == "Freetype");
    CHECK(run.requests[0].answer == Answer::not_found);
    CHECK_FALSE(run.requests[0].required);
    CHECK(run.requests[0].from == cases.generic_string());
  }
}

TEST_CASE("a platform package whose library is the machine's driver or SDK searches the machine") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  config_package(decoy, "SysMach", "1.0", defines("SysMach::SysMach"));
  config_package(decoy, "SysOther", "1.0", defines("SysOther::SysOther"));
  mud::HookState state;
  state.system_allowlist = {"SysMach", "SysOther"};
  state.system_machine = {"SysMach"};
  state.machine_environment_names = {"CMAKE_PREFIX_PATH"};
  state.machine_environment = {{"CMAKE_PREFIX_PATH", decoy.generic_string()}};
  const itest::Run run = configure(temp.path, "system_machine", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "SysMach_FOUND=1"));
  CHECK_FALSE(printed(run, "SysOther_FOUND=1"));
  CHECK(printed(run, "ignored=" + decoy.generic_string()));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].answer == Answer::system);
  CHECK(run.requests[0].found);
  CHECK(run.requests[1].answer == Answer::system);
  CHECK_FALSE(run.requests[1].found);
}

TEST_CASE("a find command gives what plain CMake gives for a variable the project has set") {
  test::TempDir temp;
  mud::HookState state;
  SUBCASE("in the project's own configure") { state.project = true; }
  SUBCASE("with variables left to the machine") {
    state.project = true;
    state.machine_variables = {"NOTHING_OF_THESE"};
  }
  SUBCASE("in an open one with a dependency") {
    state.open = true;
    state.known.push_back(alpha(temp.path / "store"));
  }
  SUBCASE("in a dependency's configure on Linux") { state.platform_roots = {temp.path / "usr"}; }
  for (const std::string minimum : {"3.10", "3.28"}) {
    const std::vector<std::string> args = {"-DMIN=" + minimum};
    const itest::Run run = configure(temp.path / minimum, "find_preset", state, args);
    INFO(run.output);
    REQUIRE(run.exit_code == 0);
    CHECK(itest::results(run.output) ==
          itest::plain_results(temp.path / minimum, "find_preset", args));
  }
}

TEST_CASE("a Find module of the project's runs under the policies of the lookup, as without mud") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "store" / "stored";
  test::put(prefix / "include" / "stored.h", "");
  mud::HookState state;
  state.known.push_back(known("stored", prefix, "Stored"));
  SUBCASE("answered by the module") {}
  SUBCASE("left to the machine") { state.machine = {"Widget"}; }
  SUBCASE("in an open configure") { state.open = true; }
  const itest::Run run = configure(temp.path, "module_policies", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(itest::results(run.output) ==
        std::vector<std::string>{"Widget: CMP0121= CMP0153=", "Widget: CMP0121=NEW CMP0153=",
                                 "Stored: CMP0121=NEW CMP0153=",
                                 "stored=" + prefix.generic_string()});
}

TEST_CASE("a lookup by NAMES is answered by the known package one of them names") {
  test::TempDir temp;
  mud::HookState state;
  state.known.push_back(alpha(temp.path / "store"));
  SUBCASE("isolated") { state.project = true; }
  SUBCASE("open") {
    state.open = true;
    config_package(temp.path / "decoy", "Alpha", "9.0",
                   "message(FATAL_ERROR \"the machine's Alpha\")\n");
  }
  const itest::Run run = configure(temp.path, "store_names", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "AL_FOUND=1 1.2.0"));
  CHECK(printed(run, "target=yes"));
  CHECK(printed(run, "Other_FOUND=0"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].name == "AL");
  CHECK(run.requests[0].names == std::vector<std::string>{"Omega", "Alpha"});
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[0].found);
  CHECK(run.requests[1].names == std::vector<std::string>{"Omega", "Psi"});
  CHECK_FALSE(run.requests[1].found);
}

TEST_CASE("FetchContent of a folder of the project's own is left to FetchContent") {
  test::TempDir temp;
  mud::HookState state;
  std::vector<std::string> args;
  const fs::path outside = temp.path / "outside";
  test::put(outside / "CMakeLists.txt",
            "set_property(GLOBAL PROPERTY BAR_ADDED \"added\")\n");
  bool left = true;
  SUBCASE("isolated") { state.project = true; }
  SUBCASE("a dependency's") {}
  SUBCASE("open") {
    state.project = state.open = true;
    args = {"-DWHERE=" + outside.generic_string(), "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF"};
  }
  SUBCASE("not of a folder of the machine's") {
    state.project = true;
    args = {"-DWHERE=" + outside.generic_string()};
    left = false;
  }
  SUBCASE("not of a mud package's name in a dependency") {
    state.package_names = {"bar"};
    left = false;
  }
  const itest::Run run = configure(temp.path, "fetch_local", state, args);
  INFO(run.output);
  REQUIRE(run.requests.size() == 1);
  CHECK(run.requests[0].name == "bar");
  if (left) {
    CHECK(run.exit_code == 0);
    CHECK(contains(run.output, "-- R bar "));
    CHECK(contains(run.output, " added\n"));
    CHECK(run.requests[0].answer == Answer::library);
    CHECK(run.requests[0].found);
  } else {
    CHECK(run.exit_code != 0);
    CHECK(run.requests[0].answer == Answer::not_found);
  }
}

TEST_CASE("the project's Find module for a dependency still looks up the machine when open") {
  test::TempDir temp;
  const fs::path decoy = temp.path / "decoy";
  config_package(decoy, "Gadget", "1.0",
                 "find_package(Inner QUIET)\nset(GADGET_SAW_INNER \"${Inner_FOUND}\")\n" +
                     defines("Gadget::Gadget"));
  config_package(decoy, "Inner", "1.0", defines("Inner::Inner"));
  test::put(decoy / "include" / "beta.h", "");
  test::put(decoy / "include" / "extra.h", "");
  const fs::path prefix = temp.path / "store" / "beta";
  test::put(prefix / "include" / "beta.h", "");
  mud::HookState state;
  state.open = true;
  state.known.push_back(known("beta", prefix, "Beta"));
  const itest::Run run =
      configure(temp.path, "open_own_module", state,
                {"-DCMAKE_PREFIX_PATH=" + decoy.generic_string(),
                 "-DSTORE=" + prefix.generic_string()});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Beta_INCLUDE_DIR=store:/include"));
  // Also where the module names the only folders it wants.
  CHECK(printed(run, "Beta_PLACE=store:/include"));
  CHECK(printed(run, "EXTRA_INCLUDE_DIR=machine:/include"));
  CHECK(printed(run, "Gadget_FOUND=1 inner=1"));
  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].name == "Beta");
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(run.requests[1].name == "Gadget");
  CHECK(run.requests[1].answer == Answer::machine);
  CHECK(run.requests[2].name == "Inner");
  CHECK(run.requests[2].answer == Answer::machine);
}

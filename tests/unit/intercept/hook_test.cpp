// The hook inside real configures: one configure per test, against stand-in packages written
// into a temporary store. Rules: docs/contracts/interception.md.
#include "doctest/doctest.h"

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

TEST_CASE("allowlisted names go to CMake's own search, compared exactly") {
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
  CHECK(printed(run, "syslib_FOUND=0"));
  CHECK(printed(run, "Python3_FOUND=0"));

  REQUIRE(run.requests.size() == 5);
  CHECK(run.requests[0].answer == Answer::system);
  CHECK(run.requests[0].found);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"SysLib::SysLib"});
  CHECK(run.requests[1].answer == Answer::tool);
  CHECK(run.requests[1].found);
  CHECK(run.requests[2].answer == Answer::system);
  CHECK_FALSE(run.requests[2].found);
  CHECK(run.requests[3].answer == Answer::not_found);
  CHECK(run.requests[4].name == "Python3");
  CHECK(run.requests[4].answer == Answer::not_found);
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
      {"alpha", "file:/tmp/libs/alpha"},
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

  REQUIRE(run.requests.size() == 5);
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
  CHECK(run.requests[3].name == "Alpha");
  CHECK(run.requests[4].name == "Sys");
  CHECK(run.requests[4].answer == Answer::system);
  CHECK(run.requests[4].found);

  // Asked again, with the rejected target still defined: refused without a search.
  fs::remove_all(run.build);
  const itest::Run required =
      configure(temp.path, "store_confined", state, {"-DMUD_CASE_REQUIRED=ON"});
  INFO(required.output);
  CHECK(required.exit_code != 0);
  CHECK(contains(required.output, "mud: the store's copy of escape does not provide Escape"));
  CHECK_FALSE(contains(required.output, "R not reached"));
  REQUIRE(required.requests.size() == 6);
  CHECK(required.requests[5].answer == Answer::store_rejected);
  CHECK(required.requests[5].required);
  CHECK(required.requests[5].reason == run.requests[1].reason);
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

TEST_CASE("an unknown name the library ships its own Find module for goes to that module") {
  test::TempDir temp;
  test::put(temp.path / "decoy" / "cmake" / "FindOutside.cmake", "set(Outside_FOUND TRUE)\n");

  const itest::Run run = configure(temp.path, "library_module", mud::HookState{});
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "CMathX_FOUND=TRUE"));
  CHECK(printed(run, "OwnMissing_FOUND=FALSE"));
  CHECK(printed(run, "Outside_FOUND=0"));
  CHECK(printed(run, "cmathx_FOUND=0"));

  // Logged as the library's; to the rest of mud, the machine's answer or a refusal.
  const std::string log = test::get(temp.path / "hook" / "requests.json");
  CHECK(contains(log, R"("name":"CMathX","required":true)"));
  CHECK(contains(log, R"("answer":"library","found":true,"targets":["CMathX::CMathX"])"));
  CHECK(contains(log, R"("answer":"library","found":false)"));
  REQUIRE(run.requests.size() == 4);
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

TEST_CASE("the library's own Find module for an entry with dependencies gives way to its config") {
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
  CHECK(printed(run, "Vorbis=1 module="));
  CHECK(printed(run, "Shaper=TRUE module=TRUE"));
  REQUIRE(run.requests.size() == 3);
  CHECK(run.requests[0].name == "Vorbis");
  CHECK(run.requests[0].answer == Answer::store);
  CHECK(targets(run.requests[0]) == std::vector<std::string>{"Vorbis::vorbis"});
  CHECK(run.requests[1].name == "Ogg");
  CHECK(run.requests[2].name == "Shaper");
  CHECK(run.requests[2].answer == Answer::store);
  CHECK(targets(run.requests[2]) == std::vector<std::string>{"Shaper::Shaper"});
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
  for (const char* var : {"M_LIB", "X11_LIB", "OTHER_LIB", "X11_DIR", "BITS_DIR"}) {
    CHECK(printed(run, std::string(var) + "=found"));
  }
  for (const char* var : {"BROTLI_LIB", "GL_LIB", "NOCACHE_LIB", "BROTLI_DIR", "ZLIB_H"}) {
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
  const std::string log = test::get(temp.path / "hook" / "requests.json");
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
  // The module path is the library's again after the lookup.
  CHECK(printed(run, "CMAKE_MODULE_PATH=" + (decoy / "cmake").generic_string() + ";" +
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
  state.system_allowlist = {"LibEvent"};
  const itest::Run run = configure(temp.path, "stub_spelling", state);
  INFO(run.output);
  REQUIRE(run.exit_code == 0);
  CHECK(printed(run, "Libevent_FOUND=0"));
  CHECK(printed(run, "LibEvent_FOUND=1 decoy"));
  REQUIRE(run.requests.size() == 2);
  CHECK(run.requests[0].answer == Answer::not_found);
  CHECK(run.requests[1].answer == Answer::system);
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

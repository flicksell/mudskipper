// The intercept module outside CMake: the hook file, its input and log, and the configure
// arguments and environment of interception.md.
#include "doctest/doctest.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "intercept/intercept.hpp"
#include "util/embedded.hpp"
#include "util/hash.hpp"

namespace fs = std::filesystem;
using mud::Os;

TEST_CASE("install_hook writes the embedded hook under its content's id") {
  test::TempDir temp;
  const auto path = mud::install_hook(temp.path);
  REQUIRE(path.has_value());
  const std::string hook(*mud::embedded_file("src/intercept/mud-hook.cmake"));
  const std::string id = mud::sha256_hex(hook).substr(0, 16);
  CHECK(*path == temp.path / "hook" / ("mud-hook-" + id + ".cmake"));
  CHECK(test::get(*path) == hook);

  const auto again = mud::install_hook(temp.path);
  REQUIRE(again.has_value());
  CHECK(*again == *path);
  CHECK(test::names_in(temp.path / "hook").size() == 1);
}

TEST_CASE("write_hook_state removes the previous log; read_requests reads what is there") {
  test::TempDir temp;
  const fs::path dir = temp.path / "a" / "hook";
  test::put(dir / "requests.json", "[]");
  REQUIRE(mud::write_hook_state(dir, mud::HookState{}).has_value());
  CHECK_FALSE(fs::exists(dir / "requests.json"));

  const auto none = mud::read_requests(dir);
  REQUIRE(none.has_value());
  CHECK(none->empty());

  test::put(dir / "requests.json",
            R"([{"kind":"FetchContent","name":"fmt","required":true,"quiet":false,"mode":"",)"
            R"("version":"","url":"https://github.com/fmtlib/fmt","from":"/p/CMakeLists.txt",)"
            R"("answer":"store","found":true,"targets":["fmt::fmt"]}])");
  const auto one = mud::read_requests(dir);
  REQUIRE(one.has_value());
  REQUIRE(one->size() == 1);
  CHECK((*one)[0].kind == mud::Request::Kind::fetch_content);
  CHECK((*one)[0].url == "https://github.com/fmtlib/fmt");
  CHECK((*one)[0].targets == std::vector<std::string>{"fmt::fmt"});

  test::put(dir / "requests.json", "[{\"kind\":\"find_package\"");
  CHECK_FALSE(mud::read_requests(dir).has_value());
  test::put(dir / "requests.json",
            R"([{"kind":"find_package","name":"x","required":true,"quiet":false,"mode":"",)"
            R"("version":"","url":"","from":"","answer":"maybe","found":true,"targets":[]}])");
  CHECK_FALSE(mud::read_requests(dir).has_value());
}

TEST_CASE("write_hook_state refuses what the hook could not tell apart") {
  test::TempDir temp;
  mud::HookState twice;
  twice.known.resize(2);
  twice.known[0].name = "jpeg";
  twice.known[0].names = {{"JPEG", {}, false}};
  twice.known[1].name = "libjpeg-turbo";
  twice.known[1].names = {{"jpeg", {}, false}};
  CHECK_FALSE(mud::write_hook_state(temp.path, twice).has_value());

  mud::HookState separator;
  separator.system_allowlist = {"a;b"};
  CHECK_FALSE(mud::write_hook_state(temp.path, separator).has_value());
}

TEST_CASE("hook_arguments name the hook, its folder and the prefixes in order") {
  const fs::path hook = "/h/hook/mud-hook-0123456789abcdef.cmake";
  CHECK(mud::hook_arguments(hook, "/h/build/x.hook", {"/s/a", "/s/b"}) ==
        std::vector<std::string>{"-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=" + hook.string(),
                                 "-DMUD_HOOK_DIR=/h/build/x.hook",
                                 "-DCMAKE_PREFIX_PATH=/s/a;/s/b"});
  CHECK(mud::hook_arguments(hook, "/h/build/x.hook", {}).size() == 2);
}

TEST_CASE("hook_environment joins the .pc folders, or names an empty one") {
  test::TempDir temp;
  const auto some =
      mud::hook_environment(temp.path, {"/s/a/lib/pkgconfig", "/s/b/share/pkgconfig"});
  REQUIRE(some.has_value());
  CHECK(*some == std::map<std::string, std::string>{
                     {"PKG_CONFIG_LIBDIR", "/s/a/lib/pkgconfig:/s/b/share/pkgconfig"}});

  const auto none = mud::hook_environment(temp.path, {});
  REQUIRE(none.has_value());
  const fs::path empty = none->at("PKG_CONFIG_LIBDIR");
  CHECK(empty.string().starts_with(temp.path.string()));
  CHECK(fs::is_directory(empty));
  CHECK(fs::is_empty(empty));
}

TEST_CASE("dependency_default_options are the contract's, with Python only when chosen") {
  const std::map<std::string, std::string> base = {
      {"BUILD_SHARED_LIBS", "OFF"},
      {"BUILD_TESTING", "OFF"},
      {"CMAKE_INSTALL_LIBDIR", "lib"},
      {"CMAKE_POLICY_VERSION_MINIMUM", "3.5"},
      {"CPM_USE_LOCAL_PACKAGES", "ON"},
      {"FETCHCONTENT_FULLY_DISCONNECTED", "ON"},
  };
  CHECK(mud::dependency_default_options({}) == base);
  std::map<std::string, std::string> with_python = base;
  for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
    with_python[name] = "/usr/bin/python3";
  }
  CHECK(mud::dependency_default_options("/usr/bin/python3") == with_python);
}

TEST_CASE("offline_environment points every proxy at a closed port and git at local files") {
  test::TempDir temp;
  test::ScopedEnv home("MUD_HOME", temp.path.string());
  const auto env = mud::offline_environment();
  for (const char* name :
       {"HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"}) {
    CHECK(env.at(name) == "http://127.0.0.1:9");
  }
  CHECK(env.at("GIT_ALLOW_PROTOCOL") == "file");
  CHECK(env.at("GIT_CEILING_DIRECTORIES") == temp.path.string());
}

TEST_CASE("the allowlists") {
  CHECK(mud::system_allowlist(Os::macos) ==
        std::vector<std::string>{"Threads", "OpenGL", "OpenMP"});
  CHECK(mud::system_allowlist(Os::linux_os).size() == 13);
  CHECK(mud::system_allowlist(Os::linux_os).back() == "xkbcommon");
  CHECK(mud::tool_allowlist(false) == std::vector<std::string>{"PkgConfig", "Git", "Perl"});
  CHECK(mud::tool_allowlist(true) == std::vector<std::string>{"PkgConfig", "Git", "Perl", "Python3",
                                                              "Python", "PythonInterp"});
}

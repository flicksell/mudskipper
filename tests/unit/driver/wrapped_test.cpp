// Wrapped mode's readers: the scan of a top-level CMakeLists.txt, and CMake's File API reply and
// CTest's list of tests, against files captured from real runs (data/fileapi).
#include "doctest/doctest.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/wrapped.hpp"

namespace fs = std::filesystem;
using namespace mud::wrapped;

namespace {

const fs::path data = fs::path(MUD_TEST_DATA_DIR) / "unit" / "driver" / "data" / "fileapi";

using Strings = std::vector<std::string>;

// The tool allowlist without an interpreter (interception.md, "Allowlists").
const Strings tools = {"PkgConfig", "Git", "Perl"};

} // namespace

TEST_CASE("wrapped scan: project(), the minimum version and what is set before project()") {
  const Scan found = scan("# set(CMAKE_TOOLCHAIN_FILE x)\n"
                          "cmake_minimum_required(VERSION 3.15...3.28)\n"
                          "#[[ project(fake)\n set(CMAKE_CXX_COMPILER g++) ]]\n"
                          "set(CMAKE_TOOLCHAIN_FILE \"${CMAKE_SOURCE_DIR}/vcpkg.cmake\")\n"
                          "SET (CMAKE_CXX_COMPILER clang++)\n"
                          "Project(demo LANGUAGES CXX)\n"
                          "set(CMAKE_C_COMPILER gcc)\n");
  CHECK(found.has_project);
  CHECK(found.project_name == "demo");
  CHECK(found.min_version == "3.15");
  CHECK(found.set_before_project == Strings{"CMAKE_TOOLCHAIN_FILE", "CMAKE_CXX_COMPILER"});
}

TEST_CASE("wrapped scan: project_name comes from the first project() call only") {
  CHECK(scan("project(\"quoted-name\" VERSION 1.0)\nproject(second)\n").project_name ==
        "quoted-name");
  CHECK(scan("project(FirstCap)\nproject(second_lower)\n").project_name == "FirstCap");
  CHECK_FALSE(scan("project()\nproject(second)\n").project_name.has_value());
  CHECK_FALSE(scan("function(f)\n  project(inner)\nendfunction()\n").project_name.has_value());
}

TEST_CASE("wrapped scan: what is inside a block or a definition does not count") {
  const Scan found = scan("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)\n"
                          "  set(CMAKE_TOOLCHAIN_FILE vcpkg.cmake)\n"
                          "endif()\n"
                          "function(setup)\n  project(inner)\n  set(CMAKE_CXX_COMPILER x)\nendfunction()\n"
                          "message(\"project(no) ) #\")\n"
                          "set(OTHER [==[ ]] set(CMAKE_C_COMPILER cc) ]==])\n");
  CHECK_FALSE(found.has_project);
  CHECK_FALSE(found.min_version);
  CHECK(found.set_before_project.empty());

}

TEST_CASE("wrapped scan: block() is not a condition, and a project() call in a branch counts") {
  const Scan in_block = scan("block()\n"
                             "  set(CMAKE_TOOLCHAIN_FILE vcpkg.cmake)\n"
                             "endblock()\n"
                             "project(real)\n");
  CHECK(in_block.has_project);
  CHECK(in_block.project_name == "real");
  CHECK(in_block.set_before_project == Strings{"CMAKE_TOOLCHAIN_FILE"});

  const Scan after_fake_project = scan("if(FALSE)\n"
                                       "  project(fake)\n"
                                       "endif()\n"
                                       "set(CMAKE_CXX_COMPILER g++)\n"
                                       "project(real)\n");
  CHECK(after_fake_project.has_project);
  CHECK(after_fake_project.project_name == "real");
  CHECK(after_fake_project.set_before_project == Strings{"CMAKE_CXX_COMPILER"});

  // SkyEmu calls project() only in the branches of an if.
  const Scan branches = scan("cmake_minimum_required(VERSION 3.15)\n"
                             "if(MACOS OR IOS)\n"
                             "  project(SkyEmu OBJC C CXX)\n"
                             "  if(IOS)\n    set(CMAKE_C_FLAGS x)\n  endif()\n"
                             "else()\n"
                             "  project(SkyEmu C CXX)\n"
                             "endif()\n"
                             "if(NOT IOS)\n  find_package(OpenGL)\nendif()\n");
  CHECK(branches.has_project);
  CHECK(branches.project_name == "SkyEmu");
  CHECK(branches.before_project.empty());
}

TEST_CASE("wrapped scan: what runs before project() when project() is in a branch") {
  const auto before = [](const std::string& text) {
    Strings names;
    for (const BeforeProject& item : scan(text).before_project) {
      names.push_back(item.name + ":" + std::to_string(item.line));
    }
    return names;
  };
  // Every branch, with an else, calls project(): what follows the if runs after it.
  CHECK(before("if(A)\n  project(a)\nelseif(B)\n  project(b)\nelse()\n  project(c)\nendif()\n"
               "find_package(ZLIB)\n")
            .empty());
  // In a branch, what comes before that branch's project() call runs before it.
  CHECK(before("if(A)\n  find_package(ZLIB)\n  project(a)\n  find_library(L z)\nelse()\n"
               "  project(b)\nendif()\n") == Strings{"find_package:2"});
  // Without an else, or with a branch that does not call it, project() may not have run.
  CHECK(before("if(A)\n  project(a)\nendif()\nfind_package(ZLIB)\nproject(b)\n") ==
        Strings{"find_package:4"});
  CHECK(before("if(A)\n  project(a)\nelseif(B)\n  message(b)\nelse()\n  project(c)\nendif()\n"
               "find_path(P z.h)\n") == Strings{"find_path:8"});
  // A loop may run no times.
  CHECK(before("foreach(x IN LISTS L)\n  project(a)\nendforeach()\nfind_file(F z.h)\n") ==
        Strings{"find_file:4"});
  // Nested: the inner if decides for the outer branch it is in.
  CHECK(before("if(A)\n  if(B)\n    project(a)\n  else()\n    project(b)\n  endif()\nelse()\n"
               "  project(c)\nendif()\nfind_package(ZLIB)\n")
            .empty());
}

TEST_CASE("wrapped: newer compares huge version numbers without overflow") {
  CHECK(newer("999999999999999999999999999999.0", "4.1.2"));
  CHECK(newer("18446744073709551616.0", "4.1.2"));
  CHECK(newer("9223372036854775808.0", "4.1.2"));
  CHECK(newer("4.999999999999999999999999999999", "4.1.2"));
  CHECK_FALSE(newer("4.1.2", "999999999999999999999999999999.0"));
  CHECK_FALSE(newer("000000000000000000000000000004.1", "4.1.0"));
  const auto huge = check("cmake_minimum_required(VERSION 999999999999999999999999999999.0)\n"
                          "project(x)\n",
                          "CMakeLists.txt", "4.1.2", tools);
  REQUIRE_FALSE(huge.has_value());
  CHECK(huge.error().exit_code == mud::exit_failure);
}

TEST_CASE("wrapped: versions compare by number") {
  CHECK(newer("4.2", "4.1.2"));
  CHECK(newer("3.10", "3.9.6"));
  CHECK_FALSE(newer("3.5", "4.1.2"));
  CHECK_FALSE(newer("4.1", "4.1.0"));
  CHECK_FALSE(newer("4.1.2", "4.1.2-rc1"));
}

TEST_CASE("wrapped check: the errors of wrapped.md") {
  const auto error = [](const std::string& text, const std::string& version = "4.1.2") {
    auto result = check(text, "CMakeLists.txt", version, tools);
    REQUIRE_FALSE(result.has_value());
    return result.error();
  };
  CHECK(check("cmake_minimum_required(VERSION 3.20)\nproject(x)\n", "CMakeLists.txt", "4.1.2", tools));

  const mud::Error none = error("add_executable(x main.cpp)\n");
  CHECK(none.message == "`CMakeLists.txt` has no project() call");
  CHECK(none.exit_code == mud::exit_usage);

  const mud::Error toolchain = error("set(CMAKE_TOOLCHAIN_FILE t.cmake)\nproject(x)\n");
  CHECK(toolchain.message == "`CMakeLists.txt:1` sets CMAKE_TOOLCHAIN_FILE before project(), "
                             "which would replace mud's toolchain file");
  CHECK(toolchain.help.find("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)") != std::string::npos);
  CHECK(toolchain.exit_code == mud::exit_usage);

  const mud::Error compiler = error("cmake_minimum_required(VERSION 3.20)\nset(CMAKE_C_COMPILER gcc)\nproject(x)\n");
  CHECK(compiler.message ==
        "`CMakeLists.txt:2` sets CMAKE_C_COMPILER before project(), which would replace mud's compiler");

  const mud::Error version = error("cmake_minimum_required(VERSION 4.9)\nproject(x)\n");
  CHECK(version.message == "`CMakeLists.txt` requires CMake 4.9 or newer, and mud's CMake is 4.1.2");
  CHECK(version.help == "set MUD_CMAKE to a newer cmake");
  CHECK(version.exit_code == mud::exit_failure);
}

TEST_CASE("wrapped check: rejects escapes before top-level project() with file and line") {
  const auto must_reject = [](const std::string& body, const std::string& expected_loc,
                              const std::string& expected_part) {
    CAPTURE(body);
    const auto result = check(body, "CMakeLists.txt", "4.1.2", tools);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().exit_code == mud::exit_usage);
    CHECK(result.error().message.find(expected_loc) != std::string::npos);
    CHECK(result.error().message.find(expected_part) != std::string::npos);
    CHECK_FALSE(result.error().help.empty());
  };

  for (const char* cmd : {"find_package(ZLIB REQUIRED)", "find_library(Z z)",
                          "find_path(I zlib.h)", "find_file(F zlib.h)", "find_program(P gcc)"}) {
    must_reject("cmake_minimum_required(VERSION 3.20)\n" + std::string(cmd) + "\nproject(x)\n",
                "`CMakeLists.txt:2`", std::string(cmd).substr(0, std::string(cmd).find('(')));
  }

  must_reject("cmake_minimum_required(VERSION 3.20)\n"
              "include(FetchContent)\n"
              "FetchContent_MakeAvailable(foo)\n"
              "project(x)\n",
              "`CMakeLists.txt:3`", "FetchContent_MakeAvailable");
  must_reject("cmake_minimum_required(VERSION 3.20)\n"
              "include(FetchContent)\n"
              "FetchContent_Populate(foo)\n"
              "project(x)\n",
              "`CMakeLists.txt:3`", "FetchContent_Populate");
  // include(FetchContent) before project() with the fetch after project() is fine.
  CHECK(check("cmake_minimum_required(VERSION 3.20)\n"
              "include(FetchContent)\n"
              "project(x)\n"
              "FetchContent_MakeAvailable(foo)\n",
              "CMakeLists.txt", "4.1.2", tools));

  for (const char* var :
       {"CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_PROJECT_INCLUDE",
        "CMAKE_PROJECT_INCLUDE_BEFORE", "CMAKE_TOOLCHAIN_FILE", "CMAKE_C_COMPILER",
        "CMAKE_CXX_COMPILER", "CMAKE_IGNORE_PREFIX_PATH", "CMAKE_IGNORE_PATH",
        "CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH", "CMAKE_FIND_ROOT_PATH", "CMAKE_PREFIX_PATH"}) {
    must_reject("cmake_minimum_required(VERSION 3.20)\n\nset(" + std::string(var) +
                    " \"\")\nproject(x)\n",
                "`CMakeLists.txt:3`", var);
  }

  // block() does not hide a toolchain or search escape; if(FALSE) project() does not end scan.
  must_reject("block()\n  set(CMAKE_TOOLCHAIN_FILE x.cmake)\nendblock()\nproject(x)\n",
              "`CMakeLists.txt:2`", "CMAKE_TOOLCHAIN_FILE");
  must_reject("if(FALSE)\n  project(fake)\nendif()\nfind_package(ZLIB REQUIRED)\nproject(real)\n",
              "`CMakeLists.txt:4`", "find_package");

  // A library looked up in a condition escapes as much as one outside it.
  must_reject("if(USE_ZLIB)\n  find_package(ZLIB 1.2 REQUIRED)\nendif()\nproject(x)\n",
              "`CMakeLists.txt:2`", "find_package");
  // A tool may be looked up before project(), by find_package only: upx looks Git up in an if.
  CHECK(check("cmake_minimum_required(VERSION 3.10)\n"
              "if(IS_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}/.git\")\n"
              "  find_package(Git)\n"
              "  if(GIT_FOUND)\n    execute_process(COMMAND \"${GIT_EXECUTABLE}\" describe)\n"
              "  endif()\n"
              "endif()\n"
              "project(upx VERSION 5.0 LANGUAGES C CXX)\n",
              "CMakeLists.txt", "4.1.2", tools));
  must_reject("find_package(Git)\nfind_package(ZLIB REQUIRED)\nproject(x)\n",
              "`CMakeLists.txt:2`", "find_package");
  must_reject("find_program(GIT git)\nproject(x)\n", "`CMakeLists.txt:1`", "find_program");
  // Compared exactly, as the hook compares the allowlist; Python only with an interpreter.
  must_reject("find_package(git REQUIRED)\nproject(x)\n", "`CMakeLists.txt:1`", "find_package");
  must_reject("find_package(Python3 REQUIRED)\nproject(x)\n", "`CMakeLists.txt:1`",
              "find_package");
  CHECK(check("find_package(Python3 REQUIRED)\nproject(x)\n", "CMakeLists.txt", "4.1.2",
              Strings{"Git", "Python3"}));
}

TEST_CASE("wrapped check: an optional lookup before project() is let through, as not found") {
  // OpenRCT2 looks for CCache in an if that is on by default; a compiler cache is a tool.
  const std::string openrct2 = "cmake_minimum_required(VERSION 3.20)\n"
                               "option(USE_CCACHE \"\" ON)\n"
                               "if(USE_CCACHE)\n"
                               "  find_package(CCache)\n"
                               "endif()\n"
                               "project(preproj C)\n";
  const Strings with_caches = {"PkgConfig", "Git", "CCache", "ccache", "sccache"};
  CHECK(check(openrct2, "CMakeLists.txt", "4.1.2", with_caches));
  CHECK(not_found_before_project(scan(openrct2), with_caches).empty());
  // Not a tool: let through all the same, and answered "not found".
  CHECK(check(openrct2, "CMakeLists.txt", "4.1.2", tools));
  const auto answered = not_found_before_project(scan(openrct2), tools);
  REQUIRE(answered.size() == 1);
  CHECK(answered[0].package == "CCache");
  CHECK(answered[0].line == 4);

  // Each name once, in order; tools and lookups after project() are not among them.
  const Scan found = scan("find_package(ZLIB)\nfind_package(Git)\nfind_package(PNG QUIET)\n"
                          "find_package(ZLIB 1.2)\nproject(x)\nfind_package(BZip2)\n");
  const auto names = not_found_before_project(found, tools);
  REQUIRE(names.size() == 2);
  CHECK(names[0].package == "ZLIB");
  CHECK(names[1].package == "PNG");
  CHECK_FALSE(found.before_project[0].required);

  // A name mud cannot know before the configure is refused, optional or not.
  const auto refused = check("find_package(${DEP})\nproject(x)\n", "CMakeLists.txt", "4.1.2",
                             tools);
  CHECK_FALSE(refused);
  // A required lookup is refused, and the help says why.
  const auto required = check("find_package(ZLIB REQUIRED)\nproject(x)\n", "CMakeLists.txt",
                              "4.1.2", tools);
  REQUIRE_FALSE(required);
  CHECK(required.error().help.find("optional") != std::string::npos);

  // find_program of a compiler cache is a tool lookup; of anything else it is refused.
  CHECK(check("find_program(CCACHE_PROGRAM ccache)\nproject(x)\n", "CMakeLists.txt", "4.1.2",
              tools));
  CHECK(check("find_program(CACHE NAMES sccache ccache DOC \"a cache\")\nproject(x)\n",
              "CMakeLists.txt", "4.1.2", tools));
  CHECK_FALSE(check("find_program(CACHE NAMES ccache gcc)\nproject(x)\n", "CMakeLists.txt",
                    "4.1.2", tools));
}

TEST_CASE("wrapped: the executables of a captured File API reply") {
  test::TempDir build;
  CHECK_FALSE(has_reply(build.path));
  CHECK_FALSE(executables(build.path));

  const fs::path reply = build.path / ".cmake" / "api" / "v1" / "reply";
  fs::create_directories(reply);
  for (const auto& entry : fs::directory_iterator(data / "reply")) {
    fs::copy_file(entry.path(), reply / entry.path().filename());
  }
  CHECK(query_file(build.path) ==
        build.path / ".cmake" / "api" / "v1" / "query" / "client-mud" / "codemodel-v2");
  CHECK(has_reply(build.path));

  auto found = executables(build.path);
  REQUIRE(found);
  REQUIRE(found->size() == 3); // the static library is not one
  CHECK((*found)[0].name == "app");
  CHECK((*found)[0].file == build.path / "app");
  CHECK((*found)[1].name == "tool");
  CHECK((*found)[1].file == build.path / "bin" / "demo-tool");
  CHECK((*found)[2].name == "unit");

  // Only the latest index file counts, and one without our reply means there is none.
  test::put(reply / "index-2026-12-18T20-06-41-0911.json", "{\"reply\": {}}");
  CHECK_FALSE(has_reply(build.path));
}

TEST_CASE("wrapped: the tests of a captured CTest list") {
  auto tests = parse_tests(test::get(data / "ctest.json"));
  REQUIRE(tests);
  REQUIRE(tests->size() == 2);
  CHECK((*tests)[0].name == "unit");
  CHECK((*tests)[0].command == "/work/build/unit");
  CHECK((*tests)[1].name == "with space");

  auto empty = parse_tests("{\"kind\": \"ctestInfo\", \"tests\": [{\"name\": \"t\"}]}");
  REQUIRE(empty);
  CHECK(empty->front().command.empty());
  CHECK_FALSE(parse_tests("not json"));
}

TEST_CASE("wrapped: diagnose_configure_failure explains missing find_package and FetchContent") {
  mud::NameMap map;
  map.by_find = {{"fmt", "fmt"}, {"png", "libpng"}, {"libpng", "libpng"}};
  map.by_url = {{"github.com/fmtlib/fmt", {{"fmt", ""}}}};

  const auto make_find = [](std::string name, bool required,
                            mud::Request::Answer answer = mud::Request::Answer::not_found,
                            bool found = false) {
    mud::Request req;
    req.kind = mud::Request::Kind::find_package;
    req.name = std::move(name);
    req.required = required;
    req.answer = answer;
    req.found = found;
    return req;
  };
  const auto make_fetch = [](std::string name, std::string url) {
    mud::Request req;
    req.kind = mud::Request::Kind::fetch_content;
    req.name = std::move(name);
    req.url = std::move(url);
    req.required = true;
    req.answer = mud::Request::Answer::not_found;
    req.found = false;
    return req;
  };

  // No required failures -> nothing diagnosed.
  CHECK_FALSE(diagnose_configure_failure("app", {}, map, mud::Os::linux_os).has_value());
  CHECK_FALSE(diagnose_configure_failure("app", {make_find("fmt", false)}, map, mud::Os::linux_os).has_value());
  CHECK_FALSE(diagnose_configure_failure(
                  "app", {make_find("Perl", true, mud::Request::Answer::tool, true)}, map,
                  mud::Os::linux_os)
                  .has_value());

  // A build tool that is not installed (doxygen: FLEX, BISON).
  const auto flex_err = diagnose_configure_failure(
      "app", {make_find("FLEX", true, mud::Request::Answer::tool)}, map, mud::Os::linux_os,
      "ID=ubuntu\n");
  REQUIRE(flex_err);
  CHECK(flex_err->exit_code == mud::exit_failure);
  CHECK(flex_err->message == "`app` needs `flex`, which is not installed");
  CHECK(flex_err->help == "sudo apt install flex; if this machine has it outside /usr/bin and "
                          "/bin, add `from-machine = [\"FLEX\"]` under [cmake]");
  // pkg-config is never left to the machine: its program is mud's choice.
  const auto pkg_config_err = diagnose_configure_failure(
      "app", {make_find("PkgConfig", true, mud::Request::Answer::tool)}, map, mud::Os::linux_os,
      "ID=ubuntu\n");
  REQUIRE(pkg_config_err);
  CHECK(pkg_config_err->message == "`app` needs `pkg-config`, which is not installed");
  CHECK(pkg_config_err->help == "sudo apt install pkg-config");
  // macOS: the Xcode command line tools' flex, or Homebrew's left to the machine.
  const auto mac_flex = diagnose_configure_failure(
      "app", {make_find("FLEX", true, mud::Request::Answer::tool)}, map, mud::Os::macos);
  REQUIRE(mac_flex);
  CHECK(mac_flex->help.find("xcode-select --install") != std::string::npos);
  CHECK(mac_flex->help.find("`from-machine = [\"FLEX\"]`") != std::string::npos);
  // Windows (thrift): WinFlexBison, which the search finds on PATH.
  const auto win_flex = diagnose_configure_failure(
      "app", {make_find("FLEX", true, mud::Request::Answer::tool)}, map, mud::Os::windows);
  REQUIRE(win_flex);
  CHECK(win_flex->help.find("winget install WinFlexBison.win_flex_bison") != std::string::npos);
  // A CMake module that finds programs only (webview's Doxygen, Cataclysm-DDA's Gettext), and a
  // project's own module that does (Dolphin's FindPowerShell.cmake), name the program.
  const auto doxygen = diagnose_configure_failure(
      "app", {make_find("Doxygen", true, mud::Request::Answer::tool)}, map, mud::Os::macos);
  REQUIRE(doxygen);
  CHECK(doxygen->message == "`app` needs `doxygen`, which is not installed");
  CHECK(doxygen->help == "install it with `brew install doxygen`, and add `from-machine = "
                         "[\"Doxygen\"]` under [cmake]: builds see only /usr/bin and /bin");
  // Doxygen is there and its `dot`, which is Graphviz's, is not: the parts asked for are named.
  mud::Request with_dot = make_find("Doxygen", true, mud::Request::Answer::tool);
  with_dot.components = {"dot"};
  const auto dot = diagnose_configure_failure("app", {with_dot}, map, mud::Os::macos);
  REQUIRE(dot);
  CHECK(dot->message == "`app` needs `doxygen` with `dot`, which this machine does not have");
  // Python's development files may be installed where an isolated build does not look.
  mud::Request python = make_find("Python", true, mud::Request::Answer::tool);
  python.components = {"Interpreter", "Development"};
  const auto embeds = diagnose_configure_failure("app", {python}, map, mud::Os::linux_os, "ID=ubuntu\n");
  REQUIRE(embeds);
  CHECK(embeds->message == "`app` needs Python's development files, which an isolated build did not find");
  CHECK(embeds->help == "add `from-machine = [\"Python\"]` under [cmake], which lets it search this machine "
                        "for Python; if they are not installed: sudo apt install python3-dev");
  python.name = "Python3";
  python.components = {"Development.Module"};
  const auto extends = diagnose_configure_failure("app", {python}, map, mud::Os::macos);
  REQUIRE(extends);
  CHECK(extends->help == "add `from-machine = [\"Python3\"]` under [cmake], which lets it search this machine "
                         "for Python");
  python.components = {"Interpreter"};
  const auto runs = diagnose_configure_failure("app", {python}, map, mud::Os::linux_os, "ID=ubuntu\n");
  REQUIRE(runs);
  CHECK(runs->help.starts_with("sudo apt install python3;"));
  // Without an interpreter its names are not on the tool allowlist.
  python.answer = mud::Request::Answer::not_found;
  const auto lacks = diagnose_configure_failure("app", {python}, map, mud::Os::linux_os, "ID=arch\n");
  REQUIRE(lacks);
  CHECK(lacks->message.starts_with("`app` needs `python3`"));
  CHECK(lacks->help.starts_with("sudo pacman -S python;"));
  const auto gettext = diagnose_configure_failure(
      "app", {make_find("Gettext", true, mud::Request::Answer::tool)}, map, mud::Os::linux_os,
      "ID=ubuntu\n");
  REQUIRE(gettext);
  CHECK(gettext->message == "`app` needs `msgfmt`, which is not installed");
  CHECK(gettext->help.starts_with("sudo apt install gettext"));
  const auto powershell = diagnose_configure_failure(
      "app", {make_find("PowerShell", true, mud::Request::Answer::tool)}, map, mud::Os::windows);
  REQUIRE(powershell);
  CHECK(powershell->message == "`app` needs `powershell`, which is not installed");

  // find_package mapped to the index (same name and aliased CMake name).
  const auto fmt_err = diagnose_configure_failure("app", {make_find("fmt", true)}, map, mud::Os::linux_os);
  REQUIRE(fmt_err);
  CHECK(fmt_err->exit_code == mud::exit_failure);
  CHECK(fmt_err->message == "`app` requires the CMake package `fmt`, which is in the index");
  CHECK(fmt_err->help == "add it with: mud add fmt, or leave it to this machine with "
                        "`from-machine = [\"fmt\"]` under [cmake]");

  const auto png_err = diagnose_configure_failure("app", {make_find("PNG", true)}, map, mud::Os::linux_os);
  REQUIRE(png_err);
  CHECK(png_err->message ==
        "`app` requires the CMake package `PNG`, which is in the index as `libpng`");
  CHECK(png_err->help == "add it with: mud add libpng, or leave it to this machine with "
                        "`from-machine = [\"PNG\"]` under [cmake]");

  // find_package mapped to nothing.
  const auto unknown_err = diagnose_configure_failure("app", {make_find("MyLib", true)}, map, mud::Os::linux_os);
  REQUIRE(unknown_err);
  CHECK(unknown_err->exit_code == mud::exit_failure);
  CHECK(unknown_err->message ==
        "`app` requires the CMake package `MyLib`, which is neither a dependency nor in the index");
  CHECK(unknown_err->help == "add it with: mud add mylib --git <url>, or leave it to this "
                            "machine with `from-machine = [\"MyLib\"]` under [cmake]");

  // FetchContent mapped by URL to the index.
  const auto fc_idx = diagnose_configure_failure(
      "app", {make_fetch("fmt_dep", "https://github.com/fmtlib/fmt.git")}, map, mud::Os::linux_os);
  REQUIRE(fc_idx);
  CHECK(fc_idx->message == "`app` fetches `fmt_dep` from https://github.com/fmtlib/fmt.git, "
                           "which is in the index as `fmt`");
  CHECK(fc_idx->help == "add it with: mud add fmt");

  // FetchContent whose URL maps to nothing never falls back to name.
  const auto fc_fork = diagnose_configure_failure(
      "app", {make_fetch("fmt", "https://example.invalid/fork/fmt.git")}, map, mud::Os::linux_os);
  REQUIRE(fc_fork);
  CHECK(fc_fork->message == "`app` fetches `fmt` from https://example.invalid/fork/fmt.git, "
                            "which is neither a dependency nor in the index");
  CHECK(fc_fork->help == "add it with: mud add fmt --git https://example.invalid/fork/fmt.git");

  // FetchContent of a repository index packages share, told apart by tag or name.
  map.by_url["github.com/msgpack/msgpack-c"] = {{"msgpack-c", "c-"}, {"msgpack-cxx", "cpp-"}};
  map.by_find["msgpack-cxx"] = "msgpack-cxx";
  mud::Request by_tag = make_fetch("msgpack", "https://github.com/msgpack/msgpack-c.git");
  by_tag.ref = "cpp-6.1.0";
  const auto fc_tag = diagnose_configure_failure("app", {by_tag}, map, mud::Os::linux_os);
  REQUIRE(fc_tag);
  CHECK(fc_tag->message == "`app` fetches `msgpack` from https://github.com/msgpack/msgpack-c.git, "
                           "which is in the index as `msgpack-cxx`");
  by_tag.ref = "v6.1.0";
  const auto fc_neither = diagnose_configure_failure("app", {by_tag}, map, mud::Os::linux_os);
  REQUIRE(fc_neither);
  CHECK(fc_neither->message ==
        "`app` fetches `msgpack` from https://github.com/msgpack/msgpack-c.git at `v6.1.0`, a "
        "repository that index packages `msgpack-c` and `msgpack-cxx` share; neither its GIT_TAG "
        "nor its name says which it means");
  CHECK(fc_neither->help.find("`cpp-` for `msgpack-cxx`") != std::string::npos);

  // FetchContent with an archive URL suggests --url.
  const auto fc_arch = diagnose_configure_failure(
      "app", {make_fetch("Custom", "https://example.invalid/custom-1.0.tar.gz")}, map, mud::Os::linux_os);
  REQUIRE(fc_arch);
  CHECK(fc_arch->help ==
        "add it with: mud add custom --url https://example.invalid/custom-1.0.tar.gz");

  // store-rejected required lookup names version and components.
  mud::Request rejected = make_find("PNG", true, mud::Request::Answer::store_rejected);
  rejected.version = "1.7";
  rejected.components = {"apng"};
  const auto rej_err = diagnose_configure_failure("app", {rejected}, map, mud::Os::linux_os);
  REQUIRE(rej_err);
  CHECK(rej_err->message == "`app` requires `PNG` version 1.7 with components apng, which the "
                            "built `libpng` does not satisfy");
  rejected.version.clear();
  rejected.components.clear();
  rejected.reason = "the store's copy of libpng does not provide PNG: PNG_LIBRARY names "
                    "/opt/lib/libpng.a, which is outside the store";
  const auto mixed = diagnose_configure_failure("app", {rejected}, map, mud::Os::linux_os);
  REQUIRE(mixed);
  CHECK(mixed->message == "`app` requires `PNG`, which was mixed with a copy from elsewhere");
  CHECK(mixed->help == rejected.reason);

  // One that lacks components other packages provide names those packages, and says why.
  mud::NameMap parts;
  parts.by_find = {{"qt6", "qt"}, {"qt6svg", "qtsvg"}, {"qt6linguisttools", "qttools"}};
  mud::Request qt = make_find("Qt6", true, mud::Request::Answer::store_rejected);
  qt.components = {"Svg", "LinguistTools"};
  qt.message = "Failed to find Qt component \"Svg\"";
  mud::Request svg = make_find("Qt6Svg", false);
  svg.depth = 1;
  const auto parts_err = diagnose_configure_failure("app", {qt, svg}, parts, mud::Os::linux_os);
  REQUIRE(parts_err);
  CHECK(parts_err->message ==
        "`app` requires `Qt6` with components Svg, LinguistTools, which the built `qt` does not "
        "satisfy: Failed to find Qt component \"Svg\"");
  CHECK(parts_err->help ==
        "add what it lacks with: mud add qtsvg qttools");

  // Another version of it, when the index has one with the first number asked for.
  mud::NameMap versions;
  versions.by_find = {{"fmt", "fmt"}, {"sfml", "sfml"}};
  versions.versions = {{"fmt", {"11.1.0", "11.2.0", "12.2.1"}}, {"sfml", {"3.1.0"}}};
  versions.in_use = {{"fmt", "12.2.1"}, {"sfml", "3.1.0"}};
  mud::Request asked = make_find("fmt", true, mud::Request::Answer::store_rejected);
  const auto help_for = [&](std::string name, std::string version) {
    asked.name = std::move(name);
    asked.version = std::move(version);
    const auto error = diagnose_configure_failure("app", {asked}, versions, mud::Os::linux_os);
    REQUIRE(error);
    return error->help;
  };
  CHECK(help_for("fmt", "11") == "the index also has `fmt` 11.2.0: `mud remove fmt`, then "
                                 "`mud add fmt@11.2.0`");
  CHECK(help_for("fmt", "11.1.0...11.9") == "the index also has `fmt` 11.1.0: `mud remove fmt`, "
                                            "then `mud add fmt@11.1.0`");
  CHECK(help_for("SFML", "2.5") == "the index has no version 2 of `sfml`: it can stay on this "
                                   "machine, and other libraries still move to mud");
  // The version is not what is wrong.
  const std::string other = "mud builds one version of each package; check the version or "
                            "components required";
  CHECK(help_for("fmt", "12.1") == other);
  CHECK(help_for("SFML", "") == other);
  versions.in_use["fmt"] = "11.2.0";
  CHECK(help_for("fmt", "11.2") == other);

  // Missing required system package uses distro install help.
  const auto sys_err = diagnose_configure_failure(
      "app", {make_find("X11", true, mud::Request::Answer::system)}, map, mud::Os::linux_os, "ID=ubuntu\n");
  REQUIRE(sys_err);
  CHECK(sys_err->message == "`app` requires `X11`, a system package that is not installed");
  CHECK(sys_err->help == "sudo apt install libx11-dev");
}

TEST_CASE("wrapped: the line of a FetchContent declaration") {
  const std::string text = "# FetchContent_Declare(googletest URL x)\n"
                           "include(FetchContent)\n"
                           "set(s \"FetchContent_Declare(googletest\")\n"
                           "fetchcontent_declare(other GIT_REPOSITORY y)\n"
                           "FetchContent_Declare(\n"
                           "  GoogleTest\n"
                           "  GIT_REPOSITORY https://github.com/google/googletest\n"
                           ")\n"
                           "FetchContent_Declare(googletest URL z)\n";
  CHECK(declaration_line(text, "googletest") == 5u);
  CHECK(declaration_line(text, "OTHER") == 4u);
  CHECK_FALSE(declaration_line(text, "fmt").has_value());
}

TEST_CASE("wrapped: the sources FetchContent declarations name") {
  const std::string text = "# FetchContent_Declare(a URL https://commented.example/a.tar.gz)\n"
                           "FetchContent_Declare(\n"
                           "  GoogleTest\n"
                           "  GIT_REPOSITORY \"https://github.com/google/googletest\"\n"
                           "  GIT_TAG v1.17.0\n"
                           ")\n"
                           "FetchContent_Declare(b URL https://example.com/b.tar.gz URL_HASH SHA256=00)\n"
                           "FetchContent_Declare(c GIT_TAG main)\n"
                           "ExternalProject_Add(d URL https://example.com/d.tar.gz)\n";
  CHECK(declared_sources(text) == std::vector<std::string>{"https://github.com/google/googletest",
                                                           "https://example.com/b.tar.gz"});
}

TEST_CASE("wrapped: FetchContent declarations as the project's files write them") {
  const std::string text = "# FetchContent_Declare(a URL https://commented.example/a.tar.gz)\n"
                           "FetchContent_Declare(GoogleTest GIT_REPOSITORY \"https://g/gt\"\n"
                           "  GIT_TAG ${GT_TAG})\n"
                           "FetchContent_Declare(b URL https://e/b.tar.gz URL_HASH SHA256=00)\n"
                           "FetchContent_Declare(c URL https://e/c.zip URL_MD5 ab)\n"
                           "FetchContent_Declare(d GIT_TAG main)\n";
  const std::vector<mud::Declaration> found = written_declarations(text);
  REQUIRE(found.size() == 3);
  CHECK(found[0].name == "GoogleTest");
  CHECK(found[0].url == "https://g/gt");
  CHECK(found[0].git);
  CHECK(found[0].ref == "${GT_TAG}");
  CHECK_FALSE(found[1].git);
  CHECK(found[1].hash == "SHA256=00");
  CHECK(found[2].hash == "MD5=ab");
}

TEST_CASE("wrapped: a configure's errors about changing an imported target") {
  const std::string output =
      "-- Configuring done\n"
      "CMake Error at externals/spdlog/cmake/fmtlib.cmake:25 (target_compile_options):\n"
      "  target_compile_options may only set INTERFACE properties on INTERFACE\n"
      "  targets\n"
      "Call Stack (most recent call first):\n"
      "  externals/spdlog/CMakeLists.txt:80 (include)\n"
      "\n"
      "CMake Error at CMakeLists.txt:11 (target_link_libraries):\r\n"
      "  IMPORTED library can only be used with the INTERFACE keyword of\r\n"
      "  target_link_libraries\r\n"
      "CMake Error at /abs/CMakeLists.txt:7 (target_include_directories):\n"
      "  Cannot specify include directories for imported target \"GTest::gtest\".\n"
      "CMake Error at CMakeLists.txt:17 (install):\n"
      "  install TARGETS given target \"gtest\" which does not exist.\n"
      "CMake Error at CMakeLists.txt:20 (message):\n"
      "  something else\n";
  const std::vector<ImportedTargetChange> changes = imported_target_changes(output);
  REQUIRE(changes.size() == 4);
  CHECK(changes[0].file == "externals/spdlog/cmake/fmtlib.cmake");
  CHECK(changes[0].line == 25);
  CHECK(changes[0].target.empty());
  CHECK(changes[1].file == "CMakeLists.txt");
  CHECK(changes[1].line == 11);
  CHECK(changes[1].target.empty());
  CHECK(changes[2].file == "/abs/CMakeLists.txt");
  CHECK(changes[2].target == "GTest::gtest");
  CHECK(changes[3].line == 17);
  CHECK(changes[3].target == "gtest");
  CHECK_FALSE(changes[2].absent);
  CHECK(imported_target_changes("CMake Error at x:y (z):\n  target_sources may only set "
                                "INTERFACE properties on IMPORTED targets\n")
            .empty());
}

TEST_CASE("wrapped: a configure's errors about a target that does not exist") {
  const std::string output =
      "CMake Error at cmake/MiMalloc.cmake:116 (target_compile_options):\n"
      "  Cannot specify compile options for target \"mimalloc\" which is not built by\n"
      "  this project.\n"
      "Call Stack (most recent call first):\n"
      "  CMakeLists.txt:35 (include)\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:3 (set_target_properties):\n"
      "  set_target_properties Can not find target to add properties to: a1\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:4 (add_executable):\n"
      "  Error evaluating generator expression:\n"
      "\n"
      "    $<TARGET_OBJECTS:a2>\n"
      "\n"
      "  Objects of target \"a2\" referenced but no such target exists.\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:5 (add_custom_command):\n"
      "  Error evaluating generator expression:\n"
      "\n"
      "    $<TARGET_FILE:a3>\n"
      "\n"
      "  No target \"a3\"\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:6 (target_link_libraries):\n"
      "  Target \"app\" links to:\n"
      "\n"
      "    ns::a4\n"
      "\n"
      "  but the target was not found.  Possible reasons include:\n"
      "\n"
      "    * There is a typo in the target name.\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:7 (add_dependencies):\n"
      "  The dependency target \"a5\" of target \"app\" does not exist.\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:8 (get_target_property):\n"
      "  get_target_property() called with non-existent target \"a6\".\n"
      "\n\n"
      "CMake Error at CMakeLists.txt:9 (add_library):\n"
      "  add_library cannot create ALIAS target \"ns::x\" because target \"a7\" does not\n"
      "  already exist.\n"
      "\n"
      "-- Configuring incomplete, errors occurred!\n";
  std::vector<std::string> targets;
  for (const ImportedTargetChange& change : imported_target_changes(output)) {
    CHECK(change.absent);
    targets.push_back(change.target);
  }
  CHECK(targets == std::vector<std::string>{"mimalloc", "a1", "a2", "a3", "ns::a4", "a5", "a6",
                                            "a7"});
}

TEST_CASE("wrapped: whether a CMake file makes a target") {
  const std::string text = "if(MI_BUILD_SHARED)\n  add_library(mimalloc SHARED ${sources})\n"
                           "endif()\nadd_library(ns::mi ALIAS mimalloc)\n"
                           "# add_library(gone STATIC a.c)\nadd_executable(tool tool.c)\n";
  CHECK(makes_target(text, "mimalloc"));
  CHECK(makes_target(text, "ns::mi"));
  CHECK(makes_target(text, "tool"));
  CHECK_FALSE(makes_target(text, "gone"));
  CHECK_FALSE(makes_target(text, "SHARED"));
}

TEST_CASE("wrapped: the first argument of the call at a line") {
  const std::string text = "FetchContent_MakeAvailable(fmt)\n"
                           "set_target_properties(fmt PROPERTIES FOLDER x)\n"
                           "target_compile_options(\n"
                           "  gmock # the mock library\n"
                           "  PRIVATE -w)\n"
                           "target_compile_options(${t} PRIVATE -w)\n";
  CHECK(first_argument(text, 2) == "fmt");
  CHECK(first_argument(text, 3) == "gmock");
  CHECK(first_argument(text, 4).empty());
  CHECK(first_argument(text, 6).empty());
  CHECK(first_argument(text, 9).empty());
}

TEST_CASE("wrapped: the declared package whose store answer made a target") {
  mud::Request fmt;
  fmt.kind = mud::Request::Kind::fetch_content;
  fmt.answer = mud::Request::Answer::store;
  fmt.package = "fmt";
  fmt.targets = {"fmt::fmt", "fmt::fmt-header-only"};
  mud::Request gtest = fmt;
  gtest.package = "googletest";
  gtest.targets = {"GTest::gtest", "GTest::gmock"};
  mud::Request found = fmt;
  found.kind = mud::Request::Kind::find_package;
  found.package = "zlib";
  found.targets = {"ZLIB::ZLIB"};
  const std::vector<mud::Request> requests = {fmt, gtest, found};
  const std::map<std::string, std::vector<std::string>> declared = {
      {"fmt", {}}, {"googletest", {"gmock_main"}}, {"zlib", {}}};
  CHECK(declared_owner("fmt", requests, declared) == "fmt");
  CHECK(declared_owner("fmt::fmt-header-only", requests, declared) == "fmt");
  CHECK(declared_owner("gmock", requests, declared) == "googletest");
  CHECK(declared_owner("gmock_main", requests, declared) == "googletest");
  CHECK_FALSE(declared_owner("ZLIB", requests, declared));
  CHECK_FALSE(declared_owner("mock", requests, declared));
  // Only declared packages: one mud.toml names is not built in the project's tree.
  CHECK_FALSE(declared_owner("fmt", requests, {{"googletest", {}}}));
}

TEST_CASE("wrapped: a project that brings a vcpkg of its own") {
  using mud::wrapped::brings_own_vcpkg;
  const std::string own = "if(USE)\n  set(CMAKE_TOOLCHAIN_FILE \"${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts"
                          "/buildsystems/vcpkg.cmake\"\n    CACHE STRING \"\")\nendif()\n";
  CHECK(brings_own_vcpkg(own));
  CHECK_FALSE(brings_own_vcpkg("# " + own.substr(own.find("set("), 30) + "\nproject(p)\n"));
  CHECK_FALSE(brings_own_vcpkg("set(CMAKE_TOOLCHAIN_FILE ndk/android.toolchain.cmake)\n"));
  // The user's when there is one, else the project's.
  CHECK_FALSE(brings_own_vcpkg(
      own + "if(DEFINED ENV{VCPKG_ROOT})\n  set(CMAKE_TOOLCHAIN_FILE "
            "\"$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake\")\nendif()\n"));
}

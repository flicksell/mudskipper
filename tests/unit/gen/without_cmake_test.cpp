// Files that are filled in, the commands of tests, how a test links the library, and include folders:
// generated-cmake.md, "Files that are filled in" and "Structure of `CMakeLists.txt`".
#include <string>

#include "doctest/doctest.h"
#include "gen/gen.hpp"
#include "gen/install.hpp"

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// Package `app` with `rest` in its mud.toml, `files`, and a template of `text` for each of `filled`.
mud::Package package_of(const std::string& rest, std::vector<std::string> files,
                        const std::vector<std::string>& filled = {},
                        const std::string& text = "@PROJECT_VERSION@") {
  const auto manifest =
      mud::parse_manifest("[package]\nname = \"app\"\nversion = \"1.2.3\"\n" + rest, "mud.toml");
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  std::vector<mud::Template> templates;
  for (const std::string& file : filled) {
    templates.push_back(mud::read_template(file, text, *manifest));
    files.push_back(file);
  }
  const auto package = mud::resolve_package(*manifest, files, mud::target_system(), templates);
  REQUIRE_MESSAGE(package.has_value(), (package ? std::string() : package.error().message));
  return *package;
}

std::string text_of(const mud::Package& package) {
  return mud::generate(package).files.at("CMakeLists.txt");
}

} // namespace

TEST_CASE("gen: a file to fill in, a header and a source") {
  const mud::Package p = package_of("", {"src/main.cpp"}, {"include/app/v.h.in", "src/v.cpp.in"});
  const std::string text = text_of(p);
  CAPTURE(text);
  CHECK(contains(text, R"(
# Files that mud fills in.
block()
  file(GLOB_RECURSE left RELATIVE "${CMAKE_CURRENT_BINARY_DIR}/filled" "${CMAKE_CURRENT_BINARY_DIR}/filled/*")
  list(REMOVE_ITEM left "commit.d" "include/app/v.h" "src/v.cpp")
  foreach(file IN LISTS left)
    file(REMOVE "${CMAKE_CURRENT_BINARY_DIR}/filled/${file}")
  endforeach()
  set(PROJECT_VERSION "1.2.3")
  configure_file("${MUD_PROJECT_DIR}/include/app/v.h.in" "${CMAKE_CURRENT_BINARY_DIR}/filled/include/app/v.h" @ONLY)
  configure_file("${MUD_PROJECT_DIR}/src/v.cpp.in" "${CMAKE_CURRENT_BINARY_DIR}/filled/src/v.cpp" @ONLY)
endblock()
)"));
  CHECK(contains(text, "add_library(app STATIC\n  \"${CMAKE_CURRENT_BINARY_DIR}/filled/src/v.cpp\"\n)\n"));
  CHECK(contains(text, "  PUBLIC \"${MUD_PROJECT_DIR}/include\" "
                       "\"${CMAKE_CURRENT_BINARY_DIR}/filled/include\"\n"));
  CHECK(contains(text, "_mud_own_headers(bin_app \"${MUD_PROJECT_DIR}/src\" "
                       "\"${CMAKE_CURRENT_BINARY_DIR}/filled/src\")\n"));
  // Without the commit nothing is run by the build.
  CHECK_FALSE(contains(text, "add_custom_command"));
  CHECK_FALSE(mud::generate(p).files.contains("mud-commit.cmake"));

  // For another project: in its build, and installed.
  const std::string library = mud::generate_installable(p).files.at("CMakeLists.txt");
  CHECK(contains(library, "\"$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/filled/include>\" "
                          "\"$<INSTALL_INTERFACE:include>\"\n"));
  CHECK(contains(library, "install(DIRECTORY \"${CMAKE_CURRENT_BINARY_DIR}/filled/include/\" "
                          "DESTINATION include)\n"));
}

TEST_CASE("gen: a template that is beside the sources of a program has their folder") {
  const std::string text = text_of(
      package_of("[[bin]]\nname = \"a\"\nmain = \"apps/a.cpp\"\n", {"apps/a.cpp"}, {"apps/v.h.in"}));
  CHECK(contains(text, "_mud_own_headers(bin_a \"${MUD_PROJECT_DIR}/src\" "
                       "\"${CMAKE_CURRENT_BINARY_DIR}/filled/apps\")\n"));
}

TEST_CASE("gen: the commit is filled in by the build, before anything is compiled") {
  const mud::Package p =
      package_of("", {"src/main.cpp"}, {"src/v.h.in"}, "@GIT_COMMIT@ @CMAKE_SYSTEM_NAME@");
  const std::string text = text_of(p);
  CAPTURE(text);
  CHECK(contains(text, "  if(NOT DEFINED CMAKE_SYSTEM_NAME)\n"));
  CHECK(contains(text, "  set(GIT_COMMIT \"@GIT_COMMIT@\")\n"));
  CHECK(contains(text, "filled/src/v.h.in\" @ONLY)\n"));
  CHECK(contains(text, "add_custom_command(OUTPUT \"${CMAKE_CURRENT_BINARY_DIR}/filled/src/v.h\"\n"));
  CHECK(contains(text, "  add_dependencies(${_mud_target} mud_commit_app)\n"));
  CHECK(mud::generate(p).files.contains("mud-commit.cmake"));

  // A library in the store is built from a copy of its source, which is in no repository.
  const mud::Package header_only = package_of("", {}, {"include/v.h.in"}, "@GIT_COMMIT@");
  const auto library = mud::generate_installable(header_only).files;
  CHECK(contains(library.at("CMakeLists.txt"), "  set(GIT_COMMIT \"unknown\")\n"));
  CHECK_FALSE(contains(library.at("CMakeLists.txt"), "add_custom_command"));
  CHECK_FALSE(library.contains("mud-commit.cmake"));

  // In a workspace the script is beside the root's file.
  const auto files = mud::generate_workspace({{"app", p, {}, {}}}, {}).files;
  CHECK(files.contains("mud-commit.cmake"));
  CHECK(contains(files.at("member-app/CMakeLists.txt"), "-P \"${CMAKE_SOURCE_DIR}/mud-commit.cmake\"\n"));
}

TEST_CASE("gen: the form with braces is filled in when CMake's names are in it") {
  CHECK(contains(text_of(package_of("", {"src/main.cpp"}, {"src/v.h.in"}, "${PROJECT_VERSION}")),
                 "filled/src/v.h\")\n"));
}

TEST_CASE("gen: what mud install takes of a file that is filled in") {
  const mud::Package p = package_of("", {"include/a.h"}, {"include/app/v.h.in"});
  const auto headers = mud::installed_headers(p, {"include/a.h", "include/app/v.h.in"});
  REQUIRE(headers.size() == 2);
  CHECK(headers[1].file == "include/app/v.h");
  CHECK(headers[1].folder == "include/app");
  CHECK(headers[1].filled);
  const std::string text = mud::install_text(p, {headers, {}, {}, {}, {}});
  CHECK(contains(text, "_mud_install_header(\"${CMAKE_CURRENT_BINARY_DIR}/filled/include/app/v.h\" "
                       "\"include/app\")\n"));
  CHECK(contains(text, "set(_mud_public_folders \"${MUD_PROJECT_DIR}/include\" "
                       "\"${CMAKE_CURRENT_BINARY_DIR}/filled/include\")\n"));
}

TEST_CASE("gen: the command and the folder of a test") {
  const std::string text = text_of(package_of(R"(
[[test]]
name = "t"
main = "tests/t.cpp"
args = ["a b", "c;\"d\"", "${X}", "--app={bin.app}"]
folder = "tests/data"
[[test]]
name = "s1"
script = ["python3", "spec.py", "{bin.app}"]
[[test]]
name = "s2"
script = ["tests/run.sh"]
[[test]]
name = "s3"
script = ["{bin.app}", "--version"]
)", {"src/main.cpp", "tests/run.sh", "tests/t.cpp"}));
  CAPTURE(text);
  CHECK(contains(text, R"(add_test(NAME t COMMAND test_t "a b" "c;\"d\"" "\${X}" "--app=$<TARGET_FILE:bin_app>" WORKING_DIRECTORY "${MUD_PROJECT_DIR}/tests/data")
add_test(NAME s1 COMMAND "python3" "spec.py" "$<TARGET_FILE:bin_app>" WORKING_DIRECTORY "${MUD_PROJECT_DIR}")
add_test(NAME s2 COMMAND "${MUD_PROJECT_DIR}/tests/run.sh" WORKING_DIRECTORY "${MUD_PROJECT_DIR}")
add_test(NAME s3 COMMAND bin_app "--version" WORKING_DIRECTORY "${MUD_PROJECT_DIR}")
)"));
  CHECK(contains(text, "set(MUD_TESTS test_t)\n"));
}

TEST_CASE("gen: a test that includes the library's sources links what it lacks of it") {
  mud::Package p = package_of("", {"src/a.cpp", "tests/one.cpp", "tests/two.cpp"});
  p.tests[0].links_whole = false;
  const std::string text = text_of(p);
  CHECK(contains(text, "target_link_libraries(test_one PRIVATE app)\n"));
  CHECK(contains(text, "target_link_libraries(test_two PRIVATE \"$<LINK_LIBRARY:WHOLE_ARCHIVE,app>\")\n"));
}

TEST_CASE("gen: include folders that mud.toml names are for both kinds of include") {
  const std::string text = text_of(package_of(R"(
[lib]
private-include = ["third_party"]
[[bin]]
name = "app"
main = "src/main.cpp"
include = ["tools"]
)", {"src/a.cpp", "src/main.cpp"}));
  CHECK(contains(text, "target_include_directories(app\n  PRIVATE \"${MUD_PROJECT_DIR}/third_party\"\n)\n"
                       "_mud_own_headers(app \"${MUD_PROJECT_DIR}/src\")\n"));
  CHECK(contains(text, "target_include_directories(bin_app PRIVATE \"${MUD_PROJECT_DIR}/tools\")\n"));
}

TEST_CASE("gen: a project that has <x.h> for its own headers is built as mud 0.1.1 did") {
  mud::Package p = package_of("", {"src/a.cpp", "src/main.cpp", "tests/t.cpp"});
  p.angled = {{"src/a.cpp", 1, "x.h", "src/x.h"}};
  const std::string text = text_of(p);
  CHECK_FALSE(contains(text, "_mud_own_headers"));
  CHECK(contains(text, "target_include_directories(app PRIVATE \"${MUD_PROJECT_DIR}/src\")\n"));
  CHECK(contains(text, "target_include_directories(test_t PRIVATE \"${MUD_PROJECT_DIR}/src\" "
                       "\"${MUD_PROJECT_DIR}/tests\")\n"));
}

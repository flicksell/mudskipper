#include "doctest/doctest.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "deps/trim.hpp"
#include "../util/test_support.hpp"

namespace {

struct Case {
  const char* library;
  const char* name;
  const char* help;
  std::optional<std::string> value; // what the rule passes; nothing = left alone
};

const std::optional<std::string> off = std::string("OFF");
const std::optional<std::string> on = std::string("ON");
const std::optional<std::string> left = std::nullopt;

// Option names and helpstrings as the libraries of the index declare them.
const std::vector<Case> cases = {
    // Tests, examples, benchmarks, docs and fuzzers, however the library spells them.
    {"fmt", "FMT_TEST", "Generate the test target.", off},
    {"fmt", "FMT_DOC", "Generate the doc target.", off},
    {"fmt", "FMT_FUZZ", "Generate the fuzz target.", off},
    {"glfw", "GLFW_BUILD_TESTS", "Build the GLFW test programs", off},
    {"glfw", "GLFW_BUILD_DOCS", "Build the GLFW documentation", off},
    {"spdlog", "SPDLOG_BUILD_EXAMPLE", "Build example", off},
    {"spdlog", "SPDLOG_BUILD_BENCH", "Build benchmarks (Requires https://github.com/google/"
                                     "benchmark.git to be installed)", off},
    {"nlohmann-json", "JSON_BuildTests", "Build the unit tests when BUILD_TESTING is enabled.", off},
    {"libtiff", "tiff-docs", "build TIFF documentation", off},
    {"libpng", "PNG_TESTS", "Build the libpng tests", off},
    {"onetbb", "TBB_TEST", "Enable testing", off},
    {"googletest", "gtest_build_samples", "Build gtest's sample programs.", off},
    {"googletest", "gtest_build_tests", "Build all of gtest's own tests.", off},
    {"mbedtls", "ENABLE_TESTING", "Build Mbed TLS tests.", off},
    {"libzip", "BUILD_REGRESS", "Build regression tests", off},
    {"jsoncpp", "JSONCPP_WITH_POST_BUILD_UNITTEST",
     "Automatically run unit-tests as a post build step", off},
    {"simdjson", "SIMDJSON_ENABLE_FUZZING", "enable building the fuzzers", off},
    {"libavif", "AVIF_BUILD_MAN_PAGES", "Build avif man pages.", off},
    {"flac", "INSTALL_MANPAGES", "Install MAN pages", off},
    {"catch2", "CATCH_INSTALL_DOCS", "Install documentation alongside library", off},
    {"box2d", "BOX2D_SAMPLES", "Build the Box2D samples", off},
    {"bullet3", "BUILD_BULLET2_DEMOS", "Set when you want to build the Bullet 2 demos", off},
    {"xz", "XZ_DOC", "Install basic documentation, examples, and license files", off},
    {"ms-gsl", "GSL_TEST", "Build and perform GSL tests", off},
    {"abseil", "ABSL_BUILD_TESTING", "If ON, Abseil will build all of Abseil's own tests.", off},
    {"flatbuffers", "FLATBUFFERS_BUILD_TESTS", "Enable the build of tests and samples.", off},
    {"libjpeg-turbo", "WITH_TESTS",
     "Enable regression tests, and build associated test programs (WARNING: Disable this at "
     "your own risk.)", off},
    // Command-line tools.
    {"libtiff", "tiff-tools", "build TIFF tools", off},
    {"libpng", "PNG_TOOLS", "Build the libpng tools", off},
    {"zstd", "ZSTD_BUILD_PROGRAMS", "Build command-line programs", off},
    {"lz4", "LZ4_BUILD_CLI", "Build lz4 program", off},
    {"libjpeg-turbo", "WITH_TOOLS", "Build command-line tools (Disabling this disables WITH_TESTS)",
     off},
    {"json-c", "BUILD_APPS", "Default to building apps", off},
    {"mbedtls", "ENABLE_PROGRAMS", "Build Mbed TLS programs.", off},
    {"openal-soft", "ALSOFT_INSTALL_UTILS",
     "Install utility programs (openal-info, alsoft-config, ...)", off},
    {"openexr", "OPENEXR_INSTALL_TOOLS", "Install OpenEXR tools", off},
    {"yaml-cpp", "YAML_CPP_BUILD_TOOLS", "Enable parse tools", off},
    // Switched off by ON.
    {"libevent", "EVENT__DISABLE_TESTS", "If tests should be compiled or not", on},
    {"libevent", "EVENT__DISABLE_SAMPLES", "Disable sample files", on},
    {"libevent", "EVENT__DISABLE_BENCHMARK",
     "Defines if libevent should build without the benchmark executables", on},
    {"libevent", "EVENT__DISABLE_REGRESS", "Disable the regress tests", on},
    {"hiredis", "DISABLE_TESTS", "If tests should be compiled or not", on},
    {"shaderc", "SHADERC_SKIP_TESTS", "Skip building tests", on},
    {"(any)", "NO_BUILD_EXAMPLES", "", on},
    // What a consumer uses: the library, its install rules, its package, its code generators.
    {"fmt", "FMT_INSTALL", "Generate the install target.", left},
    {"glfw", "GLFW_INSTALL", "Generate installation target", left},
    {"nlohmann-json", "JSON_Install", "Install CMake targets during install step.", left},
    {"libpng", "PNG_SHARED", "Build libpng as a shared library", left},
    {"googletest", "INSTALL_GTEST", "Enable installation of googletest.", left},
    {"googletest", "BUILD_GMOCK", "Builds the googlemock subproject", left},
    {"sdl3", "SDL_TEST_LIBRARY", "Build the SDL3_test library", left},
    {"abseil", "ABSL_BUILD_TEST_HELPERS",
     "If ON, Abseil will build libraries that you can use to write tests against Abseil code.",
     left},
    {"openexr", "OPENEXR_TEST_LIBRARIES", "Run library tests", left},
    {"glm", "GLM_BUILD_LIBRARY", "Build dynamic/static library", left},
    {"harfbuzz", "HB_BUILD_SUBSET", "Build harfbuzz-subset", left},
    {"cjson", "ENABLE_CJSON_UTILS", "Enable building the cJSON_Utils library.", left},
    {"libjpeg-turbo", "WITH_TURBOJPEG",
     "Include the TurboJPEG API library and associated command-line tools/test programs", left},
    {"catch2", "CATCH_INSTALL_EXTRAS",
     "Install extras (CMake scripts, debugger helpers) alongside library", left},
    {"jsoncpp", "JSONCPP_WITH_CMAKE_PACKAGE", "Generate and install cmake package files", left},
    {"flatbuffers", "FLATBUFFERS_BUILD_FLATC", "Enable the build of the flatbuffers compiler", left},
    {"flatbuffers", "FLATBUFFERS_INSTALL", "Enable the installation of targets.", left},
    {"protobuf", "protobuf_BUILD_PROTOC_BINARIES", "Build libprotoc and protoc compiler", left},
    {"grpc", "gRPC_BUILD_CODEGEN", "Build codegen", left},
    {"qt", "QT_BUILD_TOOLS_BY_DEFAULT", "", left},
    {"llvm", "LLVM_BUILD_TOOLS", "Build the LLVM tools. If OFF, just generate build targets.",
     left},
    {"(any)", "FOO_BUILD_TOOLS", "Build the code generator", left},
    {"(any)", "FOO_BUILD_UTILS", "Build the protoc plugin", left},
    {"xz", "XZ_TOOL_XZ", "Build and install the xz command line tool", left},
    {"xxhash", "XXHASH_BUILD_XXHSUM", "Build the xxhsum binary", left},
    {"pcre2", "PCRE2_BUILD_PCRE2GREP", "Build pcre2grep", left},
    {"yaml-cpp", "YAML_CPP_BUILD_CONTRIB", "Enable yaml-cpp contrib in library", left},
    {"libtiff", "tiff-contrib", "build TIFF contrib", left},
    {"bullet3", "BUILD_EXTRAS", "Set when you want to build the extras", left},
    {"spdlog", "SPDLOG_BUILD_EXAMPLE_HO", "Build header only example", left},
    {"libevent", "EVENT__DISABLE_OPENSSL",
     "Define if libevent should build without support for OpenSSL encryption", left},
    {"cereal", "JUST_INSTALL_CEREAL", "Don't do anything besides installing the library", left},
    // A negative word elsewhere in the name: unclear, so left alone.
    {"catch2", "PARSE_CATCH_TESTS_NO_HIDDEN_TESTS",
     "Exclude tests with [!hide], [.] or [.foo] tags", left},
    // CMake's own and CPM's variables.
    {"cmake", "CMAKE_SKIP_TESTS", "", left},
    {"cpm", "CPM_DONT_BUILD_TESTS", "", left},
    {"cmake", "FETCHCONTENT_SKIP_DOCS", "", left},
};

} // namespace

TEST_CASE("trim: the rule on option names and helpstrings of the index's libraries") {
  for (const Case& one : cases) {
    CAPTURE(one.library);
    CAPTURE(one.name);
    CHECK(mud::deps::trim_value(one.name, one.help) == one.value);
  }
}

TEST_CASE("trim: words are split at case changes, digits stay in their word") {
  CHECK(mud::deps::trim_value("JSONBuildTests", "") == off);
  CHECK(mud::deps::trim_value("tomlplusplus_BUILD_TESTS", "") == off);
  CHECK(mud::deps::trim_value("NFD_BUILD_SDL2_TESTS", "") == off);
  CHECK(mud::deps::trim_value("BUILD_opencv_apps", "Build utility applications") == off);
  CHECK(mud::deps::trim_value("SDLTESTS", "") == left);   // one word
  CHECK(mud::deps::trim_value("LATEST", "") == left);     // not the word TEST
  CHECK(mud::deps::trim_value("FOO_CONTESTS", "") == left);
  CHECK(mud::deps::trim_value("", "") == left);
  CHECK(mud::deps::trim_value("__", "") == left);
}

namespace {

// A CMakeCache.txt as CMake writes it, cut down.
const std::string cache = R"(# This is the CMakeCache file.
# For build in directory: /h/build/lib-0123456789abcdef

########################
# EXTERNAL cache entries
########################

//Build shared libraries
BUILD_SHARED_LIBS:BOOL=OFF

//Build the testing tree.
BUILD_TESTING:BOOL=OFF

//Build the GLFW test programs
GLFW_BUILD_TESTS:BOOL=ON

//Build the GLFW example programs
GLFW_BUILD_EXAMPLES:BOOL=OFF

//Build the GLFW documentation
GLFW_BUILD_DOCS:BOOL=TRUE

//Generate installation target
GLFW_INSTALL:BOOL=ON

//If tests should be compiled or not
EVENT__DISABLE_TESTS:BOOL=OFF

//Disable sample files
EVENT__DISABLE_SAMPLES:BOOL=ON

//Build command-line programs, which
// spans two lines
ZSTD_BUILD_PROGRAMS:BOOL=1

//Build the benchmarks
FOO_BUILD_BENCHMARKS:BOOL=ON

//Build the fuzzers, marked advanced
FOO_BUILD_FUZZERS:BOOL=ON

//No help, variable specified on the command line.
BAR_BUILD_TESTS:BOOL=ON

BAZ_BUILD_TESTS:BOOL=ON

//Where docs go
FOO_DOCS:STRING=ON

//Path to a program.
FOO_TOOLS:FILEPATH=/usr/bin/tools

//The user set this one
FOO_BUILD_EXAMPLES:BOOL=ON

//Quoted name
"QUX_BUILD_TESTS":BOOL=ON

########################
# INTERNAL cache entries
########################

//ADVANCED property for variable: FOO_BUILD_FUZZERS
FOO_BUILD_FUZZERS-ADVANCED:INTERNAL=1
//ADVANCED property for variable: GLFW_BUILD_TESTS
GLFW_BUILD_TESTS-ADVANCED:INTERNAL=0
//Internal
INT_BUILD_TESTS:INTERNAL=ON
)";

} // namespace

TEST_CASE("trim: what a CMakeCache.txt asks to switch") {
  const std::map<std::string, std::string> given = {
      {"BUILD_SHARED_LIBS", "OFF"}, {"BUILD_TESTING", "OFF"}, {"FOO_BUILD_EXAMPLES", "ON"}};
  const std::map<std::string, std::string> expected = {
      {"EVENT__DISABLE_TESTS", "ON"}, // switched off by ON
      {"FOO_BUILD_BENCHMARKS", "OFF"},
      {"GLFW_BUILD_DOCS", "OFF"},  // TRUE is on
      {"GLFW_BUILD_TESTS", "OFF"}, // ADVANCED set to 0 is not advanced
      {"QUX_BUILD_TESTS", "OFF"},
      {"ZSTD_BUILD_PROGRAMS", "OFF"}, // 1 is on; a helpstring of two lines
  };
  CHECK(mud::deps::trim_options(cache, given) == expected);

  // Left alone: already off (GLFW_BUILD_EXAMPLES, EVENT__DISABLE_SAMPLES), not the library's
  // (GLFW_INSTALL), advanced (FOO_BUILD_FUZZERS), only on the command line (BAR_), without a
  // helpstring (BAZ_), not BOOL (FOO_DOCS, FOO_TOOLS, INT_), and what the user set: an option
  // in `options` wins, whatever its value (FOO_BUILD_EXAMPLES).
}

TEST_CASE("trim: CRLF line endings, an empty cache, and the rule's own options given back") {
  std::string crlf;
  for (const char c : cache) {
    if (c == '\n') {
      crlf += '\r';
    }
    crlf += c;
  }
  const std::map<std::string, std::string> found = mud::deps::trim_options(cache, {});
  CHECK(mud::deps::trim_options(crlf, {}) == found);
  CHECK(found.contains("FOO_BUILD_EXAMPLES"));
  CHECK(mud::deps::trim_options("", {}).empty());
  CHECK(mud::deps::trim_options("garbage\n:=\n\"unterminated:BOOL=ON\n", {}).empty());

  // Once its options are on the command line, the next pass finds nothing more: the loop ends.
  CHECK(mud::deps::trim_options(cache, found).empty());
}

TEST_CASE("trim: a first guess from the library's CMake files") {
  test::TempDir temp;
  test::put(temp.path / "CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.10)\n"
            "project(foo)\n"
            "option(FOO_TESTS \"Build the tests\" ${FOO_IS_TOP})\n"
            "option(FOO_DOCS \"Build the docs\" ON)\n"
            "option(FOO_EXAMPLES \"Build the examples\" OFF)\n" // as the rule wants it
            "option(FOO_DEMOS \"Build the demos\")\n"            // OFF, as option() has it
            "option(FOO_BENCHMARKS \"Build the benchmarks\" ON)\n" // given
            "option(FOO_FAST \"Be fast\" ON)\n"
            "option(${P}_TESTS \"Build the tests\" ON)\n"
            "# option(FOO_FUZZERS \"Build the fuzzers\" ON)\n"
            "include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/options.cmake)\n"
            "include(GNUInstallDirs)\n"
            "include(cmake/missing.cmake)\n");
  test::put(temp.path / "cmake/options.cmake",
            "option(FOO_DISABLE_SAMPLES \"Leave out the samples\" OFF)\n"
            "include(cmake/deeper.cmake)\n");
  test::put(temp.path / "cmake/deeper.cmake", "option(FOO_FUZZERS \"Build the fuzzers\" ON)\n");
  const std::map<std::string, std::string> guessed =
      mud::deps::trim_guess(temp.path, {{"FOO_BENCHMARKS", "ON"}});
  CHECK(guessed == std::map<std::string, std::string>{
                       {"FOO_DISABLE_SAMPLES", "ON"}, {"FOO_DOCS", "OFF"}, {"FOO_TESTS", "OFF"}});
  CHECK(mud::deps::trim_guess(temp.path / "nowhere", {}).empty());
}

TEST_CASE("trim: of a guess, only what the library declared is kept") {
  // QUX_ is not there, GLFW_INSTALL is no guess, BAR_ came from the command line only, and an
  // option at the value it was given is one all the same.
  const std::map<std::string, std::string> guessed = {{"GLFW_BUILD_EXAMPLES", "OFF"},
                                                      {"GLFW_BUILD_TESTS", "OFF"},
                                                      {"BAR_BUILD_TESTS", "OFF"},
                                                      {"NOT_THERE_TESTS", "OFF"}};
  CHECK(mud::deps::trim_declared(cache, guessed) ==
        std::map<std::string, std::string>{{"GLFW_BUILD_EXAMPLES", "OFF"},
                                           {"GLFW_BUILD_TESTS", "OFF"}});
}

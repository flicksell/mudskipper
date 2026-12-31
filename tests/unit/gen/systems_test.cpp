// Links, flags, the languages of the kinds of source that one system has, and what Visual C++ is
// told: generated-cmake.md, "Languages", "Links" and "`[build]` settings".
#include <string>

#include "doctest/doctest.h"
#include "gen/gen.hpp"

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// Package `app` for `system`, with `rest` in its mud.toml.
mud::Package package_on(const std::string& system, const std::string& rest,
                        const std::vector<std::string>& files) {
  const auto manifest = mud::parse_manifest(
      "[package]\nname = \"app\"\nversion = \"0.1.0\"\n" + rest, "mud.toml", system);
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  const auto package = mud::resolve_package(*manifest, files, system);
  REQUIRE_MESSAGE(package.has_value(), (package ? std::string() : package.error().message));
  return *package;
}

std::string text_on(const std::string& system, const std::string& rest,
                    const std::vector<std::string>& files) {
  return mud::generate(package_on(system, rest, files)).files.at("CMakeLists.txt");
}

const std::vector<std::string> program = {"src/main.cpp"};

} // namespace

TEST_CASE("gen: links of the package, the library and a program") {
  const std::string text = text_on("linux", R"(
[build]
links = ["m", "Threads"]
[lib]
links = ["OpenGL"]
[[bin]]
name = "app"
main = "src/main.cpp"
links = ["X11", "Xext"]
)", {"src/a.cpp", "src/main.cpp"});
  CAPTURE(text);
  CHECK(contains(text, "\n# links\nfind_package(OpenGL REQUIRED)\nfind_package(Threads REQUIRED)\n"
                       "find_package(X11 REQUIRED)\n\nadd_library(app STATIC\n"));
  CHECK(contains(text, "target_link_libraries(app PUBLIC OpenGL::GL)\n"));
  CHECK(contains(text, "target_link_libraries(bin_app PRIVATE \"$<LINK_LIBRARY:WHOLE_ARCHIVE,app>\" "
                       "X11::X11 Xext)\n"));
  CHECK(contains(text, "  target_link_libraries(${_mud_target} PRIVATE m Threads::Threads)\n"));
}

TEST_CASE("gen: a framework is one argument, and OpenMP is the languages'") {
  CHECK(contains(text_on("macos", "[build.macos]\nlinks = [\"-framework Cocoa\"]\n", program),
                 "PRIVATE \"-framework Cocoa\")\n"));
  const std::string openmp = "[build]\nlinks = [\"OpenMP\"]\n";
  CHECK(contains(text_on("linux", openmp, program), "PRIVATE OpenMP::OpenMP_CXX)\n"));
  CHECK(contains(text_on("linux", openmp, {"src/main.c"}), "PRIVATE OpenMP::OpenMP_C)\n"));
  CHECK(contains(text_on("linux", openmp, {"src/a.c", "src/main.cpp"}),
                 "PRIVATE OpenMP::OpenMP_CXX OpenMP::OpenMP_C)\n"));
}

TEST_CASE("gen: a package without links or flags has no line for them") {
  const std::string text = text_on("linux", "", program);
  CHECK_FALSE(contains(text, "# links"));
  CHECK_FALSE(contains(text, "_mud_flags"));
  CHECK_FALSE(contains(text, "enable_language"));
}

TEST_CASE("gen: flags come after mud's own, for compilers only") {
  const std::string text =
      text_on("linux", "[build]\nflags = [\"-Wno-unused\", \"-DX=\\\"a;b>\\\"\"]\n", program);
  CAPTURE(text);
  CHECK(contains(text, R"(set(_mud_flags "-Wno-unused" "-DX=\"a\;b$<ANGLE-R>\""))"));
  const std::size_t warnings = text.find(":${_mud_warnings}>");
  const std::size_t flags = text.find(
      "  target_compile_options(${_mud_target} PRIVATE "
      "\"$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_mud_flags}>\")\n");
  REQUIRE(flags != std::string::npos);
  CHECK(warnings < flags);
}

TEST_CASE("gen: what Visual C++ is told gives way to what the project says") {
  const auto with = [](const std::string& build) { return text_on("windows", build, program); };
  const std::string plain = with("");
  CHECK(contains(plain, "  if(MSVC)\n"
                        "    target_compile_options(${_mud_target} PRIVATE "
                        "$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8> "
                        "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:__cplusplus>)\n"
                        "    target_compile_definitions(${_mud_target} PRIVATE "
                        "$<$<COMPILE_LANGUAGE:C,CXX>:_CRT_SECURE_NO_WARNINGS=>)\n"
                        "  endif()\n"));
  const std::string charset = with("[build.windows]\nflags = [\"/source-charset:.1252\"]\n");
  CHECK_FALSE(contains(charset, "/utf-8"));
  CHECK(contains(charset, "/Zc:__cplusplus>"));
  CHECK_FALSE(contains(with("[build]\nflags = [\"/Zc:__cplusplus-\"]\n"), "MSVC>:/Zc:"));
  CHECK_FALSE(contains(with("[build]\ndefines = [\"_CRT_SECURE_NO_WARNINGS\"]\n"), "WARNINGS="));
  CHECK_FALSE(contains(with("[build]\nflags = [\"/U_CRT_SECURE_NO_WARNINGS\"]\n"), "WARNINGS="));
  // The text is the same wherever nothing is said for one system.
  CHECK(plain == text_on("linux", "", program));
}

TEST_CASE("gen: the languages of Objective-C and of assembly") {
  const std::vector<std::string> files = {"src/a.m", "src/b.mm", "src/c.S", "src/d.asm", "src/main.cpp"};
  CHECK(contains(text_on("macos", "", files),
                 " LANGUAGES CXX C)\nenable_language(OBJC)\nenable_language(OBJCXX)\n"
                 "enable_language(ASM)\n"
                 "set(CMAKE_OBJC_LINK_LIBRARY_USING_WHOLE_ARCHIVE "
                 "\"${CMAKE_C_LINK_LIBRARY_USING_WHOLE_ARCHIVE}\")\n"
                 "set(CMAKE_OBJC_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)\n"
                 "set(CMAKE_OBJCXX_LINK_LIBRARY_USING_WHOLE_ARCHIVE "
                 "\"${CMAKE_CXX_LINK_LIBRARY_USING_WHOLE_ARCHIVE}\")\n"
                 "set(CMAKE_OBJCXX_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)\n"
                 "\nset(MUD_PACKAGE_NAME"));
  CHECK(contains(text_on("linux", "", files), " LANGUAGES CXX C)\nenable_language(ASM)\n\nset("));
  CHECK(contains(text_on("windows", "", files),
                 " LANGUAGES CXX)\n"
                 "if(MSVC AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES \"^ARM64\")\n"
                 "  enable_language(ASM_MARMASM)\n"
                 "elseif(MSVC)\n"
                 "  enable_language(ASM_MASM)\n"
                 "endif()\n\nset("));
}

TEST_CASE("gen: a workspace looks up links and turns languages on at its root") {
  // The target of a lookup in a member's folder is not known to the members that link its library.
  const mud::Package one = package_on("macos", "[lib]\nlinks = [\"OpenGL\"]\n", {"src/a.mm"});
  const mud::Generated generated = mud::generate_workspace({{"one", one, {}, {}}}, {});
  const std::string& root = generated.files.at("CMakeLists.txt");
  CAPTURE(root);
  CHECK(contains(root, "enable_language(OBJCXX)\n"));
  const std::size_t lookup = root.find("find_package(OpenGL REQUIRED)\n");
  REQUIRE(lookup != std::string::npos);
  CHECK(lookup < root.find("add_subdirectory("));
  const std::string& member = generated.files.at("member-app/CMakeLists.txt");
  CHECK_FALSE(contains(member, "find_package"));
  CHECK(contains(member, "target_link_libraries(app PUBLIC OpenGL::GL)\n"));
}

TEST_CASE("gen: a package built as a dependency looks up what it links for its users") {
  const mud::Package package = package_on(
      "windows", "[build]\nlinks = [\"Threads\"]\n[lib]\nlinks = [\"OpenGL\", \"ws2_32\"]\n",
      {"src/a.cpp", "src/icon.rc", "src/main.cpp"});
  const mud::Generated generated = mud::generate_installable(package);
  const std::string& config = generated.files.at("app-config.cmake");
  CAPTURE(config);
  CHECK(contains(config, "include(CMakeFindDependencyMacro)\nfind_dependency(OpenGL)\n"
                         "find_dependency(Threads)\ninclude("));
  CHECK_FALSE(contains(generated.files.at("CMakeLists.txt"), "icon.rc"));
}

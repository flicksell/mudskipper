// Text of the user's in the CMake files mud writes: each reaches the compiler as it was written,
// from a project, from a library built as a dependency, and from a `sources` recipe.
// Rules: docs/contracts/generated-cmake.md, "Rules for the generated text".
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "deps/backends.hpp"
#include "doctest/doctest.h"
#include "gen/gen.hpp"
#include "inspect/inspect.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

const std::vector<std::string> texts = {
    "#ff8800",
    "a # b # c",
    "x=#1=#2",
    "#%#",
    "#",
    "a;b;;c",
    "$HOME ${X} $ENV{Y} $(Z-) $$",
    "say \"hi\"",
    "C:\\dir\\new",
    "ends in \\",
    "  two  spaces ",
    "f(a, b) [c] {d}",
    "a>b,c<d>",
    "@X@ !Y!",
    "%PATH% 100% %d",
    "it's & | ^ ~ ` *?",
    "",
    "#;$x\"\\> \\\"#\\",
};

// `text` as a C string literal.
std::string literal(const std::string& text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  return out + '"';
}

// A folder with as much of `text` in its name as the system allows.
std::string folder(const std::string& text, std::size_t index) {
  std::string out = "d" + std::to_string(index);
  for (const char c : text) {
    if (std::string("/\\").find(c) != std::string::npos) continue;
    if (test::on_windows && std::string("\"<>|?*:").find(c) != std::string::npos) continue;
    out += c;
  }
  return out + "e";
}

// The definitions `<prefix><index>`, one for each text.
std::vector<std::string> defines(const std::string& prefix) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < texts.size(); ++i) {
    out.push_back(prefix + std::to_string(i) + "=" + literal(texts[i]));
  }
  return out;
}

// Statements that add to `wrong` for every definition `<prefix><index>` with another value.
std::string checks(const std::string& prefix) {
  std::string out;
  for (std::size_t i = 0; i < texts.size(); ++i) {
    const std::string name = prefix + std::to_string(i);
    out += "  if (std::strcmp(" + name + ", " + literal(texts[i]) + ") != 0) { std::printf(\"" +
           name + " is [%s]\\n\", " + name + "); ++wrong; }\n";
  }
  return out;
}

const std::string head = "#include <cstdio>\n#include <cstring>\n";

void run(const fs::path& program, const std::vector<std::string>& args) {
  mud::Command command;
  command.program = program;
  command.args = args;
  const auto ran = mud::capture(command);
  REQUIRE(ran.has_value());
  REQUIRE_MESSAGE(ran->exit_code == 0, ran->out << ran->err);
}

void build(const fs::path& source, const fs::path& folder, std::vector<std::string> more = {}) {
  std::vector<std::string> args = {"-S", source.generic_string(), "-B", folder.generic_string(),
                                   "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                                   std::string("-DCMAKE_MAKE_PROGRAM=") + MUD_TEST_NINJA};
  args.insert(args.end(), more.begin(), more.end());
  run(MUD_TEST_CMAKE, args);
  run(MUD_TEST_CMAKE, {"--build", folder.generic_string()});
}

// A library with a source file and a public include folder for each text, in `root`.
mud::Target library(const fs::path& root, const std::string& name) {
  mud::Target lib;
  lib.name = name;
  lib.cmake_name = name;
  lib.lib_type = mud::LibType::static_lib;
  std::string headers;
  std::string sum;
  for (std::size_t i = 0; i < texts.size(); ++i) {
    const std::string at = folder(texts[i], i);
    // CMake writes `$` and `|` bare into the paths of build.ninja, and on Windows links through
    // cmd, which reads the others in the paths of the object files.
    std::string from = at;
    std::erase_if(from, [](char c) {
      return std::string(test::on_windows ? "$|%&^" : "$|").find(c) != std::string::npos;
    });
    const std::string id = name + "_" + std::to_string(i);
    test::put(root / "inc" / at / (id + ".h"), "int " + id + "();\n");
    test::put(root / "src" / from / (id + ".cpp"),
              "#include \"" + id + ".h\"\nint " + id + "() { return 1; }\n");
    lib.public_includes.push_back("inc/" + at);
    lib.sources.push_back("src/" + from + "/" + id + ".cpp");
    headers += "#include \"" + id + ".h\"\n";
    sum += (sum.empty() ? "" : " + ") + id + "()";
  }
  test::put(root / "use.h", headers + "inline int " + name + "_sum() { return " + sum + "; }\n");
  return lib;
}

} // namespace

TEST_CASE("every text reaches the compiler of a project as it was written") {
  test::TempDir temp;
  const fs::path root = temp.path / "p";
  mud::Package package;
  package.manifest.name = "lib";
  package.manifest.version = "1.0.0";
  package.manifest.defines = defines("OWN");
  package.library = library(root, "lib");
  package.library->public_defines = defines("PUB");
  package.script = "s #;$x (a)/b;c #$y.cmake";
  test::put(root / *package.script, "file(WRITE \"${CMAKE_BINARY_DIR}/script-ran\" \"\")\n");

  mud::Target bin;
  bin.name = "check";
  bin.cmake_name = "bin_check";
  bin.sources = {"main.cpp"};
  package.executables = {bin};
  test::put(root / "main.cpp", head + "#include \"use.h\"\nint main() {\n  int wrong = lib_sum() - " +
                                   std::to_string(texts.size()) + ";\n" + checks("OWN") +
                                   checks("PUB") + "  return wrong;\n}\n");

  for (const auto& [name, text] : mud::generate(package).files) {
    test::put(root / ".mud/gen" / name, text);
  }
  build(root / ".mud/gen", temp.path / "b");
  run(temp.path / "b/bin" / (test::on_windows ? "check.exe" : "check"), {});
  CHECK(fs::exists(temp.path / "b/script-ran"));
}

TEST_CASE("every text reaches the users of an installed library as it was written") {
  test::TempDir temp;
  const fs::path prefix = temp.path / "prefix";
  const std::string install = "-DCMAKE_INSTALL_PREFIX=" + prefix.generic_string();

  // A mud library built as a dependency.
  const fs::path root = temp.path / "l";
  mud::Package package;
  package.manifest.name = "lib";
  package.manifest.version = "1.0.0";
  package.library = library(root, "lib");
  package.library->public_defines = defines("PUB");
  for (const auto& [name, text] : mud::generate_installable(package).files) {
    test::put(temp.path / "lgen" / name, text);
  }
  build(temp.path / "lgen", temp.path / "lb",
        {install, "-DMUD_PROJECT_DIR=" + root.generic_string()});
  run(MUD_TEST_CMAKE, {"--install", (temp.path / "lb").generic_string()});

  // A `sources` recipe, with a second library so that .pc files are written too.
  const fs::path source = temp.path / "r";
  const mud::Target made = library(source, "rec");
  test::put(source / "more/more.h", "#define MORE 1\n");
  mud::SourcesRecipe recipe;
  recipe.all.files = {"src/**"};
  recipe.all.defines = defines("REC");
  recipe.include = made.public_includes;
  recipe.libraries["extra"].include = {"more"};
  // The system it is linked on: a recipe links Linux's own libraries there.
#ifdef _WIN32
  constexpr mud::Os os = mud::Os::windows;
#elif defined(__APPLE__)
  constexpr mud::Os os = mud::Os::macos;
#else
  constexpr mud::Os os = mud::Os::linux_os;
#endif
  auto layout =
      mud::deps::expand_sources("rec", "1.0", recipe, os, source, mud::list_files(source));
  REQUIRE_MESSAGE(layout.has_value(), (layout ? std::string() : layout.error().message));
  test::put(temp.path / "rgen/CMakeLists.txt", mud::deps::sources_cmakelists(*layout));
  build(temp.path / "rgen", temp.path / "rb", {install});
  run(MUD_TEST_CMAKE, {"--install", (temp.path / "rb").generic_string()});

  test::put(temp.path / "u/main.cpp",
            head + test::get(root / "use.h") + test::get(source / "use.h") +
                "int main() {\n  int wrong = lib_sum() + rec_sum() - " +
                std::to_string(2 * texts.size()) + ";\n" + checks("PUB") + checks("REC") +
                "  return wrong;\n}\n");
  test::put(temp.path / "u/CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.28)\nproject(u LANGUAGES CXX)\n"
            "find_package(lib CONFIG REQUIRED)\nfind_package(rec CONFIG REQUIRED)\n"
            "add_executable(check main.cpp)\ntarget_link_libraries(check lib::lib rec::rec)\n");
  build(temp.path / "u", temp.path / "ub",
        {"-DCMAKE_PREFIX_PATH=" + prefix.generic_string(), "-DCMAKE_CXX_STANDARD=20",
         // As in every project mud writes: it needs a tool that not every Clang comes with.
         "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF"});
  run(temp.path / "ub" / (test::on_windows ? "check.exe" : "check"), {});

  // The .pc file gives the same definitions, one word each.
  const auto pc = mud::parse_pkgconfig(test::get(prefix / "lib/pkgconfig/rec.pc"), {});
  REQUIRE_MESSAGE(pc.has_value(), (pc ? std::string() : pc.error().message));
  for (const std::string& define : defines("REC")) {
    CAPTURE(define);
    CHECK(std::ranges::find(pc->cflags, "-D" + define) != pc->cflags.end());
  }
}

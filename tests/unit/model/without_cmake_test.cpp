// Files to fill in, tests with arguments and scripts, exclusions, and include folders
// (manifest.md, "Files to fill in", "Tests", "Layout conventions" and "Include directories").
#include "doctest/doctest.h"

#include <map>
#include <string>

#include "helpers.hpp"
#include "model/included_sources.hpp"

using namespace model_test;

namespace {

const std::string package = "[package]\nname = \"game\"\nversion = \"1.2.3-beta.4\"\n";

mud::Result<mud::Package> resolved(const std::string& rest, const Strings& files,
                                   const std::map<std::string, std::string>& templates = {}) {
  const auto manifest = mud::parse_manifest(package + rest, "mud.toml", "linux");
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  std::vector<mud::Template> read;
  Strings all = files;
  for (const auto& [file, text] : templates) {
    read.push_back(mud::read_template(file, text, *manifest));
    all.push_back(file);
  }
  return mud::resolve_package(*manifest, all, "linux", read);
}

mud::Package ok(const std::string& rest, const Strings& files,
                const std::map<std::string, std::string>& templates = {}) {
  auto found = resolved(rest, files, templates);
  REQUIRE_MESSAGE(found.has_value(), (found ? std::string() : found.error().message));
  return *found;
}

std::string error_of(const std::string& rest, const Strings& files,
                     const std::map<std::string, std::string>& templates = {}) {
  const auto found = resolved(rest, files, templates);
  REQUIRE_FALSE(found.has_value());
  return found.error().message;
}

Strings names_of(const std::vector<mud::Target>& targets) {
  Strings out;
  for (const mud::Target& target : targets) out.push_back(target.name);
  return out;
}

mud::Manifest manifest_of(const std::string& rest = "") {
  return *mud::parse_manifest(package + rest, "mud.toml", "linux");
}

} // namespace

TEST_CASE("templates: a header or a source with .in after its name") {
  for (const char* file : {"src/version.h.in", "a.hpp.in", "src/v.cpp.in", "src/app.rc.in"}) {
    CHECK_MESSAGE(mud::is_template_name(file), file);
  }
  for (const char* file : {"Makefile.in", "app.pc.in", "src/version.h", ".h.in", "src/a.txt.in"}) {
    CHECK_FALSE_MESSAGE(mud::is_template_name(file), file);
  }
}

TEST_CASE("templates: the names that a text has") {
  const mud::Manifest m = manifest_of("[cmake]\noptions = { LEVEL = 3 }\n");
  const mud::Template one = mud::read_template(
      "src/v.h.in", "@PROJECT_VERSION@ @LEVEL@ @GIT_COMMIT@ me@example.com @param x @LEVEL@", m);
  CHECK(one.names == Strings{"GIT_COMMIT", "LEVEL", "PROJECT_VERSION"});
  CHECK(one.has_commit());
  CHECK_FALSE(one.braces);
  CHECK(one.output() == "src/v.h");
  // ${...} is the text's own, unless CMake's names are in it.
  CHECK_FALSE(mud::is_template(mud::read_template("v.h.in", "sh ${HOME} `${1}`", m)));
  const mud::Template braces = mud::read_template("v.h.in", "${PROJECT_NAME}", m);
  CHECK(braces.braces);
  CHECK(braces.names == Strings{"PROJECT_NAME"});
  // What autoheader writes has no name in it, and stays what it is.
  CHECK_FALSE(mud::is_template(mud::read_template("config.h.in", "#undef HAVE_POLL\n", m)));
}

TEST_CASE("templates: CMake's names for the package, under its own name too") {
  const mud::Template one = mud::read_template(
      "v.h.in",
      "@PROJECT_NAME@ @PROJECT_VERSION@ @Game_VERSION_MAJOR@ @GAME_VERSION_MINOR@ "
      "@CMAKE_PROJECT_VERSION_PATCH@ @PROJECT_VERSION_TWEAK@ @MUD_PACKAGE_VERSION@ @CMAKE_SYSTEM_NAME@",
      manifest_of());
  CHECK(mud::check_template(one, manifest_of()).has_value());
  CHECK(mud::template_values(one, manifest_of()) ==
        std::map<std::string, std::string>{{"PROJECT_NAME", "game"},
                                           {"PROJECT_VERSION", "1.2.3"},
                                           {"Game_VERSION_MAJOR", "1"},
                                           {"GAME_VERSION_MINOR", "2"},
                                           {"CMAKE_PROJECT_VERSION_PATCH", "3"},
                                           {"PROJECT_VERSION_TWEAK", ""},
                                           {"MUD_PACKAGE_VERSION", "1.2.3-beta.4"}});
}

TEST_CASE("templates: a name without a value is told what it was meant to be") {
  const auto help = [](const std::string& name) {
    return resolved("", {"src/main.cpp"}, {{"src/v.h.in", "#define A \"@" + name + "@\""}}).error().help;
  };
  for (const auto& [name, meant] : {std::pair{"PROJECT_VERSON", "PROJECT_VERSION"},
                                    std::pair{"VERSION", "PROJECT_VERSION"},
                                    std::pair{"COMMIT", "GIT_COMMIT"},
                                    std::pair{"VERSION_MAJOR", "PROJECT_VERSION_MAJOR"}}) {
    CHECK(help(name).starts_with("did you mean `@" + std::string(meant) + "@`? If not, give it one in mud.toml"));
  }
  CHECK(help("CHANNEL").starts_with("give it one in mud.toml"));
}

TEST_CASE("templates: what cannot be filled in is an error that names build.cmake") {
  for (const auto& [text, message] :
       {std::pair{"#cmakedefine HAVE_POLL\n@PROJECT_VERSION@",
                  "`src/config.h.in` has `#cmakedefine`, which mud does not fill in"},
        std::pair{"#define A \"@APP_CHANNEL@\"",
                  "`src/config.h.in` has `@APP_CHANNEL@`, and nothing gives it a value"}}) {
    const auto found = resolved("", {"src/main.cpp"}, {{"src/config.h.in", text}});
    REQUIRE_FALSE(found.has_value());
    CHECK(found.error().message == message);
    CHECK(found.error().help.find("build.cmake") != std::string::npos);
    CHECK(found.error().exit_code == mud::exit_usage);
    // One that is in no folder of a target's, or left out, is nobody's.
    CHECK(ok("", {"src/main.cpp"}, {{"third_party/z/config.h.in", text}}).templates.empty());
    CHECK(ok("[lib]\nsources = [\"!src/config.h.in\"]\n", {"src/main.cpp", "src/a.cpp"},
             {{"src/config.h.in", text}})
              .templates.empty());
  }
}

TEST_CASE("templates: what they give is a file like any other") {
  const std::map<std::string, std::string> templates = {
      {"include/game/version.h.in", "@PROJECT_VERSION@"}, {"src/version.cpp.in", "@PROJECT_VERSION@"}};
  const mud::Package p = ok("", {"src/main.cpp"}, templates);
  CHECK(p.library->sources == Strings{"src/version.cpp"});
  CHECK(p.library->public_includes == Strings{"include"}); // though no header is there yet
  REQUIRE(p.templates.size() == 2);
  CHECK(p.templates[0].file == "include/game/version.h.in");
  // include = ["."] holds the whole project: only what is beside a source counts.
  const mud::Package whole =
      ok("[lib]\nsources = [\"core/*.cpp\"]\ninclude = [\".\"]\n", {"core/a.cpp"},
         {{"core/v.h.in", "@PROJECT_NAME@"}, {"other/v.h.in", "@NOBODY@"}});
  REQUIRE(whole.templates.size() == 1);
  CHECK(whole.templates[0].file == "core/v.h.in");
}

TEST_CASE("templates: a CMake project fills in its own") {
  CHECK(ok("[cmake]\nroot = \"CMakeLists.txt\"\nconventions = true\n",
           {"CMakeLists.txt", "src/main.cpp"}, {{"src/v.h.in", "@NOBODY@"}})
            .templates.empty());
}

TEST_CASE("sources: a pattern with ! leaves files out, wherever it stands") {
  const Strings files = {"src/a.cpp", "src/a_fuzzer.cpp", "src/bench/b.cpp", "src/net/n_fuzzer.cpp"};
  for (const char* sources : {R"(["src/**/*.cpp", "!src/**/*_fuzzer.cpp", "!src/bench/**"])",
                              R"(["!src/bench/**", "!src/**/*_fuzzer.cpp", "src/**/*.cpp"])",
                              // Without another pattern, of what src/ gives.
                              R"(["!src/bench/**", "!src/**/*_fuzzer.cpp"])"}) {
    CHECK(ok("[lib]\nsources = " + std::string(sources) + "\n", files).library->sources ==
          Strings{"src/a.cpp"});
  }
}

TEST_CASE("sources: an exclusion that matches nothing, or stands alone for a program") {
  CHECK(error_of("[lib]\nsources = [\"!src/gone.cpp\"]\n", {"src/a.cpp"}) ==
        "`sources` of library `game` matches no source file: `!src/gone.cpp`");
  CHECK(error_of("[[bin]]\nname = \"x\"\nmain = \"src/main.cpp\"\nsources = [\"!src/a.cpp\"]\n",
                 {"src/a.cpp", "src/main.cpp"}) ==
        "`sources` of executable `x` only leaves files out: `!src/a.cpp`");
  CHECK(error_of("[lib.linux]\nsources = [\"!src/a.cpp\"]\n", {"src/a.cpp"}) ==
        "`sources` of [lib.linux] only leaves files out: `!src/a.cpp`");
  CHECK(error_of("[lib]\nsources = [\"!src/a.cpp\"]\n[cmake]\nroot = \"CMakeLists.txt\"\n",
                 {"CMakeLists.txt", "src/a.cpp"}) ==
        "`sources` of library `game` only leaves files out: `!src/a.cpp`");
}

TEST_CASE("sources: a table for one system may add what the others leave out") {
  CHECK(ok("[lib]\nsources = [\"src/*.cpp\", \"!src/*_linux.cpp\"]\n"
           "[lib.linux]\nsources = [\"src/*_linux.cpp\"]\n",
           {"src/a.cpp", "src/b_linux.cpp"})
            .library->sources == Strings{"src/a.cpp", "src/b_linux.cpp"});
}

TEST_CASE("tests: a pattern in main makes one for each file") {
  const Strings files = {"src/a.cpp",        "test/args.cpp",  "test/broken.cpp", "test/help.h",
                         "test/support.cpp", "test/words.cpp", "tests/unlisted.cpp"};
  const mud::Package p = ok(R"(
[[test]]
name = "with-args"
main = "test/args.cpp"
args = ["--fast"]
[[test]]
main = "test/*.cpp"
sources = ["test/support.cpp", "!test/broken.cpp"]
defines = ["X"]
)", files);
  CHECK(names_of(p.tests) == Strings{"with-args", "words"});
  CHECK(p.tests[0].args == Strings{"--fast"});
  CHECK(p.tests[1].main == "test/words.cpp");
  CHECK(p.tests[1].sources == Strings{"test/support.cpp", "test/words.cpp"});
  CHECK(p.tests[1].private_defines == Strings{"X"});
  CHECK(names_of(ok("[[bin]]\nmain = \"tools/*.cpp\"\n", {"tools/a.cpp", "tools/b.cpp"}).executables) ==
        Strings{"a", "b"});
  CHECK(error_of("[[test]]\nmain = \"checks/*.cpp\"\n", files) ==
        "`main` of [[test]] matches no source file: `checks/*.cpp`");
}

TEST_CASE("tests: a script has no target, and turns no discovery off") {
  const Strings files = {"src/main.cpp", "tests/run.sh", "tests/unit.cpp"};
  const mud::Package p = ok(
      "[[test]]\nname = \"spec\"\nscript = [\"tests/run.sh\", \"{bin.game}\"]\nfolder = \"tests\"\n",
      files);
  CHECK(names_of(p.tests) == Strings{"unit"});
  REQUIRE(p.script_tests.size() == 1);
  CHECK(p.script_tests[0].command == Strings{"tests/run.sh", "{bin.game}"});
  CHECK(p.script_tests[0].folder == "tests");

  CHECK(error_of("[[test]]\nname = \"s\"\nscript = [\"sh\", \"{bin.gone}\"]\n", files) ==
        "test `s` names a program that the project does not have: `{bin.gone}`");
  CHECK(error_of("[[test]]\nname = \"s\"\nscript = [\"tests/gone.sh\"]\n", files) ==
        "`script` of test `s` starts with a file that does not exist: `tests/gone.sh`");
  CHECK(error_of("[[test]]\nname = \"unit\"\nscript = [\"sh\"]\n", files) ==
        "two tests are called `unit`");
}

TEST_CASE("tests: the program in a word of a command") {
  const auto pieces = mud::command_pieces("--program={bin.game}:{x}");
  REQUIRE(pieces.size() == 3);
  CHECK(pieces[0].text == "--program=");
  CHECK(pieces[1].text == "game");
  CHECK(pieces[1].is_program);
  CHECK(pieces[2].text == ":{x}");
  CHECK_FALSE(pieces[2].is_program);
}

TEST_CASE("tests: one that includes a source of the library, itself or through a header beside it") {
  const Strings files = {"src/a.c", "src/b.c", "tests/common.h", "tests/one.c", "tests/two.c"};
  mud::Package p = ok("", files);
  std::map<std::string, std::string> texts = {{"tests/one.c", "#include <a.c>\n#include \"b.h\"\n"}};
  const auto includes = [&](std::size_t test) {
    std::map<std::string, int> asked;
    mud::find_included_sources(p, files, [&](const std::string& file) {
      CHECK(++asked[file] == 1);
      return texts[file];
    });
    return !p.tests[test].links_whole;
  };
  CHECK_FALSE(includes(0));
  texts["tests/one.c"] = "  #  include \"../src/a.c\" // for its static functions\n";
  CHECK(includes(0));
  CHECK_FALSE(includes(1));
  texts["tests/one.c"] = "#include \"a.c\"\n"; // src/ is looked in
  CHECK(includes(0));
  texts = {{"tests/common.h", "#include \"../src/b.c\"\n"}};
  CHECK(includes(0));
  CHECK(includes(1));
  texts = {{"tests/common.h", "#include \"table.c\"\n"}}; // none of the library's
  CHECK_FALSE(includes(0));
}

TEST_CASE("include folders: of one program, of the library alone, and those without being told") {
  const mud::Package p = ok(R"(
[lib]
private-include = ["third_party"]
[[bin]]
name = "game"
main = "src/main.cpp"
include = ["tools"]
[[test]]
name = "t"
main = "tests/t.cpp"
include = ["tests/support"]
)", {"src/a.cpp", "src/main.cpp", "tests/t.cpp"});
  CHECK(p.library->private_includes == Strings{"third_party"});
  CHECK(p.library->quote_includes == Strings{"src"});
  CHECK(p.executables[0].private_includes == Strings{"tools"});
  CHECK(p.executables[0].quote_includes == Strings{"src"});
  CHECK(p.tests[0].private_includes == Strings{"tests/support"});
  CHECK(p.tests[0].quote_includes == Strings{"src", "tests"});
}

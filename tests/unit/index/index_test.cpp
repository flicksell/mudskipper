#include "doctest/doctest.h"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../util/test_support.hpp"
#include "index/index.hpp"
#include "util/names.hpp"

namespace {

const std::string rev_a = "cd952f49f95bb27154ae77dbb103032d95f6e580";
const std::string rev_b = "208219daff58f2a7438f6931cc2ddc358acf33ef";
const std::string hash_a =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::string git_toml(std::string_view name, std::string_view url = "https://github.com/org/lib",
                     std::string_view extra = {}) {
  std::string text = "name = \"" + std::string(name) + "\"\n";
  text += "version = \"1.2.3\"\n";
  text += "git = \"" + std::string(url) + "\"\n";
  text += "rev = \"" + rev_a + "\"\n";
  text += extra;
  return text;
}

// The folder of one library in the index at `root`: its library.toml, and versions/<folder>/source.toml
// for each of `versions`, which are folder and text.
void put_library(const std::filesystem::path& root, std::string_view folder, const std::string& common,
                 const std::vector<std::pair<std::string, std::string>>& versions) {
  const std::filesystem::path library = root / "libraries" / folder;
  test::put(library / "library.toml", common);
  for (const auto& [version, text] : versions) {
    test::put(library / "versions" / version / "source.toml", text);
  }
}

std::string version_toml(std::string_view version, std::string_view extra = {}) {
  return "version = \"" + std::string(version) + "\"\nrev = \"" + rev_a + "\"\n" + std::string(extra);
}

std::string library_toml(std::string_view name, std::string_view url, std::string_view extra = {}) {
  return "name = \"" + std::string(name) + "\"\ngit = \"" + std::string(url) + "\"\n" + std::string(extra);
}

mud::Result<mud::Index> read(const std::vector<mud::IndexFile>& files,
                             std::string_view system = mud::host_system()) {
  return mud::read_index(files, "", system);
}

mud::IndexEntry parse_ok(std::string_view toml, std::string_view file_name) {
  const auto result = mud::parse_index_entry(toml, file_name);
  if (!result) {
    FAIL_CHECK("unexpected error: " << result.error().message);
  }
  REQUIRE(result.has_value());
  return *result;
}

mud::Error parse_err(std::string_view toml, std::string_view file_name) {
  const auto result = mud::parse_index_entry(toml, file_name);
  REQUIRE_FALSE(result.has_value());
  return result.error();
}

void check_err_names(const mud::Error& error, std::string_view file_name, std::string_view key) {
  CAPTURE(error.message);
  CHECK(error.message.find(file_name) != std::string::npos);
  CHECK(error.message.find(key) != std::string::npos);
}

} // namespace

// ------------------------------------------------------------------------- parse_index_entry

TEST_CASE("index: parses a full git entry with every setting") {
  const std::string toml = R"(
name = "libpng"
version = "1.6.59"

git = "https://github.com/pnggroup/libpng"
tag = "v1.6.59"
rev = "cd952f49f95bb27154ae77dbb103032d95f6e580"

repositories = [
  "https://github.com/glennrp/libpng",
  "https://git.code.sf.net/p/libpng/code",
]

find = ["PNG"]
module-only = ["PNG"]
options = { PNG_SHARED = false, PNG_STATIC = true, PNG_LEVEL = 9, PNG_PREFIX = "m_", BUILD_SHARED_LIBS = false }
targets = ["PNG::PNG"]
subdir = "build/cmake"
aliases = { png = "PNG::PNG" }
find-variables = { PNG_USE_STATIC = true, PNG_RETRIES = 3, PNG_MODE = "static" }

[vendor.imgui]
git = "https://github.com/ocornut/imgui"
rev = "208219DAFF58F2A7438F6931CC2DDC358ACF33EF"

[vendor.stb]
url = "https://example.org/stb-1.0.tar.gz"
sha256 = "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef"
)";

  const mud::IndexEntry entry = parse_ok(toml, "registry/libpng.toml");
  CHECK(entry.name == "libpng");
  CHECK(entry.version == "1.6.59");
  CHECK(entry.source.kind == mud::Pin::Kind::git);
  CHECK(entry.source.url == "https://github.com/pnggroup/libpng");
  CHECK(entry.source.ref_kind == "tag");
  CHECK(entry.source.ref == "v1.6.59");
  CHECK(entry.source.commit == rev_a);
  CHECK(entry.source.sha256.empty());
  CHECK(entry.repositories == std::vector<std::string>{
                                  "https://github.com/glennrp/libpng",
                                  "https://git.code.sf.net/p/libpng/code",
                              });
  CHECK(entry.settings.find == std::vector<std::string>{"PNG"});
  CHECK(entry.settings.module_only == std::vector<std::string>{"PNG"});
  CHECK(entry.settings.options == std::map<std::string, std::string>{
                                      {"BUILD_SHARED_LIBS", "OFF"},
                                      {"PNG_LEVEL", "9"},
                                      {"PNG_PREFIX", "m_"},
                                      {"PNG_SHARED", "OFF"},
                                      {"PNG_STATIC", "ON"},
                                  });
  CHECK(entry.settings.targets == std::vector<std::string>{"PNG::PNG"});
  CHECK(entry.settings.subdir == "build/cmake");
  CHECK(entry.settings.aliases == std::map<std::string, std::string>{{"png", "PNG::PNG"}});
  CHECK(entry.settings.find_variables == std::map<std::string, std::string>{
                                             {"PNG_MODE", "static"},
                                             {"PNG_RETRIES", "3"},
                                             {"PNG_USE_STATIC", "ON"},
                                         });
  REQUIRE(entry.settings.vendor.size() == 2);
  const mud::Pin& imgui = entry.settings.vendor.at("imgui");
  CHECK(imgui.kind == mud::Pin::Kind::git);
  CHECK(imgui.url == "https://github.com/ocornut/imgui");
  CHECK(imgui.ref_kind.empty());
  CHECK(imgui.ref.empty());
  CHECK(imgui.commit == rev_b);
  const mud::Pin& stb = entry.settings.vendor.at("stb");
  CHECK(stb.kind == mud::Pin::Kind::url);
  CHECK(stb.url == "https://example.org/stb-1.0.tar.gz");
  CHECK(stb.sha256 == hash_a);
  CHECK_FALSE(entry.settings.cpp.has_value());
}

TEST_CASE("index: parses a git entry without tag and normalises upper-case rev") {
  const std::string toml = R"(
name = "zlib"
version = "1.3.2"
git = "https://github.com/madler/zlib"
rev = "CD952F49F95BB27154AE77DBB103032D95F6E580"
module-only = ["ZLIB"]
)";
  const mud::IndexEntry entry = parse_ok(toml, "zlib.toml");
  CHECK(entry.source.kind == mud::Pin::Kind::git);
  CHECK(entry.source.ref_kind.empty());
  CHECK(entry.source.ref.empty());
  CHECK(entry.source.commit == rev_a);
  CHECK(entry.settings.module_only == std::vector<std::string>{"ZLIB"});
}

TEST_CASE("index: parses a url archive entry with empty optional settings") {
  const std::string toml = R"(
name = "boost"
version = "1.87.0"
url = "https://example.org/boost-1.87.0.tar.xz"
sha256 = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"
repositories = []
find = []
module-only = []
options = {}
targets = []
subdir = ""
aliases = {}
find-variables = {}
vendor = {}
)";
  const mud::IndexEntry entry = parse_ok(toml, "boost.toml");
  CHECK(entry.name == "boost");
  CHECK(entry.version == "1.87.0");
  CHECK(entry.source.kind == mud::Pin::Kind::url);
  CHECK(entry.source.url == "https://example.org/boost-1.87.0.tar.xz");
  CHECK(entry.source.sha256 == hash_a);
  CHECK(entry.source.commit.empty());
  CHECK(entry.settings == mud::Settings{});
}

TEST_CASE("index: rejects invalid TOML without throwing") {
  const mud::Error err = parse_err("name = [unclosed", "bad.toml");
  CHECK(err.message.find("bad.toml") != std::string::npos);
  CHECK(err.message.find("invalid TOML") != std::string::npos);
}

TEST_CASE("index: rejects unknown keys including cpp") {
  const mud::Error unknown = parse_err(git_toml("fmt", "https://example.com/a/b", "versoin = \"1\"\n"),
                                       "fmt.toml");
  check_err_names(unknown, "fmt.toml", "versoin");
  CHECK(unknown.help == "did you mean `version`?");

  const mud::Error cpp = parse_err(git_toml("fmt", "https://example.com/a/b", "cpp = 20\n"),
                                   "fmt.toml");
  check_err_names(cpp, "fmt.toml", "cpp");
  CHECK(cpp.help.find("manifest") != std::string::npos);
}

TEST_CASE("index: validates name") {
  check_err_names(
      parse_err("version = \"1.0\"\ngit = \"u\"\nrev = \"" + rev_a + "\"\n", "fmt.toml"),
      "fmt.toml", "name");
  check_err_names(
      parse_err("name = 42\nversion = \"1.0\"\ngit = \"u\"\nrev = \"" + rev_a + "\"\n", "fmt.toml"),
      "fmt.toml", "name");
  check_err_names(parse_err(git_toml("BadName"), "BadName.toml"), "BadName.toml", "name");
  // The file it is read from has a name of its own.
  CHECK(parse_ok(git_toml("fmt"), "other.toml").name == "fmt");
}

TEST_CASE("index: validates version") {
  check_err_names(parse_err("name = \"fmt\"\ngit = \"u\"\nrev = \"" + rev_a + "\"\n", "fmt.toml"),
                  "fmt.toml", "version");
  check_err_names(
      parse_err("name = \"fmt\"\nversion = 1\ngit = \"u\"\nrev = \"" + rev_a + "\"\n", "fmt.toml"),
      "fmt.toml", "version");
  check_err_names(parse_err("name = \"fmt\"\nversion = \"*\"\ngit = \"u\"\nrev = \"" + rev_a +
                                "\"\n",
                            "fmt.toml"),
                  "fmt.toml", "version");
  check_err_names(parse_err("name = \"fmt\"\nversion = \"v1.2.3\"\ngit = \"u\"\nrev = \"" + rev_a +
                                "\"\n",
                            "fmt.toml"),
                  "fmt.toml", "version");
}

TEST_CASE("index: validates git and url source fields") {
  // Neither git nor url.
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\n", "a.toml"), "a.toml", "git");
  // Both git and url.
  check_err_names(parse_err(git_toml("a", "https://example.com/a/b",
                                     "url = \"https://example.com/a.tar.gz\"\nsha256 = \"" +
                                         hash_a + "\"\n"),
                            "a.toml"),
                  "a.toml", "url");
  // git missing rev, bad rev, empty git, empty tag, sha256 with git.
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\ngit = \"https://x/y/z\"\n", "a.toml"),
                  "a.toml", "rev");
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\ngit = \"\"\nrev = \"" + rev_a + "\"\n",
                            "a.toml"),
                  "a.toml", "git");
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\ngit = \"u\"\nrev = \"abc123\"\n",
                            "a.toml"),
                  "a.toml", "rev");
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\ngit = \"u\"\nrev = \"z" +
                                rev_a.substr(1) + "\"\n",
                            "a.toml"),
                  "a.toml", "rev");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "tag = \"\"\n"), "a.toml"), "a.toml",
                  "tag");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "tag = 12\n"), "a.toml"), "a.toml",
                  "tag");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "sha256 = \"" + hash_a + "\"\n"),
                            "a.toml"),
                  "a.toml", "sha256");

  // url missing sha256, bad sha256, empty url, rev/tag with url.
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\nurl = \"https://x/a.tgz\"\n", "a.toml"),
                  "a.toml", "sha256");
  check_err_names(
      parse_err("name = \"a\"\nversion = \"1\"\nurl = \"\"\nsha256 = \"" + hash_a + "\"\n",
                "a.toml"),
      "a.toml", "url");
  check_err_names(
      parse_err("name = \"a\"\nversion = \"1\"\nurl = \"https://x/a.tgz\"\nsha256 = \"deadbeef\"\n",
                "a.toml"),
      "a.toml", "sha256");
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\nurl = \"https://x/a.tgz\"\nsha256 = \"" +
                                hash_a + "\"\nrev = \"" + rev_a + "\"\n",
                            "a.toml"),
                  "a.toml", "rev");
  check_err_names(parse_err("name = \"a\"\nversion = \"1\"\nurl = \"https://x/a.tgz\"\nsha256 = \"" +
                                hash_a + "\"\ntag = \"v1\"\n",
                            "a.toml"),
                  "a.toml", "tag");
}

TEST_CASE("index: the components setting") {
  const mud::IndexEntry entry =
      parse_ok(git_toml("sfml", "https://github.com/SFML/SFML", "components = [\"Window\"]\n"),
               "sfml.toml");
  CHECK(entry.settings.components == std::vector<std::string>{"Window"});
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "components = [\"a b\"]\n"), "a.toml"), "a.toml",
      "components");
}

TEST_CASE("index: validates repositories, find, module-only, targets and subdir") {
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "repositories = \"x\"\n"), "a.toml"),
                  "a.toml", "repositories");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "repositories = [\"\"]\n"), "a.toml"),
                  "a.toml", "repositories");

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "find = [1]\n"), "a.toml"), "a.toml",
                  "find");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "find = [\"\"]\n"), "a.toml"), "a.toml",
                  "find");
  for (const char* bad :
       {"a)\\nmessage(FATAL_ERROR x)", "../escape", "foo bar", "foo;bar", "foo::bar", ".foo",
        "-foo", "+foo", "$<1:x>"}) {
    CAPTURE(bad);
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z", std::string("find = [\"") + bad + "\"]\n"),
                  "a.toml"),
        "a.toml", "find");
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z", std::string("module-only = [\"") + bad + "\"]\n"),
                  "a.toml"),
        "a.toml", "module-only");
  }

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "module-only = \"a\"\n"), "a.toml"),
                  "a.toml", "module-only");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "find = [\"A\"]\nmodule-only = [\"Other\"]\n"),
                "a.toml"),
      "a.toml", "module-only");

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "targets = [\"\"]\n"), "a.toml"),
                  "a.toml", "targets");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "targets = [\"$<TARGET_FILE:x>\"]\n"), "a.toml"),
      "a.toml", "targets");
  for (const char* bad :
       {"$x", "<y>", "foo bar", "foo)\\nmsg()", "../foo", "foo:bar", "::foo", "foo::", "foo:::bar",
        "foo::::bar", "foo::-bar", ".foo", "-foo", "foo;bar"}) {
    CAPTURE(bad);
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z", std::string("targets = [\"") + bad + "\"]\n"),
                  "a.toml"),
        "a.toml", "targets");
  }

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = 1\n"), "a.toml"), "a.toml",
                  "subdir");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = \"build\\\\cmake\"\n"),
                            "a.toml"),
                  "a.toml", "subdir");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = \"/abs\"\n"), "a.toml"),
                  "a.toml", "subdir");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = \"../up\"\n"), "a.toml"),
                  "a.toml", "subdir");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = \"a/../b\"\n"), "a.toml"),
                  "a.toml", "subdir");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "subdir = \"$<CONFIG>\"\n"), "a.toml"),
                  "a.toml", "subdir");
  // The rule of the manifest, word for word: one spelling for each folder.
  for (const char* subdir : {"./cmake", "cmake/", "a//b", "."}) {
    CAPTURE(subdir);
    const mud::Error error = parse_err(
        git_toml("a", "https://x/y/z", "subdir = \"" + std::string(subdir) + "\"\n"), "a.toml");
    CHECK(error.message.find("`subdir` must not have an empty or `.` part: `" +
                             std::string(subdir) + "`") != std::string::npos);
  }
}

TEST_CASE("index: validates options including every reserved option") {
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "options = []\n"), "a.toml"), "a.toml",
                  "options");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "options = { \"1BAD\" = true }\n"),
                            "a.toml"),
                  "a.toml", "options");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "options = { FOO = 1.5 }\n"), "a.toml"),
                  "a.toml", "options.FOO");

  const std::string_view reserved[] = {
      "CMAKE_INSTALL_PREFIX",
      "CMAKE_TOOLCHAIN_FILE",
      "CMAKE_BUILD_TYPE",
      "CMAKE_PREFIX_PATH",
      "CMAKE_PROJECT_TOP_LEVEL_INCLUDES",
      "CMAKE_MAKE_PROGRAM",
      mud::names::hook_dir_variable,
      "FETCHCONTENT_SOURCE_DIR_IMGUI",
  };
  for (const std::string_view key : reserved) {
    CAPTURE(key);
    const std::string extra = "options = { " + std::string(key) + " = \"x\" }\n";
    check_err_names(parse_err(git_toml("a", "https://x/y/z", extra), "a.toml"), "a.toml",
                    "options." + std::string(key));
  }
}

TEST_CASE("index: validates aliases, find-variables and vendor") {
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "aliases = []\n"), "a.toml"), "a.toml",
                  "aliases");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "aliases = { x = 1 }\n"), "a.toml"),
                  "a.toml", "aliases.x");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "aliases = { x = \"\" }\n"), "a.toml"),
                  "a.toml", "aliases.x");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "aliases = { x = \"$<BOOL:1>\" }\n"), "a.toml"),
      "a.toml", "aliases.x");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "aliases = { \"$<BOOL:1>\" = \"a::a\" }\n"),
                "a.toml"),
      "a.toml", "aliases");
  for (const char* bad :
       {"foo bar", "foo)\\nmsg()", "../foo", "foo:bar", "::foo", "foo::", "foo:::bar", ".foo",
        "-foo", "foo;bar"}) {
    CAPTURE(bad);
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z",
                           std::string("aliases = { \"") + bad + "\" = \"a::a\" }\n"),
                  "a.toml"),
        "a.toml", "aliases");
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z",
                           std::string("aliases = { x = \"") + bad + "\" }\n"),
                  "a.toml"),
        "a.toml", "aliases.x");
  }

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "find-variables = []\n"), "a.toml"),
                  "a.toml", "find-variables");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "find-variables = { \"1BAD\" = 1 }\n"),
                            "a.toml"),
                  "a.toml", "find-variables");
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "find-variables = { X = 3.14 }\n"),
                            "a.toml"),
                  "a.toml", "find-variables.X");
  for (const char* name :
       {"MUD_SYSTEM_ALLOWLIST", "MUD_HOOK_DIR", "MUD_PACKAGES", "CMAKE_IGNORE_PREFIX_PATH",
        "CMAKE_IGNORE_PATH", "CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH", "CMAKE_FIND_ROOT_PATH",
        "CMAKE_PREFIX_PATH", "CMAKE_MODULE_PATH", "CMAKE_SYSTEM_PREFIX_PATH",
        "CMAKE_TOOLCHAIN_FILE", "CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_PROJECT_INCLUDE"}) {
    CAPTURE(name);
    const mud::Error err = parse_err(
        git_toml("a", "https://x/y/z",
                 std::string("find-variables = { ") + name + " = \"x\" }\n"),
        "a.toml");
    check_err_names(err, "a.toml", std::string("find-variables.") + name);
    CHECK(err.message.find("is reserved") != std::string::npos);
    CHECK(err.exit_code == mud::exit_usage);
  }

  check_err_names(parse_err(git_toml("a", "https://x/y/z", "vendor = []\n"), "a.toml"), "a.toml",
                  "vendor");
  for (const char* bad : {"ImGui", "_imgui"}) {
    CAPTURE(bad);
    check_err_names(
        parse_err(git_toml("a", "https://x/y/z",
                           std::string("[vendor.") + bad + "]\ngit = \"u\"\nrev = \"" + rev_a +
                               "\"\n"),
                  "a.toml"),
        "a.toml", "vendor");
  }
  check_err_names(parse_err(git_toml("a", "https://x/y/z", "vendor = { imgui = \"x\" }\n"),
                            "a.toml"),
                  "a.toml", "vendor.imgui");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z",
                         "[vendor.imgui]\ngit = \"u\"\ntag = \"v1\"\nrev = \"" + rev_a + "\"\n"),
                "a.toml"),
      "a.toml", "vendor.imgui.tag");
  check_err_names(
      parse_err(git_toml("a", "https://x/y/z", "[vendor.imgui]\ngit = \"u\"\nrev = \"short\"\n"),
                "a.toml"),
      "a.toml", "vendor.imgui.rev");
  check_err_names(parse_err(git_toml("a", "https://x/y/z",
                                     "[vendor.stb]\nurl = \"u\"\nsha256 = \"short\"\n"),
                            "a.toml"),
                  "a.toml", "vendor.stb.sha256");
}

// ------------------------------------------------------------------------------- normalize_url

TEST_CASE("index: normalize_url matches every row of the contract table") {
  const struct {
    std::string_view input;
    std::string_view expected;
  } cases[] = {
      {"https://github.com/fmtlib/fmt", "github.com/fmtlib/fmt"},
      {"https://github.com/fmtlib/fmt.git", "github.com/fmtlib/fmt"},
      {"HTTPS://GitHub.com/FmtLib/FMT", "github.com/fmtlib/fmt"},
      {"git@github.com:fmtlib/fmt.git", "github.com/fmtlib/fmt"},
      {"ssh://git@github.com/fmtlib/fmt", "github.com/fmtlib/fmt"},
      {"https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz", "github.com/fmtlib/fmt"},
      {"https://github.com/fmtlib/fmt/releases/download/12.2.1/fmt-12.2.1.zip",
       "github.com/fmtlib/fmt"},
      {"https://git.example.com:8443/team/lib.git", "git.example.com/team/lib"},
      {"https://gitlab.xiph.org/xiph/ogg.git", "gitlab.xiph.org/xiph/ogg"},
      {"https://zlib.net/zlib-1.3.2.tar.gz", "zlib.net/zlib-1.3.2.tar.gz"},
      {"https://gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2",
       "gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2"},
      {"https://gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-1.62.tar.bz2",
       "gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-1.62.tar.bz2"},
      {"file:///tmp/Libs/Alpha.git/", "file:/tmp/libs/alpha"},
      {"/tmp/Libs/Alpha.tar.gz", "file:/tmp/libs/alpha.tar.gz"},
      {"C:/Libs/Alpha", "file:/c:/libs/alpha"},
  };
  for (const auto& [input, expected] : cases) {
    CAPTURE(input);
    CHECK(mud::normalize_url(input) == expected);
  }
}

TEST_CASE("index: normalize_url handles every clause and non-URL text") {
  // Schemes: git://, git+https://, http://.
  CHECK(mud::normalize_url("git://github.com/fmtlib/fmt.git") == "github.com/fmtlib/fmt");
  CHECK(mud::normalize_url("git+https://github.com/fmtlib/fmt.git") == "github.com/fmtlib/fmt");
  CHECK(mud::normalize_url("http://github.com/fmtlib/fmt/") == "github.com/fmtlib/fmt");

  // Userinfo with password before '/', '@' after '/' is kept, port with userinfo.
  CHECK(mud::normalize_url("https://user:pass@git.example.com:2222/team/lib.git") ==
        "git.example.com/team/lib");
  CHECK(mud::normalize_url("https://github.com/org/repo@v1") == "github.com/org/repo@v1");

  // SCP host:path where owner starts with digits is not mistaken for a port.
  CHECK(mud::normalize_url("git@github.com:7zip/lzma.git") == "github.com/7zip/lzma");

  // file: keeps the full path, strips trailing '/' and '.git', never truncates to 3 parts.
  CHECK(mud::normalize_url("FILE:///a/b/c/d/Repo.git") == "file:/a/b/c/d/repo");
  CHECK(mud::normalize_url("file:///a/b/c/d/Repo/") == "file:/a/b/c/d/repo");
  CHECK(mud::normalize_url("file:/a/b/c/d/Repo.git/") == "file:/a/b/c/d/repo");

  // Archives keep their whole path off the forges, and three parts on them, self-hosted GitLab
  // included. A repository on a file site is not an archive.
  CHECK(mud::normalize_url("https://ftp.gnu.org/pub/gnu/ncurses/ncurses-6.6.tar.gz") ==
        "ftp.gnu.org/pub/gnu/ncurses/ncurses-6.6.tar.gz");
  CHECK(mud::normalize_url("https://www.lua.org/ftp/lua-5.4.9.zip") ==
        "www.lua.org/ftp/lua-5.4.9.zip");
  CHECK(mud::normalize_url("https://gitlab.freedesktop.org/a/b/-/archive/1.0/b-1.0.tar.gz") ==
        "gitlab.freedesktop.org/a/b");
  CHECK(mud::normalize_url("https://codeberg.org/a/b/archive/v1.tar.gz") == "codeberg.org/a/b");
  CHECK(mud::normalize_url("https://bitbucket.org/a/b/get/v1.zip") == "bitbucket.org/a/b");
  CHECK(mud::normalize_url("https://sourceware.org/git/bzip2.git") == "sourceware.org/git/bzip2");
  CHECK(mud::normalize_url("https://example.org/pub/lib/") == "example.org/pub/lib");

  // Non-URL text never fails and comes back lower-cased.
  CHECK(mud::normalize_url("Not A URL") == "not a url");
  CHECK(mud::normalize_url("").empty());
}

// ----------------------------------------------------------------------- make_index & load_index

TEST_CASE("index: empty index and sorted lookup") {
  const auto empty = mud::make_index({});
  REQUIRE(empty.has_value());
  CHECK(empty->entries.empty());
  CHECK(empty->find("zlib") == nullptr);

  const auto built = mud::make_index({
      parse_ok(git_toml("zlib", "https://github.com/madler/zlib", "find = [\"ZLIB\"]\n"),
               "zlib.toml"),
      parse_ok(git_toml("fmt", "https://github.com/fmtlib/fmt"), "fmt.toml"),
  });
  REQUIRE(built.has_value());
  REQUIRE(built->entries.size() == 2);
  CHECK(built->entries[0].name == "fmt");
  CHECK(built->entries[1].name == "zlib");
  REQUIRE(built->find("fmt") != nullptr);
  CHECK(built->find("fmt")->name == "fmt");
  REQUIRE(built->find("zlib") != nullptr);
  CHECK(built->find("zlib")->name == "zlib");
  CHECK(built->find("missing") == nullptr);
}

TEST_CASE("index: make_index rejects duplicate name, CMake name and normalised URL conflicts") {
  // Duplicate package name.
  const auto dup_name = mud::make_index({
      parse_ok(git_toml("fmt", "https://github.com/fmtlib/fmt"), "fmt.toml"),
      parse_ok(git_toml("fmt", "https://github.com/other/fmt"), "fmt.toml"),
  });
  REQUIRE_FALSE(dup_name.has_value());
  CHECK(dup_name.error().message.find("fmt") != std::string::npos);

  // Case-insensitive CMake package name conflict across two files.
  const auto dup_find = mud::make_index({
      parse_ok(git_toml("libpng", "https://github.com/pnggroup/libpng", "find = [\"PNG\"]\n"),
               "libpng.toml"),
      parse_ok(git_toml("other", "https://github.com/org/other", "find = [\"png\"]\n"),
               "other.toml"),
  });
  REQUIRE_FALSE(dup_find.has_value());
  CHECK(dup_find.error().message.find("libpng") != std::string::npos);
  CHECK(dup_find.error().message.find("other") != std::string::npos);

  // Normalised URL conflict across git and repositories.
  const auto dup_url = mud::make_index({
      parse_ok(git_toml("libpng", "https://github.com/pnggroup/libpng",
                        "repositories = [\"https://github.com/glennrp/libpng\"]\n"),
               "libpng.toml"),
      parse_ok(git_toml("mirror", "git@github.com:glennrp/libpng.git"), "mirror.toml"),
  });
  REQUIRE_FALSE(dup_url.has_value());
  CHECK(dup_url.error().message.find("libpng") != std::string::npos);
  CHECK(dup_url.error().message.find("mirror") != std::string::npos);

  // One entry listing two URLs that normalise to the same key is not a cross-file conflict.
  const auto self_url = mud::make_index({
      parse_ok(git_toml("fmt", "https://github.com/fmtlib/fmt",
                        "repositories = [\"git@github.com:fmtlib/fmt.git\"]\n"),
               "fmt.toml"),
  });
  CHECK(self_url.has_value());
}

TEST_CASE("index: ref_prefix is the text before the first digit, and nothing for a commit") {
  CHECK(mud::ref_prefix("c-7.0.2") == "c-");
  CHECK(mud::ref_prefix("cpp-9.0.0") == "cpp-");
  CHECK(mud::ref_prefix("v1.0") == "v");
  CHECK(mud::ref_prefix("1.2.3").empty());
  CHECK(mud::ref_prefix("cpp_master") == "cpp_master");
  CHECK(mud::ref_prefix("").empty());
  CHECK(mud::ref_prefix(rev_a).empty());
  CHECK(mud::ref_prefix("e1b8bc8").empty());
  CHECK(mud::ref_prefix("e1b8bc").empty() == false); // six digits is a name, not a commit
}

TEST_CASE("index: entries share a repository only when their refs start differently") {
  const auto entry = [](std::string_view name, std::string_view tag, std::string_view extra = {}) {
    std::string more = std::string(extra);
    if (!tag.empty()) {
      more += "tag = \"" + std::string(tag) + "\"\n";
    }
    return parse_ok(git_toml(name, "https://github.com/msgpack/msgpack-c", more),
                    std::string(name) + ".toml");
  };

  const auto shared = mud::make_index({entry("msgpack-c", "c-7.0.2"),
                                       entry("msgpack-cxx", "cpp-9.0.0",
                                             "find = [\"msgpack-cxx\"]\n")});
  REQUIRE(shared.has_value());
  const auto map = mud::make_name_map(*shared, {});
  REQUIRE(map.has_value());
  const std::string url = "https://github.com/msgpack/msgpack-c.git";
  CHECK(map->package_for_url(url, "c-6.1.0") == "msgpack-c");
  CHECK(map->package_for_url(url, "cpp-6.1.0", "msgpack-c") == "msgpack-cxx");
  CHECK_FALSE(map->package_for_url(url, "v1.0", "msgpack-c").has_value());
  CHECK(map->package_for_url(url, rev_a, "MSGPACK-CXX") == "msgpack-cxx");
  CHECK(map->package_for_url(url, "", "msgpack-c") == "msgpack-c");
  CHECK_FALSE(map->package_for_url(url, rev_a, "msgpack").has_value());
  CHECK_FALSE(map->package_for_url(url).has_value());

  // A dependency of the manifest under a third name may not take the URL.
  const auto other = mud::make_name_map(*shared, {{"msgpack", {}, {url}}});
  REQUIRE_FALSE(other.has_value());
  CHECK(other.error().message.find("`msgpack-c` or `msgpack-cxx`") != std::string::npos);
  // Under one of theirs it may, and the other keeps its claim.
  const auto own = mud::make_name_map(*shared, {{"msgpack-c", {}, {url}}});
  REQUIRE(own.has_value());
  CHECK(own->package_for_url(url, "cpp-6.1.0") == "msgpack-cxx");

  // Nothing tells them apart: the same start, or a commit only.
  for (const auto& [a, b] : std::vector<std::pair<std::string, std::string>>{
           {"v1.0", "v2.0"}, {"c-7.0.2", ""}, {"", ""}, {"1.0", "2.0"}}) {
    const auto clash = mud::make_index({entry("one", a), entry("two", b)});
    REQUIRE_FALSE(clash.has_value());
    CHECK(clash.error().message.find("both claim URL") != std::string::npos);
    CHECK(clash.error().help.find("c-7.0.2") != std::string::npos);
  }
}

TEST_CASE("index: load_index loads the built-in embedded index") {
  test::ScopedEnv unset_reg(std::string(mud::names::env_registry), std::nullopt);
  const auto builtin = mud::load_index();
  REQUIRE(builtin.has_value());

  // Empty MUD_REGISTRY counts as unset.
  test::ScopedEnv empty_reg(std::string(mud::names::env_registry), std::string(""));
  const auto builtin_empty_env = mud::load_index();
  REQUIRE(builtin_empty_env.has_value());
  CHECK(builtin_empty_env->entries.size() == builtin->entries.size());
}

TEST_CASE("index: load_index reads the libraries of MUD_REGISTRY and nothing else") {
  test::TempDir dir;
  // Folders are addresses: what the files say counts.
  put_library(dir.path, "a folder", library_toml("fmt", "https://github.com/fmtlib/fmt"),
              {{"first", version_toml("11.2.0")}, {"second", version_toml("12.2.1")}});
  test::put(dir.path / "libraries" / "a folder" / "notes.md", "not toml at all {{{");
  test::put(dir.path / "libraries" / "a folder" / "example" / "example.toml", "broken = [");
  test::put(dir.path / "libraries" / "README.md", "not toml at all {{{");
  test::put(dir.path / "libraries" / "empty" / "other.toml", "broken = [");
  test::put(dir.path / "registry" / "zlib.toml", "broken = [");

  test::ScopedEnv reg(std::string(mud::names::env_registry), dir.path.string());
  const auto loaded = mud::load_index();
  REQUIRE_MESSAGE(loaded, (loaded ? std::string() : loaded.error().message));
  REQUIRE(loaded->entries.size() == 2);
  CHECK(loaded->find("fmt")->version == "12.2.1");
  CHECK(loaded->libraries().size() == 1);
  CHECK(loaded->find("a folder") == nullptr);

  // Empty folder yields an empty index.
  test::TempDir empty_dir;
  test::ScopedEnv empty_reg(std::string(mud::names::env_registry), empty_dir.path.string());
  const auto empty = mud::load_index();
  REQUIRE(empty.has_value());
  CHECK(empty->entries.empty());
}

TEST_CASE("index: what leads to a file that mud reads") {
  for (const std::string_view path :
       {"libraries", "libraries/a", "libraries/a/library.toml", "libraries/a/versions", "libraries/a/versions/1",
        "libraries/a/versions/1/source.toml", "libraries/a/versions/1/patches", "libraries/a/versions/1/files",
        "libraries/a/versions/1/files/b/c", "measured", "measured/installs.txt", "measured/results.json"}) {
    CAPTURE(path);
    CHECK(mud::index_leads_through(path));
  }
  for (const std::string_view path :
       {"README.md", "tools", "measured/other.json", "libraries/a/notes.md", "libraries/a/example/b",
        "libraries/a/versions/1/example", "libraries/a/versions/1/example/files", "libraries/a/versions/1/notes.md"}) {
    CAPTURE(path);
    CHECK_FALSE(mud::index_leads_through(path));
  }
}

#ifndef _WIN32 // making a link needs a right there that a user often lacks
TEST_CASE("index: a symbolic link anywhere mud reads is an error") {
  namespace fs = std::filesystem;
  test::TempDir outside;
  put_library(outside.path, "foo", library_toml("foo", "https://github.com/org/foo"),
              {{"1.0", version_toml("1.0")}});
  test::put(outside.path / "libraries/foo/versions/1.0/files/secret", "not the index's\n");
  test::put(outside.path / "libraries/foo/versions/1.0/patches/a.patch", "--- a\n");
  test::put(outside.path / "measured/installs.txt", "foo 1.0\n");
  REQUIRE(mud::read_index_dir(outside.path, "the index").has_value());
  for (const std::string link :
       {"libraries", "libraries/foo", "libraries/foo/library.toml", "libraries/foo/versions",
        "libraries/foo/versions/1.0", "libraries/foo/versions/1.0/source.toml",
        "libraries/foo/versions/1.0/files", "libraries/foo/versions/1.0/files/secret",
        "libraries/foo/versions/1.0/patches", "measured", "measured/installs.txt"}) {
    CAPTURE(link);
    test::TempDir dir;
    fs::copy(outside.path, dir.path, fs::copy_options::recursive);
    fs::remove_all(dir.path / link);
    fs::create_symlink(outside.path / link, dir.path / link);
    const auto files = mud::read_index_dir(dir.path, "the index");
    REQUIRE_FALSE(files.has_value());
    CHECK(files.error().message == "the index holds a symbolic link: " + (dir.path / link).string());
  }
}
#endif

TEST_CASE("index: files that are too large together are not read") {
  test::TempDir dir;
  put_library(dir.path, "foo", library_toml("foo", "https://github.com/org/foo"),
              {{"1.0", version_toml("1.0")}});
  const std::filesystem::path files = dir.path / "libraries/foo/versions/1.0/files";
  for (const char* name : {"a", "b"}) {
    test::put(files / name, "");
    std::filesystem::resize_file(files / name, 33 * 1024 * 1024);
  }
  const auto read = mud::read_index_dir(dir.path, "the index");
  REQUIRE_FALSE(read.has_value());
  CHECK(read.error().message ==
        "the index is larger than 64 MB with " +
            (dir.path / "libraries/foo/versions/1.0/files/b").string());
  std::filesystem::remove(files / "b");
  CHECK(mud::read_index_dir(dir.path, "the index").has_value());
}

TEST_CASE("index: one fetched from a host names no source on this machine") {
  test::ScopedEnv no_registry(std::string(mud::names::env_registry), std::nullopt);
  const auto fetched = [](std::string_view from, const std::string& git, const std::string& more = {}) {
    test::ScopedEnv source(std::string(mud::names::env_index), std::string{from});
    return mud::read_fetched_index({{"libraries/foo/library.toml", library_toml("foo", git, more)},
                                    {"libraries/foo/versions/1.0/source.toml", version_toml("1.0")}});
  };
  const std::string host = "https://example.org/index#main";
  const std::string vendor = "[windows.vendor.bar]\ngit = \"/srv/bar\"\nrev = \"" + rev_a + "\"\n" +
                             "[linux.vendor.bar]\ngit = \"/srv/bar\"\nrev = \"" + rev_a + "\"\n" +
                             "[macos.vendor.bar]\ngit = \"/srv/bar\"\nrev = \"" + rev_a + "\"\n";
  for (const std::string local : {"file:///srv/foo", "FILE:///srv/foo", " file:///srv/foo", "/srv/foo", "../foo", ".",
                                  "C:/foo", "\\\\\\\\server\\\\foo", "ext::sh -c id"}) {
    CAPTURE(local);
    const auto refused = fetched(host, local);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().message.starts_with("`foo` 1.0: its source must name a host: `"));
    // An index on this machine is its user's own.
    CHECK(fetched("/srv/index", local).has_value());
    CHECK(fetched("file:///srv/index", local).has_value());
  }
  const auto refused = fetched(host, "https://github.com/org/foo", vendor);
  REQUIRE_FALSE(refused.has_value());
  CHECK(refused.error().message == "`foo` 1.0: `vendor.bar` must name a host: `/srv/bar`");
  for (const std::string good : {"https://github.com/org/foo", "http://example.org/foo", "git@github.com:org/foo.git",
                                 "ssh://git@example.org/foo"}) {
    CAPTURE(good);
    CHECK(fetched(host, good).has_value());
  }
}

TEST_CASE("index: the digest changes with the index's files and nothing else") {
  test::TempDir dir;
  const std::string fmt = library_toml("fmt", "https://github.com/fmtlib/fmt");
  put_library(dir.path, "fmt", fmt, {{"1.0", version_toml("1.0")}});
  test::ScopedEnv reg(std::string(mud::names::env_registry), dir.path.string());
  const auto first = mud::load_index_digest();
  REQUIRE(first.has_value());
  CHECK(first->size() == 64);
  CHECK(mud::load_index_digest().value_or("") == *first);

  // Files that change no build leave it alone.
  test::put(dir.path / "README.md", "notes");
  test::put(dir.path / "libraries" / "fmt" / "notes.md", "notes");
  test::put(dir.path / "measured" / "installs.txt", "fmt 1.0 include=fmt\n");
  CHECK(mud::load_index_digest().value_or("") == *first);

  // A changed setting, an added version, a patch and a renamed file each change it, without parsing.
  std::string last = *first;
  const auto changed = [&] {
    const std::string now = mud::load_index_digest().value_or("");
    const bool differs = !now.empty() && now != last;
    last = now;
    return differs;
  };
  test::put(dir.path / "libraries" / "fmt" / "library.toml", fmt + "targets = [\"fmt::fmt\"]\n");
  CHECK(changed());
  const std::filesystem::path versions = dir.path / "libraries" / "fmt" / "versions";
  test::put(versions / "2.0" / "source.toml", "not parsed = [");
  CHECK(changed());
  test::put(versions / "1.0" / "patches" / "a.patch", "--- a\n");
  CHECK(changed());
  std::filesystem::rename(versions / "1.0" / "patches" / "a.patch",
                          versions / "1.0" / "patches" / "b.patch");
  CHECK(changed());

  test::ScopedEnv missing(std::string(mud::names::env_registry), (dir.path / "nope").string());
  CHECK_FALSE(mud::load_index_digest().has_value());
  test::ScopedEnv builtin(std::string(mud::names::env_registry), std::nullopt);
  const auto embedded = mud::load_index_digest();
  REQUIRE(embedded.has_value());
  CHECK(*embedded != *first);
}

TEST_CASE("index: load_index fails on bad MUD_REGISTRY path or invalid entry") {
  test::TempDir dir;
  const std::filesystem::path missing = dir.path / "does-not-exist";
  {
    test::ScopedEnv reg(std::string(mud::names::env_registry), missing.string());
    const auto err = mud::load_index();
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().exit_code == mud::exit_failure);
    CHECK(err.error().message.find(mud::names::env_registry) != std::string::npos);
  }

  const std::filesystem::path regular = dir.path / "file.txt";
  test::put(regular, "hello");
  {
    test::ScopedEnv reg(std::string(mud::names::env_registry), regular.string());
    const auto err = mud::load_index();
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().exit_code == mud::exit_failure);
    CHECK(err.error().message.find(mud::names::env_registry) != std::string::npos);
  }

  // Never skips a bad entry.
  test::TempDir bad_dir;
  put_library(bad_dir.path, "good", library_toml("good", "https://github.com/org/good"),
              {{"1.0", version_toml("1.0")}});
  put_library(bad_dir.path, "broken", library_toml("broken", "https://github.com/org/broken"),
              {{"1.0", version_toml("not-a-version")}});
  {
    test::ScopedEnv reg(std::string(mud::names::env_registry), bad_dir.path.string());
    const auto err = mud::load_index();
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().message.find("libraries/broken/versions/1.0/source.toml:1: ") !=
          std::string::npos);
  }

  // Rejects cross-file conflicts in MUD_REGISTRY.
  test::TempDir conflict_dir;
  put_library(conflict_dir.path, "a", library_toml("a", "https://github.com/org/same"),
              {{"1.0", version_toml("1.0")}});
  put_library(conflict_dir.path, "b", library_toml("b", "git@github.com:org/same.git"),
              {{"1.0", version_toml("1.0")}});
  {
    test::ScopedEnv reg(std::string(mud::names::env_registry), conflict_dir.path.string());
    const auto err = mud::load_index();
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().message.find("a") != std::string::npos);
    CHECK(err.error().message.find("b") != std::string::npos);
  }
}

// ------------------------------------------------------------------------------- NameMap

TEST_CASE("index: make_name_map maps find names and URLs, and manifest overrides index") {
  const auto empty_map = mud::make_name_map(mud::Index{}, {});
  REQUIRE(empty_map.has_value());
  CHECK_FALSE(empty_map->package_for_find("fmt").has_value());
  CHECK_FALSE(empty_map->package_for_url("https://github.com/fmtlib/fmt").has_value());

  const auto idx = mud::make_index({
      parse_ok(git_toml("libpng", "https://github.com/pnggroup/libpng",
                        "repositories = [\"https://github.com/glennrp/libpng\"]\n"
                        "find = [\"PNG\"]\n"),
               "libpng.toml"),
      parse_ok(git_toml("zlib", "https://github.com/madler/zlib", "find = [\"ZLIB\"]\n"),
               "zlib.toml"),
  });
  REQUIRE(idx.has_value());

  // Manifest dependency `myz` claims ZLIB (overriding index `zlib`), and `zlib` uses a fork URL.
  const std::vector<mud::NameSource> roots = {
      {"myz", {"ZLIB"}, {"https://example.com/me/myz.git"}},
      {"libpng", {"PNG"}, {"https://github.com/me/libpng-fork"}},
  };
  const auto map = mud::make_name_map(*idx, roots);
  REQUIRE(map.has_value());

  CHECK(map->package_for_find("PNG") == "libpng");
  CHECK(map->package_for_find("png") == "libpng");
  CHECK(map->package_for_find("LibPNG") == "libpng");
  CHECK(map->package_for_find("ZLIB") == "myz");
  CHECK(map->package_for_find("zlib") == "myz");
  CHECK(map->package_for_find("MYZ") == "myz");
  CHECK_FALSE(map->package_for_find("unknown").has_value());

  CHECK(map->package_for_url("git@github.com:pnggroup/libpng.git") == "libpng");
  CHECK(map->package_for_url("https://github.com/glennrp/libpng/archive/v1.tar.gz") == "libpng");
  CHECK(map->package_for_url("https://github.com/me/libpng-fork.git") == "libpng");
  CHECK(map->package_for_url("https://example.com/me/myz") == "myz");
  CHECK_FALSE(map->package_for_url("https://example.com/other/repo").has_value());
}

TEST_CASE("index: make_name_map conflict rules return exit_usage") {
  const auto idx = mud::make_index({
      parse_ok(git_toml("zlib", "https://github.com/madler/zlib",
                        "repositories = [\"https://zlib.net/zlib-1.3.2.tar.gz\"]\n"
                        "find = [\"ZLIB\"]\n"),
               "zlib.toml"),
  });
  REQUIRE(idx.has_value());

  // Same root claiming its own name with different case is allowed.
  CHECK(mud::make_name_map(*idx, {{"zlib", {"ZLIB"}, {"https://github.com/madler/zlib.git"}}})
            .has_value());

  // Two root dependencies claiming the same CMake package name (case-insensitive).
  const auto find_conflict = mud::make_name_map(
      *idx, {{"one", {"Foo"}, {}}, {"two", {"foo"}, {}}});
  REQUIRE_FALSE(find_conflict.has_value());
  CHECK(find_conflict.error().exit_code == mud::exit_usage);
  CHECK(find_conflict.error().message.find("one") != std::string::npos);
  CHECK(find_conflict.error().message.find("two") != std::string::npos);

  const auto own_vs_find = mud::make_name_map(
      *idx, {{"foo", {}, {}}, {"other", {"FOO"}, {}}});
  REQUIRE_FALSE(own_vs_find.has_value());
  CHECK(own_vs_find.error().exit_code == mud::exit_usage);

  // Root dependency claiming a URL that belongs to an index package of another name (source URL).
  const auto url_conflict = mud::make_name_map(
      *idx, {{"myzlib", {}, {"git@github.com:madler/zlib.git"}}});
  REQUIRE_FALSE(url_conflict.has_value());
  CHECK(url_conflict.error().exit_code == mud::exit_usage);
  CHECK(url_conflict.error().message.find("`myzlib`") != std::string::npos);
  CHECK(url_conflict.error().message.find("zlib") != std::string::npos);
  CHECK(url_conflict.error().help.find("zlib") != std::string::npos);

  // Also catches URLs listed in an index package's `repositories`.
  const auto repo_conflict = mud::make_name_map(
      *idx, {{"myzlib", {}, {"https://zlib.net/zlib-1.3.2.tar.gz"}}});
  REQUIRE_FALSE(repo_conflict.has_value());
  CHECK(repo_conflict.error().exit_code == mud::exit_usage);
  CHECK(repo_conflict.error().message.find("`myzlib`") != std::string::npos);
  CHECK(repo_conflict.error().help.find("zlib") != std::string::npos);
}

TEST_CASE("index: submodules is true or a sorted list of paths, with a git source only") {
  mud::IndexEntry entry = parse_ok(
      git_toml("grpc", "https://github.com/grpc/grpc",
               "submodules = [\"third_party/xds\", \"third_party/grpc-proto\", \"third_party/xds\"]\n"),
      "grpc.toml");
  CHECK_FALSE(entry.settings.submodules.all);
  CHECK(entry.settings.submodules.paths ==
        std::vector<std::string>{"third_party/grpc-proto", "third_party/xds"});

  entry = parse_ok(git_toml("grpc", "https://github.com/grpc/grpc", "submodules = true\n"),
                   "grpc.toml");
  CHECK(entry.settings.submodules.all);
  CHECK(entry.settings.submodules.paths.empty());

  entry = parse_ok(git_toml("grpc"), "grpc.toml");
  CHECK(entry.settings.submodules.empty());

  check_err_names(parse_err(git_toml("grpc", "https://github.com/grpc/grpc", "submodules = false\n"),
                            "grpc.toml"),
                  "grpc.toml", "`submodules`");
  check_err_names(parse_err(git_toml("grpc", "https://github.com/grpc/grpc", "submodules = \"a\"\n"),
                            "grpc.toml"),
                  "grpc.toml", "`submodules`");
  check_err_names(
      parse_err(git_toml("grpc", "https://github.com/grpc/grpc", "submodules = [\"../x\"]\n"),
                "grpc.toml"),
      "grpc.toml", "`submodules` path");
  const std::string archive = "name = \"boost\"\nversion = \"1.0\"\n"
                              "url = \"https://example.org/boost.tar.xz\"\nsha256 = \"" +
                              hash_a + "\"\nsubmodules = true\n";
  check_err_names(parse_err(archive, "boost.toml"), "boost.toml", "needs a `git` source");
}

// ---------------------------------------------------------------------------- fetched index

TEST_CASE("index: read_index_entry keeps the text with `\\n` line ends") {
  const std::string text = git_toml("fmt");
  std::string crlf;
  for (const char c : text) {
    crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
  }
  const auto entry = mud::read_index_entry(crlf, "fmt.toml");
  REQUIRE(entry);
  CHECK(entry->text == text);
  CHECK(mud::parse_index_entry(text, "fmt.toml")->text.empty());
}

TEST_CASE("index: recorded entries stand in for the index's, and push out what they claim") {
  const auto entry = [](std::string_view name, std::string_view url, std::string_view extra) {
    auto parsed = mud::read_index_entry(git_toml(name, url, extra), std::string(name) + ".toml");
    REQUIRE(parsed);
    return *parsed;
  };
  auto index = mud::make_index({
      entry("libpng", "https://github.com/pnggroup/libpng", "options = { NEW = true }\n"),
      entry("zlib", "https://github.com/madler/zlib", ""),
      // Claims a name the recorded `libpng` claims: left out.
      entry("png-ng", "https://github.com/other/png-ng", "find = [\"PNG\"]\n"),
      // Claims the recorded `libpng`'s old repository: left out.
      entry("png-mirror", "https://github.com/glennrp/libpng", ""),
  });
  REQUIRE(index);
  const mud::IndexEntry old_png =
      entry("libpng", "https://github.com/pnggroup/libpng",
            "find = [\"PNG\"]\nrepositories = [\"https://github.com/glennrp/libpng\"]\n");
  const auto overlaid = mud::with_locked_entries(*index, {old_png});
  REQUIRE_MESSAGE(overlaid, (overlaid ? std::string() : overlaid.error().message));
  REQUIRE(overlaid->find("libpng") != nullptr);
  CHECK(overlaid->find("libpng")->text == old_png.text);
  CHECK(overlaid->find("libpng")->settings.options.empty());
  CHECK(overlaid->find("zlib") != nullptr);
  CHECK(overlaid->find("png-ng") == nullptr);
  CHECK(overlaid->find("png-mirror") == nullptr);

  // A recorded entry the index no longer has is still there.
  const auto gone = mud::with_locked_entries(mud::Index{}, {old_png});
  REQUIRE(gone);
  CHECK(gone->find("libpng") != nullptr);
}

TEST_CASE("index: an index source is a repository, a branch and a folder") {
  const auto source = [](std::string_view text) {
    auto parsed = mud::parse_index_source(text);
    REQUIRE_MESSAGE(parsed, (parsed ? std::string() : parsed.error().message));
    return *parsed;
  };
  CHECK(source(mud::names::default_index) ==
        mud::IndexSource{"https://github.com/flicksell/mudskipper-index", "main", ""});
  CHECK(source("https://example.com/index.git") ==
        mud::IndexSource{"https://example.com/index.git", "", ""});
  CHECK(source("git@example.com:team/index#stable") ==
        mud::IndexSource{"git@example.com:team/index", "stable", ""});
  CHECK(source("file:///srv/index#:libs/index/") ==
        mud::IndexSource{"file:///srv/index", "", "libs/index"});
  for (const std::string_view bad : {"", "#main", "https://e/x#main:../up", "https://e/x#:a//b",
                                     "https://e/x#:/abs", "https://e/x#ma in"}) {
    CAPTURE(bad);
    const auto parsed = mud::parse_index_source(bad);
    REQUIRE_FALSE(parsed);
    CHECK(parsed.error().message.find("MUD_INDEX") != std::string::npos);
  }
}

TEST_CASE("index: a relative index source is a folder's own") {
  // `./idx` is another repository in another folder: each has its own copy and its own notes.
  const std::string here = std::filesystem::current_path().generic_string();
  const struct {
    std::string given;
    std::string url;
  } rows[] = {
      {"./idx", here + "/idx"},
      {"idx", here + "/idx"},
      {"libs/../idx", here + "/idx"},
      {"../idx", std::filesystem::current_path().parent_path().generic_string() + "/idx"},
      {"/srv/idx", "/srv/idx"},
      {"host:idx", "host:idx"},
      {"me@host:team/idx", "me@host:team/idx"},
      {"file:///srv/idx", "file:///srv/idx"},
      {"https://e/idx", "https://e/idx"},
  };
  test::ScopedEnv no_registry(std::string(mud::names::env_registry), std::nullopt);
  for (const auto& [given, url] : rows) {
    CAPTURE(given);
    const auto source = mud::parse_index_source(given + "#main:registry");
    REQUIRE(source);
    CHECK(*source == mud::IndexSource{url, "main", "registry"});
    test::ScopedEnv own(std::string(mud::names::env_index), given + "#main:registry");
    CHECK(mud::trusted_index() == url + "#main:registry");
  }
}

TEST_CASE("index: the source is MUD_INDEX, the default, or none") {
  test::ScopedEnv no_registry(std::string(mud::names::env_registry), std::nullopt);
  {
    test::ScopedEnv unset(std::string(mud::names::env_index), std::nullopt);
    const auto source = mud::index_source();
    REQUIRE(source);
    REQUIRE(source->has_value());
    CHECK((*source)->url == "https://github.com/flicksell/mudskipper-index");
  }
  {
    test::ScopedEnv own(std::string(mud::names::env_index), std::string("/srv/index#main"));
    const auto source = mud::index_source();
    REQUIRE(source);
    CHECK(**source == mud::IndexSource{"/srv/index", "main", ""});
  }
  {
    test::ScopedEnv builtin(std::string(mud::names::env_index), std::string("builtin"));
    const auto source = mud::index_source();
    REQUIRE(source);
    CHECK_FALSE(source->has_value());
    const auto updated = mud::update_index();
    REQUIRE_FALSE(updated);
    CHECK(updated.error().exit_code == mud::exit_usage);
    CHECK_FALSE(mud::refresh_index(mud::IndexRefresh::always));
  }
  {
    test::TempDir dir;
    test::ScopedEnv own(std::string(mud::names::env_index), std::string("/srv/index"));
    test::ScopedEnv registry(std::string(mud::names::env_registry), dir.path.string());
    const auto source = mud::index_source();
    REQUIRE(source);
    CHECK_FALSE(source->has_value()); // MUD_REGISTRY replaces everything
  }
}

TEST_CASE("index: when a refresh is due") {
  using namespace std::chrono_literals;
  const auto now = std::filesystem::file_time_type::clock::now();
  CHECK(mud::refresh_due(mud::IndexRefresh::always, now, now));
  CHECK(mud::refresh_due(mud::IndexRefresh::if_stale, std::nullopt, now));
  CHECK_FALSE(mud::refresh_due(mud::IndexRefresh::if_stale, now - 1h, now));
  CHECK_FALSE(mud::refresh_due(mud::IndexRefresh::if_stale, now - 23h, now));
  CHECK(mud::refresh_due(mud::IndexRefresh::if_stale, now - 24h, now));
  CHECK(mud::refresh_due(mud::IndexRefresh::if_stale, now + 1h, now)); // a clock that was wrong
}

TEST_CASE("index: guess_package prefers a CMake package name, then a name within two edits") {
  const auto built = mud::make_index({
      parse_ok(git_toml("libpng", "https://github.com/pnggroup/libpng", "find = [\"PNG\"]\n"),
               "libpng.toml"),
      parse_ok(git_toml("zlib", "https://github.com/madler/zlib", "find = [\"ZLIB\"]\n"),
               "zlib.toml"),
  });
  REQUIRE(built.has_value());
  const auto png = mud::guess_package(*built, "png");
  REQUIRE(png.has_value());
  CHECK(png->name == "libpng");
  CHECK(png->by_find);
  // A CMake package name is matched without regard to case.
  const auto upper = mud::guess_package(*built, "ZLIB");
  REQUIRE(upper.has_value());
  CHECK(upper->name == "zlib");
  CHECK(upper->by_find);
  const auto typo = mud::guess_package(*built, "zlb");
  REQUIRE(typo.has_value());
  CHECK(typo->name == "zlib");
  CHECK_FALSE(typo->by_find);
  CHECK_FALSE(mud::guess_package(*built, "z").has_value()); // three edits
  CHECK_FALSE(mud::guess_package(*built, "something").has_value());
}

// ------------------------------------------------------------------- settings by system

namespace {

mud::IndexEntry parse_on(std::string_view toml, std::string_view system) {
  const auto result = mud::parse_index_entry(toml, "lib.toml", system);
  if (!result) {
    FAIL_CHECK("unexpected error: " << result.error().message);
  }
  REQUIRE(result.has_value());
  return *result;
}

mud::Error error_on(std::string_view toml, std::string_view system = "linux") {
  const auto result = mud::parse_index_entry(toml, "lib.toml", system);
  REQUIRE_FALSE(result.has_value());
  return result.error();
}

} // namespace

TEST_CASE("index: each system's table is laid over the top level on that system only") {
  const std::string toml = git_toml("lib", "https://github.com/org/lib", R"(
targets = ["lib::lib"]

[options]
BUILD_DOC = false
CMAKE_CXX_FLAGS = "-Wno-error=unused-result"
USE_OPENSSL = true

[windows]
options = { CMAKE_CXX_FLAGS = { unset = true }, USE_OPENSSL = false, USE_SCHANNEL = true }
targets = ["lib::lib_static"]
find-variables = { LIB_STATIC = true }

[linux]
aliases = { libalias = "lib::lib" }
submodules = ["third_party/wayland"]
subdir = "cmake"
components = ["core"]

[macos]
module-only = ["lib"]
vendor.imgui = { git = "https://github.com/ocornut/imgui", rev = ")" + rev_b + R"(" }
)");

  const mud::IndexEntry windows = parse_on(toml, "windows");
  CHECK(windows.settings.options == std::map<std::string, std::string>{
                                        {"BUILD_DOC", "OFF"},
                                        {"USE_OPENSSL", "OFF"},
                                        {"USE_SCHANNEL", "ON"},
                                    });
  CHECK(windows.settings.targets == std::vector<std::string>{"lib::lib_static"});
  CHECK(windows.settings.find_variables ==
        std::map<std::string, std::string>{{"LIB_STATIC", "ON"}});
  CHECK(windows.settings.aliases.empty());
  CHECK(windows.settings.submodules.empty());

  const mud::IndexEntry on_linux = parse_on(toml, "linux");
  CHECK(on_linux.settings.options == std::map<std::string, std::string>{
                                         {"BUILD_DOC", "OFF"},
                                         {"CMAKE_CXX_FLAGS", "-Wno-error=unused-result"},
                                         {"USE_OPENSSL", "ON"},
                                     });
  CHECK(on_linux.settings.unset_options.empty());
  CHECK(on_linux.settings.targets == std::vector<std::string>{"lib::lib"});
  CHECK(on_linux.settings.aliases == std::map<std::string, std::string>{{"libalias", "lib::lib"}});
  CHECK(on_linux.settings.submodules.paths == std::vector<std::string>{"third_party/wayland"});
  CHECK(on_linux.settings.subdir == "cmake");
  CHECK(on_linux.settings.components == std::vector<std::string>{"core"});
  CHECK(on_linux.settings.find_variables.empty());

  const mud::IndexEntry macos = parse_on(toml, "macos");
  CHECK(macos.settings.options == on_linux.settings.options);
  CHECK(macos.settings.module_only == std::vector<std::string>{"lib"});
  CHECK(macos.settings.vendor.at("imgui").commit == rev_b);
  CHECK(macos.settings.subdir.empty());

  // Without the tables, the entry is the same on every system.
  const std::string plain = git_toml("lib", "https://github.com/org/lib", "targets = [\"a\"]\n");
  CHECK(parse_on(plain, "windows").settings == parse_on(plain, "linux").settings);
}

TEST_CASE("index: a recipe can replace the CMake build on one system") {
  const std::string toml = git_toml("lib", "https://github.com/lsalzman/enet", R"(
[windows]
build = "sources"
sources = { files = ["*.c"], include = ["include"], links = ["ws2_32", "winmm"] }
)");
  const mud::IndexEntry windows = parse_on(toml, "windows");
  CHECK(windows.settings.build == "sources");
  REQUIRE(windows.settings.sources.has_value());
  CHECK(windows.settings.sources->all.links == std::vector<std::string>{"ws2_32", "winmm"});
  const mud::IndexEntry macos = parse_on(toml, "macos");
  CHECK(macos.settings.build.empty());
  CHECK_FALSE(macos.settings.sources.has_value());
}

TEST_CASE("index: a recipe's own system parts are folded in on that system") {
  const std::string toml = git_toml("lib", "https://github.com/lua/lua", R"(
build = "sources"

[sources]
files = ["*.c"]
include = ["."]

[sources.linux]
links = ["m"]
)");
  const mud::IndexEntry on_linux = parse_on(toml, "linux");
  CHECK(on_linux.settings.sources->all.links == std::vector<std::string>{"m"});
  CHECK(on_linux.settings.sources->platform.empty());
  const mud::IndexEntry windows = parse_on(toml, "windows");
  CHECK(windows.settings.sources->all.links.empty());
  CHECK(windows.settings.sources->platform.empty());
}

TEST_CASE("index: system tables are checked on every system, whichever is asked for") {
  // An unknown system is an unknown key.
  mud::Error error = error_on(git_toml("lib", "https://github.com/org/lib",
                                       "[freebsd]\noptions = { A = 1 }\n"));
  CHECK(error.message == "lib.toml:5: unknown key `freebsd`");

  // A key that is the same on every system.
  error = error_on(git_toml("lib", "https://github.com/org/lib", "[windows]\nfind = [\"Lib\"]\n"));
  CHECK(error.message == "lib.toml:6: unknown key `windows.find`");
  CHECK(error.help ==
        "`find` says what a CMake package name means, which is the same on every system");
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[linux]\nrev = \"" + rev_b + "\"\n"));
  CHECK(error.message == "lib.toml:6: unknown key `linux.rev`");
  CHECK(error.help.find("the same on every system") != std::string::npos);
  error = error_on(git_toml("lib", "https://github.com/org/lib", "[linux.windows]\n"));
  CHECK(error.message == "lib.toml:5: unknown key `linux.windows`");
  CHECK(error.help == "system tables do not nest");
  error = error_on(git_toml("lib", "https://github.com/org/lib", "[macos]\ncpp = 17\n"));
  CHECK(error.message == "lib.toml:6: unknown key `macos.cpp`");
  error = error_on(git_toml("lib", "https://github.com/org/lib", "windows = 1\n"));
  CHECK(error.message == "lib.toml:5: `windows` must be a table, found an integer");

  // The ordinary rules hold inside, named by the table.
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[windows]\noptions = { CMAKE_INSTALL_PREFIX = \"/x\" }\n"));
  CHECK(error.message.find("`windows.options.CMAKE_INSTALL_PREFIX` is reserved") !=
        std::string::npos);
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[windows]\nmodule-only = [\"Other\"]\n"));
  CHECK(error.message.find("`windows.module-only` entry `Other`") != std::string::npos);
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[windows]\nsources = { include = [\".\"], linux = { links = [\"m\"] } }\n"
                            "build = \"sources\"\n"));
  CHECK(error.message == "lib.toml:6: unknown key `windows.sources.linux`");

  // The settings on each system must be complete, though only one system's are kept.
  error = error_on(git_toml("lib", "https://github.com/org/lib", "[windows]\nbuild = \"sources\"\n"),
                   "linux");
  CHECK(error.message == "lib.toml:5: on windows: `build = \"sources\"` needs a `sources` table");
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "options = { A = 1 }\n[linux]\nbuild = \"commands\"\n"
                            "commands = { build = [[\"make\"]], install = [[\"make\"]], tools = [\"make\"] }\n"),
                   "macos");
  CHECK(error.message.find("on linux: `options` cannot be used with `build = \"commands\"`") !=
        std::string::npos);
  const std::string archive = "name = \"lib\"\nversion = \"1.0\"\n"
                              "url = \"https://example.org/lib.tar.xz\"\nsha256 = \"" +
                              hash_a + "\"\n[linux]\nsubmodules = true\n";
  error = error_on(archive, "windows");
  CHECK(error.message == "lib.toml:5: `linux.submodules` needs a `git` source");
}

TEST_CASE("index: systems names the systems an entry is built on") {
  const mud::IndexEntry every = parse_ok(git_toml("lib"), "lib.toml");
  CHECK(every.systems.empty());
  const mud::IndexEntry one = parse_ok(
      git_toml("lib", "https://github.com/org/lib",
               "systems = [\"windows\", \"linux\"]\nbuild = \"sources\"\n"
               "sources = { include = [\".\"] }\n[windows]\noptions = { A = 1 }\n"),
      "lib.toml");
  CHECK(one.systems == std::vector<std::string>{"linux", "windows"});

  mud::Error error = error_on(git_toml("lib", "https://github.com/org/lib", "systems = [\"bsd\"]\n"));
  CHECK(error.message == "lib.toml:5: `systems` has an unknown system: `bsd`");
  error = error_on(git_toml("lib", "https://github.com/org/lib", "systems = []\n"));
  CHECK(error.message == "lib.toml:5: `systems` must not be empty");
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "systems = [\"macos\", \"macos\"]\n"));
  CHECK(error.message == "lib.toml:5: `systems` names a system twice");
  error = error_on(git_toml("lib", "https://github.com/org/lib", "systems = \"linux\"\n"));
  CHECK(error.message == "lib.toml:5: `systems` must be an array of strings, found a string");
  // A table for a system it is not built on says nothing.
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "systems = [\"windows\"]\n[linux]\noptions = { A = 1 }\n"));
  CHECK(error.message == "lib.toml:6: the table `[linux]` is for a system that `systems` leaves out");
  // It says where a release is built, which is the index's to say.
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[windows]\nsystems = [\"windows\"]\n"));
  CHECK(error.message == "lib.toml:6: unknown key `windows.systems`");
  const auto own = mud::parse_package_file("systems = [\"windows\"]\n", "mud-package.toml");
  REQUIRE_FALSE(own.has_value());
  CHECK(own.error().message.find("unknown key `systems`") != std::string::npos);
}

TEST_CASE("index: the name map knows the packages built on other systems only") {
  const std::string other = mud::host_system() == "windows" ? "linux" : "windows";
  std::vector<mud::IndexEntry> entries;
  entries.push_back(parse_ok(git_toml("here", "https://github.com/org/here"), "here.toml"));
  entries.push_back(parse_ok(git_toml("there", "https://github.com/org/there",
                                      "systems = [\"" + other + "\"]\nfind = [\"There\"]\n"),
                             "there.toml"));
  entries.push_back(parse_ok(
      git_toml("both", "https://github.com/org/both",
               "systems = [\"" + other + "\", \"" + std::string(mud::host_system()) + "\"]\n"),
      "both.toml"));
  const auto index = mud::make_index(std::move(entries));
  REQUIRE(index.has_value());
  const auto map = mud::make_name_map(*index, {});
  REQUIRE(map.has_value());
  CHECK(map->elsewhere == std::map<std::string, std::vector<std::string>>{{"there", {other}}});
  // Its names still mean it, so that what asks for it is told why it is missing.
  CHECK(map->package_for_find("THERE") == "there");
}

TEST_CASE("index: an option is unset with { unset = true }, in a system table only") {
  const std::string top = "options = { A = { unset = true } }\n";
  mud::Error error = error_on(git_toml("lib", "https://github.com/org/lib", top));
  CHECK(error.message ==
        "lib.toml:5: `options` unsets `A`, but nothing lies under an index entry's top-level "
        "settings");
  for (const char* wrong : {"{ unset = false }", "{ unset = 1 }", "{}", "{ unset = true, x = 1 }",
                            "{ remove = true }"}) {
    CAPTURE(wrong);
    error = error_on(git_toml("lib", "https://github.com/org/lib",
                              "options = { A = 1 }\n[windows]\noptions = { A = " +
                                  std::string(wrong) + " }\n"));
    CHECK(error.message ==
          "lib.toml:7: `windows.options.A` must be a string, a boolean, an integer or "
          "`{ unset = true }`, found a table");
  }
  // find-variables take no unset form.
  error = error_on(git_toml("lib", "https://github.com/org/lib",
                            "[windows]\nfind-variables = { A = { unset = true } }\n"));
  CHECK(error.message == "lib.toml:6: `windows.find-variables.A` must be a string, a boolean or "
                         "an integer, found a table");
}

TEST_CASE("index: trim is a boolean, not set unless written") {
  CHECK(parse_ok(git_toml("qt", "https://github.com/qt/qt5", "trim = false\n"), "qt.toml")
            .settings.trim == false);
  CHECK_FALSE(parse_ok(git_toml("qt"), "qt.toml").settings.trim);
  check_err_names(parse_err(git_toml("qt", "https://github.com/qt/qt5", "trim = 0\n"), "qt.toml"),
                  "qt.toml", "`trim` must be a boolean");

  // On one system only.
  const std::string windows_only =
      git_toml("lib", "https://github.com/org/lib", "[windows]\ntrim = false\n");
  CHECK(parse_on(windows_only, "windows").settings.trim == false);
  CHECK_FALSE(parse_on(windows_only, "linux").settings.trim);
}

// ------------------------------------------------------------------------- parse_package_file

namespace {

mud::PackageFile own_ok(std::string_view toml) {
  const auto result = mud::parse_package_file(toml, mud::names::package_file);
  if (!result) {
    FAIL_CHECK("unexpected error: " << result.error().message);
  }
  REQUIRE(result.has_value());
  return *result;
}

mud::Error own_err(std::string_view toml) {
  const auto result = mud::parse_package_file(toml, mud::names::package_file);
  REQUIRE_FALSE(result.has_value());
  return result.error();
}

} // namespace

TEST_CASE("package file: reads the settings of an index entry, with no identity required") {
  const auto file = own_ok(R"(
find = ["Their"]
module-only = ["Their"]
options = { THEIR_TESTS = false, THEIR_LEVEL = 2 }
targets = ["their::their"]
aliases = { their = "their::their" }
find-variables = { THEIR_STATIC = true }
)");
  CHECK(file.name.empty());
  CHECK(file.version.empty());
  CHECK(file.settings.find == std::vector<std::string>{"Their"});
  CHECK(file.settings.module_only == std::vector<std::string>{"Their"});
  CHECK(file.settings.options.at("THEIR_TESTS") == "OFF");
  CHECK(file.settings.options.at("THEIR_LEVEL") == "2");
  CHECK(file.settings.targets == std::vector<std::string>{"their::their"});
  CHECK(file.settings.aliases.at("their") == "their::their");
  CHECK(file.settings.find_variables.at("THEIR_STATIC") == "ON");
}

TEST_CASE("package file: `name` and `version` are informative but checked") {
  const auto file = own_ok("name = \"theirlib\"\nversion = \"2.1\"\n");
  CHECK(file.name == "theirlib");
  CHECK(file.version == "2.1");
  // Any file name: the package is named by the project that uses it.
  CHECK(own_err("name = \"Their Lib\"\n").message.find("`name`") != std::string::npos);
  CHECK(own_err("version = \"v2\"\n").message.find("`version`") != std::string::npos);
}

TEST_CASE("package file: a recipe is read and checked as in an index entry") {
  const auto file = own_ok(R"(
build = "sources"
[sources]
files = ["src/*.c"]
include = ["include"]
)");
  CHECK(file.settings.build == "sources");
  REQUIRE(file.settings.sources);
  CHECK(file.settings.sources->include == std::vector<std::string>{"include"});

  const auto missing = own_err("build = \"sources\"\n");
  CHECK(missing.message.find("needs a `sources` table") != std::string::npos);
  const auto escaping =
      own_err("build = \"commands\"\n[commands]\nbuild = [[\"sh\", \"x\"]]\ninstall = [[\"make\"]]\n");
  CHECK(escaping.message.find("`commands.tools`") != std::string::npos);
}

TEST_CASE("package file: the source keys and the keys needed to read it are refused") {
  for (const std::string_view key :
       {"git = \"https://example.com/x\"", "url = \"https://example.com/x.tar.gz\"",
        "rev = \"cd952f49f95bb27154ae77dbb103032d95f6e580\"", "tag = \"v1\"",
        "sha256 = \"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"",
        "repositories = [\"https://example.com/y\"]", "subdir = \"cmake\"",
        "submodules = true"}) {
    CAPTURE(key);
    const auto error = own_err(std::string(key) + "\n");
    const std::string name = std::string(key.substr(0, key.find(' ')));
    CHECK(error.message.find("mud-package.toml:1: `" + name + "` cannot be set in a library's "
                             "own mud-package.toml") == 0);
    CHECK(error.help.find("mud.toml") != std::string::npos);
  }
}

TEST_CASE("package file: unknown keys, wrong types and `cpp` fail as in an index file") {
  const auto typo = own_err("optons = {}\n");
  CHECK(typo.message.find("unknown key `optons`") != std::string::npos);
  CHECK(typo.help.find("`options`") != std::string::npos);
  CHECK(own_err("targets = \"a\"\n").message.find("`targets` must be an array of strings") !=
        std::string::npos);
  CHECK(own_err("cpp = 17\n").message.find("unknown key `cpp`") != std::string::npos);
  CHECK(own_err("options = { CMAKE_INSTALL_PREFIX = \"/x\" }\n").message.find("reserved") !=
        std::string::npos);
}

TEST_CASE("package file: `module-only` is checked against `name` when the file gives one") {
  CHECK(own_ok("module-only = [\"Mine\"]\n").settings.module_only ==
        std::vector<std::string>{"Mine"});
  CHECK(own_err("name = \"theirs\"\nmodule-only = [\"Mine\"]\n").message.find("`module-only`") !=
        std::string::npos);
}

TEST_CASE("package file: `find-variables` that steer a lookup are refused, others are read") {
  CHECK(own_ok("find-variables = { THEIR_USE_INSTALLED_FMT = true }\n")
            .settings.find_variables.at("THEIR_USE_INSTALLED_FMT") == "ON");
  for (const std::string_view variable :
       {"ZLIB_ROOT", "fmt_DIR", "ZLIB_LIBRARY", "ZLIB_LIBRARY_RELEASE", "ZLIB_INCLUDE_DIRS",
        "PNG_FOUND", "CMAKE_LIBRARY_PATH", "PKG_CONFIG_EXECUTABLE",
        "Python_EXECUTABLE", "LUA_MATH_LIBRARY"}) {
    CAPTURE(variable);
    const auto error =
        own_err("find-variables = { " + std::string(variable) + " = \"/elsewhere\" }\n");
    CHECK(error.message.find("`find-variables." + std::string(variable) +
                             "` cannot be set in a library's own mud-package.toml") !=
          std::string::npos);
    CHECK(error.help.find("mud.toml") != std::string::npos);
  }
  // What mud reserves everywhere keeps its own message.
  CHECK(own_err("find-variables = { CMAKE_FIND_ROOT_PATH = \"/x\" }\n").message.find("reserved") !=
        std::string::npos);
  // The index may set them: it is reviewed with mud.
  CHECK(parse_ok(git_toml("lua", "https://github.com/lua/lua",
                          "find-variables = { LUA_MATH_LIBRARY = \"m\" }\n"),
                 "lua.toml")
            .settings.find_variables.at("LUA_MATH_LIBRARY") == "m");
}

TEST_CASE("package file: a `vendor` source must name a host") {
  const auto file = own_ok(
      "[vendor.imgui]\ngit = \"https://github.com/ocornut/imgui\"\nrev = \"" + rev_a + "\"\n");
  CHECK(file.settings.vendor.at("imgui").url == "https://github.com/ocornut/imgui");
  CHECK(own_ok("[vendor.x]\ngit = \"git@example.com:team/x.git\"\nrev = \"" + rev_a + "\"\n")
            .settings.vendor.contains("x"));
  for (const std::string_view url :
       {"file:///home/me/secret", "/home/me/secret", "../secret", "C:/secret",
        "ext::sh -c touch% /tmp/x", "FILE:///x"}) {
    CAPTURE(url);
    const auto error =
        own_err("[vendor.x]\ngit = \"" + std::string(url) + "\"\nrev = \"" + rev_a + "\"\n");
    CHECK(error.message.find("`vendor.x` in a library's own mud-package.toml must name a host") !=
          std::string::npos);
  }
  const auto archive =
      own_err("[vendor.x]\nurl = \"file:///tmp/x.tar.gz\"\nsha256 = \"" + hash_a + "\"\n");
  CHECK(archive.message.find("must name a host") != std::string::npos);
}

TEST_CASE("package file: system tables work as in an index file, with the same refusals") {
  const std::string text = "options = { A = 1 }\n[linux]\noptions = { A = 2 }\n";
  CHECK(mud::parse_package_file(text, "mud-package.toml", "linux")->settings.options.at("A") ==
        "2");
  CHECK(mud::parse_package_file(text, "mud-package.toml", "macos")->settings.options.at("A") ==
        "1");
  const auto subdir = own_err("[windows]\nsubdir = \"win\"\n");
  CHECK(subdir.message.find("`windows.subdir` cannot be set in a library's own "
                            "mud-package.toml") != std::string::npos);
  const auto steering = own_err("[macos]\nfind-variables = { ZLIB_ROOT = \"/opt\" }\n");
  CHECK(steering.message.find("`macos.find-variables.ZLIB_ROOT` cannot be set") !=
        std::string::npos);
}

TEST_CASE("package file: a library may keep its own tests and tools with trim = false") {
  CHECK(own_ok("trim = false\n").settings.trim == false);
  CHECK_FALSE(own_ok("targets = [\"their::their\"]\n").settings.trim);
}

TEST_CASE("index: the table of what entries install") {
  const std::vector<mud::Installs> rows = mud::parse_installs(
      "# a comment\n"
      "\n"
      "ncurses 6.6 pc=formw,ncursesw include=ncursesw\r\n"
      "ffmpeg 9.1 pc=libavcodec,libavutil\n"
      "openssl 3.5.1 include=openssl\n"
      "zlib 1.3.1\n"
      "lonely\n"
      "broken 1.0 pc=a other=b\n"
      "glew 2.2.0 include=GL\n"
      "glad 2.0.8 include=GL,KHR,glad\n"
      "glew 2.3.0 include=GL\n"); // another version of it
  REQUIRE(rows.size() == 7);
  CHECK(rows[0].package == "ncurses");
  CHECK(rows[0].version == "6.6");
  CHECK(rows[0].modules == std::vector<std::string>{"formw", "ncursesw"});
  CHECK(rows[0].includes == std::vector<std::string>{"ncursesw"});
  CHECK(rows[3].modules.empty());
  CHECK(mud::packages_installing_module(rows, "NcursesW") == std::vector<std::string>{"ncurses"});
  CHECK(mud::packages_installing_module(rows, "tinfo").empty());
  CHECK(mud::packages_installing_header(rows, "openssl/ssl.h") ==
        std::vector<std::string>{"openssl"});
  CHECK(mud::packages_installing_header(rows, "openssl\\ssl.h") ==
        std::vector<std::string>{"openssl"});
  CHECK(mud::packages_installing_header(rows, "GL/gl.h") ==
        (std::vector<std::string>{"glew", "glad"}));
  CHECK(mud::packages_installing_header(rows, "ssl.h").empty());
}

TEST_CASE("index: the table of what entries install is the one beside the index in use") {
  test::TempDir dir;
  test::ScopedEnv reg(std::string(mud::names::env_registry), dir.path.string());
  CHECK(mud::load_installs().empty());
  test::put(dir.path / "measured" / "installs.txt", "fmt 1.0.0 include=fmt\n");
  const std::vector<mud::Installs> rows = mud::load_installs();
  REQUIRE(rows.size() == 1);
  CHECK(rows[0].includes == std::vector<std::string>{"fmt"});
}

TEST_CASE("index: a URL with a user name or a password is refused") {
  const std::string head = "name = \"x\"\nversion = \"1\"\n";
  const std::string rev = "rev = \"" + std::string(40, 'a') + "\"\n";
  const std::string good = "git = \"https://e/x\"\n" + rev;
  for (const std::string& text :
       {head + "git = \"https://u:secret@e/x\"\n" + rev,
        head + "url = \"https://secret@e/x.tgz\"\nsha256 = \"" + std::string(64, 'a') + "\"\n",
        head + good + "repositories = [\"https://u:secret@e/y\"]\n",
        head + good + "[vendor.v]\ngit = \"https://u:secret@e/v\"\n" + rev}) {
    CAPTURE(text);
    const auto parsed = mud::read_index_entry(text, "x.toml");
    REQUIRE_FALSE(parsed);
    CHECK(parsed.error().message.find("holds a user name or a password") != std::string::npos);
    CHECK(parsed.error().message.find("secret") == std::string::npos);
    CHECK_FALSE(parsed.error().help.empty());
  }
  CHECK(mud::read_index_entry(head + good, "x.toml"));
}

// ------------------------------------------------------------------------- libraries and versions

TEST_CASE("index: a version is its source.toml laid over library.toml, key by key") {
  const std::string common =
      "name = \"foo\"\n"
      "title = \"Foo #69\"\n"
      "description = \"Does foo\"\n"
      "licence = \"MIT\"\n"
      "categories = [\"Math\", \"Web\"]\n"
      "install-first = { apt = \"foo-dev\" }\n"
      "git = \"https://github.com/org/foo\"\n"
      "find = [\"Foo\"]\n"
      "targets = [\"foo::a\", \"foo::b\"]\n"
      "options = { TLS = false, IDN = false }\n"
      "[windows]\n"
      "options = { FLAG = 1, TLS = true }\n";
  const std::string own =
      "version = \"1.9.0\"\n"
      "tag = \"v1.9.0\"\n"
      "rev = \"" + rev_a + "\"\n"
      "licence = \"Zlib\"\n"
      "targets = [\"foo::a\"]\n"
      "options = { IDN = { unset = true }, OLD = true }\n"
      "[windows]\n"
      "options = { FLAG = { unset = true }, OLD = { unset = true } }\n";
  const std::vector<mud::IndexFile> files = {
      {"libraries/foo/library.toml", common},
      {"libraries/foo/versions/1.9.0/source.toml", own},
      {"libraries/foo/versions/2.0/source.toml", version_toml("2.0")},
  };
  const auto linux = read(files, "linux");
  REQUIRE_MESSAGE(linux, (linux ? std::string() : linux.error().message));
  REQUIRE(linux->entries.size() == 2);
  const mud::IndexEntry* old = linux->find("foo", "1.9");
  REQUIRE(old != nullptr);
  CHECK(old->version == "1.9.0");
  CHECK(old->source.ref == "v1.9.0");
  CHECK(old->about.title == "Foo #69");
  CHECK(old->about.licence == "Zlib");
  CHECK(old->about.categories == std::vector<std::string>{"Math", "Web"});
  CHECK(old->about.install_first == std::map<std::string, std::string>{{"apt", "foo-dev"}});
  CHECK(old->settings.targets == std::vector<std::string>{"foo::a"});
  CHECK(old->settings.options ==
        std::map<std::string, std::string>{{"OLD", "ON"}, {"TLS", "OFF"}});
  CHECK(linux->find("foo")->version == "2.0");
  CHECK(linux->find("foo")->about.licence == "MIT");
  CHECK(linux->find("foo")->settings.options ==
        std::map<std::string, std::string>{{"IDN", "OFF"}, {"TLS", "OFF"}});

  // In a system's options `{ unset = true }` keeps its meaning there: not passed on that system.
  const auto windows = read(files, "windows");
  REQUIRE(windows);
  CHECK(windows->find("foo", "1.9")->settings.options ==
        std::map<std::string, std::string>{{"TLS", "ON"}});

  // The entry in one piece reads as the two files do, on every system, without what is for readers.
  for (const std::string_view system : {"linux", "macos", "windows"}) {
    const auto index = read(files, system);
    REQUIRE(index);
    for (const mud::IndexEntry& entry : index->entries) {
      const auto again = mud::parse_index_entry(entry.text, "mud.lock", system);
      REQUIRE_MESSAGE(again, (again ? std::string() : again.error().message));
      CHECK(again->settings == entry.settings);
      CHECK(again->source == entry.source);
      CHECK(entry.text.find("Does foo") == std::string::npos);
    }
  }
  CHECK(linux->find("foo", "2")->text ==
        "name = \"foo\"\nversion = \"2.0\"\ngit = \"https://github.com/org/foo\"\nrev = \"" + rev_a +
            "\"\nfind = [\"Foo\"]\ntargets = [\"foo::a\", \"foo::b\"]\n\n[options]\nIDN = false\n"
            "TLS = false\n\n[windows.options]\nFLAG = 1\nTLS = true\n");
}

TEST_CASE("index: a source is one thing, of the library or of a version") {
  const auto index = read({
      {"libraries/foo/library.toml",
       library_toml("foo", "https://github.com/org/foo",
                    "[vendor.bar]\ngit = \"https://github.com/org/bar\"\nrev = \"" + rev_a + "\"\n")},
      {"libraries/foo/versions/1.0/source.toml",
       "version = \"1.0\"\nurl = \"https://example.org/foo-1.0.zip\"\nsha256 = \"" + hash_a +
           "\"\n[vendor.bar]\nurl = \"https://example.org/bar.zip\"\nsha256 = \"" + hash_a + "\"\n"},
      {"libraries/foo/versions/2.0/source.toml",
       version_toml("2.0", "git = \"https://github.com/new/foo\"\n")},
  });
  REQUIRE_MESSAGE(index, (index ? std::string() : index.error().message));
  CHECK(index->find("foo", "1.0")->source.kind == mud::Pin::Kind::url);
  CHECK(index->find("foo", "1.0")->settings.vendor.at("bar").url == "https://example.org/bar.zip");
  CHECK(index->find("foo", "2.0")->source.url == "https://github.com/new/foo");

  // So too in a system's table.
  const auto windows = read({
      {"libraries/foo/library.toml",
       library_toml("foo", "https://github.com/org/foo",
                    "[windows.vendor.bar]\ngit = \"https://github.com/org/bar\"\nrev = \"" + rev_a + "\"\n")},
      {"libraries/foo/versions/1.0/source.toml",
       version_toml("1.0", "[windows.vendor.bar]\nurl = \"https://example.org/bar.zip\"\nsha256 = \"" + hash_a +
                               "\"\n")},
  }, "windows");
  REQUIRE_MESSAGE(windows, (windows ? std::string() : windows.error().message));
  CHECK(windows->find("foo")->settings.vendor.at("bar").url == "https://example.org/bar.zip");
}

TEST_CASE("index: what a library's files may not say") {
  struct Case {
    std::string common;
    std::string own;
    std::string_view expect; // in the message, which names the file and line
  };
  const std::string common = library_toml("foo", "https://github.com/org/foo", "targets = [\"foo::a\"]\n");
  for (const Case& c : std::vector<Case>{
           {common + "tag = \"v1\"\n", version_toml("1.0"), "library.toml:4: `tag` is true of one version"},
           {common + "version = \"1\"\n", version_toml("1.0"), "`version` is true of one version"},
           {common, "rev = \"" + rev_a + "\"\n", "source.toml: missing required key `version`"},
           {common, version_toml("1.0", "name = \"foo\"\n"), "source.toml:3: `name` is the same for every"},
           {common, version_toml("1.0", "title = \"Foo\"\n"), "`title` is the same for every version"},
           {common, version_toml("1.0", "find = { unset = true }\n"),
            "source.toml:3: `find` is not set in library.toml"},
           {common, version_toml("1.0", "options = { A = { unset = true } }\n"),
            "`options.A` is not set in library.toml"},
           {common, version_toml("1.0", "patches = [\"a\"]\n"), "unknown key `patches`"},
           {common, version_toml("1.0", "targets = [1]\n"), "source.toml:3: `targets` must be an array"},
           {common, version_toml("1.0", "withdrawn = \"\"\n"), "`withdrawn` must not be empty"},
           {common, version_toml("1.0", "breaks-at = 1\n"), "`breaks-at` is the same for every version"},
           {common + "breaks-at = 5\n", version_toml("1.0"),
            "library.toml:4: `breaks-at` must be a number from 0 to 4"},
           {common + "breaks-at = \"2\"\n", version_toml("1.0"), "`breaks-at` must be a number from 0 to 4"},
           {common + "description = 1\n", version_toml("1.0"), "`description` must be a string"},
           {common + "subdir = \"../x\"\n", version_toml("1.0"), "library.toml:4: `subdir`"},
           {common + "nonsense = 1\n", version_toml("1.0"), "library.toml:4: unknown key `nonsense`"},
           {"git = \"https://github.com/org/foo\"\n", version_toml("1.0"), "missing required key `name`"},
           {common, "version = [", "source.toml:1: invalid TOML"},
       }) {
    CAPTURE(c.expect);
    const auto index = read({{"libraries/foo/library.toml", c.common},
                             {"libraries/foo/versions/1.0/source.toml", c.own}});
    REQUIRE_FALSE(index.has_value());
    CAPTURE(index.error().message);
    CHECK(index.error().message.find(c.expect) != std::string::npos);
  }
  const auto none = read({{"libraries/foo/library.toml", common}});
  REQUIRE_FALSE(none.has_value());
  CHECK(none.error().message.find("has no version") != std::string::npos);
  const auto twice = read({{"libraries/foo/library.toml", common},
                           {"libraries/foo/versions/a/source.toml", version_toml("1.0")},
                           {"libraries/foo/versions/b/source.toml", version_toml("1")}});
  REQUIRE_FALSE(twice.has_value());
  CHECK(twice.error().message.find("of `foo` twice") != std::string::npos);
  const auto two = read({{"libraries/a/library.toml", common},
                         {"libraries/a/versions/1/source.toml", version_toml("1")},
                         {"libraries/b/library.toml", common},
                         {"libraries/b/versions/2/source.toml", version_toml("2")}});
  REQUIRE_FALSE(two.has_value());
  CHECK(two.error().message.find("another library is named `foo`") != std::string::npos);
}

TEST_CASE("index: `breaks-at` says which versions fit together, and is recorded nowhere") {
  const auto index = read({
      {"libraries/foo/library.toml",
       library_toml("foo", "https://github.com/org/foo", "breaks-at = 2\n")},
      {"libraries/foo/versions/1/source.toml", version_toml("1.4.0")},
      {"libraries/foo/versions/2/source.toml", version_toml("1.4.2")},
      {"libraries/foo/versions/3/source.toml", version_toml("1.5.0")},
      {"libraries/foo/versions/4/source.toml", version_toml("1.4.3", "withdrawn = \"broken\"\n")},
  });
  REQUIRE_MESSAGE(index, (index ? std::string() : index.error().message));
  CHECK(index->find("foo")->breaks_at == 2);
  CHECK(index->find("foo")->text.find("breaks-at") == std::string::npos);
  CHECK(index->newest("foo")->version == "1.5.0");
  CHECK(index->newest("foo", "1.4.0")->version == "1.4.2");
  CHECK(index->newest("foo", "1.3") == nullptr);
  CHECK(index->newest("bar") == nullptr);
}

TEST_CASE("index: a key this mud does not know is an error in a folder and nothing in a fetched copy") {
  const std::string common = library_toml(
      "foo", "https://github.com/org/foo",
      "build = \"sources\"\nnew-top = \"x\"\ninstall-first = { apt = \"a\", port = [1] }\n"
      "[sources]\nfiles = [\"a.c\"]\nnew-source = 1\n[sources.linux]\nlinks = [\"m\"]\nnew-part = 1\n"
      "[linux]\nnew-setting = { a = 1 }\n[new-table]\na = 1\n");
  const std::string plain = library_toml(
      "foo", "https://github.com/org/foo",
      "build = \"sources\"\ninstall-first = { apt = \"a\" }\n"
      "[sources]\nfiles = [\"a.c\"]\n[sources.linux]\nlinks = [\"m\"]\n");
  const std::string vendor = "vendor = { bar = { git = \"https://e/b\", rev = \"" + rev_a + "\"";
  const auto files = [](const std::string& library, const std::string& source) {
    return std::vector<mud::IndexFile>{{"libraries/foo/library.toml", library},
                                       {"libraries/foo/versions/1/source.toml", source}};
  };
  const auto fetched = mud::read_fetched_index(
      files(common, version_toml("1.0", "new-own = true\n" + vendor + ", new-pin = 1 } }\n")));
  REQUIRE_MESSAGE(fetched, (fetched ? std::string() : fetched.error().message));
  const auto without = mud::read_index(files(plain, version_toml("1.0", vendor + " } }\n")));
  REQUIRE_MESSAGE(without, (without ? std::string() : without.error().message));
  // As if they were not there, also in what a lockfile records, which this mud reads back.
  CHECK(fetched->entries[0].settings == without->entries[0].settings);
  CHECK(fetched->entries[0].about.install_first == without->entries[0].about.install_first);
  CHECK(fetched->entries[0].text == without->entries[0].text);
  CHECK(mud::read_index_entry(fetched->entries[0].text, "mud.lock"));

  for (const auto& [library, source, expect] : std::vector<std::array<std::string, 3>>{
           {plain + "[linux]\na = 1\n", version_toml("1.0"), "library.toml:10: unknown key `linux.a`"},
           {"new = 1\n" + plain, version_toml("1.0"), "library.toml:1: unknown key `new`"},
           {plain, version_toml("1.0", "new = 1\n"), "source.toml:3: unknown key `new`"},
           {plain, version_toml("1.0", vendor + ", new = 1 } }\n"), "unknown key `vendor.bar.new`"},
           {plain, version_toml("1.0", "[sources]\nnew = 1\n"), "unknown key `sources.new`"}}) {
    const auto refused = mud::read_index(files(library, source));
    REQUIRE_FALSE(refused);
    CHECK_MESSAGE(refused.error().message.find(expect) != std::string::npos, refused.error().message);
    CHECK(mud::read_fetched_index(files(library, source)));
  }
  // What it does know is read by its rules there too.
  CHECK_FALSE(mud::read_fetched_index(files(plain, version_toml("1.0", "targets = 1\n"))));
  CHECK_FALSE(mud::read_fetched_index(files("version = \"1\"\n" + plain, version_toml("1.0"))));
}

TEST_CASE("index: the number of its format") {
  CHECK(*mud::parse_index_format("1\n") == 1);
  CHECK(*mud::parse_index_format("12\r\n") == 12);
  for (const char* wrong : {"", "\n", "0\n", "-1", "1.0", "one", "1 2", "99999999999"}) {
    CHECK_FALSE(mud::parse_index_format(wrong));
  }
  const auto files = [](const std::string& format) {
    return std::vector<mud::IndexFile>{
        {"FORMAT", format},
        {"libraries/foo/library.toml", library_toml("foo", "https://github.com/org/foo", "")},
        {"libraries/foo/versions/1/source.toml", version_toml("1.0")}};
  };
  const std::string known = std::to_string(mud::index_format);
  const std::string next = std::to_string(mud::index_format + 1);
  CHECK(mud::read_index(files(known + "\n"), "i/"));
  CHECK(mud::read_index(files(next), "i/").error().message ==
        "i/FORMAT: the index has format " + next + ", and this mud reads up to " + known);
  CHECK_FALSE(mud::read_fetched_index(files(next)));
  CHECK(mud::index_reads("FORMAT"));
  CHECK(mud::index_leads_through("FORMAT")); // so a link in its place is refused
  CHECK_FALSE(mud::index_reads("FORMAT/x"));
}

TEST_CASE("index: the newest version is neither withdrawn nor a pre-release") {
  std::vector<mud::IndexFile> files = {
      {"libraries/foo/library.toml", library_toml("foo", "https://github.com/org/foo")},
      {"libraries/foo/versions/1/source.toml", version_toml("1.10")},
      {"libraries/foo/versions/2/source.toml", version_toml("1.9")},
      {"libraries/foo/versions/3/source.toml", version_toml("2.0", "withdrawn = \"broken\"\n")},
      {"libraries/foo/versions/4/source.toml", version_toml("2.1-rc1")},
  };
  const auto index = read(files);
  REQUIRE_MESSAGE(index, (index ? std::string() : index.error().message));
  CHECK(index->find("foo")->version == "1.10");
  std::vector<std::string> order;
  for (const mud::IndexEntry* entry : index->versions("foo")) {
    order.push_back(entry->version);
  }
  CHECK(order == std::vector<std::string>{"1.9", "1.10", "2.0", "2.1-rc1"});
  CHECK(index->find("foo", "2.0")->withdrawn == "broken");
  CHECK(index->find("foo", "2.0")->text.find("broken") == std::string::npos);
  CHECK(index->find("foo", "3.0") == nullptr);
  CHECK(index->versions("bar").empty());
  // One with no other version is still known.
  files.erase(files.begin() + 1, files.begin() + 3);
  files.pop_back();
  const auto withdrawn = read(files);
  REQUIRE(withdrawn);
  CHECK(withdrawn->find("foo")->version == "2.0");
}

TEST_CASE("index: patches and files are read with a version, by path") {
  const std::vector<mud::IndexFile> files = {
      {"libraries/foo/library.toml", library_toml("foo", "https://github.com/org/foo")},
      {"libraries/foo/versions/1/source.toml", version_toml("1")},
      {"libraries/foo/versions/1/patches/0002-b.patch", "b"},
      {"libraries/foo/versions/1/patches/0001-a.patch", "a"},
      {"libraries/foo/versions/1/files/src/config.h", "#define A\n"},
      {"libraries/foo/versions/1/notes.md", "a note"},
      {"libraries/foo/versions/2/source.toml", version_toml("2")},
  };
  const auto index = read(files);
  REQUIRE_MESSAGE(index, (index ? std::string() : index.error().message));
  const mud::SourceChanges& changes = index->find("foo", "1")->changes;
  REQUIRE(changes.patches.size() == 2);
  CHECK(changes.patches[0].path == "0001-a.patch");
  CHECK(changes.patches[0].text == "a");
  REQUIRE(changes.files.size() == 1);
  CHECK(changes.files[0].path == "src/config.h");
  CHECK(index->find("foo", "2")->changes.empty());

  // A lockfile records their hashes, by which a recorded entry's are compared with the index's.
  const auto recorded = mud::parse_index_entry(index->find("foo", "1")->text, "mud.lock");
  REQUIRE_MESSAGE(recorded, (recorded ? std::string() : recorded.error().message));
  CHECK(recorded->changes == changes);
  CHECK(recorded->changes.patches[0].text.empty());

  // They are part of what the source is.
  mud::Pin pin = index->find("foo", "1")->source;
  const std::string plain = mud::source_identity(pin);
  pin.changes = changes;
  const std::string changed = mud::source_identity(pin);
  CHECK(changed.starts_with(plain + "&changes="));
  pin.changes.patches[0].sha256 = hash_a;
  CHECK(mud::source_identity(pin) != changed);

  for (const std::string bad : {"patches/readme.txt", "patches/deep/a.patch"}) {
    auto wrong = files;
    wrong.push_back({"libraries/foo/versions/1/" + bad, "x"});
    const auto refused = read(wrong);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().message.find(bad) != std::string::npos);
  }
}

TEST_CASE("index: what a version needs is what any system built it against") {
  const mud::MeasuredNeeds needs = mud::parse_measured_needs(R"({"runs": {}, "libraries": {
    "curl": {"8.0": {"linux": {"result": "pass", "deps": ["openssl"], "tools": ["perl"]},
                     "windows": {"result": "pass", "deps": ["zlib"]}}},
    "fmt": {"12.0": {"macos": {"result": "pass"}}, "11.0": {"macos": {"result": "fail", "deps": ["x"]}}},
    "odd": 7, "odder": {"1": [1]}}})");
  CHECK(needs == mud::MeasuredNeeds{{{"curl", "8.0"}, {"openssl", "perl", "zlib"}}, {{"fmt", "12.0"}, {}}});
  for (const std::string_view text : {"", "[]", "{", R"({"libraries": 3})"}) {
    CAPTURE(text);
    CHECK(mud::parse_measured_needs(text).empty());
  }
}

#include "doctest/doctest.h"

#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "spec/spec.hpp"
#include "util/hash.hpp"

namespace {

// The commits and the hash the contracts use in their examples.
const std::string fmt_commit = "208219daff58f2a7438f6931cc2ddc358acf33ef";
const std::string mylib_commit = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
const std::string png_commit = "cd952f49f95bb27154ae77dbb103032d95f6e580";
const std::string archive_hash =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

mud::Pin git_pin(std::string url, std::string ref_kind, std::string ref, std::string commit) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::git;
  pin.url = std::move(url);
  pin.ref_kind = std::move(ref_kind);
  pin.ref = std::move(ref);
  pin.commit = std::move(commit);
  return pin;
}

mud::Pin url_pin(std::string url, std::string sha256) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::url;
  pin.url = std::move(url);
  pin.sha256 = std::move(sha256);
  return pin;
}

// Checks both directions: the pin is written as `text`, and `text` is read as the pin.
void check_source_string(const mud::Pin& pin, const std::string& text) {
  CAPTURE(text);
  CHECK(mud::to_source_string(pin) == text);
  const mud::Result<mud::Pin> parsed = mud::parse_source_string(text);
  REQUIRE(parsed.has_value());
  CHECK(*parsed == pin);
}

// The error of a source string that must not parse.
mud::Error parse_error(std::string_view text) {
  const mud::Result<mud::Pin> parsed = mud::parse_source_string(text);
  REQUIRE_FALSE(parsed.has_value());
  return parsed.error();
}

int sign(int value) { return (value > 0) - (value < 0); }

} // namespace

// ------------------------------------------------------------------------- source strings

TEST_CASE("a pin is written as the source strings of lockfile.md and read back") {
  // The three entries of the example lockfile.
  check_source_string(git_pin("https://github.com/fmtlib/fmt", "tag", "12.2.1", fmt_commit),
                      "git+https://github.com/fmtlib/fmt?tag=12.2.1#" + fmt_commit);
  check_source_string(git_pin("https://example.com/mylib.git", "branch", "main", mylib_commit),
                      "git+https://example.com/mylib.git?branch=main#" + mylib_commit);
  check_source_string(url_pin("https://example.com/zlib-1.3.2.tar.gz", archive_hash),
                      "url+https://example.com/zlib-1.3.2.tar.gz#sha256=" + archive_hash);

  // The other two git forms: a rev, and no ref at all.
  check_source_string(git_pin("https://example.com/exact.git", "rev", mylib_commit, mylib_commit),
                      "git+https://example.com/exact.git?rev=" + mylib_commit + "#" +
                          mylib_commit);
  check_source_string(git_pin("https://github.com/pnggroup/libpng", "", "", png_commit),
                      "git+https://github.com/pnggroup/libpng#" + png_commit);
}

TEST_CASE("the URL of a source string is kept as written") {
  check_source_string(git_pin("git@github.com:fmtlib/fmt.git", "tag", "12.2.1", fmt_commit),
                      "git+git@github.com:fmtlib/fmt.git?tag=12.2.1#" + fmt_commit);
  check_source_string(git_pin("ssh://git@github.com/fmtlib/fmt", "", "", fmt_commit),
                      "git+ssh://git@github.com/fmtlib/fmt#" + fmt_commit);
  check_source_string(git_pin("HTTPS://GitHub.com/FmtLib/FMT", "branch", "master", fmt_commit),
                      "git+HTTPS://GitHub.com/FmtLib/FMT?branch=master#" + fmt_commit);
  check_source_string(git_pin("file:///tmp/Libs/Alpha.git/", "tag", "v1", fmt_commit),
                      "git+file:///tmp/Libs/Alpha.git/?tag=v1#" + fmt_commit);
  check_source_string(url_pin("file:///tmp/archives/alpha.tar.gz", archive_hash),
                      "url+file:///tmp/archives/alpha.tar.gz#sha256=" + archive_hash);
}

TEST_CASE("a source string is split at its last '#' and its last ref") {
  // A tag may hold '#', '=' and '/'; a commit and a hash cannot hold '#'.
  check_source_string(git_pin("https://example.com/a", "tag", "release/v1#rc=2", fmt_commit),
                      "git+https://example.com/a?tag=release/v1#rc=2#" + fmt_commit);
  check_source_string(git_pin("https://example.com/a", "branch", "tag=v1", fmt_commit),
                      "git+https://example.com/a?branch=tag=v1#" + fmt_commit);

  // A '?' or a '#' of the URL itself stays in the URL.
  check_source_string(git_pin("https://example.com/a?token=x", "", "", fmt_commit),
                      "git+https://example.com/a?token=x#" + fmt_commit);
  check_source_string(git_pin("https://example.com/a?token=x", "tag", "v1", fmt_commit),
                      "git+https://example.com/a?token=x?tag=v1#" + fmt_commit);
  check_source_string(git_pin("https://example.com/a?tag=x", "branch", "main", fmt_commit),
                      "git+https://example.com/a?tag=x?branch=main#" + fmt_commit);
  check_source_string(git_pin("https://example.com/a#part", "", "", fmt_commit),
                      "git+https://example.com/a#part#" + fmt_commit);
  check_source_string(git_pin("https://example.com/a?tags=v1", "", "", fmt_commit),
                      "git+https://example.com/a?tags=v1#" + fmt_commit);

  // An archive has no ref: everything before the hash is its URL.
  check_source_string(url_pin("https://example.com/get?file=a.tar.gz&tag=v1", archive_hash),
                      "url+https://example.com/get?file=a.tar.gz&tag=v1#sha256=" + archive_hash);
  check_source_string(url_pin("https://example.com/a.zip#sha256=abc", archive_hash),
                      "url+https://example.com/a.zip#sha256=abc#sha256=" + archive_hash);
}

TEST_CASE("a rev may be written in upper case; the commit it pins is lower case") {
  const std::string upper = "4F1C2AB3D05E6F7A8B9C0D1E2F3A4B5C6D7E8F90";
  check_source_string(git_pin("https://example.com/exact.git", "rev", upper, mylib_commit),
                      "git+https://example.com/exact.git?rev=" + upper + "#" + mylib_commit);
}

TEST_CASE("a parsed pin leaves the fields of the other kind empty") {
  const auto git = mud::parse_source_string("git+https://example.com/a?tag=v1#" + fmt_commit);
  REQUIRE(git.has_value());
  CHECK(git->kind == mud::Pin::Kind::git);
  CHECK(git->url == "https://example.com/a");
  CHECK(git->ref_kind == "tag");
  CHECK(git->ref == "v1");
  CHECK(git->commit == fmt_commit);
  CHECK(git->sha256.empty());

  const auto url = mud::parse_source_string("url+https://example.com/a.tgz#sha256=" + archive_hash);
  REQUIRE(url.has_value());
  CHECK(url->kind == mud::Pin::Kind::url);
  CHECK(url->url == "https://example.com/a.tgz");
  CHECK(url->sha256 == archive_hash);
  CHECK(url->ref_kind.empty());
  CHECK(url->ref.empty());
  CHECK(url->commit.empty());
}

TEST_CASE("a source string that does not parse is a usage error that quotes it") {
  const std::string url = "https://example.com/a";
  const struct {
    std::string text;
    std::string_view reason;
  } cases[] = {
      // Neither kind.
      {"", "must start with \"git+\", \"url+\" or \"path+\""},
      {url + "#" + fmt_commit, "must start with \"git+\", \"url+\" or \"path+\""},
      {"hg+" + url + "#" + fmt_commit, "must start with \"git+\", \"url+\" or \"path+\""},
      {"GIT+" + url + "#" + fmt_commit, "must start with \"git+\", \"url+\" or \"path+\""},
      {" git+" + url + "#" + fmt_commit, "must start with \"git+\", \"url+\" or \"path+\""},
      {"git", "must start with \"git+\", \"url+\" or \"path+\""},
      {"path+", "it has no path"},
      // Nothing pinned.
      {"git+", "has no \"#\""},
      {"git+" + url, "has no \"#\""},
      {"git+" + url + "?tag=v1", "has no \"#\""},
      {"url+" + url + ".tgz", "has no \"#\""},
      // No URL.
      {"git+#" + fmt_commit, "has no URL"},
      {"git+?tag=v1#" + fmt_commit, "has no URL"},
      {"url+#sha256=" + archive_hash, "has no URL"},
      // A commit that is not 40 lower-case hexadecimal characters.
      {"git+" + url + "#", "a full commit"},
      {"git+" + url + "#208219d", "a full commit"},
      {"git+" + url + "#" + fmt_commit.substr(1), "a full commit"},
      {"git+" + url + "#" + fmt_commit + "0", "a full commit"},
      {"git+" + url + "#208219DAFF58F2A7438F6931CC2DDC358ACF33EF", "a full commit"},
      {"git+" + url + "#g" + fmt_commit.substr(1), "a full commit"},
      {"git+" + url + "#" + fmt_commit + "\n", "a full commit"},
      {"git+" + url + "#sha256=" + archive_hash, "a full commit"},
      {"git+" + url + "?tag=v1#main", "a full commit"},
      // A ref that is empty, or a rev that is another commit.
      {"git+" + url + "?tag=#" + fmt_commit, "its tag is empty"},
      {"git+" + url + "?branch=#" + fmt_commit, "its branch is empty"},
      {"git+" + url + "?rev=#" + fmt_commit, "its rev is empty"},
      {"git+" + url + "?rev=" + mylib_commit + "#" + fmt_commit, "its rev is not the commit"},
      {"git+" + url + "?rev=208219d#" + fmt_commit, "its rev is not the commit"},
      // A hash that is not "sha256=" and 64 lower-case hexadecimal characters.
      {"url+" + url + "#", "\"#sha256=\""},
      {"url+" + url + "#" + archive_hash, "\"#sha256=\""},
      {"url+" + url + "#sha256=", "\"#sha256=\""},
      {"url+" + url + "#sha256=" + archive_hash.substr(1), "\"#sha256=\""},
      {"url+" + url + "#sha256=" + archive_hash + "0", "\"#sha256=\""},
      {"url+" + url + "#sha256=" + "0123456789ABCDEF" + archive_hash.substr(16), "\"#sha256=\""},
      {"url+" + url + "#sha512=" + archive_hash, "\"#sha256=\""},
      {"url+" + url + "#SHA256=" + archive_hash, "\"#sha256=\""},
      {"url+" + url + "#" + fmt_commit, "\"#sha256=\""},
  };
  for (const auto& [text, reason] : cases) {
    CAPTURE(text);
    const mud::Error error = parse_error(text);
    CHECK(error.exit_code == mud::exit_usage);
    CHECK(error.message.starts_with("invalid source \"" + text + "\": "));
    CHECK(error.message.find(reason) != std::string::npos);
    CHECK(error.help.empty());
  }
}

// ------------------------------------------------------------------- identity and source id

TEST_CASE("the source identity is what the content is, without what was asked for") {
  // The build key example of store.md.
  CHECK(mud::source_identity(git_pin("https://github.com/pnggroup/libpng", "tag", "v1.6.59",
                                     png_commit)) ==
        "git+https://github.com/pnggroup/libpng#" + png_commit);
  CHECK(mud::source_identity(url_pin("https://example.com/zlib-1.3.2.tar.gz", archive_hash)) ==
        "url+https://example.com/zlib-1.3.2.tar.gz#sha256=" + archive_hash);

  // However it was asked for, one commit of one URL is one source.
  const std::string url = "https://example.com/mylib.git";
  const std::string identity = "git+" + url + "#" + mylib_commit;
  for (const mud::Pin& pin : {git_pin(url, "", "", mylib_commit),
                              git_pin(url, "tag", "v1.2", mylib_commit),
                              git_pin(url, "branch", "main", mylib_commit),
                              git_pin(url, "rev", mylib_commit, mylib_commit)}) {
    CAPTURE(mud::to_source_string(pin));
    CHECK(mud::source_identity(pin) == identity);
    CHECK(mud::source_id(pin) == mud::source_id(git_pin(url, "", "", mylib_commit)));
  }
  // Without a ref the source string and the identity are the same text.
  CHECK(mud::to_source_string(git_pin(url, "", "", mylib_commit)) == identity);
}

TEST_CASE("the source id is the first 16 characters of the SHA-256 of the identity") {
  // Checked against `shasum -a 256`; for a git source after a line `3`, how its files are made.
  const mud::Pin png = git_pin("https://github.com/pnggroup/libpng", "tag", "v1.6.59", png_commit);
  CHECK(mud::source_id(png) == "e4aaaef8897c65f3");
  const mud::Pin zlib = url_pin("https://example.com/zlib-1.3.2.tar.gz", archive_hash);
  CHECK(mud::source_id(zlib) == "83904ff1f352b03b");

  for (const mud::Pin& pin : {png, zlib}) {
    const std::string first_line = pin.kind == mud::Pin::Kind::git ? "3\n" : "";
    CHECK(mud::source_id(pin) ==
          mud::sha256_hex(first_line + mud::source_identity(pin)).substr(0, 16));
  }
}

TEST_CASE("another URL, commit, hash or kind is another source") {
  const mud::Pin base = git_pin("https://example.com/a", "tag", "v1", fmt_commit);
  const mud::Pin archive = url_pin("https://example.com/a", archive_hash);
  std::string other_hash = archive_hash;
  other_hash.back() = '0';

  for (const mud::Pin& other : {git_pin("https://example.com/b", "tag", "v1", fmt_commit),
                                git_pin("https://example.com/a.git", "tag", "v1", fmt_commit),
                                git_pin("https://example.com/a", "tag", "v1", mylib_commit),
                                archive}) {
    CAPTURE(mud::source_identity(other));
    CHECK(mud::source_identity(other) != mud::source_identity(base));
    CHECK(mud::source_id(other) != mud::source_id(base));
  }
  CHECK(mud::source_id(url_pin("https://example.com/a", other_hash)) != mud::source_id(archive));
  CHECK(mud::source_id(url_pin("https://example.com/b", archive_hash)) != mud::source_id(archive));
}

TEST_CASE("pins are equal when every field is") {
  const mud::Pin pin = git_pin("https://example.com/a", "tag", "v1", fmt_commit);
  CHECK(pin == git_pin("https://example.com/a", "tag", "v1", fmt_commit));
  CHECK(pin != git_pin("https://example.com/a", "branch", "v1", fmt_commit));
  CHECK(pin != git_pin("https://example.com/a", "tag", "v2", fmt_commit));
  CHECK(pin != git_pin("https://example.com/a", "tag", "v1", mylib_commit));
  CHECK(pin != git_pin("https://example.com/b", "tag", "v1", fmt_commit));
  CHECK(mud::Pin() == git_pin("", "", "", ""));
  CHECK(mud::Pin() != url_pin("", ""));
}

// --------------------------------------------------------------------------------- settings

TEST_CASE("merging with nothing set changes nothing") {
  mud::Settings settings;
  settings.options = {{"PNG_SHARED", "OFF"}, {"PNG_FRAMEWORK", "OFF"}};
  settings.targets = {"PNG::PNG"};
  settings.subdir = "build/cmake";
  settings.find = {"PNG"};
  settings.module_only = {"PNG"};
  settings.aliases = {{"png", "PNG::PNG"}};
  settings.find_variables = {{"PNG_USE_STATIC", "ON"}};
  settings.vendor = {{"imgui", git_pin("https://example.com/imgui", "", "", fmt_commit)}};
  settings.cpp = 17;
  settings.trim = false;

  CHECK(mud::merge_settings(settings, mud::Settings()) == settings);
  CHECK(mud::merge_settings(mud::Settings(), settings) == settings);
  CHECK(mud::merge_settings(mud::Settings(), mud::Settings()) == mud::Settings());
  CHECK(mud::merge_settings(settings, settings) == settings);
}

TEST_CASE("trim laid over wins whichever way it is set") {
  mud::Settings off;
  off.trim = false;
  mud::Settings on;
  on.trim = true;
  CHECK(mud::merge_settings(off, on).trim == true);
  CHECK(mud::merge_settings(on, off).trim == false);
  CHECK(mud::merge_settings(off, mud::Settings()).trim == false);
}

TEST_CASE("a table is merged key by key and the entry laid over wins") {
  // index.md: `curl = { options = { CURL_ENABLE_SSL = true } }` changes one option of the
  // index's entry and keeps the others.
  mud::Settings index;
  index.options = {{"CURL_ENABLE_SSL", "OFF"}, {"BUILD_CURL_EXE", "OFF"}};
  index.aliases = {{"libcurl", "CURL::libcurl"}, {"curl", "CURL::libcurl"}};
  index.find_variables = {{"CURL_NO_CURL_CMAKE", "ON"}};
  index.vendor = {{"imgui", git_pin("https://example.com/imgui", "", "", fmt_commit)},
                  {"stb", url_pin("https://example.com/stb.zip", archive_hash)}};

  mud::Settings manifest;
  manifest.options = {{"CURL_ENABLE_SSL", "ON"}, {"CURL_USE_LIBPSL", "OFF"}};
  manifest.aliases = {{"curl", "CURL::libcurl_static"}, {"curl_static", "CURL::libcurl_static"}};
  manifest.find_variables = {{"CURL_NO_CURL_CMAKE", "OFF"}, {"CURL_USE_STATIC", "ON"}};
  manifest.vendor = {{"imgui", git_pin("https://example.com/my-imgui", "", "", mylib_commit)},
                     {"glad", git_pin("https://example.com/glad", "", "", mylib_commit)}};

  const mud::Settings merged = mud::merge_settings(index, manifest);
  CHECK(merged.options == std::map<std::string, std::string>{{"BUILD_CURL_EXE", "OFF"},
                                                             {"CURL_ENABLE_SSL", "ON"},
                                                             {"CURL_USE_LIBPSL", "OFF"}});
  CHECK(merged.aliases ==
        std::map<std::string, std::string>{{"curl", "CURL::libcurl_static"},
                                           {"curl_static", "CURL::libcurl_static"},
                                           {"libcurl", "CURL::libcurl"}});
  CHECK(merged.find_variables == std::map<std::string, std::string>{{"CURL_NO_CURL_CMAKE", "OFF"},
                                                                    {"CURL_USE_STATIC", "ON"}});
  CHECK(merged.vendor ==
        std::map<std::string, mud::Pin>{
            {"glad", git_pin("https://example.com/glad", "", "", mylib_commit)},
            {"imgui", git_pin("https://example.com/my-imgui", "", "", mylib_commit)},
            {"stb", url_pin("https://example.com/stb.zip", archive_hash)}});

  // An option laid over with an empty value is still laid over: only a missing key keeps
  // the one below.
  mud::Settings emptied;
  emptied.options = {{"BUILD_CURL_EXE", ""}};
  CHECK(mud::merge_settings(index, emptied).options ==
        std::map<std::string, std::string>{{"BUILD_CURL_EXE", ""}, {"CURL_ENABLE_SSL", "OFF"}});
}

TEST_CASE("any other setting that is set replaces the one below, whole") {
  mud::Settings index;
  index.targets = {"absl::strings", "absl::base"};
  index.subdir = "build/cmake";
  index.find = {"absl", "Abseil"};
  index.module_only = {"absl"};

  mud::Settings manifest;
  manifest.targets = {"absl::flat_hash_map"};
  manifest.subdir = "cmake";
  manifest.find = {"ABSL"};
  manifest.module_only = {"ABSL"};
  manifest.cpp = 20;

  const mud::Settings merged = mud::merge_settings(index, manifest);
  CHECK(merged.targets == std::vector<std::string>{"absl::flat_hash_map"});
  CHECK(merged.subdir == "cmake");
  CHECK(merged.find == std::vector<std::string>{"ABSL"});
  CHECK(merged.module_only == std::vector<std::string>{"ABSL"});
  CHECK(merged.cpp == 20);

  // Each one on its own, so that no field rides on another.
  mud::Settings only_targets;
  only_targets.targets = {"absl::flat_hash_map"};
  mud::Settings expected = index;
  expected.targets = {"absl::flat_hash_map"};
  CHECK(mud::merge_settings(index, only_targets) == expected);

  mud::Settings only_subdir;
  only_subdir.subdir = "cmake";
  expected = index;
  expected.subdir = "cmake";
  CHECK(mud::merge_settings(index, only_subdir) == expected);

  mud::Settings only_find;
  only_find.find = {"ABSL"};
  expected = index;
  expected.find = {"ABSL"};
  CHECK(mud::merge_settings(index, only_find) == expected);

  mud::Settings only_module_only;
  only_module_only.module_only = {"Abseil"};
  expected = index;
  expected.module_only = {"Abseil"};
  CHECK(mud::merge_settings(index, only_module_only) == expected);

  mud::Settings only_cpp;
  only_cpp.cpp = 23;
  expected = index;
  expected.cpp = 23;
  CHECK(mud::merge_settings(index, only_cpp) == expected);
}

TEST_CASE("an empty array or string, or no C++ standard, sets nothing") {
  mud::Settings below;
  below.targets = {"zstd::libzstd_static"};
  below.subdir = "build/cmake";
  below.find = {"zstd"};
  below.module_only = {"zstd"};
  below.cpp = 17;

  const mud::Settings merged = mud::merge_settings(below, mud::Settings());
  CHECK(merged.targets == std::vector<std::string>{"zstd::libzstd_static"});
  CHECK(merged.subdir == "build/cmake");
  CHECK(merged.find == std::vector<std::string>{"zstd"});
  CHECK(merged.module_only == std::vector<std::string>{"zstd"});
  CHECK(merged.cpp == 17);
}

// ------------------------------------------------------------------------------------ names

TEST_CASE("is_package_name accepts ^[a-z0-9][a-z0-9_.+-]*$") {
  for (const std::string_view name :
       {"fmt", "zlib", "libpng", "nlohmann-json", "cpp-lazy", "sdl3", "7zip", "a", "0",
        "libstdc++", "boost.asio", "foo_bar", "x-", "x.", "x+", "x_", "a.b-c_d+e",
        "3", "mylib", "abcdefghijklmnopqrstuvwxyz0123456789"}) {
    CAPTURE(name);
    CHECK(mud::is_package_name(name));
  }
  // Far longer than a manifest's own package name may be.
  CHECK(mud::is_package_name(std::string(200, 'a')));
}

TEST_CASE("is_package_name rejects everything else") {
  using namespace std::string_view_literals;
  for (const std::string_view name :
       {""sv, "Fmt"sv, "fmT"sv, "ZLIB"sv, "-fmt"sv, ".fmt"sv, "_fmt"sv, "+fmt"sv, "fmt lib"sv,
        " fmt"sv, "fmt "sv, "fmt\n"sv, "fmt/core"sv, "fmt\\core"sv, "fmt:core"sv, "fmt@1"sv,
        "fmt#1"sv, "fmt*"sv, "fmt=1"sv, "fmt,zlib"sv, "fm\tt"sv, "caf\xc3\xa9"sv, "fmt\0"sv,
        "\0"sv, "a\0b"sv}) {
    CAPTURE(name);
    CHECK_FALSE(mud::is_package_name(name));
  }
}

// --------------------------------------------------------------------------------- versions

TEST_CASE("is_version accepts one to four numbers separated by dots") {
  for (const std::string_view text :
       {"3", "1.3.2", "20260817.0", "1.6.59", "2026.12.8", "12", "8.20", "1.3", "0", "0.0.0.0",
        "1.2.3.4", "12.2.1", "01.002", "00", "123456789012345678901234567890.1"}) {
    CAPTURE(text);
    CHECK(mud::is_version(text));
  }
}

TEST_CASE("is_version rejects everything else") {
  using namespace std::string_view_literals;
  for (const std::string_view text :
       {""sv, "*"sv, "."sv, "1."sv, ".1"sv, "1..2"sv, "1.2."sv, "1.2.3.4.5"sv, "1.2.3.4."sv,
        "v1.2"sv, "1.2a"sv, "1.2-rc1"sv, "1.2.3-beta"sv, "1.2+build"sv, "-1"sv, "+1"sv,
        "1,2"sv, " 1.2"sv, "1.2 "sv, "1 .2"sv, "1.2\n"sv, "1.x"sv, "^1.2"sv, ">=1.2"sv,
        "1.2.*"sv, "0x10"sv, "1e3"sv, "1\0"sv, "\xd9\xa1"sv}) {
    CAPTURE(text);
    CHECK_FALSE(mud::is_version(text));
  }
}

TEST_CASE("compare_versions compares number by number") {
  const struct {
    std::string_view lower;
    std::string_view higher;
  } ordered[] = {
      {"1", "2"},
      {"1.3.1", "1.3.2"},
      {"1.3.2", "1.4"},
      {"1.9", "1.10"},       // numbers, not text
      {"9", "10"},
      {"1.3", "1.3.1"},      // a missing number counts as 0
      {"1.3", "1.3.0.1"},
      {"1", "1.0.0.1"},
      {"0", "0.0.0.1"},
      {"12", "12.2.1"},      // manifest.md: "12" accepts fmt 12.2.1
      {"8.20", "8.20.1"},
      {"1.6.58", "1.6.59"},
      {"2.99.99.99", "3"},
      {"2026.12.8", "2026.12.10"}, // index.md: a date tag
      {"2026.12.8", "20260817.0"},
      {"20260817.0", "20260817.1"},
      {"1.2", "1.03"},       // leading zeros do not count
      // Larger than any integer type.
      {"99999999999999999999", "100000000000000000000"},
      {"123456789012345678901234567890", "123456789012345678901234567891"},
      {"1.99999999999999999999", "2.0"},
  };
  for (const auto& [lower, higher] : ordered) {
    CAPTURE(lower);
    CAPTURE(higher);
    CHECK(mud::compare_versions(lower, higher) < 0);
    CHECK(mud::compare_versions(higher, lower) > 0);
    CHECK(mud::compare_versions(lower, lower) == 0);
    CHECK(mud::compare_versions(higher, higher) == 0);
  }
}

TEST_CASE("compare_versions treats a missing number and leading zeros as nothing") {
  const struct {
    std::string_view a;
    std::string_view b;
  } equal[] = {
      {"1.3", "1.3.0"}, // spec.hpp
      {"1.3", "1.3.0.0"},
      {"3", "3.0.0.0"},
      {"0", "0.0"},
      {"0", "000"},
      {"1.02", "1.2"},
      {"01.2.3", "1.2.3.0"},
      {"20260817.0", "20260817"},
      {"00000000000000000000000000000001", "1"},
  };
  for (const auto& [a, b] : equal) {
    CAPTURE(a);
    CAPTURE(b);
    CHECK(mud::compare_versions(a, b) == 0);
    CHECK(mud::compare_versions(b, a) == 0);
  }
}

// The same rows as tests/test_tools.py of the index's repository.
TEST_CASE("compatible_versions: versions of the index, and where they break") {
  struct Row {
    const char* a;
    const char* b;
    std::optional<int> breaks_at;
    bool compatible;
  };
  const Row rows[] = {
      // The first number that is not 0.
      {"11.2.0", "12.2.1", {}, false},      // fmt
      {"12.0.0", "12.2.1", {}, true},
      {"3.50.4", "3.55.0", {}, true},       // sqlite3
      {"37.0", "38.0", {}, false},          // protobuf
      {"0.71.0", "0.72.0", {}, false},      // cpp-httplib
      {"0.8.3", "0.8.4", {}, true},         // xxhash
      {"0.9.1", "1.0", {}, false},
      {"0.0.4", "0.0.5", {}, false},        // replxx
      {"1.1.1", "1.1.1w", {}, true},
      {"2.0.0-rc1", "2.0.0", {}, true},
      {"1.4.370.0", "1.4.372", {}, true},   // the Vulkan libraries
      // A date breaks nothing by itself, and is on no side of a number that counts.
      {"20190702", "20210625", {}, true},   // argon2
      {"2025.12.30", "2026.1.2", {}, true}, // pl_mpeg
      {"26.12.11", "27.1.1", {}, false},
      {"20190702", "1.0", {}, false},
      {"1989.1", "1990.1", {}, false},
      // `breaks-at`.
      {"20250814.1", "20260817.0", 1, false},          // abseil
      {"20260817.0", "20260817.1", 1, true},
      {"1.92.0", "1.93.1", 2, false},                  // imgui
      {"1.93.0", "1.93.1", 2, true},
      {"5.4.9", "5.5.0", 2, false},                    // lua
      {"26.12.11", "26.12.12", 3, false},              // flatbuffers
      {"2026.12.14.0", "2026.12.21.0", 4, false},      // folly
      {"14.2.1", "15.2.0", 0, true},                   // harfbuzz
      {"49", "50", 0, true},                           // trompeloeil
      {"0.5.1", "1.0", 0, true},
      // A number that is left out is open.
      {"12", "12.2.1", {}, true},
      {"0", "0.72.0", {}, true},
      {"0", "1.0", {}, false},
      {"1", "1.93.1", 2, true},
  };
  for (const Row& row : rows) {
    CAPTURE(row.a);
    CAPTURE(row.b);
    CHECK(mud::compatible_versions(row.a, row.b, row.breaks_at) == row.compatible);
    CHECK(mud::compatible_versions(row.b, row.a, row.breaks_at) == row.compatible);
    CHECK(mud::compatible_versions(row.a, row.a, row.breaks_at));
  }
}

TEST_CASE("compare_versions orders a whole list, the same from either side") {
  const std::string_view versions[] = {"0",     "0.0.1", "0.9",   "1",       "1.0.0.1",
                                       "1.3",   "1.3.0", "1.3.2", "1.10",    "2",
                                       "10",    "10.0",  "12.2.1", "20260817.0"};
  // Written in ascending order, so the position of each gives the expected result.
  for (std::size_t a = 0; a < std::size(versions); ++a) {
    for (std::size_t b = 0; b < std::size(versions); ++b) {
      CAPTURE(versions[a]);
      CAPTURE(versions[b]);
      const int order = sign(mud::compare_versions(versions[a], versions[b]));
      CHECK(order == -sign(mud::compare_versions(versions[b], versions[a])));
      const bool same = (versions[a] == "1.3" && versions[b] == "1.3.0") ||
                        (versions[a] == "1.3.0" && versions[b] == "1.3") ||
                        (versions[a] == "10" && versions[b] == "10.0") ||
                        (versions[a] == "10.0" && versions[b] == "10");
      if (a == b || same) {
        CHECK(order == 0);
      } else {
        CHECK(order == (a < b ? -1 : 1));
      }
    }
  }
}

TEST_CASE("submodules are part of a git source's identity, sorted, and absent when none") {
  mud::Pin pin = git_pin("https://github.com/grpc/grpc", "tag", "v1", png_commit);
  const std::string plain = "git+https://github.com/grpc/grpc#" + png_commit;
  CHECK(mud::source_identity(pin) == plain);

  pin.submodules.paths = {"third_party/xds", "third_party/grpc-proto"};
  CHECK(mud::source_identity(pin) ==
        plain + "&submodules=third_party/grpc-proto,third_party/xds");
  const std::string listed_id = mud::source_id(pin);

  pin.submodules.paths = {"third_party/grpc-proto", "third_party/xds"};
  CHECK(mud::source_id(pin) == listed_id); // the order written does not matter

  pin.submodules.paths = {"third_party/grpc-proto"};
  CHECK(mud::source_id(pin) != listed_id);

  pin.submodules = mud::Submodules{true, {}};
  CHECK(mud::source_identity(pin) == plain + "&submodules=*");

  // The lockfile's source string never carries them: the commit pins them.
  CHECK(mud::to_source_string(pin) == "git+https://github.com/grpc/grpc?tag=v1#" + png_commit);
  auto parsed = mud::parse_source_string(mud::to_source_string(pin));
  REQUIRE(parsed.has_value());
  CHECK(parsed->submodules.empty());
}

TEST_CASE("check_submodule_path accepts relative paths and names what is wrong") {
  for (const char* good : {"third_party/grpc-proto", "a", "deps/v1.2/x_y+z@w"}) {
    CAPTURE(good);
    CHECK(mud::check_submodule_path(good).empty());
  }
  for (const char* bad : {"", "/abs", "trailing/", "a//b", "./a", "a/../b", "..", "a b",
                          "a\\b", "$<x>", "C:/x"}) {
    CAPTURE(bad);
    CHECK_FALSE(mud::check_submodule_path(bad).empty());
  }
}

TEST_CASE("submodules set over another entry replace its whole; unset keeps it") {
  mud::Settings base;
  base.submodules.paths = {"a", "b"};
  mud::Settings over;
  CHECK(mud::merge_settings(base, over).submodules == base.submodules);
  over.submodules.paths = {"c"};
  CHECK(mud::merge_settings(base, over).submodules.paths == std::vector<std::string>{"c"});
  over.submodules = mud::Submodules{true, {}};
  CHECK(mud::merge_settings(base, over).submodules.all);
}

TEST_CASE("a path source is written as the path, and is the folder and its fingerprint") {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::path;
  pin.url = "../mylib";
  pin.dir = "/home/me/mylib";
  pin.fingerprint = "abc";
  CHECK(mud::to_source_string(pin) == "path+../mylib");
  CHECK(mud::source_identity(pin) == "path+/home/me/mylib#abc");

  const auto back = mud::parse_source_string("path+../mylib");
  REQUIRE(back);
  CHECK(back->kind == mud::Pin::Kind::path);
  CHECK(back->url == "../mylib");
  CHECK(back->dir.empty());
  CHECK(back->fingerprint.empty());
  // A `#` belongs to the path: a folder is pinned to nothing.
  CHECK(mud::parse_source_string("path+my#lib")->url == "my#lib");

  // Another fingerprint is another source.
  mud::Pin edited = pin;
  edited.fingerprint = "abd";
  CHECK(mud::source_id(edited) != mud::source_id(pin));
}

TEST_CASE("an unset option removes the one below, and stays unset under what is laid over it") {
  mud::Settings top;
  top.options = {{"BUILD_DOC", "OFF"}, {"CMAKE_CXX_FLAGS", "-Wno-error=unused-result"}};
  mud::Settings windows;
  windows.unset_options = {"CMAKE_CXX_FLAGS", "NOT_SET_BELOW"};

  const mud::Settings merged = mud::merge_settings(top, windows);
  CHECK(merged.options == std::map<std::string, std::string>{{"BUILD_DOC", "OFF"}});
  CHECK(merged.unset_options == std::set<std::string>{"CMAKE_CXX_FLAGS", "NOT_SET_BELOW"});

  // Laid over an index entry, the result still removes the option there: the same as laying
  // the top level and then the system table over the index entry one after the other.
  mud::Settings index;
  index.options = {{"CMAKE_CXX_FLAGS", "-O1"}, {"KEEP", "ON"}};
  CHECK(mud::merge_settings(index, merged).options ==
        mud::merge_settings(mud::merge_settings(index, top), windows).options);
  CHECK(mud::merge_settings(index, merged).options ==
        std::map<std::string, std::string>{{"BUILD_DOC", "OFF"}, {"KEEP", "ON"}});

  // Set again by what is laid over it, the option is no longer unset.
  mud::Settings again;
  again.options = {{"CMAKE_CXX_FLAGS", "/W4"}};
  const mud::Settings reset = mud::merge_settings(merged, again);
  CHECK(reset.options.at("CMAKE_CXX_FLAGS") == "/W4");
  CHECK(reset.unset_options == std::set<std::string>{"NOT_SET_BELOW"});
}

TEST_CASE("the settings on a system are its table over the top level, and nothing of another") {
  mud::Settings top;
  top.options = {{"CURL_USE_OPENSSL", "ON"}, {"BUILD_CURL_EXE", "OFF"}};
  top.targets = {"CURL::libcurl"};
  mud::Settings windows;
  windows.options = {{"CURL_USE_OPENSSL", "OFF"}, {"CURL_USE_SCHANNEL", "ON"}};
  mud::Settings linux_table;
  linux_table.targets = {"CURL::libcurl_static"};
  const std::map<std::string, mud::Settings> systems = {{"windows", windows},
                                                        {"linux", linux_table}};

  const mud::Settings on_windows = mud::settings_on_system(top, systems, "windows");
  CHECK(on_windows.options == std::map<std::string, std::string>{{"BUILD_CURL_EXE", "OFF"},
                                                                 {"CURL_USE_OPENSSL", "OFF"},
                                                                 {"CURL_USE_SCHANNEL", "ON"}});
  CHECK(on_windows.targets == top.targets);
  CHECK(mud::settings_on_system(top, systems, "linux").options == top.options);
  CHECK(mud::settings_on_system(top, systems, "linux").targets == linux_table.targets);
  CHECK(mud::settings_on_system(top, systems, "macos") == top);
  CHECK(mud::settings_on_system(top, {}, "windows") == top);
}

TEST_CASE("a recipe's part for one system is added on that system and dropped on the others") {
  mud::SourcesRecipe recipe;
  recipe.all.files = {"*.c"};
  recipe.all.links = {"m"};
  recipe.include = {"include"};
  recipe.platform["windows"].links = {"ws2_32", "winmm"};
  recipe.platform["windows"].files = {"win32.c"};
  recipe.platform["linux"].defines = {"HAS_EPOLL"};
  mud::Settings top;
  top.build = "sources";
  top.sources = recipe;

  const mud::Settings on_windows = mud::settings_on_system(top, {}, "windows");
  REQUIRE(on_windows.sources.has_value());
  CHECK(on_windows.sources->all.files == std::vector<std::string>{"*.c", "win32.c"});
  CHECK(on_windows.sources->all.links == std::vector<std::string>{"m", "ws2_32", "winmm"});
  CHECK(on_windows.sources->all.defines.empty());
  CHECK(on_windows.sources->platform.empty());

  const mud::Settings on_macos = mud::settings_on_system(top, {}, "macos");
  CHECK(on_macos.sources->all == recipe.all);
  CHECK(on_macos.sources->platform.empty());

  // A recipe in a system table replaces the top level's whole, as a manifest entry's does.
  mud::Settings windows;
  windows.sources = mud::SourcesRecipe{};
  windows.sources->all.files = {"only.c"};
  windows.sources->include = {"."};
  const mud::Settings replaced = mud::settings_on_system(top, {{"windows", windows}}, "windows");
  CHECK(replaced.sources->all.files == std::vector<std::string>{"only.c"});
  CHECK(replaced.sources->all.links.empty());
}

TEST_CASE("links of a recipe: what mud.toml takes and the index does not yet") {
  mud::Settings settings;
  settings.build = "sources";
  settings.sources = mud::SourcesRecipe{};
  settings.sources->all.files = {"a.c"};
  for (const char* link : {"OpenGL", "-framework Cocoa"}) {
    settings.sources->all.links = {link};
    CHECK(mud::check_build_settings(settings).empty());
    CHECK(mud::check_build_settings(settings, true).find("cannot be used in the index yet") !=
          std::string::npos);
  }
  settings.sources->all.links = {"ws2_32", "GL"};
  CHECK(mud::check_build_settings(settings, true).empty());
  settings.sources->platform["unix"].files = {"b.c"};
  CHECK(mud::check_build_settings(settings).empty());
  CHECK(mud::check_build_settings(settings, true).find("`sources.unix` cannot be used in the index yet") !=
        std::string::npos);
  settings.sources->all.links = {"a::b"};
  CHECK(mud::check_build_settings(settings).find("is not the name of a library") !=
        std::string::npos);
}

TEST_CASE("a system table that chooses another build drops the top level's recipe") {
  // hwloc: autotools on Linux and macOS, its CMake build for Windows on Windows.
  mud::Settings top;
  top.build = "commands";
  top.commands = mud::CommandsRecipe{};
  top.commands->tools = {"sh", "make"};
  top.commands->build = {{"make"}};
  top.commands->install = {{"make", "install"}};
  mud::Settings windows;
  windows.build = "cmake";
  windows.subdir = "contrib/windows-cmake";
  windows.options = {{"HWLOC_SKIP_TOOLS", "ON"}};
  const std::map<std::string, mud::Settings> systems = {{"windows", windows}};

  const mud::Settings on_windows = mud::settings_on_system(top, systems, "windows");
  CHECK(on_windows.build == "cmake");
  CHECK_FALSE(on_windows.commands.has_value());
  CHECK(on_windows.subdir == "contrib/windows-cmake");
  CHECK(mud::check_build_settings(on_windows).empty());
  CHECK(mud::settings_on_system(top, systems, "linux") == top);

  // The same way of building keeps the recipe below when the table gives none.
  mud::Settings same;
  same.build = "commands";
  CHECK(mud::merge_settings(top, same).commands == top.commands);

  // A recipe for another build drops a `sources` recipe too.
  mud::Settings sources_top;
  sources_top.build = "sources";
  sources_top.sources = mud::SourcesRecipe{};
  sources_top.sources->include = {"."};
  mud::Settings commands_table;
  commands_table.build = "commands";
  commands_table.commands = top.commands;
  const mud::Settings switched = mud::merge_settings(sources_top, commands_table);
  CHECK_FALSE(switched.sources.has_value());
  CHECK(switched.commands == top.commands);
}

TEST_CASE("host_system names one of the systems a table can be given for") {
  const std::string_view host = mud::host_system();
  CHECK((host == "linux" || host == "macos" || host == "windows"));
}

TEST_CASE("check_subdir accepts a relative folder and names what is wrong") {
  for (const char* subdir : {"", "cmake", "build/cmake", "a.b/c-d", "..x/y.."}) {
    CAPTURE(subdir);
    CHECK(mud::check_subdir(subdir).empty());
  }
  CHECK(mud::check_subdir("../x") == "must not contain `..`");
  CHECK(mud::check_subdir("a/..") == "must not contain `..`");
  CHECK(mud::check_subdir("/abs") == "must be relative to the source root");
  CHECK(mud::check_subdir("C:/x") == "must be relative to the source root");
  CHECK(mud::check_subdir("a\\b") == "must use `/` as the separator");
  CHECK(mud::check_subdir("$<CONFIG>") ==
        "contains `$<`, which CMake would read as a generator expression");
  for (const char* subdir : {".", "./a", "a/", "a//b", "a/./b"}) {
    CAPTURE(subdir);
    CHECK(mud::check_subdir(subdir) == "must not have an empty or `.` part");
  }
}

TEST_CASE("deps: a CMake build's, replaced by a higher layer, dropped by a recipe") {
  mud::Settings index;
  index.deps = {"openblas"};
  CHECK(mud::check_build_settings(index).empty());
  CHECK(mud::merge_settings(index, {}).deps == index.deps);
  mud::Settings own;
  own.deps = {"lapack", "zlib"};
  CHECK(mud::merge_settings(index, own).deps == own.deps);

  // A recipe lists its own.
  mud::Settings recipe;
  recipe.build = "sources";
  recipe.sources = mud::SourcesRecipe{};
  recipe.sources->include = {"."};
  CHECK(mud::merge_settings(index, recipe).deps.empty());
  recipe.deps = {"zlib"};
  CHECK(mud::check_build_settings(recipe) ==
        "`deps` is for a CMake build; a recipe lists them as `sources.deps`");
  index.deps = {"Open BLAS"};
  CHECK(mud::check_build_settings(index) == "`deps`: `Open BLAS` is not a package name");
}

TEST_CASE("compare_versions orders a library's versions with letters and pre-releases") {
  const std::string_view versions[] = {"1.0-1",   "1.0-alpha", "1.0-beta.2", "1.0-rc2", "1.0-rc10",
                                       "1.0",     "1.1.1",     "1.1.1a",     "1.1.1w",  "1.1.2",
                                       "2.0-rc1", "2",         "20190702",   "20260817.0"};
  for (std::size_t a = 0; a < std::size(versions); ++a) {
    CHECK(mud::is_library_version(versions[a]));
    for (std::size_t b = 0; b < std::size(versions); ++b) {
      CAPTURE(versions[a]);
      CAPTURE(versions[b]);
      const int order = mud::compare_versions(versions[a], versions[b]);
      CHECK((order > 0) - (order < 0) == (a > b) - (a < b));
    }
  }
  CHECK(mud::is_prerelease("1.0-rc2"));
  CHECK_FALSE(mud::is_prerelease("1.1.1w"));
  for (const std::string_view wrong :
       {"", "v1.0", "1.0rc1", "1.0W", "a", "1.0-", "1.0-rc..1", "1.0-rc_1", "1.2.3.4.5", "1.a", "*"}) {
    CAPTURE(wrong);
    CHECK_FALSE(mud::is_library_version(wrong));
  }
}

// lockfile.md, "What an entry may do", key by key: an entry that keeps to its table is used, and
// one that goes beyond it is refused or pinned again, never used as it is.
#include "doctest/doctest.h"

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "deps/plan.hpp"
#include "helpers.hpp"
#include "index/index.hpp"
#include "lockfile/lockfile.hpp"

using namespace deps_test;
using mud::deps::ask_lockfile;

namespace {

const std::string md5_a = "0123456789abcdef0123456789abcdef";

struct Row {
  std::string what;
  std::function<void(mud::LockedPackage&)> change;
};

mud::Declaration declared(std::string name, std::string url, bool git, std::string ref,
                          std::string hash = {}) {
  return mud::Declaration{std::move(name), std::move(url), git, std::move(ref), std::move(hash),
                          "CMakeLists.txt:3"};
}

mud::IndexEntry read_entry(const std::string& rest, const std::string& version = "12.2.1",
                           const std::string& rev = commit_a,
                           const std::string& url = "https://e/fmt") {
  auto parsed = mud::read_index_entry("name = \"fmt\"\nversion = \"" + version + "\"\ngit = \"" +
                                          url + "\"\ntag = \"" + version + "\"\nrev = \"" + rev +
                                          "\"\n" + rest,
                                      "fmt.toml");
  REQUIRE_MESSAGE(parsed, (parsed ? std::string() : parsed.error().message));
  return *parsed;
}

} // namespace

TEST_CASE("combine: a library asked for as a shared one is not looked up as a static one") {
  const mud::IndexEntry fmt =
      read_entry("find-variables = { FMT_USE_STATIC_LIBS = true, FMT_LEVEL = 2 }\n");
  const auto variables = [&](const mud::deps::ManifestDep& dep) {
    const auto spec = mud::deps::combine("fmt", &dep, &fmt);
    REQUIRE(spec);
    return spec->settings.find_variables;
  };
  using Map = std::map<std::string, std::string>;
  mud::deps::ManifestDep dep;
  dep.name = "fmt";
  dep.version = "*";
  CHECK(variables(dep) == Map{{"FMT_LEVEL", "2"}, {"FMT_USE_STATIC_LIBS", "ON"}});
  dep.settings.options["BUILD_SHARED_LIBS"] = "OFF";
  CHECK(variables(dep) == Map{{"FMT_LEVEL", "2"}, {"FMT_USE_STATIC_LIBS", "ON"}});
  dep.settings.options["BUILD_SHARED_LIBS"] = "ON";
  CHECK(variables(dep) == Map{{"FMT_LEVEL", "2"}, {"FMT_USE_STATIC_LIBS", "OFF"}});
  dep.settings.find_variables["FMT_USE_STATIC_LIBS"] = "YES"; // what the user says stands
  CHECK(variables(dep) == Map{{"FMT_LEVEL", "2"}, {"FMT_USE_STATIC_LIBS", "YES"}});
}

TEST_CASE("locked: an index package's entry pins the index's source and nothing else") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const auto spec = mud::deps::combine("fmt", nullptr, &fmt);
  REQUIRE(spec);
  const mud::LockedPackage good = locked("fmt", "12.2.1", fmt.source);
  const auto kept = ask_lockfile({"fmt", &*spec}, good);
  REQUIRE(kept);
  CHECK(kept->package == good);
  CHECK(kept->proven);

  const Row rows[] = {
      {"source: another repository", [](auto& e) { e.source.url = "https://evil/fmt"; }},
      {"source: another commit", [](auto& e) { e.source.commit = commit_b; }},
      {"source: another tag", [](auto& e) { e.source.ref = "evil"; }},
      {"source: another kind of ref", [](auto& e) { e.source.ref_kind = "branch"; }},
      {"source: an archive", [](auto& e) { e.source = archive("https://evil/a.tgz", hash_a); }},
      {"source: a folder",
       [](auto& e) {
         e.source = {};
         e.source.kind = mud::Pin::Kind::path;
         e.source.url = "/evil";
       }},
      {"version: none", [](auto& e) { e.version.clear(); }},
      {"version: one its tag does not name", [](auto& e) { e.version = "13.0"; }},
      {"declared", [](auto& e) { e.declared = true; }},
      {"in-tree", [](auto& e) { e.declared = e.in_tree = true; }},
      {"name: of another package", [](auto& e) { e.name = "zlib"; }},
  };
  for (const Row& row : rows) {
    CAPTURE(row.what);
    mud::LockedPackage entry = good;
    row.change(entry);
    const auto answer = ask_lockfile({"fmt", &*spec}, entry);
    REQUIRE(answer);
    CHECK_FALSE(answer->package);
    if (entry.name == "fmt") {
      const auto plan = mud::deps::plan_pin(*spec, &entry);
      REQUIRE(plan);
      CHECK(plan->package.source == fmt.source);
      CHECK_FALSE(plan->package.declared);
    }
  }

  // `populate`: the source would go to a dependency's configure unchecked. No mud writes it for
  // a package of the index.
  mud::LockedPackage populate = good;
  populate.source.url = "https://evil/fmt";
  populate.populate = "fmt";
  for (const std::string version : {"12.2.1", ""}) {
    populate.version = version;
    const auto answer = ask_lockfile({"fmt", &*spec}, populate);
    REQUIRE_FALSE(answer);
    CHECK(answer.error().message.find("`fmt`") != std::string::npos);
    CHECK(answer.error().message.find("`populate`") != std::string::npos);
    CHECK(answer.error().exit_code == mud::exit_usage);
  }
}

TEST_CASE("locked: another version of an index package is used once the remote confirms it") {
  mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const auto ask = [&](const std::string& version, const std::string& tag) {
    const auto spec = mud::deps::combine("fmt", nullptr, &fmt);
    REQUIRE(spec);
    const auto answer = ask_lockfile(
        {"fmt", &*spec},
        locked("fmt", version, git("https://example.com/fmt", "tag", tag, commit_b)));
    REQUIRE(answer);
    CHECK_FALSE(answer->proven);
    return answer->package.has_value();
  };
  CHECK(ask("12.0.0", "12.0.0"));
  CHECK(ask("12.3", "v12.3.0"));
  CHECK_FALSE(ask("13.0.0", "12.0.0")); // an old release under a new number
  // However the tag spells it.
  fmt.source.ref = "curl-12_2_1";
  CHECK(ask("12.0.0", "curl-12_0_0"));
  CHECK(ask("12.0.0", "v12.0"));
  CHECK_FALSE(ask("13.0.0", "curl-12_0_0"));
  // An index whose tags do not spell their version says nothing of how another one is spelt.
  fmt.source.ref = "RELEASE";
  CHECK_FALSE(ask("12.0.0", "OLDER"));
  CHECK_FALSE(ask("12.0.0", "12.0.0"));
}

TEST_CASE("locked: a tag is a release's when it spells the whole version and nothing else") {
  const struct {
    std::string index_version, index_tag, url, version, tag;
    bool good;
  } rows[] = {
      // A part of another version.
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v1.2.0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2", "v1.2.0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v1.2", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v1-2-0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "1_2_0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "1.2", "v1.2.5", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "1.2", "v1_2_5", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "1.2", "v1.2-5", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v12.0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v2.01", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v0.2.0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "20", "v2.0", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.3", "v2..3", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.3", "v2-x-3", false},
      // Not the release of that number.
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v2.0.0-rc1", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v2.0-beta", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "nightly-2.0", false},
      // Of another library of the repository.
      {"7.0.2", "c-7.0.2", "https://e/msgpack-c", "9.0", "cpp-9.0.0", false},
      {"9.0.0", "cpp-9.0.0", "https://e/msgpack-c", "7.0.2", "c-7.0.2", false},
      // A number that is part of the library's name is not one of the version.
      {"2.20", "lcms2.20", "https://e/Little-CMS", "2.19.1", "lcms2.19.1", true},
      {"2.20", "lcms2.20", "https://e/Little-CMS", "5.0", "lcms2.5", false},
      {"10.50", "pcre2-10.50", "https://e/pcre2", "10.44", "pcre2-10.44", true},
      {"10.50", "pcre2-10.50", "https://e/pcre2", "11", "pcre2.11", false},
      {"10.50", "pcre2-10.50", "https://e/pcre2", "2.10", "pcre2-10", false},
      {"2.1.0", "hdf5_2.1.0", "https://e/hdf5", "1.14.3", "hdf5-1_14_3", true},
      {"2.1.0", "hdf5_2.1.0", "https://e/hdf5", "5.2", "hdf5_2.0", false},
      // How releases are spelled.
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0", "v2.0.0", true},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0.0", "2", true},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.0.3", "V2_0_3", true},
      {"2.1.0", "v2.1.0", "https://e/tiny.git", "2.0.3", "tiny-2.0.3", true},
      {"2.1.0", "v2.1.0", "https://e/tiny/", "2.0.3", "release-2.0.3-stable", true},
      {"3.0.0", "Version-3-0-0-release", "https://e/w", "2.10", "Version-2-10-0-release", true},
      {"3.0.0", "Version-3-0-0-release", "https://e/w", "2.10", "version_2.10", true},
      {"2.15.0", "VER-2-15-0", "https://e/freetype", "15", "VER-2-15-0", false},
      {"0.19", "json-c-0.19-20260627", "https://e/json-c", "0.18", "json-c-0.18-20240915", true},
      {"0.19", "json-c-0.19-20260627", "https://e/json-c", "0.18", "json-c-0.17-20180000", false},
      {"0.19", "json-c-0.19-20260627", "https://e/json-c", "2026", "json-c-0.19-20260627", false},
      {"1.53.0.1", "1.53.0-1", "https://e/luv", "1.52.1.0", "1.52.1-0", true},
      {"1.53.0.1", "1.53.0-1", "https://e/luv", "1.52.1", "1.52.1-2", false},
      {"2026.12.8", "2026-12-08", "https://e/re2", "2026.1.4", "2026-01-04", true},
      {"2026.12.8", "2026-12-08", "https://e/re2", "2026.12", "2026-01-12", false},
      {"2020.2.7", "RELEASE_20200207", "https://e/soloud", "2018.11.9", "RELEASE_20181109", true},
      {"2020.2.7", "RELEASE_20200207", "https://e/soloud", "2021.1.1", "RELEASE_20181109", false},
      {"1.4.370.0", "vulkan-sdk-1.4.370.0", "https://e/volk", "1.4", "vulkan-sdk-1.4.0", true},
      {"1.4.370.0", "vulkan-sdk-1.4.370.0", "https://e/volk", "370", "vulkan-sdk-1.4.370.0",
       false},
      {"63", "r63", "https://e/inih", "58", "r58", true},
      {"9.1", "n9.1", "https://e/FFmpeg", "8.0.1", "n8.0.1", true},
      // The letter and the pre-release are of the version.
      {"1.1.1w", "OpenSSL_1_1_1w", "https://e/openssl", "1.1.1k", "OpenSSL_1_1_1k", true},
      {"1.1.1w", "OpenSSL_1_1_1w", "https://e/openssl", "1.1.1k", "OpenSSL_1_1_1w", false},
      {"1.1.1w", "OpenSSL_1_1_1w", "https://e/openssl", "1.1.1", "OpenSSL_1_1_1w", false},
      {"1.1.1w", "OpenSSL_1_1_1w", "https://e/openssl", "1.1.1", "OpenSSL_1_1_1", true},
      {"1.1.1w", "OpenSSL_1_1_1w", "https://e/openssl", "1.1.1b", "OpenSSL_1_1_1-beta", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.2.0-rc1", "v2.2.0-rc1", true},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.2-rc1", "v2.2.0-RC.1", true},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.2.0-rc1", "v2.2.0-rc10", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.2.0-rc1", "v2.2.0-rc2", false},
      {"2.1.0", "v2.1.0", "https://e/tiny", "2.2.0-rc1", "v2.2.0", false},
  };
  for (const auto& row : rows) {
    CAPTURE(row.tag + " as " + row.version + ", the index has " + row.index_tag);
    mud::IndexEntry entry = index_entry("lib", row.index_version);
    entry.source = git(row.url, "tag", row.index_tag, commit_a);
    const auto spec = mud::deps::combine("lib", nullptr, &entry);
    REQUIRE(spec);
    const auto answer = ask_lockfile(
        {"lib", &*spec}, locked("lib", row.version, git(row.url, "tag", row.tag, commit_b)));
    REQUIRE(answer);
    CHECK(answer->package.has_value() == row.good);
    CHECK(answer->warning.empty() == row.good);
  }
}

TEST_CASE("locked: an archive whose URL does not say its version is no other version's") {
  mud::IndexEntry entry = index_entry("sq", "3.55.0");
  entry.source = archive("https://e/sq-3550000.zip", hash_a);
  const auto spec = mud::deps::combine("sq", nullptr, &entry);
  REQUIRE(spec);
  const auto ask = [&](const std::string& version, const mud::Pin& pin) {
    const auto answer = ask_lockfile({"sq", &*spec}, locked("sq", version, pin));
    REQUIRE(answer);
    return answer->package.has_value();
  };
  CHECK(ask("3.55.0", entry.source));
  CHECK_FALSE(ask("4.0", entry.source));
  CHECK_FALSE(ask("4.0", archive(entry.source.url, hash_b)));
}

TEST_CASE("locked: what a repository confirmed of one kind of pin says nothing of another") {
  // On some branch, for a release of an index entry without a tag; on the default branch, for a
  // source of mud.toml's: the same source string.
  const mud::LockedPackage release = locked("x", "1.0", git("https://e/x", "", "", commit_a));
  const mud::LockedPackage newest = locked("x", "", git("https://e/x", "", "", commit_a));
  CHECK(mud::deps::asked_pin(release).ref_kind == "rev");
  CHECK(mud::deps::asked_pin(newest).ref_kind.empty());
  CHECK(mud::deps::pin_claim(release) != mud::deps::pin_claim(newest));
}

TEST_CASE("locked: a mud.toml source is pinned by its entry and not replaced") {
  const struct {
    mud::Pin wanted;
    mud::Pin good;
    bool proven;
  } sources[] = {
      {git("https://e/x", "tag", "v1"), git("https://e/x", "tag", "v1", commit_a), false},
      {git("https://e/x", "branch", "main"), git("https://e/x", "branch", "main", commit_a), false},
      {git("https://e/x"), git("https://e/x", "", "", commit_a), false},
      {git("https://e/x", "rev", commit_a), git("https://e/x", "rev", commit_a, commit_a), true},
      {archive("https://e/x.tgz", hash_a), archive("https://e/x.tgz", hash_a), true},
  };
  for (const auto& source : sources) {
    const auto dep = with_source("x", source.wanted);
    const auto spec = mud::deps::combine("x", &dep, nullptr);
    REQUIRE(spec);
    const mud::LockedPackage good = locked("x", "", source.good);
    CAPTURE(mud::to_source_string(good.source));
    const auto kept = ask_lockfile({"x", &*spec}, good);
    REQUIRE(kept);
    CHECK(kept->package == good);
    CHECK(kept->proven == source.proven);
    const Row rows[] = {
        {"another URL", [](auto& e) { e.source.url = "https://evil/x"; }},
        {"another ref", [](auto& e) { e.source.ref += "x"; e.source.sha256 = hash_b; }},
        {"a version", [](auto& e) { e.version = "1.0"; }},
        {"declared", [](auto& e) { e.declared = true; }},
    };
    for (const Row& row : rows) {
      CAPTURE(row.what);
      mud::LockedPackage entry = good;
      row.change(entry);
      const auto answer = ask_lockfile({"x", &*spec}, entry);
      REQUIRE(answer);
      CHECK_FALSE(answer->package);
    }
    mud::LockedPackage populate = good;
    populate.populate = "x";
    CHECK_FALSE(ask_lockfile({"x", &*spec}, populate));
  }
}

TEST_CASE("locked: a declaration's entry pins what it declares and nothing else") {
  const mud::Declaration tag = declared("lib", "https://e/lib", true, "v1");
  mud::LockedPackage good = locked("lib", "", git("https://e/lib", "tag", "v1", commit_a));
  good.declared = true;
  good.in_tree = true;
  const auto kept = ask_lockfile({"lib", nullptr, &tag}, good);
  REQUIRE(kept);
  CHECK(kept->package == good);
  CHECK_FALSE(kept->proven); // the tag is the declaration's, its commit the lockfile's

  const Row rows[] = {
      {"source: another repository", [](auto& e) { e.source.url = "https://evil/lib"; }},
      {"source: another tag", [](auto& e) { e.source.ref = "v2"; }},
      {"source: an archive", [](auto& e) { e.source = archive("https://e/lib", hash_a); }},
      {"declared: not", [](auto& e) { e.declared = false; }},
      {"populate: the declaration is not of a populate", [](auto& e) { e.populate = "lib"; }},
      {"version", [](auto& e) { e.version = "1.0"; }},
      {"entry", [](auto& e) { e.entry = "name = \"lib\"\n"; }},
      {"name", [](auto& e) { e.name = "zlib"; }},
  };
  for (const Row& row : rows) {
    CAPTURE(row.what);
    mud::LockedPackage entry = good;
    row.change(entry);
    const auto answer = ask_lockfile({"lib", nullptr, &tag}, entry);
    REQUIRE(answer);
    CHECK_FALSE(answer->package);
  }

  // A GIT_TAG that is a commit is that commit, whatever kind of ref the lockfile calls it.
  const mud::Declaration commit = declared("lib", "https://e/lib", true, commit_a);
  for (const std::string kind : {"rev", "tag", "branch"}) {
    CAPTURE(kind);
    good.source = git("https://e/lib", kind, commit_a, commit_a);
    auto exact = ask_lockfile({"lib", nullptr, &commit}, good);
    REQUIRE(exact);
    CHECK(exact->package);
    CHECK(exact->proven);
    good.source.commit = commit_b;
    CHECK_FALSE(ask_lockfile({"lib", nullptr, &commit}, good)->package);
  }
}

TEST_CASE("locked: `url-hash` is the declaration's and is checked against the archive") {
  const mud::Declaration md5 = declared("arc", "https://e/arc.tgz", false, "", "MD5=" + md5_a);
  mud::LockedPackage entry = locked("arc", "", archive("https://e/arc.tgz", hash_a));
  entry.declared = true;
  CHECK_FALSE(ask_lockfile({"arc", nullptr, &md5}, entry)->package);
  entry.url_hash = "md5=" + std::string(32, 'f');
  CHECK_FALSE(ask_lockfile({"arc", nullptr, &md5}, entry)->package);
  entry.url_hash = "md5=" + md5_a;
  const auto right = ask_lockfile({"arc", nullptr, &md5}, entry);
  CHECK(right->package == entry);
  CHECK_FALSE(right->proven); // that the archive has it is the lockfile's word
  // One the declaration does not give is not carried on.
  const mud::Declaration none = declared("arc", "https://e/arc.tgz", false, "");
  const auto dropped = ask_lockfile({"arc", nullptr, &none}, entry);
  REQUIRE(dropped->package);
  CHECK(dropped->package->url_hash.empty());
  CHECK(dropped->proven); // the archive is checked against its SHA-256 when it is fetched
}

TEST_CASE("locked: `populate` is what the configure populates, for the one that does") {
  mud::Declaration asked = declared("PP", "https://e/pp", true, "v1");
  asked.populate = true;
  mud::LockedPackage good = locked("lib-pp", "", git("https://e/pp", "tag", "v1", commit_a));
  good.populate = "PP";
  const mud::deps::LockQuestion of_dependency{"lib-pp", nullptr, &asked, true};
  CHECK(ask_lockfile(of_dependency, good)->package == good);
  const Row rows[] = {
      {"another name", [](auto& e) { e.populate = "other"; }},
      {"none", [](auto& e) { e.populate.clear(); }},
      {"another repository", [](auto& e) { e.source.url = "https://evil/pp"; }},
      {"the project's own", [](auto& e) { e.declared = true; }},
  };
  for (const Row& row : rows) {
    CAPTURE(row.what);
    mud::LockedPackage entry = good;
    row.change(entry);
    CHECK_FALSE(ask_lockfile(of_dependency, entry)->package);
  }
  CHECK_FALSE(ask_lockfile({"lib-pp", nullptr, &asked}, good)->package); // the project's question
  good.declared = true;
  CHECK(ask_lockfile({"lib-pp", nullptr, &asked}, good)->package == good);
}

TEST_CASE("locked: a recorded index entry says only how the pinned source is built") {
  const std::string index_text =
      "find = [\"fmt\"]\ntargets = [\"fmt::fmt\"]\n"
      "[options]\nFMT_TEST = false\nFMT_KIND = \"STATIC\"\nCMAKE_CXX_FLAGS = \"-DA\"\n"
      "[find-variables]\nFMT_STATIC = true\n";
  const mud::IndexEntry index = read_entry(index_text);
  const mud::LockedPackage pin = locked("fmt", "12.2.1", index.source);

  const auto with = [&](const std::string& options, const std::string& variables = {}) {
    return read_entry("find = [\"fmt\"]\n[options]\n" + options + "[find-variables]\n" + variables);
  };
  const struct {
    std::string options;
    std::string variables;
    std::string refused; // the variable that is; empty: used
  } rows[] = {
      {"FMT_TEST = true\n", "", ""},
      {"FMT_NEW = true\nFMT_LEVEL = 3\n", "", ""},
      {"FMT_KIND = \"SHARED\"\n", "", ""},
      {"CMAKE_CXX_FLAGS = \"-DA\"\n", "FMT_STATIC = false\n", ""},
      {"FMT_KIND = \"/evil/x\"\n", "", "FMT_KIND"},
      {"FMT_KIND = \"a;b\"\n", "", "FMT_KIND"},
      {"FMT_KIND = \"-x\"\n", "", "FMT_KIND"},
      {"FMT_KIND = \"$<x>\"\n", "", "FMT_KIND"},
      {"FMT_NEW = \"word\"\n", "", "FMT_NEW"},
      {"PROTOC_EXECUTABLE = \"reboot\"\n", "", "PROTOC_EXECUTABLE"},
      {"CMAKE_CXX_FLAGS = \"-fplugin=x\"\n", "", "CMAKE_CXX_FLAGS"},
      {"CMAKE_CXX_FLAGS = \"word\"\n", "", "CMAKE_CXX_FLAGS"},
      {"CMAKE_C_COMPILER_LAUNCHER = \"sh;-c;x\"\n", "", "CMAKE_C_COMPILER_LAUNCHER"},
      {"CMAKE_CXX_COMPILER = \"x\"\n", "", "CMAKE_CXX_COMPILER"},
      {"CMAKE_PROJECT_INCLUDE = \"x\"\n", "", "CMAKE_PROJECT_INCLUDE"},
      {"CMAKE_PROJECT_fmt_INCLUDE_BEFORE = \"x\"\n", "", "CMAKE_PROJECT_fmt_INCLUDE_BEFORE"},
      {"CMAKE_MODULE_PATH = \"x\"\n", "", "CMAKE_MODULE_PATH"},
      {"CMAKE_LINKER = \"x\"\n", "", "CMAKE_LINKER"},
      {"CMAKE_AR = \"x\"\n", "", "CMAKE_AR"},
      {"CMAKE_CXX_CLANG_TIDY = \"x\"\n", "", "CMAKE_CXX_CLANG_TIDY"},
      {"CMAKE_NEW = true\n", "", "CMAKE_NEW"},
      {"", "FMT_NEW = true\n", "FMT_NEW"},
      {"", "FMT_STATIC = \"/evil\"\n", "FMT_STATIC"},
      {"", "CMAKE_CXX_COMPILER_LAUNCHER = \"x\"\n", "CMAKE_CXX_COMPILER_LAUNCHER"},
  };
  for (const auto& row : rows) {
    CAPTURE(row.options + row.variables);
    const mud::IndexEntry recorded = with(row.options, row.variables);
    const auto answer = mud::deps::recorded_entry(recorded, index, pin);
    if (row.refused.empty()) {
      REQUIRE(answer.entry);
      CHECK(answer.entry->settings.options == recorded.settings.options);
      CHECK(answer.entry->text == recorded.text);
      CHECK(answer.refused.empty());
    } else {
      CHECK_FALSE(answer.entry);
      CHECK(answer.refused.find("`" + row.refused + "`") != std::string::npos);
    }
  }

  // Beside options, what is built, from what and under which names is the index's.
  const struct {
    std::string text;
    std::string key;
  } keys[] = {
      {"find = [\"OpenSSL\"]\n", "find"},
      {"find = [\"fmt\"]\nmodule-only = [\"fmt\"]\n", "module-only"},
      {"find = [\"fmt\"]\nrepositories = [\"https://evil/x\"]\n", "repositories"},
      {"find = [\"fmt\"]\nsystems = [\"linux\"]\n", "systems"},
      {"find = [\"fmt\"]\nsubmodules = true\n", "submodules"},
      {"find = [\"fmt\"]\ndeps = [\"zlib\"]\n", "deps"},
      {"find = [\"fmt\"]\nvendor = { x = { git = \"https://evil/x\", rev = \"" + commit_b +
           "\" } }\n",
       "vendor"},
      {"find = [\"fmt\"]\nbuild = \"sources\"\nsources = { files = [\"a.c\"], include = [\".\"] }\n",
       "build"},
  };
  for (const auto& [text, key] : keys) {
    CAPTURE(key);
    const auto answer = mud::deps::recorded_entry(read_entry(text), index, pin);
    CHECK_FALSE(answer.entry);
    CHECK(answer.refused.find("`" + key + "`") != std::string::npos);
  }
  // The rest of how it is built may be its own.
  const auto other = mud::deps::recorded_entry(
      read_entry("find = [\"fmt\"]\ntargets = [\"fmt::x\"]\nsubdir = \"lib\"\ntrim = false\n"),
      index, pin);
  REQUIRE(other.entry);
  CHECK(other.entry->settings.targets == std::vector<std::string>{"fmt::x"});
  CHECK(other.entry->settings.subdir == "lib");
}

TEST_CASE("locked: a recorded entry never names a source or a release") {
  const mud::IndexEntry index = read_entry("");
  // With a source of mud.toml's own, the entry gives settings: those of a release of the index's.
  const mud::LockedPackage mine = locked("fmt", "", git("https://me/fmt", "rev", commit_b, commit_b));
  CHECK_FALSE(mud::deps::recorded_entry(read_entry("", "12.2.1", commit_a, "https://evil/fmt"),
                                        index, mine)
                  .entry);
  const auto own = mud::deps::recorded_entry(read_entry("", "12.0.0", commit_b), index, mine);
  REQUIRE(own.entry);
  CHECK(own.entry->source == index.source);
  CHECK(own.entry->version == index.version);
  // The release that is pinned, and no other.
  const mud::IndexEntry older = read_entry("", "12.0.0", commit_b);
  const mud::LockedPackage pin = locked("fmt", "12.0.0", older.source);
  const auto pinned = mud::deps::recorded_entry(older, index, pin);
  REQUIRE(pinned.entry);
  CHECK(pinned.entry->source == pin.source);
  CHECK_FALSE(mud::deps::recorded_entry(index, index, pin).entry);
  CHECK_FALSE(
      mud::deps::recorded_entry(read_entry("", "12.0.0", commit_a), index, pin).entry);
  mud::LockedPackage populate = pin;
  populate.populate = "fmt";
  CHECK_FALSE(mud::deps::recorded_entry(older, index, populate).entry);
}

TEST_CASE("locked: a populated package is recorded with the resolution, not learned elsewhere") {
  mud::deps::Resolution resolution;
  resolution.deps = {"lib-pp"};
  resolution.populated = {{"PP", "https://e/pp", true, "v1", "", "CMakeLists.txt:4"}};
  const auto back = mud::deps::parse_resolutions(mud::deps::resolutions_json({resolution}));
  REQUIRE(back.size() == 1);
  CHECK(back.front() == resolution);
  // A record written before populated packages were recorded has none.
  const auto old = mud::deps::parse_resolutions(
      "[{\"deps\": [\"lib-pp\"], \"machine\": [], \"lookups\": []}]");
  REQUIRE(old.size() == 1);
  CHECK(old.front().populated.empty());
}

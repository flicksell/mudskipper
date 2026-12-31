#include "doctest/doctest.h"

#include <cctype>
#include <cstddef>
#include <map>
#include <string_view>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "deps/plan.hpp"
#include "index/index.hpp"
#include "manifest/manifest.hpp"
#include "helpers.hpp"

using namespace deps_test;
using mud::deps::PinPlan;

namespace {

mud::Index index_of(std::vector<mud::IndexEntry> entries) {
  return mud::Index{std::move(entries)};
}

mud::deps::PackageSpec spec_of(const mud::deps::ManifestDep* dep, const mud::IndexEntry* entry,
                               const std::string& name) {
  auto spec = mud::deps::combine(name, dep, entry);
  REQUIRE(spec);
  return *spec;
}

// Whether the lockfile's entry answers a declaration of the project's CMake.
bool declaration_pinned(const mud::Declaration& declaration, const mud::LockedPackage& entry) {
  const auto answer = mud::deps::ask_lockfile({entry.name, nullptr, &declaration}, entry);
  return answer && answer->package == entry;
}

bool recorded_entry_usable(const mud::IndexEntry& recorded, const mud::IndexEntry& index,
                           const mud::LockedPackage& pin) {
  return mud::deps::recorded_entry(recorded, index, pin).entry.has_value();
}

mud::AddEntry add_request(std::string name) {
  mud::AddEntry request;
  request.name = std::move(name);
  return request;
}

} // namespace

// ---------------------------------------------------------------------------- combine

TEST_CASE("combine: an index entry in the manifest takes the index's source and version") {
  const mud::IndexEntry zlib = index_entry("zlib", "1.3.2", {"ZLIB"});
  const mud::deps::ManifestDep dep = from_index("zlib", "1.3");
  const auto spec = spec_of(&dep, &zlib, "zlib");
  CHECK(spec.from_index);
  CHECK(spec.source == zlib.source);
  CHECK(spec.index_version == "1.3.2");
  CHECK(spec.min_version == "1.3");
  CHECK(spec.settings.find == std::vector<std::string>{"ZLIB"});
}

TEST_CASE("combine: the manifest's settings are laid over the index's, key by key") {
  mud::IndexEntry curl = index_entry("curl", "8.20");
  curl.settings.options = {{"CURL_ENABLE_SSL", "OFF"}, {"BUILD_CURL_EXE", "OFF"}};
  mud::deps::ManifestDep dep = from_index("curl");
  dep.settings.options = {{"CURL_ENABLE_SSL", "ON"}};
  const auto spec = spec_of(&dep, &curl, "curl");
  CHECK(spec.settings.options.at("CURL_ENABLE_SSL") == "ON");
  CHECK(spec.settings.options.at("BUILD_CURL_EXE") == "OFF");
  CHECK(spec.min_version.empty()); // "*" is any version
}

TEST_CASE("combine: a manifest source replaces the index's and keeps the index's settings") {
  const mud::IndexEntry zlib = index_entry("zlib", "1.3.2", {"ZLIB"});
  const mud::deps::ManifestDep dep =
      with_source("zlib", git("https://github.com/me/zlib", "branch", "fix"));
  const auto spec = spec_of(&dep, &zlib, "zlib");
  CHECK_FALSE(spec.from_index);
  CHECK(spec.source.url == "https://github.com/me/zlib");
  CHECK(spec.index_version.empty());
  CHECK(spec.settings.find == std::vector<std::string>{"ZLIB"});
}

TEST_CASE("combine: a package only the loop reaches is the index entry unchanged") {
  const mud::IndexEntry png = index_entry("libpng", "1.6.59", {"PNG"});
  const auto spec = spec_of(nullptr, &png, "libpng");
  CHECK(spec.from_index);
  CHECK(spec.settings == png.settings);
  CHECK(spec.min_version.empty());
}

TEST_CASE("combine: a name with no source that the index lacks is a usage error") {
  const mud::deps::ManifestDep dep = from_index("nosuch");
  const auto spec = mud::deps::combine("nosuch", &dep, nullptr);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message == "`nosuch` is not in the index");
  CHECK(spec.error().help.find("git = ") != std::string::npos);
  CHECK(spec.error().exit_code == mud::exit_usage);
}

TEST_CASE("combine: asking for a higher version than the index has is a usage error") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const mud::deps::ManifestDep dep = from_index("fmt", "13");
  const auto spec = mud::deps::combine("fmt", &dep, &fmt);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message.find("`fmt`") != std::string::npos);
  CHECK(spec.error().message.find("13") != std::string::npos);
  CHECK(spec.error().message.find("12.2.1") != std::string::npos);
  CHECK(spec.error().exit_code == mud::exit_usage);
}

TEST_CASE("combine: a `module-only` from the index must name a `find` the manifest keeps") {
  mud::IndexEntry png = index_entry("libpng", "1.6.59", {"PNG", "libpng16"});
  png.settings.module_only = {"libpng16"};
  mud::deps::ManifestDep dep = from_index("libpng");
  dep.settings.find = {"PNG"}; // replaces the index's list
  const auto spec = mud::deps::combine("libpng", &dep, &png);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message.find("mud.toml") != std::string::npos);
  CHECK(spec.error().message.find("`libpng16`") != std::string::npos);
  CHECK(spec.error().exit_code == mud::exit_usage);

  mud::deps::ManifestDep sourced =
      with_source("libpng", git("https://github.com/me/libpng", "branch", "fix"));
  sourced.settings.find = {"PNG"};
  CHECK_FALSE(mud::deps::combine("libpng", &sourced, &png));

  dep.settings.find = {"PNG", "LIBPNG16"}; // compared without regard to case
  CHECK(mud::deps::combine("libpng", &dep, &png));
  png.settings.module_only = {"LibPNG"}; // the package's own name
  dep.settings.find = {"PNG"};
  CHECK(mud::deps::combine("libpng", &dep, &png));
}

TEST_CASE("combine: a `module-only` of a folder's entry must be one of its names") {
  mud::Pin folder;
  folder.kind = mud::Pin::Kind::path;
  folder.dir = "/work/mylib";
  mud::deps::ManifestDep dep = with_source("mylib", folder);
  dep.settings.module_only = {"Nope"};
  const auto spec = mud::deps::combine("mylib", &dep, nullptr);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message.find("names `Nope`, which is not `mylib`") != std::string::npos);
  CHECK(spec.error().exit_code == mud::exit_usage);

  dep.settings.module_only = {"MyLib"};
  CHECK(mud::deps::combine("mylib", &dep, nullptr));
  dep.settings.find = {"Nope"};
  dep.settings.module_only = {"Nope"};
  CHECK(mud::deps::combine("mylib", &dep, nullptr));
}

// ---------------------------------------------------------------------------- pinning

TEST_CASE("pin: an index entry is kept when the lockfile's version is not lower") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const mud::deps::ManifestDep dep = from_index("fmt", "12");
  const auto spec = spec_of(&dep, &fmt, "fmt");
  // Behind the index, from the same repository: its commit is not known without the network.
  const mud::LockedPackage old =
      locked("fmt", "12.0.0", git("https://example.com/fmt", "tag", "12.0.0", commit_b));
  const PinPlan plan = *mud::deps::plan_pin(spec, &old);
  CHECK(plan.action == PinPlan::Action::keep);
  CHECK(plan.package == old);
  CHECK(plan.warning.empty());
  // Ahead of the index (written by a newer mud), the same.
  const mud::LockedPackage ahead =
      locked("fmt", "12.3.0", git("https://example.com/fmt", "tag", "12.3.0", commit_b));
  CHECK(mud::deps::plan_pin(spec, &ahead)->action == PinPlan::Action::keep);
  // The index's own version is its exact pin.
  const mud::LockedPackage exact = locked("fmt", "12.2.1", fmt.source);
  CHECK(mud::deps::plan_pin(spec, &exact)->action == PinPlan::Action::keep);
}

TEST_CASE("pin: an index entry's lockfile entry from another source is pinned again") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const mud::deps::ManifestDep dep = from_index("fmt", "12");
  const auto spec = spec_of(&dep, &fmt, "fmt");
  const auto repinned = [&](const mud::LockedPackage& old) {
    const PinPlan plan = *mud::deps::plan_pin(spec, &old);
    CHECK(plan.action == PinPlan::Action::set);
    CHECK(plan.package == locked("fmt", "12.2.1", fmt.source));
    CHECK(plan.warning.find("`fmt`") != std::string::npos);
    CHECK(plan.warning.find(mud::to_source_string(old.source)) != std::string::npos);
    CHECK(plan.warning.find("https://example.com/fmt") != std::string::npos);
  };
  // Another repository, at any version: what a hostile mud.lock would hold.
  repinned(locked("fmt", "12.2.1", git("https://evil/fmt", "tag", "12.2.1", commit_a)));
  repinned(locked("fmt", "12.0.0", git("https://evil/fmt", "tag", "12.0.0", commit_b)));
  // The index's version with another commit or ref.
  repinned(locked("fmt", "12.2.1", git("https://example.com/fmt", "tag", "12.2.1", commit_b)));
  repinned(locked("fmt", "12.2.1", git("https://example.com/fmt", "branch", "main", commit_a)));
  // Another kind of ref, or a rev that is not its commit.
  repinned(locked("fmt", "12.0.0", git("https://example.com/fmt", "branch", "main", commit_b)));
  // An archive for a git package.
  repinned(locked("fmt", "12.2.1", archive("https://example.com/fmt.tgz", hash_a)));
}

TEST_CASE("pin: an index archive behind the index must come from the index's URL") {
  mud::IndexEntry zlib = index_entry("zlib", "1.3.2");
  zlib.source = archive("https://zlib.net/zlib-1.3.2.tar.gz", hash_a);
  const auto spec = spec_of(nullptr, &zlib, "zlib");
  const mud::LockedPackage behind =
      locked("zlib", "1.3.1", archive("https://zlib.net/zlib-1.3.1.tar.gz", hash_b));
  CHECK(mud::deps::plan_pin(spec, &behind)->action == PinPlan::Action::keep);
  const mud::LockedPackage elsewhere =
      locked("zlib", "1.3.1", archive("https://evil.example/zlib-1.3.1.tar.gz", hash_b));
  const PinPlan plan = *mud::deps::plan_pin(spec, &elsewhere);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.warning.find("https://evil.example/zlib-1.3.1.tar.gz") != std::string::npos);
  // The index's version with another hash.
  const mud::LockedPackage other_hash =
      locked("zlib", "1.3.2", archive("https://zlib.net/zlib-1.3.2.tar.gz", hash_b));
  CHECK(mud::deps::plan_pin(spec, &other_hash)->action == PinPlan::Action::set);
}

TEST_CASE("pin: an index entry is replaced when the lockfile's version is lower") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const mud::deps::ManifestDep dep = from_index("fmt", "12.1");
  const auto spec = spec_of(&dep, &fmt, "fmt");
  const mud::LockedPackage old = locked("fmt", "12.0.0", git("https://old/fmt", "", "", commit_b));
  const PinPlan plan = *mud::deps::plan_pin(spec, &old);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.package == locked("fmt", "12.2.1", fmt.source));
}

TEST_CASE("pin: an index entry replaces a lockfile entry without a version") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const auto spec = spec_of(nullptr, &fmt, "fmt");
  const mud::LockedPackage old = locked("fmt", "", git("https://me/fmt", "branch", "x", commit_b));
  CHECK(mud::deps::plan_pin(spec, &old)->action == PinPlan::Action::set);
}

TEST_CASE("pin: a package the loop needs keeps its lockfile entry and is pinned when absent") {
  const mud::IndexEntry zlib = index_entry("zlib", "1.3.2");
  const auto spec = spec_of(nullptr, &zlib, "zlib");
  const mud::LockedPackage old =
      locked("zlib", "1.3.1", git("https://example.com/zlib", "tag", "1.3.1", commit_b));
  CHECK(mud::deps::plan_pin(spec, &old)->action == PinPlan::Action::keep);
  const PinPlan fresh = *mud::deps::plan_pin(spec, nullptr);
  CHECK(fresh.action == PinPlan::Action::set);
  CHECK(fresh.package.version == "1.3.2");
  // The same rule as for a dependency: a lockfile cannot send it elsewhere.
  const mud::LockedPackage moved = locked("zlib", "1.3.1", archive("https://z/z.tgz", hash_a));
  CHECK(mud::deps::plan_pin(spec, &moved)->action == PinPlan::Action::set);
}

TEST_CASE("pin: a git entry is kept for the same URL and ref, else resolved again") {
  const mud::deps::ManifestDep dep =
      with_source("mylib", git("https://example.com/mylib.git", "tag", "v1.2"));
  const auto spec = spec_of(&dep, nullptr, "mylib");
  const mud::LockedPackage same =
      locked("mylib", "", git("https://example.com/mylib.git", "tag", "v1.2", commit_a));
  CHECK(mud::deps::plan_pin(spec, &same)->action == PinPlan::Action::keep);

  const mud::LockedPackage other_ref =
      locked("mylib", "", git("https://example.com/mylib.git", "tag", "v1.1", commit_a));
  const PinPlan plan = *mud::deps::plan_pin(spec, &other_ref);
  CHECK(plan.action == PinPlan::Action::resolve);
  CHECK(plan.package.source.ref == "v1.2");
  CHECK(plan.package.source.commit.empty());
  CHECK(plan.package.version.empty());

  const mud::LockedPackage other_url =
      locked("mylib", "", git("https://example.com/fork.git", "tag", "v1.2", commit_a));
  CHECK(mud::deps::plan_pin(spec, &other_url)->action == PinPlan::Action::resolve);
}

TEST_CASE("pin: a rev is pinned without asking the remote") {
  const mud::deps::ManifestDep dep =
      with_source("exact", git("https://example.com/exact.git", "rev", commit_b));
  const PinPlan plan = *mud::deps::plan_pin(spec_of(&dep, nullptr, "exact"), nullptr);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.package.source.commit == commit_b);
}

TEST_CASE("pin: a lockfile entry for a rev must have pinned that commit") {
  const mud::deps::ManifestDep dep =
      with_source("exact", git("https://example.com/exact.git", "rev", commit_b));
  const auto spec = spec_of(&dep, nullptr, "exact");
  const mud::LockedPackage same =
      locked("exact", "", git("https://example.com/exact.git", "rev", commit_b, commit_b));
  CHECK(mud::deps::plan_pin(spec, &same)->action == PinPlan::Action::keep);
  const mud::LockedPackage other =
      locked("exact", "", git("https://example.com/exact.git", "rev", commit_b, commit_a));
  const PinPlan plan = *mud::deps::plan_pin(spec, &other);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.package.source.commit == commit_b);
  CHECK(plan.warning.find(commit_a) != std::string::npos);
}

TEST_CASE("pin: a url entry is kept for the same URL and hash, else replaced") {
  const mud::deps::ManifestDep dep =
      with_source("arch", archive("https://example.com/arch-1.0.tar.gz", hash_a));
  const auto spec = spec_of(&dep, nullptr, "arch");
  const mud::LockedPackage same = locked("arch", "", dep.source.value());
  CHECK(mud::deps::plan_pin(spec, &same)->action == PinPlan::Action::keep);
  const mud::LockedPackage other =
      locked("arch", "", archive("https://example.com/arch-1.0.tar.gz", hash_b));
  const PinPlan plan = *mud::deps::plan_pin(spec, &other);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.package.source.sha256 == hash_a);
}

TEST_CASE("lockfile: a build never removes an entry it did not need") {
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("zlib", "1.3.2", archive("https://z/z.tgz", hash_a)));
  mud::deps::put_locked(lockfile, locked("winonly", "2.0", archive("https://w/w.tgz", hash_a)));
  // A build that needs fmt only.
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  const PinPlan plan = *mud::deps::plan_pin(spec_of(nullptr, &fmt, "fmt"),
                                           mud::deps::find_locked(lockfile, "fmt"));
  mud::deps::put_locked(lockfile, plan.package);
  REQUIRE(lockfile.packages.size() == 3);
  CHECK(lockfile.packages[0].name == "fmt");
  CHECK(lockfile.packages[1].name == "winonly");
  CHECK(lockfile.packages[2].name == "zlib");
}

TEST_CASE("lockfile: a changed manifest entry is resolved again and the others are kept") {
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("fmt", "12.2.1", fmt.source));
  mud::deps::put_locked(lockfile, locked("mylib", "", git("https://e/mylib", "tag", "v1",
                                                         commit_a)));
  const mud::deps::ManifestDep fmt_dep = from_index("fmt", "12");
  const mud::deps::ManifestDep mylib_dep = with_source("mylib", git("https://e/mylib", "tag", "v2"));
  CHECK(mud::deps::plan_pin(spec_of(&fmt_dep, &fmt, "fmt"),
                            mud::deps::find_locked(lockfile, "fmt"))
            ->action == PinPlan::Action::keep);
  CHECK(mud::deps::plan_pin(spec_of(&mylib_dep, nullptr, "mylib"),
                            mud::deps::find_locked(lockfile, "mylib"))
            ->action == PinPlan::Action::resolve);
}

TEST_CASE("lockfile: put replaces by name and erase reports what it removed") {
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("b", "1", archive("u", hash_a)));
  mud::deps::put_locked(lockfile, locked("a", "1", archive("u", hash_a)));
  mud::deps::put_locked(lockfile, locked("b", "2", archive("u", hash_a)));
  REQUIRE(lockfile.packages.size() == 2);
  CHECK(lockfile.packages[1].version == "2");
  CHECK(mud::deps::erase_locked(lockfile, "a"));
  CHECK_FALSE(mud::deps::erase_locked(lockfile, "a"));
}

TEST_CASE("pin: a path entry is kept for the same path, else replaced, never resolved") {
  mud::Pin folder;
  folder.kind = mud::Pin::Kind::path;
  folder.url = "../mylib";
  const mud::deps::ManifestDep dep = with_source("mylib", folder);
  const auto spec = spec_of(&dep, nullptr, "mylib");
  const mud::LockedPackage same = locked("mylib", "", folder);
  CHECK(mud::deps::plan_pin(spec, &same)->action == PinPlan::Action::keep);
  mud::Pin moved = folder;
  moved.url = "../libs/mylib";
  const mud::LockedPackage other = locked("mylib", "", moved);
  const PinPlan plan = *mud::deps::plan_pin(spec, &other);
  CHECK(plan.action == PinPlan::Action::set);
  CHECK(plan.package.source.url == "../mylib");
  // From a git source to a folder, as an override of a local checkout does.
  const mud::LockedPackage was_git = locked("mylib", "", git("u", "tag", "v1", commit_a));
  CHECK(mud::deps::plan_pin(spec, &was_git)->action == PinPlan::Action::set);
  CHECK(mud::deps::plan_pin(spec, nullptr)->action == PinPlan::Action::set);
  CHECK(mud::deps::label(plan.package) == "mylib (../mylib)");
}

TEST_CASE("add: a path is written relative to the project") {
  mud::AddEntry request = add_request("mylib");
  request.path = "/work/libs/mylib";
  auto dep = mud::deps::plan_add(request, "/work/app", {}, index_of({}), std::nullopt);
  REQUIRE(dep);
  REQUIRE(dep->source);
  CHECK(dep->source->kind == mud::Pin::Kind::path);
  CHECK(dep->source->url == "../libs/mylib");

  request.path = "/work/app/vendor/mylib";
  CHECK(mud::deps::plan_add(request, "/work/app", {}, index_of({}), std::nullopt)->source->url ==
        "vendor/mylib");

  request.git = "https://example.com/mylib.git";
  const auto both = mud::deps::plan_add(request, "/work/app", {}, index_of({}), std::nullopt);
  REQUIRE_FALSE(both);
  CHECK(both.error().exit_code == mud::exit_usage);
  CHECK(both.error().message == "only one of `--git`, `--url` and `--path` may be used");
}

TEST_CASE("label: version, else tag, else ten characters of the commit, else the name") {
  CHECK(mud::deps::label(locked("fmt", "12.2.1", git("u", "tag", "12.2.1", commit_a))) ==
        "fmt 12.2.1");
  CHECK(mud::deps::label(locked("mylib", "", git("u", "tag", "v1.2", commit_a))) == "mylib v1.2");
  CHECK(mud::deps::label(locked("other", "", git("u", "branch", "main", commit_b))) ==
        "other 4f1c2ab3d0");
  CHECK(mud::deps::label(locked("arch", "", archive("u", hash_a))) == "arch");
}

TEST_CASE("lock_changes: lists changed, added and dropped entries by name") {
  mud::Lockfile before;
  mud::deps::put_locked(before, locked("a", "1", archive("u", hash_a)));
  mud::deps::put_locked(before, locked("b", "1", archive("u", hash_a)));
  mud::deps::put_locked(before, locked("c", "1", archive("u", hash_a)));
  mud::Lockfile after = before;
  mud::deps::put_locked(after, locked("a", "2", archive("u", hash_b)));
  mud::deps::erase_locked(after, "b");
  mud::deps::put_locked(after, locked("d", "1", archive("u", hash_a)));
  const auto changes = mud::deps::lock_changes(before, after);
  REQUIRE(changes.size() == 3);
  CHECK(changes[0].name == "a");
  CHECK(changes[0].before == "a 1");
  CHECK(changes[0].after == "a 2");
  CHECK(changes[1].name == "b");
  CHECK(changes[1].after.empty());
  CHECK(changes[2].name == "d");
  CHECK(changes[2].before.empty());
}

// ---------------------------------------------------------------------------- add

TEST_CASE("add: an index package gets the index's version and no source") {
  const auto index = index_of({index_entry("fmt", "12.2.1")});
  mud::AddEntry request = add_request("fmt");
  request.dev = true;
  const auto dep = mud::deps::plan_add(request, "/work/app", {}, index, std::nullopt);
  REQUIRE(dep);
  CHECK(dep->version == "12.2.1");
  CHECK_FALSE(dep->source);
  CHECK(dep->dev);
}

TEST_CASE("add: a git source keeps the ref it was asked for") {
  mud::AddEntry request = add_request("mylib");
  request.git = "https://example.com/mylib.git";
  request.ref_kind = "tag";
  request.ref = "v1.2";
  const auto dep = mud::deps::plan_add(request, "/work/app", {}, index_of({}), std::nullopt);
  REQUIRE(dep);
  REQUIRE(dep->source);
  CHECK(*dep->source == git("https://example.com/mylib.git", "tag", "v1.2"));
}

TEST_CASE("add: usage errors change nothing and exit 2") {
  const auto index = index_of({index_entry("zlib", "1.3.2"), index_entry("libpng", "1.6.59",
                                                                          {"PNG"})});
  const std::vector<mud::deps::ManifestDep> manifest{from_index("zlib")};
  const auto error = [&](mud::AddEntry request,
                         std::optional<std::string> owner = std::nullopt) {
    const auto dep = mud::deps::plan_add(request, "/work/app", manifest, index, owner);
    REQUIRE_FALSE(dep);
    CHECK(dep.error().exit_code == mud::exit_usage);
    return dep.error();
  };

  CHECK(error(add_request("Bad Name")).message.find("not a valid dependency name") !=
        std::string::npos);

  mud::AddEntry both = add_request("x");
  both.git = "https://a";
  both.url = "https://b";
  CHECK(error(both).message == "only one of `--git`, `--url` and `--path` may be used");

  mud::AddEntry tag_alone = add_request("x");
  tag_alone.ref_kind = "tag";
  tag_alone.ref = "v1";
  CHECK(error(tag_alone).message == "`--tag` needs `--git`");

  mud::AddEntry hash_alone = add_request("x");
  hash_alone.sha256 = hash_a;
  CHECK(error(hash_alone).message == "`--sha256` needs `--url`");

  mud::AddEntry short_rev = add_request("x");
  short_rev.git = "https://a";
  short_rev.ref_kind = "rev";
  short_rev.ref = "4f1c2ab";
  CHECK(error(short_rev).message.find("40") != std::string::npos);

  const mud::Error twice = error(add_request("zlib"));
  CHECK(twice.message == "`zlib` is already in [dependencies]");
  CHECK(twice.help.find("mud.toml") != std::string::npos);

  mud::AddEntry stolen = add_request("myfmt");
  stolen.git = "https://github.com/fmtlib/fmt";
  const mud::Error owned = error(stolen, std::string("fmt"));
  CHECK(owned.message.find("`fmt`") != std::string::npos);
}

TEST_CASE("add: a library that is there as it is asked for stays, and any other request is an error") {
  mud::deps::ManifestDep tagged = from_index("mylib", "");
  tagged.source = git("https://example.com/mylib.git", "tag", "v1.2");
  mud::deps::ManifestDep folder = from_index("greet", "");
  folder.source.emplace();
  folder.source->kind = mud::Pin::Kind::path;
  folder.source->url = "../greet";
  const std::vector<mud::deps::ManifestDep> manifest{from_index("zlib", "1.3"), from_index("fmt", "11.2.0"),
                                                     from_index("catch2", "3.8.0", true), tagged, folder};
  mud::Lockfile lockfile;
  mud::LockedPackage pinned;
  pinned.name = "fmt";
  pinned.version = "12.2.1";
  lockfile.set(pinned);
  const auto there = [&](const mud::AddEntry& request) {
    return mud::deps::already_there(request, "/work/app", manifest, lockfile);
  };

  // The version is the pinned one, else the one mud.toml gives.
  CHECK(there(add_request("fmt")) == mud::Kept{"fmt", "fmt 12.2.1", "dependencies"});
  CHECK(there(add_request("fmt@12.2.1")));
  CHECK_FALSE(there(add_request("fmt@11.2.0")));
  CHECK(there(add_request("zlib")) == mud::Kept{"zlib", "zlib 1.3", "dependencies"});
  CHECK(there(add_request("zlib@1.3.0")));
  CHECK_FALSE(there(add_request("zlib@1.4")));
  CHECK_FALSE(there(add_request("zlib@")));
  CHECK(there(add_request("catch2")) == mud::Kept{"catch2", "catch2 3.8.0", "dev-dependencies"});
  CHECK_FALSE(there(add_request("libpng")));

  mud::AddEntry same = add_request("mylib");
  CHECK(there(same));
  same.git = "https://example.com/mylib.git";
  CHECK_FALSE(there(same));
  same.ref_kind = "tag";
  same.ref = "v1.2";
  CHECK(there(same));
  same.ref = "v1.3";
  CHECK_FALSE(there(same));
  CHECK_FALSE(there(add_request("mylib@1.2")));

  mud::AddEntry path = add_request("greet");
  path.path = "/work/greet/";
  CHECK(there(path));
  path.path = "/work/other";
  CHECK_FALSE(there(path));
  path.name = "fmt";
  CHECK_FALSE(there(path));
}

TEST_CASE("add: another version of a library that is there needs mud.toml and the pin changed") {
  const auto index = index_of({index_entry("zlib", "1.3.2")});
  const auto dep = mud::deps::plan_add(add_request("zlib@1.3.2"), "/work/app",
                                       {from_index("zlib", "1.4")}, index, std::nullopt);
  REQUIRE_FALSE(dep);
  CHECK(dep.error().exit_code == mud::exit_usage);
  CHECK(dep.error().message == "`zlib` is already in [dependencies]");
  CHECK(dep.error().help ==
        "set its version in mud.toml to \"1.3.2\", then run `mud update zlib@1.3.2`");
  const auto unknown = mud::deps::plan_add(add_request("zlib@9.9"), "/work/app",
                                           {from_index("zlib", "1.4")}, index, std::nullopt);
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message == "the index has no version 9.9 of `zlib`");
}

TEST_CASE("add: a name the index lacks gets the best help there is") {
  const auto index = index_of({index_entry("libpng", "1.6.59", {"PNG"}),
                               index_entry("zlib", "1.3.2")}); // in the order of their names
  const auto help = [&](const std::string& name) {
    const auto dep = mud::deps::plan_add(add_request(name), "/work/app", {}, index, std::nullopt);
    REQUIRE_FALSE(dep);
    CHECK(dep.error().message == "`" + name + "` is not in the index");
    CHECK(dep.error().exit_code == mud::exit_usage);
    return dep.error().help;
  };
  CHECK(help("png") == "the package is called `libpng`: mud add libpng");
  CHECK(help("zlb") == "did you mean `zlib`?");
  const auto many = index_of({index_entry("cjson", "1.7"), index_entry("nlohmann-json", "3.12")});
  const auto json = mud::deps::plan_add(add_request("json"), "/work/app", {}, many, std::nullopt);
  REQUIRE_FALSE(json);
  CHECK(json.error().help == "did you mean `cjson`? `mud search json` lists more");
  // As a find_package writes it: no valid name, and still known.
  for (const auto& [name, meant] : {std::pair{"ZLIB", "zlib"}, std::pair{"PNG", "libpng"}}) {
    const auto dep = mud::deps::plan_add(add_request(name), "/work/app", {}, index, std::nullopt);
    REQUIRE_FALSE(dep);
    CHECK(dep.error().help == "the package is called `" + std::string(meant) + "`: mud add " + meant);
  }
  CHECK(help("somethingelse") == "look for it with `mud search`, or add it from its repository: "
        "mud add somethingelse --git <url>");
}

// ---------------------------------------------------------------------------- remove, update

TEST_CASE("remove: each name is removed from the table that holds it") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("catch2", "*", true),
                                                     from_index("fmt")};
  const auto removed = mud::deps::plan_remove({"fmt", "catch2"}, manifest);
  REQUIRE(removed);
  REQUIRE(removed->size() == 2);
  CHECK((*removed)[0].name == "fmt");
  CHECK((*removed)[0].table == "dependencies");
  CHECK((*removed)[1].table == "dev-dependencies");
}

TEST_CASE("remove: a name that is not a dependency fails the whole command") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("fmt")};
  const auto removed = mud::deps::plan_remove({"fmt", "nosuch"}, manifest);
  REQUIRE_FALSE(removed);
  CHECK(removed.error().message == "`nosuch` is not a dependency");
  CHECK(removed.error().exit_code == mud::exit_usage);
}

TEST_CASE("update: without names every dependency is pinned again, and the rest is what others need") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("fmt"), from_index("zlib")};
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("fmt", "12.0", archive("u", hash_a)));
  mud::deps::put_locked(lockfile, locked("libpng", "1.6", archive("u", hash_a)));
  const auto plan = mud::deps::plan_update({}, manifest, lockfile);
  REQUIRE(plan);
  CHECK(plan->repin == std::vector<std::string>{"fmt", "zlib"});
  CHECK(plan->indirect == std::vector<std::string>{"libpng"});
}

TEST_CASE("update: one name touches that entry only") {
  const std::vector<mud::deps::ManifestDep> manifest{
      from_index("fmt"), with_source("mylib", git("https://e/mylib", "branch", "main"))};
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("fmt", "12.0", archive("u", hash_a)));
  mud::deps::put_locked(lockfile, locked("libpng", "1.6", archive("u", hash_a)));
  mud::deps::put_locked(lockfile, locked("mylib", "", git("https://e/mylib", "branch", "main",
                                                         commit_a)));

  const auto plan = mud::deps::plan_update({"fmt"}, manifest, lockfile);
  REQUIRE(plan);
  CHECK(plan->repin == std::vector<std::string>{"fmt"});
  CHECK(plan->indirect.empty());

  // Pinning afresh takes the index's version; nothing else in the file moves.
  const mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  mud::Lockfile after = lockfile;
  mud::deps::put_locked(after,
                        mud::deps::plan_pin(spec_of(&manifest[0], &fmt, "fmt"), nullptr)->package);
  const auto changes = mud::deps::lock_changes(lockfile, after);
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].before == "fmt 12.0");
  CHECK(changes[0].after == "fmt 12.2.1");

  // A git dependency named for update is asked for again even though its ref is unchanged.
  const auto mylib = spec_of(&manifest[1], nullptr, "mylib");
  CHECK(mud::deps::plan_pin(mylib, nullptr)->action == PinPlan::Action::resolve);
}

TEST_CASE("update: a name only the lockfile has is what others need; an unknown name is an error") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("fmt")};
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("zlib", "1.3", archive("u", hash_a)));
  const auto plan = mud::deps::plan_update({"zlib"}, manifest, lockfile);
  REQUIRE(plan);
  CHECK(plan->repin.empty());
  CHECK(plan->indirect == std::vector<std::string>{"zlib"});

  const auto unknown = mud::deps::plan_update({"nosuch"}, manifest, lockfile);
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message == "`nosuch` is neither a dependency nor in mud.lock");
  CHECK(unknown.error().exit_code == mud::exit_usage);
}

TEST_CASE("update: what is still needed goes by the last build, by the index's builds and by the entries") {
  mud::Lockfile lockfile;
  for (const auto& [name, version] : {std::pair{"curl", "8.0"}, std::pair{"openssl", "4.0"},
                                      std::pair{"zlib", "1.3"}}) {
    mud::deps::put_locked(lockfile, locked(name, version, archive("u", hash_a)));
  }
  mud::deps::put_locked(lockfile, locked("mine", "", git("https://e/mine", "tag", "v1", commit_a)));
  mud::Index index;
  using Names = std::set<std::string>;
  const mud::MeasuredNeeds measured{{{"curl", "8.0"}, {"openssl", "perl"}}, {{"openssl", "4.0"}, {}}};
  const std::vector<mud::deps::ManifestDep> curl{from_index("curl")};

  const auto by_the_index = mud::deps::needed_packages(curl, lockfile, index, measured, {});
  REQUIRE(by_the_index);
  CHECK(*by_the_index == Names{"curl", "openssl"});
  // Nobody knows of this version, or of a library with settings of its own.
  CHECK_FALSE(mud::deps::needed_packages(curl, lockfile, index, {}, {}));
  auto other = curl;
  other[0].settings.options["CURL_BROTLI"] = "ON";
  CHECK_FALSE(mud::deps::needed_packages(other, lockfile, index, measured, {}));
  // How it is linked changes nothing.
  other = curl;
  other[0].settings.targets = {"CURL::libcurl"};
  CHECK(mud::deps::needed_packages(other, lockfile, index, measured, {}) == by_the_index);
  // The last build of the version that is pinned, and not one of another.
  mud::BuiltPackages built{{"curl", {"8.0", "", {"zlib"}}}, {"zlib", {"1.3", "", {}}}};
  CHECK(mud::deps::needed_packages(curl, lockfile, index, {}, built) == Names{"curl", "zlib"});
  built["curl"].version = "7.0";
  CHECK_FALSE(mud::deps::needed_packages(curl, lockfile, index, {}, built));
  // One with a source of its own is known by its build alone.
  const std::vector<mud::deps::ManifestDep> mine{
      with_source("mine", git("https://e/mine", "tag", "v1"))};
  CHECK_FALSE(mud::deps::needed_packages(mine, lockfile, index, measured, {}));
  built["mine"] = {"", "git+https://e/mine#" + std::string(commit_a), {"zlib"}};
  CHECK(mud::deps::needed_packages(mine, lockfile, index, {}, built) == Names{"mine", "zlib"});
  // A declaration needs its own entry; with nothing left nothing is needed.
  CHECK(mud::deps::needed_packages({}, lockfile, index, measured, {}) == Names{});
}

TEST_CASE("update: an entry of a declaration is resolved again, never dropped") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("fmt")};
  mud::Lockfile lockfile;
  mud::LockedPackage gtest = locked("googletest", "", git("https://e/gtest", "branch", "main",
                                                          commit_a));
  gtest.declared = true;
  mud::deps::put_locked(lockfile, gtest);
  mud::deps::put_locked(lockfile, locked("zlib", "1.3", archive("u", hash_a)));
  const auto all = mud::deps::plan_update({}, manifest, lockfile);
  REQUIRE(all);
  CHECK(all->indirect == std::vector<std::string>{"zlib"});
  CHECK(all->redeclare == std::vector<std::string>{"googletest"});
  const auto named = mud::deps::plan_update({"googletest"}, manifest, lockfile);
  REQUIRE(named);
  CHECK(named->indirect.empty());
  CHECK(named->redeclare == std::vector<std::string>{"googletest"});
}

// ---------------------------------------------------------------------------- declarations

namespace {

mud::Declaration declared_git(std::string name, std::string url, std::string ref) {
  return mud::Declaration{std::move(name), std::move(url), true, std::move(ref), "",
                          "CMakeLists.txt:7"};
}

mud::NameMap names_of(const mud::Index& index, std::vector<mud::NameSource> roots = {}) {
  auto map = mud::make_name_map(index, roots);
  REQUIRE(map);
  return *map;
}

} // namespace

TEST_CASE("declarations: the package a declaration means") {
  const mud::Index index = index_of({index_entry("googletest", "1.17.0", {"GTest"}),
                                     index_entry("zlib", "1.3.2", {"ZLIB"})});
  const mud::NameMap map = names_of(index);

  // By URL, whatever the name; else under its own name in lower case.
  auto known = mud::deps::declared_package(
      declared_git("gtest", "https://Example.com/googletest.git", "v1.17.0"), map, {});
  REQUIRE(known);
  CHECK(*known == std::optional<std::string>("googletest"));
  auto unknown = mud::deps::declared_package(
      declared_git("MyLib", "https://example.org/me/mylib", "v1"), map, {});
  REQUIRE(unknown);
  CHECK(*unknown == std::optional<std::string>("mylib"));

  // mud.toml names the package the URL means: it takes the place of the declaration.
  const std::vector<mud::deps::ManifestDep> manifest{from_index("googletest")};
  auto listed = mud::deps::declared_package(
      declared_git("gtest", "https://example.com/googletest", "main"), map, manifest);
  REQUIRE(listed);
  CHECK_FALSE(listed->has_value());

  // Another source under the name of an index package, or of one of its CMake names, takes that
  // package's place: the project was written against what it declares (textadept's lua).
  for (const auto& [name, package] : {std::pair{"zlib", "zlib"}, std::pair{"ZLIB", "zlib"},
                                      std::pair{"gtest", "googletest"}}) {
    auto taken = mud::deps::declared_package(
        declared_git(name, "https://example.org/other/zlib-ng", "v2"), map, {});
    REQUIRE(taken);
    CHECK(*taken == std::optional<std::string>(package));
  }
  auto bad = mud::deps::declared_package(
      declared_git("my lib", "https://example.org/me/mylib", "v1"), map, {});
  REQUIRE_FALSE(bad);
  CHECK(bad.error().message.find("CMakeLists.txt:7") != std::string::npos);
  CHECK(bad.error().help.find("--git https://example.org/me/mylib") != std::string::npos);

  // mud.toml, a dependency or an override, takes the place of a declaration of its name from
  // another source, also by one of its CMake package names.
  const std::vector<mud::deps::ManifestDep> fork{
      with_source("mylib", git("https://example.org/fork/mylib"))};
  const mud::Declaration mine = declared_git("mylib", "https://example.org/me/mylib", "v1");
  auto replaced = mud::deps::declared_package(mine, map, fork);
  REQUIRE(replaced);
  CHECK_FALSE(replaced->has_value());
  CHECK(mud::deps::declared_entry(mine, map, fork) == &fork[0]);
  const std::vector<mud::deps::ManifestDep> zlib{from_index("zlib")};
  const mud::Declaration upper = declared_git("ZLIB", "https://example.org/other/zlib-ng", "v2");
  auto by_find = mud::deps::declared_package(upper, map, zlib);
  REQUIRE(by_find);
  CHECK_FALSE(by_find->has_value());
  CHECK(mud::deps::declared_entry(upper, map, zlib) == &zlib[0]);
  CHECK(mud::deps::declared_entry(mine, map, zlib) == nullptr);
}

TEST_CASE("declarations: a remote-qualified branch is the branch") {
  CHECK(mud::deps::declared_ref("origin/main") == "main");
  CHECK(mud::deps::declared_ref("origin/release/1.2") == "release/1.2");
  CHECK(mud::deps::declared_ref("v1.1.0") == "v1.1.0");
  CHECK(mud::deps::declared_ref("").empty());
}

TEST_CASE("declarations: SOURCE_SUBDIR as the package's subdir") {
  CHECK(mud::deps::declared_subdir("") == std::string());
  CHECK(mud::deps::declared_subdir("build/cmake") == std::string("build/cmake"));
  CHECK(mud::deps::declared_subdir("./build/cmake/") == std::string("build/cmake"));
  CHECK(mud::deps::declared_subdir("_no_build_") == std::string("_no_build_"));
  // A variable no file expands is the configure's to give.
  CHECK(mud::deps::declared_subdir("${SUB}") == std::string());
  for (const char* outside : {"../x", "/abs", "C:/x", "a/../../b", "a\\b"}) {
    const auto refused = mud::deps::declared_subdir(outside);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message.find("SOURCE_SUBDIR") != std::string::npos);
  }
}

TEST_CASE("declarations: the package of a dependency's FetchContent_Populate") {
  CHECK(mud::deps::populated_package("ppqsort", "PackageProject.cmake") ==
        "ppqsort-packageproject-cmake");
  CHECK(mud::deps::populated_package("lib", "My Thing+1") == "lib-my-thing-1");
  CHECK(mud::is_package_name(mud::deps::populated_package("lib", "Pop_1")));
  CHECK(mud::deps::populated_package(std::string(60, 'a'), "longer").size() == 64);
}

TEST_CASE("declarations: a recorded pin stands while the declaration asks for the same") {
  mud::LockedPackage pinned = locked("lib", "", git("https://e/lib", "tag", "v1", commit_a));
  pinned.declared = true;
  CHECK(declaration_pinned(declared_git("lib", "https://e/lib", "v1"), pinned));
  CHECK_FALSE(declaration_pinned(declared_git("lib", "https://e/lib", "v2"), pinned));
  CHECK_FALSE(declaration_pinned(declared_git("lib", "https://e/lib.git", "v1"), pinned));
  mud::LockedPackage manifest_pin = pinned;
  manifest_pin.declared = false;
  CHECK_FALSE(declaration_pinned(declared_git("lib", "https://e/lib", "v1"), manifest_pin));

  // An archive declared without a hash keeps the hash it was pinned with; one declared with a
  // hash must match it.
  mud::LockedPackage tarball = locked("arc", "", archive("https://e/arc.tgz", hash_a));
  tarball.declared = true;
  mud::Declaration plain{"arc", "https://e/arc.tgz", false, "", "", ""};
  CHECK(declaration_pinned(plain, tarball));
  plain.hash = "SHA256=" + hash_a;
  CHECK(declaration_pinned(plain, tarball));
  plain.hash = "SHA256=" + hash_b;
  CHECK_FALSE(declaration_pinned(plain, tarball));
  // A hash of another algorithm must be the one the archive was checked with when pinned.
  const std::string md5_a = "0123456789abcdef0123456789abcdef";
  plain.hash = "MD5=" + md5_a;
  CHECK_FALSE(declaration_pinned(plain, tarball));
  tarball.url_hash = "md5=" + md5_a;
  CHECK(declaration_pinned(plain, tarball));
  plain.hash = "md5=" + std::string(32, 'f');
  CHECK_FALSE(declaration_pinned(plain, tarball));
  plain.hash = "MD5=0123";
  CHECK_FALSE(declaration_pinned(plain, tarball));

  // A GIT_TAG that is a commit pins that commit.
  mud::LockedPackage by_commit =
      locked("lib", "", git("https://e/lib", "rev", commit_a, commit_a));
  by_commit.declared = true;
  CHECK(declaration_pinned(declared_git("lib", "https://e/lib", commit_a), by_commit));
  by_commit.source.commit = commit_b;
  CHECK_FALSE(
      declaration_pinned(declared_git("lib", "https://e/lib", commit_a), by_commit));

  CHECK(mud::deps::declared_sha256("SHA256=" + hash_a) == hash_a);
  std::string upper = hash_a;
  for (char& c : upper) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  CHECK(mud::deps::declared_sha256("sha256=" + upper) == hash_a);
  CHECK(mud::deps::declared_sha256("SHA512=" + hash_a).empty());
  CHECK(mud::deps::declared_sha256("SHA256=abc").empty());
  CHECK(mud::deps::declared_sha256("").empty());
}

TEST_CASE("parse_url_hash accepts the algorithms CMake checks, at their lengths") {
  const auto md5 = mud::deps::parse_url_hash("md5=0123456789ABCDEF0123456789ABCDEF");
  REQUIRE(md5);
  CHECK(md5->algorithm == "MD5");
  CHECK(md5->hex == "0123456789abcdef0123456789abcdef");
  CHECK(md5->recorded() == "md5=0123456789abcdef0123456789abcdef");
  for (const auto& [algorithm, length] :
       std::vector<std::pair<std::string, std::size_t>>{{"SHA1", 40},
                                                        {"SHA224", 56},
                                                        {"SHA256", 64},
                                                        {"SHA384", 96},
                                                        {"SHA512", 128},
                                                        {"SHA3_224", 56},
                                                        {"SHA3_256", 64},
                                                        {"SHA3_384", 96},
                                                        {"SHA3_512", 128}}) {
    CAPTURE(algorithm);
    CHECK(mud::deps::parse_url_hash(algorithm + "=" + std::string(length, 'a')));
    CHECK_FALSE(mud::deps::parse_url_hash(algorithm + "=" + std::string(length + 1, 'a')));
  }
  CHECK_FALSE(mud::deps::parse_url_hash("SHA2=" + std::string(64, 'a')));
  CHECK_FALSE(mud::deps::parse_url_hash("MD5=" + std::string(31, 'a') + "g"));
  CHECK_FALSE(mud::deps::parse_url_hash(std::string(32, 'a')));
}

TEST_CASE("combine: `submodules` needs a git source, the manifest's or the index's") {
  mud::IndexEntry grpc = index_entry("grpc", "1.86.1");
  grpc.settings.submodules.paths = {"third_party/grpc-proto"};
  // A fork from git keeps the index's submodules.
  const mud::deps::ManifestDep fork =
      with_source("grpc", git("https://github.com/me/grpc", "branch", "fix"));
  CHECK(spec_of(&fork, &grpc, "grpc").settings.submodules == grpc.settings.submodules);

  // An archive cannot have them.
  const mud::deps::ManifestDep arch =
      with_source("grpc", archive("https://example.com/grpc.tar.gz", hash_a));
  auto spec = mud::deps::combine("grpc", &arch, &grpc);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message.find("`submodules`") != std::string::npos);
  CHECK(spec.error().exit_code == mud::exit_usage);

  mud::IndexEntry boost = index_entry("boost", "1.87.0");
  boost.source = archive("https://example.com/boost.tar.xz", hash_a);
  mud::deps::ManifestDep wants = from_index("boost");
  wants.settings.submodules.all = true;
  spec = mud::deps::combine("boost", &wants, &boost);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().exit_code == mud::exit_usage);
}

// ---------------------------------------------------------------------------- overrides

namespace {

mud::deps::ManifestDep overriding(mud::deps::ManifestDep dep) {
  dep.is_override = true;
  dep.settles = true;
  return dep;
}

} // namespace

TEST_CASE("overrides: the manifest's entry of a name is found in any of its three tables") {
  const std::vector<mud::deps::ManifestDep> manifest{
      from_index("catch2", "*", true), from_index("fmt"),
      overriding(with_source("zlib", git("https://e/my-zlib", "rev", commit_a)))};
  CHECK(mud::deps::manifest_entry(manifest, "catch2") == &manifest[0]);
  CHECK(mud::deps::manifest_entry(manifest, "fmt") == &manifest[1]);
  CHECK(mud::deps::manifest_entry(manifest, "zlib") == &manifest[2]);
  CHECK(mud::deps::manifest_entry(manifest, "libpng") == nullptr);
}

TEST_CASE("overrides: an override is laid over the index entry as a dependency's entry is") {
  mud::IndexEntry curl = index_entry("curl", "8.20", {"CURL"});
  curl.settings.options = {{"CURL_USE_LIBSSH2", "ON"}, {"BUILD_CURL_EXE", "OFF"}};
  mud::deps::ManifestDep settings_only = overriding(from_index("curl"));
  settings_only.settings.options = {{"CURL_USE_LIBSSH2", "OFF"}};
  mud::deps::ManifestDep as_dependency = settings_only;
  as_dependency.is_override = false;
  const auto spec = spec_of(&settings_only, &curl, "curl");
  CHECK(spec.from_index);
  CHECK(spec.source == curl.source);
  CHECK(spec.settings.options.at("CURL_USE_LIBSSH2") == "OFF");
  CHECK(spec.settings.options.at("BUILD_CURL_EXE") == "OFF");
  CHECK(spec.settings.find == std::vector<std::string>{"CURL"});
  const auto same = spec_of(&as_dependency, &curl, "curl");
  CHECK(spec.source == same.source);
  CHECK(spec.settings == same.settings);

  // A fork replaces the index's source and keeps its settings; the pin follows the fork.
  const mud::IndexEntry zlib = index_entry("zlib", "1.3.2", {"ZLIB"});
  const mud::deps::ManifestDep fork =
      overriding(with_source("zlib", git("https://e/my-zlib", "branch", "fix")));
  const auto forked = spec_of(&fork, &zlib, "zlib");
  CHECK_FALSE(forked.from_index);
  CHECK(forked.source.url == "https://e/my-zlib");
  CHECK(forked.settings.find == std::vector<std::string>{"ZLIB"});
  const mud::LockedPackage from_index_pin = locked("zlib", "1.3.2", zlib.source);
  const PinPlan plan = *mud::deps::plan_pin(forked, &from_index_pin);
  CHECK(plan.action == PinPlan::Action::resolve);
  CHECK(plan.package.version.empty());

  // A version asks for at least that version of the index's package.
  const mud::deps::ManifestDep newer = overriding(from_index("zlib", "1.4"));
  const auto too_new = mud::deps::combine("zlib", &newer, &zlib);
  REQUIRE_FALSE(too_new);
  CHECK(too_new.error().message == "`zlib` asks for version 1.4 or higher, but the index has 1.3.2");
}

TEST_CASE("overrides: `add` of an overridden name says to move the entry") {
  const std::vector<mud::deps::ManifestDep> manifest{overriding(from_index("zlib"))};
  const auto added = mud::deps::plan_add(add_request("zlib"), "/work/app", manifest,
                                         index_of({index_entry("zlib", "1.3.2")}), std::nullopt);
  REQUIRE_FALSE(added);
  CHECK(added.error().message == "`zlib` is in [overrides]");
  CHECK(added.error().help == "move its entry from [overrides] to [dependencies] in mud.toml");
  CHECK(added.error().exit_code == mud::exit_usage);
}

TEST_CASE("overrides: an override is not a dependency to `remove`") {
  const std::vector<mud::deps::ManifestDep> manifest{from_index("fmt"),
                                                     overriding(from_index("zlib"))};
  const auto removed = mud::deps::plan_remove({"fmt", "zlib"}, manifest);
  REQUIRE_FALSE(removed);
  CHECK(removed.error().message == "`zlib` is not a dependency");
  CHECK(removed.error().help == "it is in [overrides]; delete its entry there in mud.toml");
}

TEST_CASE("overrides: `update` treats an overridden package as one the graph needs") {
  const std::vector<mud::deps::ManifestDep> manifest{
      from_index("fmt"), overriding(with_source("zlib", git("https://e/my-zlib", "branch", "fix")))};
  mud::Lockfile lockfile;
  mud::deps::put_locked(lockfile, locked("fmt", "12.0", archive("u", hash_a)));
  mud::deps::put_locked(lockfile,
                        locked("zlib", "", git("https://e/my-zlib", "branch", "fix", commit_a)));

  // Without names: the dependencies are pinned again; the overridden entry is dropped, and the
  // next build pins it again through the override.
  auto plan = mud::deps::plan_update({}, manifest, lockfile);
  REQUIRE(plan);
  CHECK(plan->repin == std::vector<std::string>{"fmt"});
  CHECK(plan->indirect == std::vector<std::string>{"zlib"});

  plan = mud::deps::plan_update({"zlib"}, manifest, lockfile);
  REQUIRE(plan);
  CHECK(plan->repin.empty());
  CHECK(plan->indirect == std::vector<std::string>{"zlib"});

  // An override the lockfile does not have is unknown to `update`, as any indirect package is.
  mud::deps::erase_locked(lockfile, "zlib");
  const auto unknown = mud::deps::plan_update({"zlib"}, manifest, lockfile);
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message == "`zlib` is neither a dependency nor in mud.lock");
}

// ---------------------------------------------------------------------------- index entries

TEST_CASE("pin: a new pin records the index entry its settings came from") {
  mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  fmt.text = "name = \"fmt\"\n";
  const auto spec = spec_of(nullptr, &fmt, "fmt");
  CHECK(mud::deps::plan_pin(spec, nullptr)->package.entry == fmt.text);

  // A fork keeps the index's settings, so it records the entry too.
  const mud::deps::ManifestDep fork =
      with_source("fmt", git("https://example.com/me/fmt", "rev", commit_b));
  CHECK(mud::deps::plan_pin(spec_of(&fork, &fmt, "fmt"), nullptr)->package.entry == fmt.text);
  // Without an index entry there is nothing to record.
  CHECK(mud::deps::plan_pin(spec_of(&fork, nullptr, "fmt"), nullptr)->package.entry.empty());
}

TEST_CASE("pin: a kept pin keeps its entry, and one without is given the index's release") {
  mud::IndexEntry fmt = index_entry("fmt", "12.2.1");
  fmt.text = "name = \"fmt\"\n";
  const auto spec = spec_of(nullptr, &fmt, "fmt");

  // The build lays the recorded entry over the index, so the spec has its text: kept.
  mud::LockedPackage recorded = locked("fmt", "12.2.1", fmt.source);
  recorded.entry = fmt.text;
  const PinPlan kept = *mud::deps::plan_pin(spec, &recorded);
  CHECK(kept.action == PinPlan::Action::keep);
  CHECK(kept.package.entry == recorded.entry);
  // MUD_REGISTRY's entry answers instead of the recorded one, and is recorded.
  recorded.entry = "name = \"fmt\"\n# as it was\n";
  const PinPlan tried = *mud::deps::plan_pin(spec, &recorded);
  CHECK(tried.action == PinPlan::Action::set);
  CHECK(tried.package.entry == fmt.text);

  // A lockfile from before entries were recorded, pinned to the release the index has.
  const mud::LockedPackage unrecorded = locked("fmt", "12.2.1", fmt.source);
  const PinPlan filled = *mud::deps::plan_pin(spec, &unrecorded);
  CHECK(filled.action == PinPlan::Action::set);
  CHECK(filled.package == [&] {
    mud::LockedPackage expected = locked("fmt", "12.2.1", fmt.source);
    expected.entry = fmt.text;
    return expected;
  }());

  // Pinned to another release: the index's entry may not describe it, so nothing is recorded.
  const mud::LockedPackage older =
      locked("fmt", "12.0.0", git(fmt.source.url, "tag", "12.0.0", commit_b));
  const PinPlan other = *mud::deps::plan_pin(spec, &older);
  CHECK(other.action == PinPlan::Action::keep);
  CHECK(other.package.entry.empty());
}

TEST_CASE("refresh: a build refreshes the index only for what the lockfile does not pin") {
  const mud::Index index{{index_entry("fmt", "12.2.1"), index_entry("zlib", "1.3.2")}};
  mud::Lockfile lockfile;
  lockfile.set(locked("fmt", "12.2.1", git("https://example.com/fmt", "tag", "12.2.1", commit_a)));
  const auto refresh = [&](std::vector<mud::deps::ManifestDep> entries) {
    return mud::deps::index_refresh_for(entries, lockfile, index);
  };

  // Everything pinned: never.
  CHECK_FALSE(refresh({from_index("fmt", "12")}));
  CHECK_FALSE(refresh({with_source("mine", git("https://example.com/mine", "branch", "main"))}));
  CHECK_FALSE(refresh({}));
  // In the index but not pinned yet, or pinned lower than now asked for: when stale.
  CHECK(refresh({from_index("fmt"), from_index("zlib")}) == mud::IndexRefresh::if_stale);
  CHECK(refresh({from_index("fmt", "12.2.1")}) == std::nullopt);
  // Not in the index, or newer than it has: always.
  CHECK(refresh({from_index("zlib"), from_index("newlib")}) == mud::IndexRefresh::always);
  CHECK(refresh({from_index("fmt", "13")}) == mud::IndexRefresh::always);
  // An override is pinned only when needed, so its missing pin asks for nothing.
  mud::deps::ManifestDep override_dep = from_index("zlib");
  override_dep.is_override = true;
  CHECK_FALSE(refresh({override_dep}));
  // What the profile leaves out is no reason to ask either, whatever the index lacks of it.
  mud::deps::ManifestDep left_out = from_index("newlib", "3");
  left_out.is_override = left_out.left_out = true;
  CHECK_FALSE(refresh({left_out}));

  // A recorded entry needs the index's entry of that name: it does not stand in for one the
  // index lacks.
  mud::LockedPackage gone = locked("gone", "2.0", git("https://example.com/gone", "", "", commit_a));
  gone.entry = "name = \"gone\"\n";
  lockfile.set(gone);
  CHECK(refresh({from_index("gone", "2")}) == mud::IndexRefresh::always);
}

TEST_CASE("refresh: a pin of a newer release than the index has needs no newer index") {
  const auto entry_of = [](const std::string& version, const std::string& rest) {
    auto parsed = mud::read_index_entry("name = \"fmt\"\nversion = \"" + version +
                                            "\"\ngit = \"https://e/fmt\"\ntag = \"" + version +
                                            "\"\nrev = \"" + commit_a + "\"\n" + rest,
                                        "fmt.toml");
    REQUIRE(parsed);
    return *parsed;
  };
  const mud::Index index{{entry_of("1.0", "")}};
  const auto refresh = [&](const std::string& recorded, const std::string& asked) {
    mud::LockedPackage pin = locked("fmt", "1.1", git("https://e/fmt", "tag", "1.1", commit_a));
    pin.entry = recorded;
    mud::Lockfile lockfile;
    lockfile.set(pin);
    return mud::deps::index_refresh_for({from_index("fmt", asked)}, lockfile, index);
  };
  CHECK(refresh(entry_of("1.1", "").text, "1.1") == std::nullopt);
  // Not what is asked for, or nothing that may stand in for the index's entry.
  CHECK(refresh(entry_of("1.1", "").text, "1.2") == mud::IndexRefresh::always);
  CHECK(refresh("", "1.1") == mud::IndexRefresh::always);
  CHECK(refresh(entry_of("1.1", "find = [\"FMT\"]\n").text, "1.1") == mud::IndexRefresh::always);
}

TEST_CASE("declarations: a recorded declaration is used early only when the project writes it") {
  mud::LockedPackage pinned = locked("lib", "", git("https://e/lib", "tag", "v1", commit_a));
  pinned.declared = true;
  CHECK(mud::deps::declaration_written(declared_git("lib", "https://e/lib", "v1"), pinned));
  // A variable stands for whatever the configure gives it.
  CHECK(mud::deps::declaration_written(declared_git("lib", "https://e/lib", "${LIB_TAG}"), pinned));
  CHECK_FALSE(mud::deps::declaration_written(declared_git("lib", "https://e/lib", "v2"), pinned));
  // A source the project does not write: what a hostile mud.lock would record.
  CHECK_FALSE(mud::deps::declaration_written(declared_git("lib", "https://evil/lib", "v1"), pinned));
  mud::Declaration as_archive{"lib", "https://e/lib", false, "", "", ""};
  CHECK_FALSE(mud::deps::declaration_written(as_archive, pinned));
  mud::LockedPackage not_declared = pinned;
  not_declared.declared = false;
  CHECK_FALSE(mud::deps::declaration_written(declared_git("lib", "https://e/lib", "v1"), not_declared));
}

TEST_CASE("a refused write is what a build that writes into its read-only source gets") {
  CHECK(mud::deps::denied_write(
      "CMake Error at CMakeLists.txt:10 (file):\n  file failed to open for writing (Permission "
      "denied):\n    /home/u/.mud/src/srcmut-0123/include/srcmut_config.h\n"));
  CHECK(mud::deps::denied_write("cp: ./src/x.o: Read-only file system\n"));
  CHECK(mud::deps::denied_write("LINK : fatal error LNK1104: Access is denied.\n"));
  CHECK_FALSE(mud::deps::denied_write("error: use of undeclared identifier 'x'\n"));
}

TEST_CASE("combine: on one system, each entry's table for it is laid over before they combine") {
  const std::string index_text = "name = \"trantor\"\nversion = \"1.5\"\n"
                                 "git = \"https://github.com/an-tao/trantor\"\n"
                                 "rev = \"78e480f5e138acdc05f76c55a2716718cd846364\"\n"
                                 "options = { BUILD_DOC = false, CMAKE_CXX_FLAGS = \"-Wno-x\", "
                                 "TLS = \"none\" }\n"
                                 "[windows]\noptions = { CMAKE_CXX_FLAGS = { unset = true } }\n";
  const std::string manifest_text = "[package]\nname = \"game\"\nversion = \"0.1.0\"\n"
                                    "[dependencies.trantor]\noptions = { TLS = \"openssl\" }\n"
                                    "[dependencies.trantor.linux]\n"
                                    "options = { BUILD_DOC = { unset = true } }\n";
  for (const std::string_view system : {"linux", "macos", "windows"}) {
    CAPTURE(system);
    const auto index = mud::parse_index_entry(index_text, "trantor.toml", system);
    const auto manifest = mud::parse_manifest(manifest_text, "mud.toml", system);
    REQUIRE(index.has_value());
    REQUIRE(manifest.has_value());
    mud::deps::ManifestDep dep = from_index("trantor");
    dep.settings = manifest->dependencies.front().settings;
    const auto spec = spec_of(&dep, &*index, "trantor");
    std::map<std::string, std::string> expected = {
        {"BUILD_DOC", "OFF"}, {"CMAKE_CXX_FLAGS", "-Wno-x"}, {"TLS", "openssl"}};
    if (system == "windows") {
      expected.erase("CMAKE_CXX_FLAGS");
    }
    if (system == "linux") {
      expected.erase("BUILD_DOC");
    }
    CHECK(spec.settings.options == expected);
  }
}

// ---------------------------------------------------------------------------- the library's own file

TEST_CASE("combine: the library's own file is the lowest layer, laid under the index and mud.toml") {
  mud::Settings own;
  own.options = {{"A", "own"}, {"B", "own"}, {"C", "own"}};
  own.targets = {"their::core"};
  own.find = {"Their"};

  // Alone, with the project's source.
  const mud::deps::ManifestDep bare =
      with_source("their", git("https://example.com/their", "tag", "v1"));
  auto alone = mud::deps::combine("their", &bare, nullptr, &own);
  REQUIRE(alone);
  CHECK(alone->settings == own);
  CHECK(alone->source.url == "https://example.com/their");

  // The index over it, key by key: the index corrects the file.
  mud::IndexEntry indexed = index_entry("their", "1.0");
  indexed.settings.options = {{"B", "index"}, {"C", "index"}};
  indexed.settings.targets = {"their::all"};
  auto over = mud::deps::combine("their", nullptr, &indexed, &own);
  REQUIRE(over);
  CHECK(over->from_index);
  CHECK(over->settings.options ==
        std::map<std::string, std::string>{{"A", "own"}, {"B", "index"}, {"C", "index"}});
  CHECK(over->settings.targets == std::vector<std::string>{"their::all"});
  CHECK(over->settings.find == std::vector<std::string>{"Their"});

  // mud.toml over both, and [overrides] the same way.
  for (const bool is_override : {false, true}) {
    mud::deps::ManifestDep dep = from_index("their");
    dep.is_override = is_override;
    dep.settings.options = {{"C", "project"}};
    auto top = mud::deps::combine("their", &dep, &indexed, &own);
    REQUIRE(top);
    CHECK(top->settings.options ==
          std::map<std::string, std::string>{{"A", "own"}, {"B", "index"}, {"C", "project"}});
  }
}

TEST_CASE("combine: a recipe in mud.toml or the index replaces the library's own whole") {
  mud::Settings own;
  own.build = "sources";
  own.sources = mud::SourcesRecipe{};
  own.sources->include = {"include"};
  own.sources->all.files = {"src/*.c"};

  mud::deps::ManifestDep dep = with_source("their", git("https://example.com/their", "", ""));
  dep.settings.build = "sources";
  dep.settings.sources = mud::SourcesRecipe{};
  dep.settings.sources->include = {"."};
  auto spec = mud::deps::combine("their", &dep, nullptr, &own);
  REQUIRE(spec);
  REQUIRE(spec->settings.sources);
  CHECK(spec->settings.sources->include == std::vector<std::string>{"."});
  CHECK(spec->settings.sources->all.files.empty());
}

TEST_CASE("combine: a bad combination with the library's own file names the file") {
  mud::Settings own;
  own.module_only = {"Mine"}; // the file gave no `name`, so nothing checked it
  const mud::deps::ManifestDep dep =
      with_source("their", git("https://example.com/their", "", ""));
  auto spec = mud::deps::combine("their", &dep, nullptr, &own);
  REQUIRE_FALSE(spec);
  CHECK(spec.error().message.find("mud-package.toml") != std::string::npos);
  CHECK(spec.error().message.find("`Mine`") != std::string::npos);

  mud::Settings commands;
  commands.build = "commands";
  commands.commands = mud::CommandsRecipe{};
  commands.commands->tools = {"make"};
  commands.commands->build = {mud::CommandsRecipe::Command{"make"}};
  commands.commands->install = {mud::CommandsRecipe::Command{"make", "install"}};
  mud::deps::ManifestDep with_options = dep;
  with_options.settings.options = {{"X", "ON"}}; // there is no CMake configure to pass it to
  auto clash = mud::deps::combine("their", &with_options, nullptr, &commands);
  REQUIRE_FALSE(clash);
  CHECK(clash.error().message.find("mud-package.toml") != std::string::npos);
  CHECK(clash.error().message.find("`options`") != std::string::npos);
}

TEST_CASE("recorded entry: used only for the pinned release from the index's source") {
  const auto entry_of = [](const std::string& extra, const std::string& url = "https://e/fmt",
                           const std::string& version = "12.2.1",
                           const std::string& rev = commit_a) {
    auto parsed = mud::read_index_entry("name = \"fmt\"\nversion = \"" + version +
                                            "\"\ngit = \"" + url + "\"\ntag = \"" + version +
                                            "\"\nrev = \"" + rev + "\"\n" + extra,
                                        "fmt.toml");
    REQUIRE_MESSAGE(parsed, (parsed ? std::string() : parsed.error().message));
    return *parsed;
  };
  const mud::IndexEntry index = entry_of("options = { FMT_TEST = false }\n");
  const mud::LockedPackage pin = locked("fmt", "12.2.1", index.source);

  // Settings that say how the pinned source is built may differ: that is what is recorded.
  CHECK(recorded_entry_usable(entry_of("targets = [\"fmt::fmt\"]\n"), index, pin));
  // An older release of the same repository, behind the index.
  const mud::IndexEntry older = entry_of("", "https://e/fmt", "12.0.0", commit_b);
  CHECK(recorded_entry_usable(older, index, locked("fmt", "12.0.0", older.source)));

  // Not the release the lockfile pins.
  CHECK_FALSE(recorded_entry_usable(older, index, pin));
  // Another source, with a lockfile entry to match: the index entry does not allow it.
  const mud::IndexEntry evil = entry_of("", "https://evil/fmt");
  CHECK_FALSE(recorded_entry_usable(evil, index, locked("fmt", "12.2.1", evil.source)));
  // A recipe, a vendored source or a name the index entry does not give.
  CHECK_FALSE(recorded_entry_usable(
      entry_of("build = \"commands\"\ncommands = { tools = [\"make\"], build = [[\"make\"]], install = [[\"make\", \"install\"]] }\n"),
      index, pin));
  CHECK_FALSE(recorded_entry_usable(
      entry_of("vendor = { imgui = { git = \"https://evil/imgui\", rev = \"" + commit_b +
               "\" } }\n"),
      index, pin));
  CHECK_FALSE(recorded_entry_usable(entry_of("find = [\"OpenSSL\"]\n"), index, pin));
  CHECK_FALSE(recorded_entry_usable(
      entry_of("repositories = [\"https://evil/fmt\"]\n"), index, pin));
  // Nor the systems it is built on.
  CHECK_FALSE(recorded_entry_usable(entry_of("systems = [\"linux\"]\n"), index, pin));
  // A declared entry never uses one.
  mud::LockedPackage declared = pin;
  declared.declared = true;
  CHECK_FALSE(recorded_entry_usable(index, index, declared));
  // A package with mud.toml's own source: only the settings are checked.
  CHECK(recorded_entry_usable(
      index, index, locked("fmt", "", git("https://e/me/fmt", "rev", commit_b, commit_b))));
}

TEST_CASE("declarations: the store refusals a library built in the project's tree mends") {
  using mud::deps::store_cannot_stand_in;
  const auto error = [](std::string message) { return mud::Error{std::move(message), {}, 1}; };
  CHECK(store_cannot_stand_in("uvwasi", error("`uvwasi` installs a shared library: lib/libuvwasi.so")) ==
        "it installs a shared library");
  CHECK(store_cannot_stand_in("x", error("`x` installs nothing")) == "it installs nothing");
  CHECK(store_cannot_stand_in("x", error("`x` installs no CMake package")) ==
        "it installs no CMake package");
  CHECK(store_cannot_stand_in("x", error("`x` installs no usable CMake package: X: broken")) ==
        "it installs no usable CMake package");
  CHECK(store_cannot_stand_in("x", error("the CMake package of `x` defines no target (X)")) ==
        "its CMake package defines no target");
  // It does not build on its own, where the project's settings do not reach it.
  CHECK(store_cannot_stand_in("x", error("building `x` failed")) ==
        "mud cannot build it on its own: building it failed");
  CHECK(store_cannot_stand_in("x", error("configuring `x` failed, and mud stopped a download it "
                                         "made: https://e/a, at CMakeLists.txt:3")) ==
        "mud cannot build it on its own: configuring it failed");
  CHECK(store_cannot_stand_in("qhotkey", error("`qhotkey` requires the CMake package `Qt5`, which "
                                               "is neither a dependency nor in the index")) ==
        "mud cannot build it on its own: it requires the CMake package `Qt5`");
  CHECK(store_cannot_stand_in("x", error("`x` fetches `y` from https://e/y, which is nothing")) ==
        "mud cannot build it on its own: it fetches `y` from https://e/y");
  CHECK(store_cannot_stand_in("x", error("`x` needs `doxygen`, which is not installed")) ==
        "mud cannot build it on its own: it needs `doxygen`");
  CHECK(store_cannot_stand_in("x", mud::deps::machine_dependency_error("x", "qt").error()) ==
        "it requires `qt`, which comes from this machine");
  // Another package's failure, a source that cannot be fetched and a leak are not mended by it.
  CHECK_FALSE(store_cannot_stand_in("uvwasi", error("`libuv` installs a shared library: lib/x.so")));
  CHECK_FALSE(store_cannot_stand_in("x", error("building `y` failed")));
  CHECK_FALSE(store_cannot_stand_in("x", error("`x`: cannot fetch https://e/x.git")));
  CHECK_FALSE(store_cannot_stand_in("x", error("`x` installs /usr/lib/a.a, outside its prefix")));
}

// ---------------------------------------------------------------------------- versions

namespace {

// foo at 1.0, 2.0, 3.0 (withdrawn), 4.0-rc1 and 4.0, and bar at 1.0.
mud::Index versions_index() {
  mud::IndexEntry withdrawn = index_entry("foo", "3.0");
  withdrawn.withdrawn = "it breaks";
  auto index = mud::make_index({index_entry("foo", "4.0"), index_entry("foo", "1.0"), withdrawn,
                                index_entry("foo", "4.0-rc1"), index_entry("foo", "2.0"),
                                index_entry("bar", "1.0")});
  REQUIRE_MESSAGE(index, (index ? std::string() : index.error().message));
  return *index;
}

} // namespace

TEST_CASE("versions: the lowest one that is not lower than what is asked for, or the newest") {
  mud::Index index = versions_index();
  for (mud::IndexEntry& entry : index.entries) {
    entry.breaks_at = 0;
  }
  const auto chosen = [&](std::string_view minimum, std::string* passed_over = nullptr) {
    const auto entry = mud::deps::choose_version(index, "foo", minimum, passed_over);
    REQUIRE(entry);
    return (*entry)->version;
  };
  CHECK(chosen("") == "4.0");
  CHECK(chosen("*") == "4.0");
  CHECK(chosen("1") == "1.0");
  CHECK(chosen("1.0.1") == "2.0");
  CHECK(chosen("4.0-rc1") == "4.0-rc1");
  // Past one that is withdrawn, and past a pre-release that nobody named.
  std::string passed_over;
  CHECK(chosen("2.5", &passed_over) == "4.0");
  CHECK(passed_over.empty());
  CHECK(chosen("3.0", &passed_over) == "4.0");
  CHECK(passed_over == "`foo` 3.0 is withdrawn: it breaks; 4.0 is used");

  const auto higher = mud::deps::choose_version(index, "foo", "5");
  REQUIRE_FALSE(higher);
  CHECK(higher.error().message == "`foo` asks for version 5 or higher, but the index has 4.0");
  CHECK(higher.error().exit_code == mud::exit_usage);
  CHECK(*mud::deps::choose_version(index, "nothing", "1") == nullptr);

  // A pre-release is not taken for want of anything else: it has to be named.
  mud::IndexEntry old = index_entry("early", "1.0");
  old.withdrawn = "it breaks";
  const mud::Index early = index_of({old, index_entry("early", "2.0-rc1")});
  const auto unnamed = mud::deps::choose_version(early, "early", "");
  REQUIRE_FALSE(unnamed);
  CHECK(unnamed.error().message == "every version of `early` that is left is a pre-release");
  CHECK(unnamed.error().help == "name the one to use: 2.0-rc1");
  CHECK((*mud::deps::choose_version(early, "early", "2.0-rc1"))->version == "2.0-rc1");

  mud::IndexEntry only = index_entry("gone", "1.0");
  only.withdrawn = "it never worked";
  const mud::Index one = index_of({only});
  for (const char* minimum : {"", "1.0", "1"}) {
    const auto none = mud::deps::choose_version(one, "gone", minimum);
    REQUIRE_FALSE(none);
    CHECK(none.error().message.find("it never worked") != std::string::npos);
  }
}

TEST_CASE("versions: `add` takes the newest, or the version it names") {
  const mud::Index index = versions_index();
  const auto add = [&](const std::string& name) {
    return mud::deps::plan_add(add_request(name), "/work/app", {}, index, std::nullopt);
  };
  CHECK(add("foo")->version == "4.0");
  const auto named = add("foo@1");
  REQUIRE(named);
  CHECK(named->name == "foo");
  CHECK(named->version == "1.0");
  CHECK(add("foo@4.0-rc1")->version == "4.0-rc1");
  CHECK(add("foo@3.0").error().message == "`foo` 3.0 is withdrawn: it breaks");
  CHECK(add("foo@1.5").error().help == "it has 4.0, 4.0-rc1, 3.0 (withdrawn), 2.0, 1.0");
  CHECK_FALSE(add("foo@"));
  mud::AddEntry sourced = add_request("foo@1.0");
  sourced.git = "https://e/foo";
  CHECK_FALSE(mud::deps::plan_add(sourced, "/work/app", {}, index, std::nullopt));
}

TEST_CASE("versions: what fits together with a version, and what is beyond it") {
  const auto version = [](const std::string& number, const std::string& withdrawn = {}) {
    mud::IndexEntry entry = index_entry("lib", number);
    entry.withdrawn = withdrawn;
    return entry;
  };
  const mud::Index index = index_of({version("1.4"), version("1.6"), version("1.7", "it breaks"),
                                     version("2.0"), version("2.1"), version("3.0-rc1")});
  using mud::deps::choose_version;
  using mud::deps::updated_version;
  // A lowest version is not met by one beyond a breaking release.
  CHECK((*choose_version(index, "lib", "1.5"))->version == "1.6");
  CHECK((*choose_version(index, "lib", "1"))->version == "1.4");
  const auto none = choose_version(index, "lib", "1.8");
  REQUIRE_FALSE(none);
  CHECK(none.error().message == "the index has no version of `lib` from 1.8 on that code written for "
                                "it works with: the next one, 2.0, may break it");
  CHECK(none.error().help == "it has 3.0-rc1, 2.1, 2.0, 1.7 (withdrawn), 1.6, 1.4; name the one to use "
                             "in mud.toml");
  CHECK(none.error().exit_code == mud::exit_usage);
  CHECK(choose_version(index, "lib", "1.7").error().message == "`lib` 1.7 is withdrawn: it breaks");
  CHECK(choose_version(index, "lib", "4").error().message ==
        "`lib` asks for version 4 or higher, but the index has 2.1");

  const auto updated = [&](const std::string& pinned, const std::string& minimum) {
    const auto found = updated_version(index, "lib", pinned, minimum);
    return found ? (*found)->version : found.error().message;
  };
  CHECK(updated("", "") == "2.1");
  CHECK(updated("1.4", "") == "1.6");
  CHECK(updated("", "1.4") == "1.6");
  // The pin says where the project is, also beyond what mud.toml names; a raised mud.toml moves it.
  CHECK(updated("2.0", "1.4") == "2.1");
  CHECK(updated("1.4", "2.0") == "2.1");
  CHECK(updated("1.7", "1.7") == "`lib` 1.7 is withdrawn: it breaks");
  CHECK(updated("3.0-rc1", "") == "3.0-rc1");

  CHECK(mud::deps::version_beyond(index, "lib", "1.6")->version == "2.1");
  CHECK(mud::deps::version_beyond(index, "lib", "2.0") == nullptr);
  CHECK(mud::deps::version_beyond(index, "lib", "3.0-rc1") == nullptr);
}

TEST_CASE("versions: `add` beside a pin stays with it") {
  const mud::Index index = versions_index();
  const auto add = [&](const std::string& name, const std::string& beside) {
    return mud::deps::plan_add(add_request(name), "/work/app", {}, index, std::nullopt, beside);
  };
  CHECK(add("foo", "2.0")->version == "2.0");
  CHECK(add("foo@4.0", "2.0")->version == "4.0");
  CHECK(add("foo", "")->version == "4.0");
}

TEST_CASE("versions: two parts of a build that ask for what does not fit together") {
  const mud::Index index = versions_index();
  const mud::Error one =
      mud::deps::versions_apart(index, "foo", {"`b`", "2.0"}, {"mud.toml", "1.0"}, true);
  CHECK(one.message == "mud.toml asks for `foo` 1.0 and `b` for 2.0, and code written for one may not "
                       "work with the other");
  CHECK(one.help == "a build has one version of a library: use versions of the two that go together, "
                    "or build both with 2.0: mud update foo@2.0");
  const mud::Error other =
      mud::deps::versions_apart(index, "foo", {"`a`", "1.0"}, {"`b`", "2.0"}, false);
  CHECK(other.help == "a build has one version of a library: use versions of the two that go "
                      "together, or build both with 2.0: foo = \"2.0\" in [overrides] of mud.toml");

  // No version is named that the index does not have.
  CHECK(mud::deps::versions_apart(index, "foo", {"`a`", "1.0"}, {"`b`", "2.5"}, true).help ==
        "a build has one version of a library: use versions of the two that go together");

  mud::deps::ManifestDep entry = from_index("foo", "2.0");
  CHECK_FALSE(mud::deps::members_apart(index, entry));
  entry.asked = {{"a", "2.0"}, {"b", "2"}};
  CHECK_FALSE(mud::deps::members_apart(index, entry));
  entry.asked.emplace_back("c", "1.0");
  REQUIRE(mud::deps::members_apart(index, entry));
  CHECK(mud::deps::members_apart(index, entry)->message.starts_with(
      "`c` asks for `foo` 1.0 and `a` for 2.0, and"));
}

TEST_CASE("versions: a build takes one version of each library, and keeps what is pinned") {
  const mud::Index index = versions_index();
  const auto version = [&](const mud::deps::Minimums& minimums, const mud::Lockfile& lockfile) {
    const auto selection = mud::deps::select_versions(index, {}, minimums, lockfile, false);
    REQUIRE(selection);
    CHECK(selection->index.entries.size() == 2);
    return selection->index.find("foo")->version +
           (selection->kept.contains("foo") ? " kept" : "") +
           (selection->unproven.contains("foo") ? " unproven" : "");
  };
  CHECK(version({}, {}) == "4.0");
  CHECK(version({{"foo", "2.0"}}, {}) == "2.0");
  // What cannot be had is an error only when it is asked for.
  CHECK(version({{"foo", "9"}}, {}) == "4.0");

  const auto pinned = [&](const std::string& number, const std::string& commit = commit_a) {
    mud::Lockfile lockfile;
    lockfile.set(locked("foo", number, git("https://example.com/foo", "tag", number, commit)));
    return lockfile;
  };
  CHECK(version({}, pinned("1.0")) == "1.0 kept");
  CHECK(version({{"foo", "1.0"}}, pinned("2.0")) == "2.0 kept");
  CHECK(version({{"foo", "2.0"}}, pinned("1.0")) == "2.0");
  CHECK(version({}, pinned("3.0")) == "3.0 kept"); // withdrawn, and pinned
  // A version the index lacks, from its repository: its release, with the newest one's settings.
  CHECK(version({}, pinned("2.5")) == "4.0 kept");
  // From elsewhere: nothing to keep.
  mud::Lockfile elsewhere;
  elsewhere.set(locked("foo", "2.5", git("https://evil/foo", "tag", "2.5", commit_a)));
  CHECK(version({{"foo", "1.0"}}, elsewhere) == "1.0");

  // The recorded entry of such a version is used on the lockfile's word.
  mud::Lockfile recorded = pinned("2.5");
  recorded.packages[0].entry =
      "name = \"foo\"\nversion = \"2.5\"\ngit = \"https://example.com/foo\"\ntag = \"2.5\"\nrev = \"" +
      commit_a + "\"\n[options]\nOLD = true\n";
  const auto selection = mud::deps::select_versions(index, {}, {}, recorded, false);
  REQUIRE(selection);
  CHECK(selection->index.find("foo")->version == "2.5");
  CHECK(selection->index.find("foo")->settings.options.contains("OLD"));
  CHECK(selection->unproven.contains("foo"));
  // MUD_REGISTRY's folder answers instead of it.
  CHECK(mud::deps::select_versions(index, {}, {}, recorded, true)->index.find("foo")->version == "4.0");
}

TEST_CASE("versions: [overrides] settles one, also below what is pinned") {
  const mud::Index index = versions_index();
  const auto version = [&](const std::string& asked, const std::string& pinned) {
    mud::Lockfile lockfile;
    lockfile.set(locked("foo", pinned, git("https://example.com/foo", "tag", pinned, commit_a)));
    const std::vector<mud::deps::ManifestDep> entries{overriding(from_index("foo", asked))};
    const auto selection = mud::deps::select_versions(
        index, entries, mud::deps::minimums_of(entries), lockfile, false);
    REQUIRE(selection);
    const mud::IndexEntry* used = selection->index.find("foo");
    // The pin follows the version that was selected.
    const auto spec = mud::deps::combine("foo", &entries[0], used);
    REQUIRE(spec);
    const auto plan = mud::deps::plan_pin(*spec, &lockfile.packages[0]);
    REQUIRE(plan);
    CHECK(plan->warning.empty());
    CHECK(plan->package.version == used->version);
    return used->version + (selection->kept.contains("foo") ? " kept" : "");
  };
  CHECK(version("1.0", "2.0") == "1.0");
  CHECK(version("1", "1.0") == "1.0 kept");
  CHECK(version("4.0", "2.0") == "4.0");
  // One the index does not have, or has withdrawn, is a lowest version like any other.
  CHECK(version("1.5", "4.0") == "4.0 kept");
  CHECK(version("3.0", "4.0") == "4.0 kept");
  CHECK(version("3.0", "3.0") == "3.0 kept");
}

TEST_CASE("versions: a pin of a source of its own says nothing of the version that replaces it") {
  const mud::Index index = versions_index();
  mud::Lockfile lockfile;
  lockfile.set(locked("foo", "", git("https://example.com/fork", "tag", "v1", commit_b)));
  lockfile.packages[0].entry =
      "name = \"foo\"\nversion = \"2.0\"\ngit = \"https://example.com/foo\"\ntag = \"2.0\"\nrev = \"" +
      commit_a + "\"\n";
  const auto version = [&](const std::vector<mud::deps::ManifestDep>& entries) {
    const auto selection = mud::deps::select_versions(
        index, entries, mud::deps::minimums_of(entries), lockfile, false);
    REQUIRE(selection);
    return selection->index.find("foo")->version +
           (selection->settings_only.contains("foo") ? " settings" : "");
  };
  // Its settings go with that source, and with no other.
  CHECK(version({with_source("foo", git("https://example.com/fork", "tag", "v1"))}) == "2.0");
  CHECK(version({from_index("foo", "1.0")}) == "1.0");
  CHECK(version({from_index("foo", "4.0")}) == "4.0");
  CHECK(version({from_index("foo")}) == "4.0");
  // What a library of the graph says is not known yet.
  CHECK(version({}) == "2.0 settings");
}

TEST_CASE("versions: only the project's entries from the index ask for one") {
  const auto minimums = mud::deps::minimums_of(
      {from_index("a", "1.2"), from_index("b"), with_source("c", git("https://e/c")),
       from_index("d", "2.0-rc1")});
  CHECK(minimums == mud::deps::Minimums{{"a", "1.2"}, {"d", "2.0-rc1"}});
}

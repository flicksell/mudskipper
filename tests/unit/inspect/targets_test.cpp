#include "doctest/doctest.h"

#include <string>
#include <utility>
#include <vector>

#include "inspect/inspect.hpp"
#include "store/store.hpp"

using mud::DefaultRule;
using mud::DefaultTargets;
using mud::ExportedPackage;
using mud::ExportedTarget;

namespace {

ExportedTarget lib(std::string name, std::string type = "STATIC_LIBRARY") {
  return ExportedTarget{std::move(name), std::move(type), {}};
}

ExportedTarget alias_of(std::string name, std::string real, std::string type = "STATIC_LIBRARY") {
  return ExportedTarget{std::move(name), std::move(type), std::move(real)};
}

ExportedTarget exe(std::string name) { return ExportedTarget{std::move(name), "EXECUTABLE", {}}; }

ExportedPackage pkg(std::string find, std::vector<ExportedTarget> targets) {
  return ExportedPackage{std::move(find), false, "lib/cmake", std::move(targets)};
}

} // namespace

TEST_CASE("default_targets returns none when no library targets are exported") {
  SUBCASE("no packages") {
    const DefaultTargets result = mud::default_targets("foo", {}, {});
    CHECK(result.rule == DefaultRule::none);
    CHECK(result.targets.empty());
  }
  SUBCASE("empty target list") {
    const DefaultTargets result = mud::default_targets("foo", {}, {pkg("foo", {})});
    CHECK(result.rule == DefaultRule::none);
    CHECK(result.targets.empty());
  }
  SUBCASE("only executable targets, even if named after the package") {
    const DefaultTargets result =
        mud::default_targets("foo", {"Foo"}, {pkg("Foo", {exe("Foo::Foo"), exe("foo")})});
    CHECK(result.rule == DefaultRule::none);
    CHECK(result.targets.empty());
  }
}

TEST_CASE("default_targets clause 2 picks the sole library target") {
  SUBCASE("single library target of any library type") {
    for (const std::string type : {"STATIC_LIBRARY", "SHARED_LIBRARY", "INTERFACE_LIBRARY",
                                   "UNKNOWN_LIBRARY", "MODULE_LIBRARY", "OBJECT_LIBRARY"}) {
      CAPTURE(type);
      const DefaultTargets result =
          mud::default_targets("curl", {"CURL"}, {pkg("CURL", {lib("CURL::libcurl_static", type)})});
      CHECK(result.rule == DefaultRule::only_library);
      CHECK(result.targets == std::vector<std::string>{"CURL::libcurl_static"});
    }
  }
  SUBCASE("executables are not counted") {
    const DefaultTargets result = mud::default_targets(
        "ogg", {"Ogg"}, {pkg("Ogg", {exe("ogg-tool"), lib("Ogg::ogg"), exe("ogg-check")})});
    CHECK(result.rule == DefaultRule::only_library);
    CHECK(result.targets == std::vector<std::string>{"Ogg::ogg"});
  }
  SUBCASE("aliases are not counted") {
    const DefaultTargets result = mud::default_targets(
        "foo", {},
        {pkg("foo", {lib("foo::foo_static"), alias_of("foo::foo", "foo::foo_static")})});
    CHECK(result.rule == DefaultRule::only_library);
    CHECK(result.targets == std::vector<std::string>{"foo::foo_static"});
  }
  SUBCASE("duplicate target across two exported packages is counted once") {
    const DefaultTargets result = mud::default_targets(
        "zlib", {"ZLIB"},
        {pkg("zlib", {lib("ZLIB::ZLIB")}), pkg("ZLIB", {lib("ZLIB::ZLIB")})});
    CHECK(result.rule == DefaultRule::only_library);
    CHECK(result.targets == std::vector<std::string>{"ZLIB::ZLIB"});
  }
}

TEST_CASE("default_targets clause 3 matches package name then find names") {
  SUBCASE("<name>::<name> matched case-insensitively") {
    const DefaultTargets result = mud::default_targets(
        "fmt", {}, {pkg("fmt", {lib("fmt::fmt"), lib("fmt::fmt-header-only", "INTERFACE_LIBRARY")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"fmt::fmt"});
  }
  SUBCASE("matches an ALIAS library target when multiple libraries exist") {
    const DefaultTargets result = mud::default_targets(
        "sdl3", {"SDL3"},
        {pkg("SDL3", {lib("SDL3::Headers", "INTERFACE_LIBRARY"),
                      alias_of("SDL3::SDL3", "SDL3::SDL3-static"), lib("SDL3::SDL3-static"),
                      lib("SDL3::SDL3_test")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"SDL3::SDL3"});
  }
  SUBCASE("prefers <X>::<X> over unqualified <X>") {
    const DefaultTargets result = mud::default_targets(
        "foo", {}, {pkg("foo", {lib("foo"), lib("Foo::Foo"), lib("foo::extra")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"Foo::Foo"});
  }
  SUBCASE("falls back to unqualified <X> when <X>::<X> is absent") {
    const DefaultTargets result = mud::default_targets(
        "gflags", {}, {pkg("gflags", {lib("gflags"), lib("gflags_nothreads")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"gflags"});
  }
  SUBCASE("uses find names in order after package name") {
    const std::vector<ExportedPackage> pkgs = {
        pkg("First", {lib("First::first"), lib("First::extra")}),
        pkg("Second", {lib("Second::Second")}),
    };
    const DefaultTargets first_wins = mud::default_targets("mylib", {"First", "Second"}, pkgs);
    CHECK(first_wins.rule == DefaultRule::named);
    CHECK(first_wins.targets == std::vector<std::string>{"First::first"});

    const DefaultTargets second_wins = mud::default_targets("mylib", {"Second", "First"}, pkgs);
    CHECK(second_wins.rule == DefaultRule::named);
    CHECK(second_wins.targets == std::vector<std::string>{"Second::Second"});
  }
  SUBCASE("package name takes precedence over find names") {
    const DefaultTargets result = mud::default_targets(
        "freetype", {"PNG"},
        {pkg("freetype", {lib("freetype"), lib("PNG::PNG")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"freetype"});
  }
  SUBCASE("skips an executable named <X> and continues to matching library") {
    const DefaultTargets result = mud::default_targets(
        "libpng", {"PNG"},
        {pkg("PNG", {exe("libpng"), lib("PNG::PNG"), lib("PNG::png_static")})});
    CHECK(result.rule == DefaultRule::named);
    CHECK(result.targets == std::vector<std::string>{"PNG::PNG"});
  }
  SUBCASE("does not match arbitrary CMake packages installed in the same prefix") {
    // Regression from spike: protobuf installs utf8_range alongside protobuf::libprotobuf.
    const DefaultTargets result = mud::default_targets(
        "protobuf", {},
        {pkg("protobuf", {lib("protobuf::libprotobuf"), lib("protobuf::libprotobuf-lite")}),
         pkg("utf8_range", {lib("utf8_range::utf8_range")})});
    CHECK(result.rule == DefaultRule::none);
    CHECK(result.targets.empty());
  }
}

TEST_CASE("default_targets clause 4 returns none when multiple libraries match nothing") {
  const DefaultTargets result = mud::default_targets(
      "zstd", {},
      {pkg("zstd", {lib("zstd::libzstd_static"), lib("zstd::libzstd_shared", "SHARED_LIBRARY")})});
  CHECK(result.rule == DefaultRule::none);
  CHECK(result.targets.empty());
}

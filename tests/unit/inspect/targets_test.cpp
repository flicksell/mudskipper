#include "doctest/doctest.h"

#include <string>
#include <string_view>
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
    CHECK(result.rule == DefaultRule::spelled);
    CHECK(result.targets == std::vector<std::string>{"protobuf::libprotobuf"});
  }
}

TEST_CASE("default_targets clause 4 takes the one target that is the name but for its spelling") {
  const auto chosen = [](std::string_view name, const std::vector<std::string>& find,
                         std::vector<ExportedTarget> targets) {
    const DefaultTargets result = mud::default_targets(name, find, {pkg("X", std::move(targets))});
    CHECK((result.rule == DefaultRule::spelled) == !result.targets.empty());
    return result.targets.empty() ? std::string() : result.targets.front();
  };
  CHECK(chosen("zstd", {}, {lib("zstd::libzstd_static"),
                            lib("zstd::libzstd_shared", "SHARED_LIBRARY")}) ==
        "zstd::libzstd_static");
  // Of the two that zstd exports, the one it names for its users.
  CHECK(chosen("zstd", {}, {lib("zstd::libzstd", "INTERFACE_LIBRARY"),
                            lib("zstd::libzstd_static")}) == "zstd::libzstd");
  CHECK(chosen("curl", {}, {lib("CURL::OpenSSL_Crypto"), lib("CURL::libcurl_static"),
                            alias_of("CURL::libcurl", "CURL::libcurl_static")}) ==
        "CURL::libcurl_static");
  CHECK(chosen("c-ares", {"Libcares"}, {lib("c-ares::cares"), lib("c-ares::other")}) ==
        "c-ares::cares");
  CHECK(chosen("hdf5", {}, {lib("hdf5-static"), lib("hdf5_hl-static")}) == "hdf5-static");
  CHECK(chosen("mongo-cxx-driver", {"mongocxx", "bsoncxx"},
               {lib("mongo::bsoncxx_static"), lib("mongo::mongocxx_static")}) ==
        "mongo::mongocxx_static");
  // The name of the whole target, as Qt's packages have it.
  CHECK(chosen("qtsvg", {"Qt6Svg", "Qt6SvgWidgets"}, {lib("Qt6::Svg"), lib("Qt6::SvgWidgets")}) ==
        "Qt6::Svg");
  // Two are no choice, and neither is an executable or a name that is something else.
  CHECK(chosen("foo", {}, {lib("a::libfoo"), lib("b::foo-")}).empty());
  CHECK(chosen("foo", {}, {exe("x::libfoo"), lib("x::foobar"), lib("x::other")}).empty());
  CHECK(chosen("foo", {}, {lib("a::foo_static"), lib("b::libfoo-static")}).empty());
  CHECK(chosen("lib", {}, {lib("x::a"), lib("x::static")}).empty());
}

TEST_CASE("default_targets clause 5 returns none when multiple libraries match nothing") {
  const DefaultTargets result = mud::default_targets(
      "pcre2", {}, {pkg("pcre2", {lib("pcre2::pcre2-8-static"), lib("pcre2::pcre2-posix-static")})});
  CHECK(result.rule == DefaultRule::none);
  CHECK(result.targets.empty());
}

TEST_CASE("select_targets applies rule 1 over default_targets") {
  const std::vector<ExportedPackage> pkgs = {
      pkg("abseil", {lib("absl::strings"), lib("absl::flat_hash_map"),
                     alias_of("absl::absl", "absl::strings"), exe("absl::tool")}),
  };

  SUBCASE("returns configured targets in order when every name is exported") {
    const auto chosen = mud::select_targets("abseil", {}, pkgs,
                                            {"absl::flat_hash_map", "absl::strings"});
    REQUIRE(chosen.has_value());
    CHECK(*chosen == std::vector<std::string>{"absl::flat_hash_map", "absl::strings"});
  }

  SUBCASE("accepts an exported ALIAS target") {
    const auto chosen = mud::select_targets("abseil", {}, pkgs, {"absl::absl"});
    REQUIRE(chosen.has_value());
    CHECK(*chosen == std::vector<std::string>{"absl::absl"});
  }

  SUBCASE("configured targets override rules 2 and 3") {
    const std::vector<ExportedPackage> single = {pkg("foo", {lib("foo::foo"), lib("foo::alt")})};
    const auto chosen = mud::select_targets("foo", {"Foo"}, single, {"foo::alt"});
    REQUIRE(chosen.has_value());
    CHECK(*chosen == std::vector<std::string>{"foo::alt"});
  }

  SUBCASE("empty configured list falls back to rules 2 to 5") {
    const auto sole = mud::select_targets("curl", {"CURL"},
                                          {pkg("CURL", {lib("CURL::libcurl_static")})}, {});
    REQUIRE(sole.has_value());
    CHECK(*sole == std::vector<std::string>{"CURL::libcurl_static"});

    const auto named = mud::select_targets("abseil", {"absl"}, pkgs, {});
    REQUIRE(named.has_value());
    CHECK(*named == std::vector<std::string>{"absl::absl"});

    const auto none = mud::select_targets("abseil", {}, pkgs, {});
    REQUIRE(none.has_value());
    CHECK(none->empty());
  }

  SUBCASE("unknown target fails, names package and target, and lists exported library targets") {
    const auto err =
        mud::select_targets("abseil", {}, pkgs, {"absl::strings", "absl::missing"});
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().exit_code == mud::exit_failure);
    CHECK(err.error().message.find("`abseil`") != std::string::npos);
    CHECK(err.error().message.find("`absl::missing`") != std::string::npos);
    CHECK(err.error().message.find("absl::strings") != std::string::npos);
    CHECK(err.error().message.find("absl::flat_hash_map") != std::string::npos);
    CHECK(err.error().message.find("absl::tool") == std::string::npos);
    CHECK(err.error().help.find("targets = [") != std::string::npos);
  }

  SUBCASE("matching is case-sensitive") {
    const auto err = mud::select_targets("abseil", {}, pkgs, {"ABSL::STRINGS"});
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().message.find("`ABSL::STRINGS`") != std::string::npos);
    CHECK(err.error().message.find("absl::strings") != std::string::npos);
  }

  SUBCASE("caps exported library target list at 20 and appends remaining count") {
    std::vector<ExportedTarget> many;
    for (int i = 0; i < 23; ++i) {
      std::string suffix = (i < 10 ? "0" : "") + std::to_string(i);
      many.push_back(lib("boost::lib" + suffix));
    }
    const auto err =
        mud::select_targets("boost", {}, {pkg("Boost", std::move(many))}, {"boost::nope"});
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().message.find("boost::lib00") != std::string::npos);
    CHECK(err.error().message.find("boost::lib19") != std::string::npos);
    CHECK(err.error().message.find("boost::lib20") == std::string::npos);
    CHECK(err.error().message.find("and 3 more") != std::string::npos);
  }

  SUBCASE("reports no library target when only executables or no targets are exported") {
    const auto err = mud::select_targets("tool", {}, {pkg("Tool", {exe("Tool::cli")})},
                                         {"Tool::missing"});
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().message.find("no library target") != std::string::npos);
    CHECK(err.error().help.find("targets = [") != std::string::npos);
  }
}

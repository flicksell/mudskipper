#include "doctest/doctest.h"

#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../util/test_support.hpp"
#include "deps/deps.hpp"
#include "deps/plan.hpp"

namespace {

mud::ExportedPackage exported(std::string find, std::vector<std::string> targets,
                              bool module_mode = false) {
  mud::ExportedPackage package;
  package.find = std::move(find);
  package.module_mode = module_mode;
  package.config_dir = module_mode ? "" : "lib/cmake/" + package.find;
  for (std::string& name : targets) {
    package.targets.push_back(mud::ExportedTarget{std::move(name), "STATIC_LIBRARY", ""});
  }
  return package;
}

mud::ResolvedPackage resolved(std::string name, std::vector<std::string> deps,
                              std::vector<mud::ExportedPackage> packages,
                              std::vector<std::string> link) {
  mud::ResolvedPackage package;
  package.name = name;
  package.prefix = "/home/store/" + name;
  package.deps = std::move(deps);
  package.meta.packages = std::move(packages);
  package.meta.default_targets = link;
  package.link_targets = std::move(link);
  return package;
}

// app depends on fmt, libpng and sdl3-image; sdl3-image on libpng and sdl3; libpng on zlib;
// catch2 is a dev dependency.
mud::Graph sample() {
  mud::Graph graph;
  graph.packages = {
      resolved("catch2", {}, {exported("Catch2", {"Catch2::Catch2"})}, {"Catch2::Catch2"}),
      resolved("fmt", {}, {exported("fmt", {"fmt::fmt"})}, {"fmt::fmt"}),
      resolved("sdl3", {}, {exported("SDL3", {"SDL3::SDL3"})}, {"SDL3::SDL3"}),
      resolved("zlib", {}, {exported("ZLIB", {"ZLIB::ZLIB"}, true)}, {"ZLIB::ZLIB"}),
      resolved("libpng", {"zlib"}, {exported("PNG", {"PNG::PNG"})}, {"PNG::PNG"}),
      resolved("sdl3-image", {"libpng", "sdl3"},
               {exported("SDL3_image", {"SDL3_image::SDL3_image"})},
               {"SDL3_image::SDL3_image"}),
  };
  graph.packages[4].meta.pkgconfig_dirs = {"lib/pkgconfig"};
  graph.roots = {"fmt", "sdl3-image"};
  graph.dev_roots = {"catch2", "libpng"};
  return graph;
}

std::map<std::string, std::vector<std::string>> edges(const mud::Graph& graph) {
  std::map<std::string, std::vector<std::string>> out;
  for (const auto& package : graph.packages) {
    out[package.name] = package.deps;
  }
  return out;
}

} // namespace

TEST_CASE("order: build order puts dependencies first, ties by name") {
  const auto order = mud::deps::build_order(edges(sample()), {"sdl3-image", "fmt"});
  CHECK(order == std::vector<std::string>{"fmt", "sdl3", "zlib", "libpng", "sdl3-image"});
}

TEST_CASE("order: link order puts dependents first, ties by name") {
  const auto order = mud::deps::link_order(edges(sample()), {"sdl3-image", "fmt"});
  CHECK(order == std::vector<std::string>{"fmt", "sdl3-image", "libpng", "sdl3", "zlib"});
}

TEST_CASE("link plan: the whole closure of [dependencies] is linked, dependents first") {
  const mud::LinkPlan plan = mud::link_plan(sample());
  CHECK(plan.targets == std::vector<std::string>{"fmt::fmt", "SDL3_image::SDL3_image",
                                                 "PNG::PNG", "SDL3::SDL3", "ZLIB::ZLIB"});
  // libpng is in both tables; what [dependencies] already links is not repeated.
  CHECK(plan.dev_targets == std::vector<std::string>{"Catch2::Catch2"});
  REQUIRE(plan.finds.size() == 6);
  // Dependencies first, in the mode the entry's metadata says.
  CHECK(plan.finds[0].name == "Catch2");
  CHECK(plan.finds[3].name == "ZLIB");
  CHECK(plan.finds[3].module_mode);
  CHECK(plan.finds[4].name == "PNG");
  CHECK(plan.finds[5].name == "SDL3_image");
}

TEST_CASE("link plan: of a part of the project, by its own dependencies") {
  const mud::LinkPlan plan = mud::link_plan(sample(), {"libpng", "not-on-this-system"}, {"fmt"});
  CHECK(plan.targets == std::vector<std::string>{"PNG::PNG", "ZLIB::ZLIB"});
  CHECK(plan.dev_targets == std::vector<std::string>{"fmt::fmt"});
}

TEST_CASE("link plan: prefixes and .pc folders follow the graph order") {
  const mud::Graph graph = sample();
  const auto prefixes = mud::prefixes(graph);
  REQUIRE(prefixes.size() == 6);
  CHECK(prefixes[0] == std::filesystem::path("/home/store/catch2"));
  CHECK(mud::pkgconfig_dirs(graph) ==
        std::vector<std::filesystem::path>{"/home/store/libpng/lib/pkgconfig"});
  CHECK(graph.find("zlib") == &graph.packages[3]);
  CHECK(graph.find("nosuch") == nullptr);
}

TEST_CASE("targets: the `targets` setting wins and must name exported targets") {
  mud::EntryMeta meta;
  meta.packages = {exported("absl", {"absl::base", "absl::strings"})};
  mud::Settings settings;
  settings.targets = {"absl::strings"};
  const auto chosen = mud::deps::link_targets("abseil", settings, meta, true);
  REQUIRE(chosen);
  CHECK(*chosen == std::vector<std::string>{"absl::strings"});

  settings.targets = {"absl::nope"};
  const auto unknown = mud::deps::link_targets("abseil", settings, meta, false);
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message ==
        "`abseil` does not export the target `absl::nope`; it exports absl::base, absl::strings");
  CHECK(unknown.error().exit_code == mud::exit_failure);
}

TEST_CASE("targets: a root without a default target is an error that shows the line to add") {
  mud::EntryMeta meta;
  std::vector<std::string> names;
  for (int i = 0; i < 25; ++i) {
    names.push_back("boost::lib" + std::to_string(100 + i));
  }
  meta.packages = {exported("Boost", names)};
  const auto none = mud::deps::link_targets("boost", {}, meta, true);
  REQUIRE_FALSE(none);
  CHECK(none.error().message.find("has no default target") != std::string::npos);
  CHECK(none.error().message.find("boost::lib119") != std::string::npos);
  CHECK(none.error().message.find("boost::lib120") == std::string::npos);
  CHECK(none.error().message.find("and 5 more") != std::string::npos);
  CHECK(none.error().help.find("targets = [\"boost::lib100\"]") != std::string::npos);
  // The library's author can set it once, for every project, in the library's own file.
  CHECK(none.error().help.find("mud-package.toml") != std::string::npos);

  // Any other package with no target is linked through whatever depends on it.
  const auto transitive = mud::deps::link_targets("boost", {}, meta, false);
  REQUIRE(transitive);
  CHECK(transitive->empty());
}

TEST_CASE("hook: a package's names, config folders and what it was built against") {
  const mud::Graph graph = sample();
  mud::ResolvedPackage png = graph.packages[4];
  png.settings.find = {"PNG", "libpng16"};
  png.settings.module_only = {"libpng16"};
  png.settings.aliases = {{"png", "PNG::PNG"}};
  png.urls = {{"github.com/pnggroup/libpng"}};
  const mud::KnownPackage known = mud::deps::known_package(png, {&graph.packages[3]});
  CHECK(known.name == "libpng");
  CHECK(known.prefix == std::filesystem::path("/home/store/libpng"));
  REQUIRE(known.names.size() == 3);
  CHECK(known.names[0].find == "PNG");
  CHECK(known.names[0].config_dir == std::filesystem::path("/home/store/libpng/lib/cmake/PNG"));
  CHECK(known.names[1].find == "libpng16");
  CHECK(known.names[1].module_only);
  CHECK(known.names[2].find == "libpng");
  CHECK(known.names[2].config_dir.empty());
  CHECK(known.built_against == std::vector<std::string>{"ZLIB"});
  CHECK(known.urls == std::vector<mud::KnownUrl>{{"github.com/pnggroup/libpng"}});
  CHECK(known.aliases.at("png") == "PNG::PNG");
}

TEST_CASE("hook: a static target is known by the plain name of the shared one too") {
  mud::ResolvedPackage mixer;
  mixer.name = "mixer";
  mixer.settings.aliases = {{"C::c", "C::other"}};
  mixer.meta.packages = {{"Mixer", false, "lib/cmake/Mixer",
                          {{"A::a-static", "STATIC_LIBRARY", ""}, {"B::b", "STATIC_LIBRARY", ""},
                           {"B::b_static", "STATIC_LIBRARY", ""}, {"C::c_static", "STATIC_LIBRARY", ""},
                           {"plain-static", "STATIC_LIBRARY", ""}}}};
  CHECK(mud::deps::known_package(mixer, {}).aliases ==
        std::map<std::string, std::string>{{"A::a", "A::a-static"}, {"C::c", "C::other"}});
}

TEST_CASE("hook: a find name that differs from the package name only in case is kept") {
  mud::ResolvedPackage zlib;
  zlib.name = "zlib";
  zlib.settings.find = {"ZLIB"};
  zlib.settings.module_only = {"ZLIB"};
  const auto names = mud::deps::known_names(zlib);
  REQUIRE(names.size() == 1);
  CHECK(names[0].find == "ZLIB"); // CMake's FindZLIB.cmake: the spelling matters on Linux
  CHECK(names[0].module_only);
}

TEST_CASE("hook: a second config file does not take a name from the package that owns it") {
  mud::ResolvedPackage pkga =
      resolved("pkga", {}, {exported("PkgA", {"PkgA::a"}), exported("Secondary", {"S::s"})},
               {"PkgA::a"});
  pkga.settings.find = {"PkgA"};
  mud::ResolvedPackage secondary =
      resolved("secondary", {}, {exported("Secondary", {"Secondary::Secondary"})},
               {"Secondary::Secondary"});
  secondary.settings.find = {"Secondary"};
  const std::map<std::string, const mud::ResolvedPackage*> all{{"pkga", &pkga},
                                                               {"secondary", &secondary}};
  const auto names = [](const mud::KnownPackage& known) {
    std::vector<std::string> out;
    for (const auto& name : known.names) {
      out.push_back(name.find);
    }
    return out;
  };

  const auto both = mud::deps::known_packages({&pkga, &secondary}, all);
  REQUIRE(both.size() == 2);
  CHECK(names(both[0]) == std::vector<std::string>{"PkgA"});
  CHECK(names(both[1]) == std::vector<std::string>{"Secondary"});

  // Without the owner in the same hook state the name stays with the package that has it.
  const auto alone = mud::deps::known_packages({&pkga}, all);
  REQUIRE(alone.size() == 1);
  CHECK(names(alone[0]) == std::vector<std::string>{"PkgA", "Secondary"});
}

TEST_CASE("targets: a package of CMake modules has nothing to link, which is no error") {
  mud::EntryMeta meta;
  meta.packages = {exported("ECM", {})};
  const auto none = mud::deps::link_targets("extra-cmake-modules", {}, meta, true);
  REQUIRE(none);
  CHECK(none->empty());
}

TEST_CASE("targets: one whose package does not load says what it lacks") {
  mud::EntryMeta meta;
  meta.packages = {exported("Qt6Core", {"Qt6::Core"})};
  meta.broken_configs = {
      {"Qt6Dbus", "Qt6Dbus could not be found because dependency DBus1 could not be found", {}},
      {"Qt6Gui",
       "CMake Error at /store/qt/Qt6GuiConfig.cmake:12 (message):\n  XKB is not here\n", {}}};
  mud::Settings settings;
  settings.targets = {"Qt6::Gui"};
  const auto failed = mud::deps::link_targets("qt", settings, meta, true);
  REQUIRE_FALSE(failed);
  CHECK(failed.error().message ==
        "`qt` does not export the target `Qt6::Gui`; it exports Qt6::Core. Its CMake package "
        "Qt6Gui does not load: XKB is not here");
}

TEST_CASE("machine_identity tells a Vulkan SDK by what is in it, not only by where it is") {
  test::TempDir temp;
  const std::filesystem::path sdk = temp.path / "sdk";
  const auto identity = [&] { return mud::machine_identity("$VULKAN_SDK", temp.path / "home"); };
  const test::ScopedEnv env("VULKAN_SDK", sdk.string());
  CHECK(identity() == sdk.string()); // it is not there: its name is all there is to tell

  const std::filesystem::path header = sdk / "include" / "vulkan" / "vulkan_core.h";
  test::put(header, "#define VK_HEADER_VERSION 1\n");
  const std::string first = identity();
  CHECK(first != sdk.string());
  CHECK(identity() == first);
  test::put(header, "#define VK_HEADER_VERSION 2\n"); // of the same size
  const std::string second = identity();
  CHECK(second != first);
  for (const char* loader : {"libvulkan.dylib", "libvulkan.so", "vulkan-1.lib"}) {
    CAPTURE(loader);
    const std::string before = identity();
    test::put(sdk / "lib" / loader, "one");
    const std::string with = identity();
    CHECK(with != before);
    test::put(sdk / "lib" / loader, "two");
    CHECK(identity() != with);
  }

  const test::ScopedEnv unset("VULKAN_SDK", std::nullopt);
  CHECK(identity().empty());
}

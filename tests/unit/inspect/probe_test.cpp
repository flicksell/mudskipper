// Target discovery probe against the real dependency hook: real CMake configures against
// stand-in installed packages in a temporary folder. Rules: docs/contracts/interception.md.
#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"
#include "intercept/intercept.hpp"
#include "store/store.hpp"
#include "toolchain/toolchain.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

struct ProbeEnv {
  mud::Tools tools;
  fs::path toolchain_file;
  std::string build_type;
  std::map<std::string, std::string> environment;
  fs::path hook_file;
};

// Detects the host compiler once for all probe tests, writes a real toolchain file and installs
// the embedded hook under `root`.
ProbeEnv make_env(const fs::path& root) {
  static const mud::Compiler compiler = [] {
    const auto detected = mud::detect_compiler();
    REQUIRE_MESSAGE(detected.has_value(),
                    (detected ? std::string{} : detected.error().message));
    return *detected;
  }();

  ProbeEnv env;
  env.tools.cmake = MUD_TEST_CMAKE;
  env.tools.ninja = MUD_TEST_NINJA;

  const mud::Profile profile =
      mud::make_profile(compiler, env.tools, mud::ProfileName::dev, 20, true);
  env.toolchain_file = root / "toolchain.cmake";
  test::put(env.toolchain_file, mud::toolchain_file(profile));
  env.build_type = profile.build_type;
  env.environment = mud::build_environment(compiler);
  for (const auto& [k, v] : mud::offline_environment(root / "home")) {
    env.environment[k] = v;
  }
  const auto hook_env = mud::hook_environment(root / "home", {});
  REQUIRE(hook_env.has_value());
  for (const auto& [k, v] : *hook_env) {
    env.environment[k] = v;
  }

  const auto hook = mud::install_hook(root / "home");
  REQUIRE(hook.has_value());
  env.hook_file = *hook;
  return env;
}

mud::ProbeRequest make_request(const ProbeEnv& env, const fs::path& work_dir,
                               mud::KnownPackage entry, mud::HookState visible = {}) {
  mud::ProbeRequest req;
  req.tools = env.tools;
  req.toolchain_file = env.toolchain_file;
  req.build_type = env.build_type;
  req.environment = env.environment;
  req.hook_file = env.hook_file;
  req.work_dir = work_dir;
  req.entry = std::move(entry);
  req.visible = std::move(visible);
  return req;
}

// Writes `<prefix>/lib/cmake/<name>/<name>Config.cmake` and a matching version file.
fs::path write_config_package(const fs::path& prefix, const std::string& name,
                              const std::string& version, const std::string& body) {
  const fs::path dir = prefix / "lib" / "cmake" / name;
  test::put(dir / (name + "Config.cmake"), body);
  test::put(dir / (name + "ConfigVersion.cmake"),
            "set(PACKAGE_VERSION \"" + version + "\")\n"
            "set(PACKAGE_VERSION_COMPATIBLE TRUE)\n");
  return dir;
}

// Writes `<prefix>/lib/cmake/<dir_name>/<lower_name>-config.cmake` and a matching version file.
fs::path write_lower_config_package(const fs::path& prefix, const std::string& dir_name,
                                    const std::string& lower_name, const std::string& version,
                                    const std::string& body) {
  const fs::path dir = prefix / "lib" / "cmake" / dir_name;
  test::put(dir / (lower_name + "-config.cmake"), body);
  test::put(dir / (lower_name + "-config-version.cmake"),
            "set(PACKAGE_VERSION \"" + version + "\")\n"
            "set(PACKAGE_VERSION_COMPATIBLE TRUE)\n");
  return dir;
}

std::string define_imported(const std::string& target, const std::string& kind = "STATIC",
                            bool global = false) {
  std::string out = "if(NOT TARGET " + target + ")\n";
  if (kind == "EXECUTABLE") {
    out += "  add_executable(" + target + " IMPORTED" + (global ? " GLOBAL" : "") + ")\n";
  } else {
    out += "  add_library(" + target + " " + kind + " IMPORTED" + (global ? " GLOBAL" : "") +
           ")\n";
  }
  out += "endif()\n";
  return out;
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("probe discovers a single config package with one target") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "alpha";
  write_config_package(prefix, "Alpha", "1.2.0", define_imported("Alpha::alpha", "STATIC"));
  // Version files in alternate spellings must be ignored.
  test::put(prefix / "lib" / "cmake" / "Alpha" / "AlphaVersionConfig.cmake",
            "message(FATAL_ERROR \"version file must not be probed\")\n");

  mud::KnownPackage entry;
  entry.name = "alpha";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"alpha", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  const mud::ExportedPackage& pkg = result->packages[0];
  CHECK(pkg.find == "Alpha");
  CHECK_FALSE(pkg.module_mode);
  CHECK(pkg.config_dir == "lib/cmake/Alpha");
  CHECK(pkg.targets == std::vector<mud::ExportedTarget>{
                           mud::ExportedTarget{"Alpha::alpha", "STATIC_LIBRARY", ""}});
}

TEST_CASE("probe keeps packages whose names end in \"version\"") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "boost";
  write_lower_config_package(prefix, "boost_conversion-1.93.0", "boost_conversion", "1.93.0",
                             define_imported("Boost::conversion", "INTERFACE"));

  mud::KnownPackage entry;
  entry.name = "boost";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"boost", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].find == "boost_conversion");
}

TEST_CASE("probe discovers several targets and an ALIAS target") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "widget";
  const std::string body =
      define_imported("Widget::widget-static", "STATIC", /*global=*/true) +
      define_imported("Widget::Headers", "INTERFACE") +
      define_imported("Widget::tool", "EXECUTABLE") +
      "if(NOT TARGET Widget::Widget)\n"
      "  add_library(Widget::Widget ALIAS Widget::widget-static)\n"
      "endif()\n"
      "if(NOT TARGET widget)\n"
      "  add_library(widget ALIAS Widget::widget-static)\n"
      "endif()\n";
  write_config_package(prefix, "Widget", "2.0.0", body);

  mud::KnownPackage entry;
  entry.name = "widget";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"widget", {}, false}, mud::KnownName{"Widget", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  const mud::ExportedPackage& pkg = result->packages[0];
  CHECK(pkg.find == "Widget");
  CHECK_FALSE(pkg.module_mode);
  CHECK(pkg.config_dir == "lib/cmake/Widget");
  CHECK(pkg.targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"Widget::Headers", "INTERFACE_LIBRARY", ""},
            mud::ExportedTarget{"Widget::Widget", "STATIC_LIBRARY", "Widget::widget-static"},
            mud::ExportedTarget{"Widget::tool", "EXECUTABLE", ""},
            mud::ExportedTarget{"Widget::widget-static", "STATIC_LIBRARY", ""},
            mud::ExportedTarget{"widget", "STATIC_LIBRARY", "Widget::widget-static"},
        });
}

TEST_CASE("probe discovers two packages in one prefix and assigns aliases to the owner") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "bundle";
  write_config_package(prefix, "CorePkg", "1.0.0",
                       define_imported("CorePkg::core_impl", "STATIC", /*global=*/true) +
                           "if(NOT TARGET CorePkg::CorePkg)\n"
                           "  add_library(CorePkg::CorePkg ALIAS CorePkg::core_impl)\n"
                           "endif()\n");
  write_lower_config_package(prefix, "extra", "extrapkg", "1.0.0",
                             "include(CMakeFindDependencyMacro)\n"
                             "find_dependency(CorePkg)\n" +
                                 define_imported("ExtraPkg::extra", "INTERFACE"));

  mud::KnownPackage entry;
  entry.name = "bundle";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"bundle", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 2);

  // Sorted by `find`: "CorePkg" < "extrapkg".
  CHECK(result->packages[0].find == "CorePkg");
  CHECK_FALSE(result->packages[0].module_mode);
  CHECK(result->packages[0].config_dir == "lib/cmake/CorePkg");
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"CorePkg::CorePkg", "STATIC_LIBRARY", "CorePkg::core_impl"},
            mud::ExportedTarget{"CorePkg::core_impl", "STATIC_LIBRARY", ""},
        });

  CHECK(result->packages[1].find == "extrapkg");
  CHECK_FALSE(result->packages[1].module_mode);
  CHECK(result->packages[1].config_dir == "lib/cmake/extra");
  CHECK(result->packages[1].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"ExtraPkg::extra", "INTERFACE_LIBRARY", ""}});
}

TEST_CASE("probe skips a broken config for a Module-only name and probes via Find module") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "zlib";
  // A broken config file that would fail if Config mode were attempted.
  write_config_package(prefix, "ZLIB", "1.3.1",
                       "message(FATAL_ERROR \"module-only config must not be loaded\")\n");
  // What CMake's FindZLIB.cmake looks for under ZLIB_ROOT.
  test::put(prefix / "include" / "zlib.h", "#define ZLIB_VERSION \"1.3.1\"\n");
  test::put(prefix / "lib" / "libz.a", "!<arch>\n");

  mud::KnownPackage entry;
  entry.name = "zlib";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"zlib", {}, false}, mud::KnownName{"ZLIB", {}, true}};

  const fs::path work_dir = temp.path / "work";
  const auto result = mud::discover_targets(make_request(env, work_dir, std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  const mud::ExportedPackage& pkg = result->packages[0];
  CHECK(pkg.find == "ZLIB");
  CHECK(pkg.module_mode);
  CHECK(pkg.config_dir.empty());
  CHECK(pkg.targets == std::vector<mud::ExportedTarget>{
                           mud::ExportedTarget{"ZLIB::ZLIB", "UNKNOWN_LIBRARY", ""}});
  // Confirm FindZLIB actually resolved the temporary prefix rather than a platform SDK copy.
  const std::string cache = test::get(work_dir / "module" / "build" / "CMakeCache.txt");
  CHECK(contains(cache, (prefix / "include").generic_string()));
  CHECK(contains(cache, (prefix / "lib" / "libz.a").generic_string()));
}

TEST_CASE("probe preserves module_only flag when another config calls find_dependency on it") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "zlibplus";
  write_config_package(prefix, "ZLIB", "1.3.1",
                       "message(FATAL_ERROR \"module-only ZLIBConfig must not be loaded\")\n");
  write_config_package(prefix, "ZlibExtra", "1.3.1",
                       "include(CMakeFindDependencyMacro)\n"
                       "find_dependency(ZLIB)\n" +
                           define_imported("ZlibExtra::extra", "INTERFACE"));
  test::put(prefix / "include" / "zlib.h", "#define ZLIB_VERSION \"1.3.1\"\n");
  test::put(prefix / "lib" / "libz.a", "!<arch>\n");

  mud::KnownPackage entry;
  entry.name = "zlib";
  entry.prefix = prefix;
  // Lowercase non-module-only entry before uppercase module-only entry must not drop module_only.
  entry.names = {mud::KnownName{"zlib", {}, false}, mud::KnownName{"ZLIB", {}, true}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 2);
  // Config packages come before module packages.
  CHECK(result->packages[0].find == "ZlibExtra");
  CHECK_FALSE(result->packages[0].module_mode);
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"ZlibExtra::extra", "INTERFACE_LIBRARY", ""}});
  CHECK(result->packages[1].find == "ZLIB");
  CHECK(result->packages[1].module_mode);
  CHECK(result->packages[1].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"ZLIB::ZLIB", "UNKNOWN_LIBRARY", ""}});
}

TEST_CASE("probe loads a package's dependencies before probing its config") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path dep_prefix = temp.path / "store" / "base";
  const fs::path dep_dir =
      write_config_package(dep_prefix, "Base", "1.0.0", define_imported("Base::base", "STATIC"));

  const fs::path consumer_prefix = temp.path / "store" / "consumer";
  write_config_package(consumer_prefix, "Consumer", "1.0.0",
                       "if(NOT TARGET Base::base)\n"
                       "  message(FATAL_ERROR \"Base::base must be loaded first\")\n"
                       "endif()\n" +
                           define_imported("Consumer::consumer", "STATIC") +
                           "target_link_libraries(Consumer::consumer INTERFACE Base::base)\n");

  mud::KnownPackage dep;
  dep.name = "base";
  dep.prefix = dep_prefix;
  dep.names = {mud::KnownName{"Base", dep_dir, false}};

  mud::HookState visible;
  visible.known = {dep};

  mud::KnownPackage entry;
  entry.name = "consumer";
  entry.prefix = consumer_prefix;
  entry.names = {mud::KnownName{"consumer", {}, false}, mud::KnownName{"Consumer", {}, false}};
  entry.built_against = {"Base"};

  const auto result = mud::discover_targets(
      make_request(env, temp.path / "work", std::move(entry), std::move(visible)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  const mud::ExportedPackage& pkg = result->packages[0];
  CHECK(pkg.find == "Consumer");
  CHECK_FALSE(pkg.module_mode);
  CHECK(pkg.config_dir == "lib/cmake/Consumer");
  // Base::base belongs to the dependency, not to Consumer.
  CHECK(pkg.targets == std::vector<mud::ExportedTarget>{
                           mud::ExportedTarget{"Consumer::consumer", "STATIC_LIBRARY", ""}});
}

TEST_CASE("probe records a broken config and still probes the other packages") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "mixed";
  write_config_package(prefix, "Broken", "1.0.0",
                       "message(FATAL_ERROR \"missing required artifact\")\n");
  write_config_package(prefix, "Good", "1.0.0", define_imported("Good::good", "STATIC"));

  mud::KnownPackage entry;
  entry.name = "mixed";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"mixed", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].find == "Good");
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"Good::good", "STATIC_LIBRARY", ""}});

  REQUIRE(result->broken.size() == 1);
  CHECK(result->broken[0].find == "Broken");
  CHECK(contains(result->broken[0].error, "missing required artifact"));
}

TEST_CASE("probe passes find_variables, ignores system targets, and handles empty or failing runs") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  SUBCASE("find_variables are set before probing and system targets do not leak into exports") {
    const fs::path prefix = temp.path / "store" / "varpkg";
    write_config_package(prefix, "VarPkg", "1.0.0",
                         "if(NOT VARPKG_MODE STREQUAL \"static\")\n"
                         "  message(FATAL_ERROR \"VARPKG_MODE not set\")\n"
                         "endif()\n"
                         "include(CMakeFindDependencyMacro)\n"
                         "find_dependency(Threads)\n" +
                             define_imported("VarPkg::varpkg", "STATIC"));
    // CPS appendix file must not be treated as a separate package.
    test::put(prefix / "lib" / "cps" / "varpkg@release.cps", "{}\n");

    mud::KnownPackage entry;
    entry.name = "varpkg";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"varpkg", {}, false}};
    entry.find_variables = {{"VARPKG_MODE", "static"}};

    mud::HookState visible;
    visible.system_allowlist = {"Threads"};

    const auto result = mud::discover_targets(
        make_request(env, temp.path / "work-vars", std::move(entry), std::move(visible)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->broken.empty());
    REQUIRE(result->packages.size() == 1);
    CHECK(result->packages[0].find == "VarPkg");
    CHECK(result->packages[0].targets ==
          std::vector<mud::ExportedTarget>{
              mud::ExportedTarget{"VarPkg::varpkg", "STATIC_LIBRARY", ""}});
  }

  SUBCASE("prefix with no CMake packages returns empty Discovery without error") {
    const fs::path prefix = temp.path / "store" / "empty";
    test::put(prefix / "include" / "only.h", "// header only\n");

    mud::KnownPackage entry;
    entry.name = "empty";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"empty", {}, false}};

    const auto result =
        mud::discover_targets(make_request(env, temp.path / "work-empty", std::move(entry)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->packages.empty());
    CHECK(result->broken.empty());
  }

  SUBCASE("sole broken config is recorded as broken") {
    const fs::path prefix = temp.path / "store" / "sole-broken";
    write_config_package(prefix, "SoleBroken", "1.0.0",
                         "message(FATAL_ERROR \"sole config failure\")\n");

    mud::KnownPackage entry;
    entry.name = "sole-broken";
    entry.prefix = prefix;

    const auto result =
        mud::discover_targets(make_request(env, temp.path / "work-sole", std::move(entry)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->packages.empty());
    REQUIRE(result->broken.size() == 1);
    CHECK(result->broken[0].find == "SoleBroken");
    CHECK(contains(result->broken[0].error, "sole config failure"));
  }

  SUBCASE("configure failure before any find_package fails the probe instead of marking configs broken") {
    const fs::path prefix = temp.path / "store" / "good-pkg";
    write_config_package(prefix, "GoodPkg", "1.0.0", define_imported("GoodPkg::good", "STATIC"));

    mud::KnownPackage entry;
    entry.name = "good-pkg";
    entry.prefix = prefix;

    mud::ProbeRequest req = make_request(env, temp.path / "work-bad-hook", std::move(entry));
    req.hook_file = temp.path / "does-not-exist.cmake";

    const auto result = mud::discover_targets(req);
    CHECK_FALSE(result.has_value());
  }
}

TEST_CASE("probe rejects targets whose library or include locations are outside allowed prefixes") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path machine_dir = temp.path / "machine";
  const fs::path machine_lib = machine_dir / "lib" / "libhostlib.a";
  const fs::path machine_inc = machine_dir / "include";
  test::put(machine_lib, "!<arch>\n");
  test::put(machine_inc / "hostlib.h", "// host\n");

  const fs::path modules_dir = temp.path / "modules";
  // The Find modules of these cases are reached through the toolchain file: a package's own
  // settings may not set the module path.
  std::ofstream(env.toolchain_file, std::ios::app)
      << "list(APPEND CMAKE_MODULE_PATH \"" << modules_dir.generic_string() << "\")\n";

  SUBCASE("Module-mode target with library location outside the prefix is recorded as broken") {
    const fs::path prefix = temp.path / "store" / "empty-mod";
    fs::create_directories(prefix / "include");
    test::put(modules_dir / "FindHostLib.cmake",
              "add_library(HostLib::HostLib UNKNOWN IMPORTED)\n"
              "set_target_properties(HostLib::HostLib PROPERTIES\n"
              "  IMPORTED_LOCATION \"" +
                  machine_lib.generic_string() +
                  "\"\n"
                  "  INTERFACE_INCLUDE_DIRECTORIES \"" +
                  (prefix / "include").generic_string() +
                  "\")\n"
                  "set(HostLib_FOUND TRUE)\n");

    mud::KnownPackage entry;
    entry.name = "hostlib";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"HostLib", {}, true}};

    const auto result =
        mud::discover_targets(make_request(env, temp.path / "work-mod-lib", std::move(entry)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->packages.empty());
    REQUIRE(result->broken.size() == 1);
    CHECK(result->broken[0].find == "HostLib");
    CHECK(contains(result->broken[0].error, "HostLib::HostLib"));
    CHECK(contains(result->broken[0].error, "outside"));
  }

  SUBCASE("Module-mode target with include dir outside the prefix is recorded as broken") {
    const fs::path prefix = temp.path / "store" / "inc-leak-mod";
    const fs::path prefix_lib = prefix / "lib" / "libhostinc.a";
    test::put(prefix_lib, "!<arch>\n");
    test::put(modules_dir / "FindHostInc.cmake",
              "add_library(HostInc::HostInc UNKNOWN IMPORTED)\n"
              "set_target_properties(HostInc::HostInc PROPERTIES\n"
              "  IMPORTED_CONFIGURATIONS RELEASE\n"
              "  IMPORTED_LOCATION_RELEASE \"" +
                  prefix_lib.generic_string() +
                  "\"\n"
                  "  INTERFACE_INCLUDE_DIRECTORIES \"" +
                  machine_inc.generic_string() +
                  "\")\n"
                  "set(HostInc_FOUND TRUE)\n");

    mud::KnownPackage entry;
    entry.name = "hostinc";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"HostInc", {}, true}};

    const auto result =
        mud::discover_targets(make_request(env, temp.path / "work-mod-inc", std::move(entry)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->packages.empty());
    REQUIRE(result->broken.size() == 1);
    CHECK(result->broken[0].find == "HostInc");
    // The hook refuses such a target before the probe sees it; either wording names the reason.
    CHECK(contains(result->broken[0].error, "outside"));
  }

  SUBCASE("Module-mode target pointing into prefix and dependency prefix is accepted") {
    const fs::path dep_prefix = temp.path / "store" / "dep-mod";
    const fs::path dep_inc = dep_prefix / "include";
    test::put(dep_inc / "dep.h", "// dep\n");

    const fs::path prefix = temp.path / "store" / "good-mod";
    const fs::path prefix_lib = prefix / "lib" / "libgoodmod.a";
    const fs::path prefix_inc = prefix / "include";
    test::put(prefix_lib, "!<arch>\n");
    test::put(prefix_inc / "good.h", "// good\n");

    test::put(modules_dir / "FindGoodMod.cmake",
              "add_library(GoodMod::GoodMod UNKNOWN IMPORTED)\n"
              "set_target_properties(GoodMod::GoodMod PROPERTIES\n"
              "  IMPORTED_LOCATION \"" +
                  prefix_lib.generic_string() +
                  "\"\n"
                  "  INTERFACE_INCLUDE_DIRECTORIES \"" +
                  prefix_inc.generic_string() + ";" + dep_inc.generic_string() +
                  "\")\n"
                  "set(GoodMod_FOUND TRUE)\n");

    // The dependency is a real package that the entry was built against: only then may the
    // entry's targets point into its prefix.
    const fs::path dep_config = dep_prefix / "lib" / "cmake" / "Dep";
    test::put(dep_config / "DepConfig.cmake", "set(Dep_FOUND TRUE)\n");

    mud::KnownPackage dep;
    dep.name = "dep";
    dep.prefix = dep_prefix;
    dep.names = {mud::KnownName{"Dep", dep_config, false}};

    mud::HookState visible;
    visible.known = {dep};

    mud::KnownPackage entry;
    entry.name = "goodmod";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"GoodMod", {}, true}};
    entry.built_against = {"Dep"};

    const auto result = mud::discover_targets(
        make_request(env, temp.path / "work-mod-ok", std::move(entry), std::move(visible)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->broken.empty());
    REQUIRE(result->packages.size() == 1);
    CHECK(result->packages[0].find == "GoodMod");
    CHECK(result->packages[0].module_mode);
    CHECK(result->packages[0].targets ==
          std::vector<mud::ExportedTarget>{
              mud::ExportedTarget{"GoodMod::GoodMod", "UNKNOWN_LIBRARY", ""}});
  }

  SUBCASE("Config-mode target with location outside the prefix is recorded as broken") {
    const fs::path prefix = temp.path / "store" / "bad-cfg";
    write_config_package(prefix, "BadCfg", "1.0.0",
                         define_imported("BadCfg::bad", "STATIC") +
                             "set_target_properties(BadCfg::bad PROPERTIES IMPORTED_LOCATION \"" +
                             machine_lib.generic_string() + "\")\n");

    mud::KnownPackage entry;
    entry.name = "bad-cfg";
    entry.prefix = prefix;

    const auto result =
        mud::discover_targets(make_request(env, temp.path / "work-cfg-bad", std::move(entry)));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->packages.empty());
    REQUIRE(result->broken.size() == 1);
    CHECK(result->broken[0].find == "BadCfg");
    CHECK(contains(result->broken[0].error, "BadCfg::bad"));
  }
}

TEST_CASE("probe records a package that says without a reason that it is not found") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  const fs::path prefix = temp.path / "store" / "mixed";
  write_config_package(prefix, "Silent", "1.0.0", "set(Silent_FOUND FALSE)\n");
  write_config_package(prefix, "Good", "1.0.0", define_imported("Good::good", "STATIC"));

  mud::KnownPackage entry;
  entry.name = "mixed";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"mixed", {}, false}};
  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].find == "Good");
  CHECK(result->broken.empty());
  REQUIRE(result->not_found.size() == 1);
  CHECK(result->not_found[0].find == "Silent");
  CHECK(contains(result->not_found[0].error, "does not say why"));
}

TEST_CASE("probe takes a package that replaces add_library as CMake does") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  const fs::path prefix = temp.path / "store" / "wrapping";
  write_config_package(prefix, "Wraps", "1.0.0",
                       "macro(add_library)\n  _add_library(${ARGN})\nendmacro()\n"
                       "function(add_executable)\n  _add_executable(${ARGN})\nendfunction()\n" +
                           define_imported("Wraps::wraps", "STATIC", /*global=*/true) +
                           "add_executable(Wraps::tool IMPORTED GLOBAL)\n"
                           "add_library(wraps_${CMAKE_VERSION} ALIAS Wraps::wraps)\n");

  mud::KnownPackage entry;
  entry.name = "wrapping";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"wrapping", {}, false}};
  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK_MESSAGE(result->broken.empty(),
                (result->broken.empty() ? std::string{} : result->broken[0].error));
  REQUIRE(result->packages.size() == 1);
  // Its alias too, whose name no text of the file holds.
  CHECK(result->packages[0].targets.size() == 3);
}

TEST_CASE("probe discovers arbitrary ALIAS targets defined in installed config files") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "aliased";
  const std::string curl_body =
      define_imported("CURL::libcurl_static", "STATIC", /*global=*/true) +
      "if(NOT TARGET CURL::libcurl)\n"
      "  add_library(CURL::libcurl ALIAS CURL::libcurl_static)\n"
      "endif()\n"
      "if(NOT TARGET libcurl)\n"
      "  add_library(libcurl ALIAS CURL::libcurl_static)\n"
      "endif()\n";
  write_config_package(prefix, "CURL", "8.24.0", curl_body);

  const std::string pcre_body =
      define_imported("PCRE2::pcre2-8-static", "STATIC", /*global=*/true) +
      define_imported("PCRE2::pcre2-16-static", "STATIC", /*global=*/true) +
      define_imported("PCRE2::pcre2grep", "EXECUTABLE", /*global=*/true) +
      "add_library(PCRE2::8BIT ALIAS PCRE2::pcre2-8-static)\n"
      "foreach(_comp 16BIT)\n"
      "  add_library(PCRE2::${_comp} ALIAS PCRE2::pcre2-16-static)\n"
      "endforeach()\n"
      "add_executable(PCRE2::grep ALIAS PCRE2::pcre2grep)\n";
  write_lower_config_package(prefix, "pcre2", "pcre2", "10.50.0", pcre_body);

  mud::KnownPackage entry;
  entry.name = "aliased";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"aliased", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work-aliases", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 2);

  CHECK(result->packages[0].find == "CURL");
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"CURL::libcurl", "STATIC_LIBRARY", "CURL::libcurl_static"},
            mud::ExportedTarget{"CURL::libcurl_static", "STATIC_LIBRARY", ""},
            mud::ExportedTarget{"libcurl", "STATIC_LIBRARY", "CURL::libcurl_static"},
        });

  CHECK(result->packages[1].find == "pcre2");
  CHECK(result->packages[1].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"PCRE2::16BIT", "STATIC_LIBRARY", "PCRE2::pcre2-16-static"},
            mud::ExportedTarget{"PCRE2::8BIT", "STATIC_LIBRARY", "PCRE2::pcre2-8-static"},
            mud::ExportedTarget{"PCRE2::grep", "EXECUTABLE", "PCRE2::pcre2grep"},
            mud::ExportedTarget{"PCRE2::pcre2-16-static", "STATIC_LIBRARY", ""},
            mud::ExportedTarget{"PCRE2::pcre2-8-static", "STATIC_LIBRARY", ""},
            mud::ExportedTarget{"PCRE2::pcre2grep", "EXECUTABLE", ""},
        });

  const auto selected_curl =
      mud::select_targets("curl", {"CURL"}, result->packages, {"CURL::libcurl"});
  REQUIRE(selected_curl.has_value());
  CHECK(*selected_curl == std::vector<std::string>{"CURL::libcurl"});

  const auto selected_pcre =
      mud::select_targets("pcre2", {"PCRE2"}, result->packages, {"PCRE2::8BIT", "PCRE2::16BIT"});
  REQUIRE(selected_pcre.has_value());
  CHECK(*selected_pcre == std::vector<std::string>{"PCRE2::8BIT", "PCRE2::16BIT"});
}

TEST_CASE("probe skips a config file whose name is already owned by a dependency") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path dep_prefix = temp.path / "store" / "base";
  const fs::path dep_dir = write_config_package(
      dep_prefix, "Base", "1.0.0", define_imported("Base::from_dep", "STATIC"));

  const fs::path consumer_prefix = temp.path / "store" / "consumer";
  // Shadowing config file in consumer's prefix with the same name (different casing) as Base.
  write_lower_config_package(
      consumer_prefix, "base", "base", "0.1.0",
      "message(FATAL_ERROR \"shadowed Base config must not be loaded\")\n");
  write_config_package(consumer_prefix, "Consumer", "1.0.0",
                       "include(CMakeFindDependencyMacro)\n"
                       "find_dependency(Base)\n"
                       "if(NOT TARGET Base::from_dep)\n"
                       "  message(FATAL_ERROR \"dependency Base was not loaded\")\n"
                       "endif()\n" +
                           define_imported("Consumer::consumer", "STATIC"));

  mud::KnownPackage dep;
  dep.name = "base";
  dep.prefix = dep_prefix;
  dep.names = {mud::KnownName{"Base", dep_dir, false}};

  mud::HookState visible;
  visible.known = {dep};

  mud::KnownPackage entry;
  entry.name = "consumer";
  entry.prefix = consumer_prefix;
  entry.names = {mud::KnownName{"consumer", {}, false}, mud::KnownName{"Consumer", {}, false}};
  entry.built_against = {"Base"};

  const auto result = mud::discover_targets(
      make_request(env, temp.path / "work-shadow", std::move(entry), std::move(visible)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].find == "Consumer");
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{
            mud::ExportedTarget{"Consumer::consumer", "STATIC_LIBRARY", ""}});
}

TEST_CASE("probe reports what each target links, followed through the targets it names") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path quern = temp.path / "machine" / "quern";
  test::put(quern / "QuernConfig.cmake", "set(QUERN_INCLUDE_DIRS /usr/include/quern)\n");
  const fs::path prefix = temp.path / "store" / "alpha";
  test::put(prefix / "lib" / "libalpha.a", "archive");
  write_config_package(
      prefix, "Alpha", "1.0",
      define_imported("Alpha::core", "INTERFACE") + define_imported("Alpha::alpha", "STATIC") +
          "set_target_properties(Alpha::alpha PROPERTIES IMPORTED_LOCATION \"" +
          (prefix / "lib" / "libalpha.a").generic_string() +
          "\" INTERFACE_LINK_LIBRARIES \"Alpha::core;-lm\")\n"
          "set_target_properties(Alpha::core PROPERTIES INTERFACE_LINK_LIBRARIES "
          "\"$<LINK_ONLY:brotlidec>;Alpha::alpha\")\n"
          "set(dir /usr/lib/somewhere)\nset(png -lpng)\nset(_ALPHA_LIBRARIES -lpng)\n"
          "set(ALPHA_LIBRARIES Alpha::alpha \"${dir}/libpng.so\" ${png})\n"
          "set(Alpha_INCLUDE_DIRS \"${dir}/../include\")\n"
          // A tool it looks up, as FindPython3 does, says where the machine has that.
          "set(Quern_DIR \"" + quern.generic_string() + "\")\nfind_package(Quern CONFIG)\n");

  mud::KnownPackage entry;
  entry.name = "alpha";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"Alpha", {}, false}};

  mud::HookState visible;
  visible.tool_allowlist = {"Quern"};
  const auto result = mud::discover_targets(
      make_request(env, temp.path / "work", std::move(entry), std::move(visible)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  const auto has = [&](const std::string& target, const std::string& item) {
    return std::find(result->links.begin(), result->links.end(),
                     mud::LinkItem{target, item}) != result->links.end();
  };
  CHECK(has("Alpha::alpha", (prefix / "lib" / "libalpha.a").generic_string()));
  CHECK(has("Alpha::alpha", "-lm"));
  CHECK(has("Alpha::alpha", "$<LINK_ONLY:brotlidec>"));
  CHECK(has("Alpha::core", "$<LINK_ONLY:brotlidec>"));
  CHECK(has("Alpha::core", "-lm"));
  CHECK_FALSE(has("Alpha::alpha", "Alpha::core"));
  CHECK(contains(mud::read_file(temp.path / "work/config/build/results.tsv").value_or(""),
                 "QUERN_INCLUDE_DIRS"));
  // What its variables come to, once CMake has read the file.
  CHECK(result->variables ==
        std::vector<mud::LinkItem>{{"ALPHA_LIBRARIES", "/usr/lib/somewhere/libpng.so"},
                                   {"ALPHA_LIBRARIES", "-lpng"},
                                   {"Alpha_INCLUDE_DIRS", "/usr/lib/somewhere/../include"}});
}

TEST_CASE("probe skips a config file whose package name is not a valid one") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "stray";
  write_config_package(prefix, "Good", "1.0.0", define_imported("Good::good", "STATIC"));
  test::put(prefix / "lib/cmake/Good/bad nameConfig.cmake", define_imported("Bad::bad"));

  mud::KnownPackage entry;
  entry.name = "stray";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"stray", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].find == "Good");
  CHECK(result->broken.empty());
  REQUIRE(result->skipped.size() == 1);
  CHECK(result->skipped[0].path == "lib/cmake/Good/bad nameConfig.cmake");
}

TEST_CASE("probe records a package that links another package of the prefix without loading it") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "suite";
  write_config_package(prefix, "Core", "1.0.0", define_imported("Core::core", "INTERFACE"));
  write_config_package(prefix, "Extra", "1.0.0",
                       define_imported("Extra::extra", "INTERFACE") +
                           "set_property(TARGET Extra::extra PROPERTY INTERFACE_LINK_LIBRARIES "
                           "Core::core)\n");
  write_config_package(prefix, "Loads", "1.0.0",
                       "include(CMakeFindDependencyMacro)\nfind_dependency(Core)\n" +
                           define_imported("Loads::loads", "INTERFACE") +
                           "set_property(TARGET Loads::loads PROPERTY INTERFACE_LINK_LIBRARIES "
                           "Core::core)\n");

  // A lookup that a comment speaks of is none.
  write_config_package(prefix, "Told", "1.0.0",
                       "# find_dependency(Core) was dropped in 2.0\n"
                       "#[[ find_package(Core)\n find_dependency(Core) ]]\n" +
                           define_imported("Told::told", "INTERFACE") +
                           "set_property(TARGET Told::told PROPERTY INTERFACE_LINK_LIBRARIES "
                           "Core::core)\n");

  // As Boost's config files: loaded only when not loaded yet, which it is by then.
  write_config_package(prefix, "Guarded", "1.0.0",
                       "include(CMakeFindDependencyMacro)\nif(NOT Core_FOUND)\n"
                       "  find_dependency(Core 1.0.0)\nendif()\n" +
                           define_imported("Guarded::guarded", "INTERFACE") +
                           "set_property(TARGET Guarded::guarded PROPERTY "
                           "INTERFACE_LINK_LIBRARIES Core::core)\n");
  // As Qt's: the names are data for a loop, and skipped once found.
  write_config_package(prefix, "Listed", "1.0.0",
                       "include(CMakeFindDependencyMacro)\nset(_deps \"Core\\;1.0.0\")\n"
                       "foreach(_dep IN LISTS _deps)\n  list(GET _dep 0 _name)\n"
                       "  if(NOT ${_name}_FOUND)\n    find_dependency(${_name})\n  endif()\n"
                       "endforeach()\n" +
                           define_imported("Listed::listed", "INTERFACE") +
                           "set_property(TARGET Listed::listed PROPERTY "
                           "INTERFACE_LINK_LIBRARIES Core::core)\n");

  mud::KnownPackage entry;
  entry.name = "suite";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"suite", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  std::vector<std::string> finds;
  for (const mud::ExportedPackage& pkg : result->packages) {
    finds.push_back(pkg.find);
  }
  CHECK(finds == std::vector<std::string>{"Core", "Guarded", "Listed", "Loads"});
  REQUIRE(result->broken.size() == 2);
  CHECK(result->broken[0].find == "Extra");
  CHECK(contains(result->broken[0].error, "Core::core"));
  CHECK(contains(result->broken[0].error, "does not load"));
  CHECK(result->broken[0].targets ==
        std::vector<mud::ExportedTarget>{{"Extra::extra", "INTERFACE_LIBRARY", ""}});
  CHECK(result->broken[1].find == "Told");
  CHECK(contains(result->broken[1].error, "does not load"));
}

// Each links Core::core, which another package of the prefix loads or sets a variable for.
TEST_CASE("probe tells which of several packages loads what they all link") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "suite";
  const auto linking = [](const std::string& name, const std::string& link) {
    return define_imported(name + "::it", "INTERFACE") + "set_property(TARGET " + name +
           "::it PROPERTY INTERFACE_LINK_LIBRARIES " + link + ")\n";
  };
  write_config_package(prefix, "Core", "1.0.0",
                       define_imported("Core::core", "INTERFACE") +
                           "set(CORE_TARGETS Core::core)\n");
  // Two in one folder: one loads Core, by a file of its own beside both, the other does not.
  const fs::path shared = prefix / "lib" / "cmake" / "Shared";
  test::put(shared / "NeedsDependencies.cmake",
            "include(CMakeFindDependencyMacro)\nfind_dependency(Core)\n");
  test::put(shared / "NeedsConfig.cmake",
            "include(\"${CMAKE_CURRENT_LIST_DIR}/NeedsDependencies.cmake\")\n" +
                linking("Needs", "Core::core"));
  test::put(shared / "OmitsConfig.cmake", linking("Omits", "Core::core"));
  // One that says so in a comment alone, and one that takes the name from Core's variable.
  write_config_package(prefix, "Says", "1.0.0",
                       "# find_dependency(Core)\n" + linking("Says", "Core::core"));
  write_config_package(prefix, "Takes", "1.0.0", linking("Takes", "${CORE_TARGETS}"));

  mud::KnownPackage entry;
  entry.name = "suite";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"suite", {}, false}};
  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  std::vector<std::string> finds;
  for (const mud::ExportedPackage& pkg : result->packages) {
    finds.push_back(pkg.find);
  }
  CHECK(finds == std::vector<std::string>{"Core", "Needs"});
  std::vector<std::string> broken;
  for (const mud::BrokenConfig& config : result->broken) {
    broken.push_back(config.find);
    CHECK(contains(config.error, "does not load"));
  }
  CHECK(broken == std::vector<std::string>{"Omits", "Says", "Takes"});
}

TEST_CASE("probe settles packages in doubt together, and loads what the entry was built against once") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path base = temp.path / "store" / "base";
  const fs::path base_dir = write_config_package(
      base, "Base", "1.0.0",
      "file(APPEND \"${CMAKE_CURRENT_LIST_DIR}/loads.txt\" \"x\")\n" +
          define_imported("Base::base", "INTERFACE"));

  const fs::path prefix = temp.path / "store" / "suite";
  write_config_package(prefix, "Core", "1.0.0", define_imported("Core::core", "INTERFACE"));
  for (const std::string name : {"Part1", "Part2", "Part3", "Part4", "Part5", "Part6"}) {
    write_config_package(prefix, name, "1.0.0",
                         "file(APPEND \"${CMAKE_CURRENT_LIST_DIR}/reads.txt\" \"x\")\n"
                         "if(NOT TARGET Base::base)\n  message(FATAL_ERROR \"no Base\")\nendif()\n"
                         "set(_name Core)\nif(NOT ${_name}_FOUND)\n"
                         "  find_package(${_name} QUIET)\nendif()\n" +
                             define_imported(name + "::part", "INTERFACE") + "set_property(TARGET " +
                             name + "::part PROPERTY INTERFACE_LINK_LIBRARIES Core::core)\n");
  }
  write_config_package(prefix, "Rest", "1.0.0",
                       define_imported("Rest::rest", "INTERFACE") +
                           "set_property(TARGET Rest::rest PROPERTY INTERFACE_LINK_LIBRARIES "
                           "Core::core)\n");

  mud::KnownPackage dependency;
  dependency.name = "base";
  dependency.prefix = base;
  dependency.names = {mud::KnownName{"Base", base_dir, false}};
  mud::HookState visible;
  visible.known = {dependency};
  mud::KnownPackage entry;
  entry.name = "suite";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"Core", {}, false}};
  entry.built_against = {"Base"};

  const auto result = mud::discover_targets(
      make_request(env, temp.path / "work", std::move(entry), std::move(visible)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->broken.size() == 1);
  CHECK(result->broken[0].find == "Rest");
  CHECK(result->packages.size() == 7);
  // Once in the configure that looks up every package, once in the one that asks each what it
  // looks up, once in the one for the package still in doubt.
  const auto loads = mud::read_file(base_dir / "loads.txt");
  REQUIRE(loads.has_value());
  CHECK(*loads == "xxx");
  // Once in the first, twice in the second, not in the third.
  const auto reads = mud::read_file(prefix / "lib/cmake/Part1/reads.txt");
  REQUIRE(reads.has_value());
  CHECK(*reads == "xxx");
}

TEST_CASE("probe counts what a package's config files loaded in an earlier lookup as loaded by it") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  // As Qt's: Qt6Core loads Qt6ZlibPrivate by a name in a list, skipped once it is found, and
  // Qt6Concurrent, probed before Qt6Core, loads Qt6Core first.
  const fs::path prefix = temp.path / "store" / "qtlike";
  write_config_package(prefix, "Zlibish", "1.0.0", define_imported("Zlibish::zlibish", "INTERFACE"));
  write_config_package(prefix, "Core", "1.0.0",
                       "include(CMakeFindDependencyMacro)\nset(_core_deps Zlibish)\n"
                       "foreach(_dep IN LISTS _core_deps)\n"
                       "  if(NOT ${_dep}_FOUND)\n    find_dependency(${_dep})\n  endif()\n"
                       "endforeach()\n"
                       "if(NOT TARGET Core::core)\n" +
                           define_imported("Core::core", "INTERFACE") +
                           "set_property(TARGET Core::core PROPERTY INTERFACE_LINK_LIBRARIES "
                           "Zlibish::zlibish)\nendif()\n");
  write_config_package(prefix, "Concurrent", "1.0.0",
                       "include(CMakeFindDependencyMacro)\nfind_dependency(Core)\n" +
                           define_imported("Concurrent::concurrent", "INTERFACE") +
                           "set_property(TARGET Concurrent::concurrent PROPERTY "
                           "INTERFACE_LINK_LIBRARIES Core::core)\n");

  mud::KnownPackage entry;
  entry.name = "qtlike";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"qtlike", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  std::vector<std::string> finds;
  for (const mud::ExportedPackage& pkg : result->packages) {
    finds.push_back(pkg.find);
  }
  CHECK(finds == std::vector<std::string>{"Concurrent", "Core", "Zlibish"});
  CHECK(result->broken.empty());
}

TEST_CASE("probe records an unusable target alone when its package has usable ones") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "arrow";
  test::put(prefix / "lib/libarrow.a", "!<arch>\n");
  write_config_package(
      prefix, "Arrow", "1.0.0",
      define_imported("Arrow::arrow_static") +
          "set_target_properties(Arrow::arrow_static PROPERTIES IMPORTED_LOCATION \"" +
          (prefix / "lib/libarrow.a").generic_string() + "\")\n" +
          define_imported("Arrow::extra") +
          "set_target_properties(Arrow::extra PROPERTIES IMPORTED_LOCATION \"" +
          (prefix / "lib/libmissing.a").generic_string() + "\")\n" +
          "add_library(Arrow::extra_alias ALIAS Arrow::extra)\n");

  mud::KnownPackage entry;
  entry.name = "arrow";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"Arrow", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{{"Arrow::arrow_static", "STATIC_LIBRARY", ""}});
  REQUIRE(result->broken.size() == 1);
  CHECK(result->broken[0].find == "Arrow");
  CHECK(contains(result->broken[0].error, "libmissing.a"));
  CHECK(result->broken[0].targets ==
        std::vector<mud::ExportedTarget>{{"Arrow::extra", "STATIC_LIBRARY", ""},
                                         {"Arrow::extra_alias", "STATIC_LIBRARY", "Arrow::extra"}});
}

TEST_CASE("probe records include folders a config gives in variables for a target with none") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);

  const fs::path prefix = temp.path / "store" / "lept";
  test::put(prefix / "lib/liblept.a", "!<arch>\n");
  fs::create_directories(prefix / "include/leptonica");
  fs::create_directories(temp.path / "machine/include");
  write_config_package(
      prefix, "Leptonica", "1.0.0",
      define_imported("leptonica") +
          "set_target_properties(leptonica PROPERTIES IMPORTED_LOCATION \"" +
          (prefix / "lib/liblept.a").generic_string() + "\")\n" +
          "set(Leptonica_INCLUDE_DIRS \"" + (prefix / "include/leptonica").generic_string() +
          ";" + (temp.path / "machine/include").generic_string() + "\")\n");

  mud::KnownPackage entry;
  entry.name = "leptonica";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"Leptonica", {}, false}};

  const auto result =
      mud::discover_targets(make_request(env, temp.path / "work", std::move(entry)));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->target_includes ==
        std::vector<mud::TargetIncludes>{{"leptonica", {"include/leptonica"}}});

  // The companion file gives them to the target once loaded after the package.
  REQUIRE(mud::write_target_includes(prefix, result->target_includes).has_value());
  const fs::path work = temp.path / "load";
  test::put(work / "src/CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.28)\nproject(load NONE)\n"
            "include(\"" + (prefix / "lib/cmake/Leptonica/LeptonicaConfig.cmake").generic_string() +
            "\")\ninclude(\"" +
            (prefix / "lib/cmake/mud-generated/mud-includes.cmake").generic_string() +
            "\")\nget_target_property(dirs leptonica INTERFACE_INCLUDE_DIRECTORIES)\n"
            "file(WRITE \"${CMAKE_BINARY_DIR}/dirs.txt\" \"${dirs}\")\n");
  mud::Command command;
  command.program = env.tools.cmake;
  command.args = {"-S", (work / "src").string(), "-B", (work / "build").string()};
  const auto ran = mud::capture(command);
  REQUIRE(ran.has_value());
  REQUIRE_MESSAGE(ran->exit_code == 0, ran->err);
  CHECK(test::get(work / "build/dirs.txt") == (prefix / "include/leptonica").generic_string());

  REQUIRE(mud::write_target_includes(prefix, {}).has_value());
  CHECK_FALSE(fs::exists(prefix / "lib/cmake/mud-generated/mud-includes.cmake"));
}

TEST_CASE("probe asks a package that loads without a target for its components") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  // `GLOBAL` too: what a component's lookup alone made is there for the others.
  for (const bool global : {false, true}) {
    CAPTURE(global);
    const fs::path root = temp.path / (global ? "global" : "local");
    const fs::path prefix = root / "store" / "own";
    const fs::path dir = write_config_package(
        prefix, "Own", "1",
        "foreach(c IN LISTS Own_FIND_COMPONENTS)\n"
        "  include(\"${CMAKE_CURRENT_LIST_DIR}/Own${c}Targets.cmake\")\n"
        "endforeach()\nset(Own_FOUND TRUE)\n");
    test::put(dir / "OwnCoreTargets.cmake", define_imported("Own::Core", "STATIC", global));
    test::put(dir / "OwnGuiTargets.cmake", define_imported("Own::Gui", "STATIC", global));
    mud::KnownPackage entry;
    entry.name = "own";
    entry.prefix = prefix;
    entry.names = {mud::KnownName{"own", {}, false}};
    const auto result = mud::discover_targets(make_request(env, root / "work", entry));
    REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
    CHECK(result->broken.empty());
    REQUIRE(result->packages.size() == 1);
    CHECK(result->packages[0].targets ==
          std::vector<mud::ExportedTarget>{{"Own::Core", "STATIC_LIBRARY", "", "Core"},
                                           {"Own::Gui", "STATIC_LIBRARY", "", "Gui"}});
  }
}

TEST_CASE("probe reads no list inside a generator expression as folders or targets") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  const fs::path prefix = temp.path / "store" / "own";
  for (const char* dir : {"include/a", "include/b", "include/c"}) {
    fs::create_directories(prefix / dir);
  }
  write_config_package(
      prefix, "Own", "1",
      define_imported("Own::own") + define_imported("Own::gone") +
          "set(P \"" + prefix.generic_string() + "\")\n"
          "set_target_properties(Own::own PROPERTIES\n"
          "  INTERFACE_INCLUDE_DIRECTORIES\n"
          "    \"\\$<\\$<COMPILE_LANGUAGE:CXX>:${P}/include/a;${P}/include/b;${P}/include/c>\"\n"
          "  INTERFACE_LINK_LIBRARIES \"\\$<\\$<PLATFORM_ID:Nowhere>:One::a;Two::b;Three::c>\")\n"
          // One whose value is what it holds is still read.
          "set_target_properties(Own::gone PROPERTIES INTERFACE_INCLUDE_DIRECTORIES\n"
          "  \"\\$<INSTALL_INTERFACE:${P}/include/a;${P}/include/gone>\")\n");
  mud::KnownPackage entry;
  entry.name = "own";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"own", {}, false}};
  const auto result = mud::discover_targets(make_request(env, temp.path / "work", entry));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  REQUIRE_FALSE(result->broken.empty());
  INFO(result->broken[0].error);
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].targets ==
        std::vector<mud::ExportedTarget>{{"Own::own", "STATIC_LIBRARY", ""}});
  REQUIRE(result->broken.size() == 1);
  CHECK(contains(result->broken[0].error, "include/gone, which does not exist"));
}

TEST_CASE("probe takes a package's config file from where CMake looks for it") {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  const fs::path prefix = temp.path / "store" / "own";
  write_config_package(prefix, "Own", "1", define_imported("Own::own"));
  const std::string copy = "message(FATAL_ERROR \"a copy that is not the package\")\n";
  test::put(prefix / "doc/examples/own/OwnConfig.cmake", copy);
  test::put(prefix / "lib/Own/template/OwnConfig.cmake", copy);
  mud::KnownPackage entry;
  entry.name = "own";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"own", {}, false}};
  const auto result = mud::discover_targets(make_request(env, temp.path / "work", entry));
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string{} : result.error().message));
  CHECK(result->broken.empty());
  REQUIRE(result->packages.size() == 1);
  CHECK(result->packages[0].config_dir == "lib/cmake/Own");
}

TEST_CASE("probe calls no package broken for a configure that was killed" * test::unix_only) {
  test::TempDir temp;
  const ProbeEnv env = make_env(temp.path);
  const fs::path prefix = temp.path / "store" / "own";
  write_config_package(prefix, "Own", "1", define_imported("Own::own"));
  write_config_package(prefix, "OwnExtra", "1",
                       define_imported("OwnExtra::x") +
                           "execute_process(COMMAND sh -c \"kill -9 $PPID\")\n");
  mud::KnownPackage entry;
  entry.name = "own";
  entry.prefix = prefix;
  entry.names = {mud::KnownName{"own", {}, false}};
  const auto result = mud::discover_targets(make_request(env, temp.path / "work", entry));
  REQUIRE_FALSE(result.has_value());
  CHECK(contains(result.error().message, "probe configure failed"));
}

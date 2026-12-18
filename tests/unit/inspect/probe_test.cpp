// Target discovery probe against the real dependency hook: real CMake configures against
// stand-in installed packages in a temporary folder. Rules: docs/contracts/interception.md.
#include "doctest/doctest.h"

#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../util/test_support.hpp"
#include "inspect/inspect.hpp"
#include "intercept/intercept.hpp"
#include "store/store.hpp"
#include "toolchain/toolchain.hpp"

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
  env.environment = mud::build_environment();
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

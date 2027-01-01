#include "doctest/doctest.h"

#include <map>
#include <string_view>
#include <string>
#include <vector>

#include "deps/backends.hpp"
#include "index/index.hpp"
#include "manifest/manifest.hpp"
#include "spec/spec.hpp"
#include "store/store.hpp"
#include "../util/test_support.hpp"

namespace {

using mud::CommandsRecipe;
using mud::Profile;
using mud::Settings;
using mud::SourcesRecipe;

const std::vector<std::string> disk = {
    "README.md",          "include/lib/a.h",   "include/lib/detail/b.hpp", "include/top.h",
    "platform/linux.c",   "platform/macos.c",  "src/one.c",                "src/two.cpp",
    "src/internal.h",     "tests/t.c",
};

SourcesRecipe sources() {
  SourcesRecipe recipe;
  recipe.all.files = {"src/*.c*"};
  recipe.all.defines = {"LIB_X=1"};
  recipe.include = {"include"};
  recipe.platform["linux"].files = {"platform/linux.c"};
  recipe.platform["linux"].links = {"m"};
  recipe.platform["macos"].files = {"platform/macos.c"};
  return recipe;
}

CommandsRecipe commands() {
  CommandsRecipe recipe;
  recipe.tools = {"perl", "make"};
  recipe.deps = {"zlib"};
  recipe.configure = {{"perl", "{source}/Configure", "--prefix={prefix}", "--with-zlib={deps.zlib}"}};
  recipe.build = {{"make", "-j{jobs}"}};
  recipe.install = {{"make", "install_sw", "DESTDIR={destdir}"}};
  return recipe;
}

Settings with_commands(CommandsRecipe recipe) {
  Settings settings;
  settings.build = "commands";
  settings.commands = std::move(recipe);
  return settings;
}

} // namespace

TEST_CASE("backends: globs") {
  using mud::deps::glob_match;
  CHECK(glob_match("src/*.c", "src/one.c"));
  CHECK_FALSE(glob_match("src/*.c", "src/sub/one.c"));
  CHECK(glob_match("src/**/*.c", "src/one.c"));
  CHECK(glob_match("src/**/*.c", "src/a/b/one.c"));
  CHECK(glob_match("**", "a/b"));
  CHECK(glob_match("./sqlite3.c", "sqlite3.c"));
  CHECK(glob_match("imgui?.cpp", "imgui2.cpp"));
  CHECK_FALSE(glob_match("imgui*.cpp", "backends/imgui_impl.cpp"));
}

TEST_CASE("backends: a sources recipe applied to a folder") {
  auto linux_layout =
      mud::deps::expand_sources("lib", "1.0", sources(), mud::Os::linux_os, "/src/lib", disk);
  REQUIRE(linux_layout);
  CHECK(linux_layout->files ==
        std::vector<std::string>{"platform/linux.c", "src/one.c", "src/two.cpp"});
  CHECK(linux_layout->links == std::vector<std::string>{"m", "pthread", "dl"});
  CHECK(linux_layout->include == std::vector<std::string>{"include"});
  CHECK(linux_layout->headers == std::vector<std::pair<std::string, std::string>>{
                                     {"include/lib/a.h", "lib"},
                                     {"include/lib/detail/b.hpp", "lib/detail"},
                                     {"include/top.h", ""}});

  auto mac_layout =
      mud::deps::expand_sources("lib", "1.0", sources(), mud::Os::macos, "/src/lib", disk);
  REQUIRE(mac_layout);
  CHECK(mac_layout->files ==
        std::vector<std::string>{"platform/macos.c", "src/one.c", "src/two.cpp"});
  CHECK(mac_layout->links.empty());
}

TEST_CASE("backends: header globs, the root as include folder, and errors") {
  SourcesRecipe recipe;
  recipe.include = {"."};
  recipe.headers = {"*.h"};
  auto layout = mud::deps::expand_sources("stb", "", recipe, mud::Os::linux_os, "/s", {
      "stb_image.h", "stb_ds.h", "deprecated/old.h", "tests/x.c"});
  REQUIRE(layout);
  CHECK(layout->files.empty());
  CHECK(layout->headers == std::vector<std::pair<std::string, std::string>>{
                               {"stb_ds.h", ""}, {"stb_image.h", ""}});

  // Without `include`: the folder of that name, or the source folder.
  recipe.include.clear();
  layout = mud::deps::expand_sources("stb", "", recipe, mud::Os::macos, "/s", {"stb_ds.h", "x.c"});
  REQUIRE(layout);
  CHECK(layout->include == std::vector<std::string>{"."});
  recipe.headers.clear();
  layout = mud::deps::expand_sources("stb", "", recipe, mud::Os::macos, "/s",
                                     {"include/stb/a.h", "src/b.h"});
  REQUIRE(layout);
  CHECK(layout->include == std::vector<std::string>{"include"});
  CHECK(layout->headers ==
        std::vector<std::pair<std::string, std::string>>{{"include/stb/a.h", "stb"}});

  recipe.all.files = {"nothing/*.c"};
  auto missing = mud::deps::expand_sources("stb", "", recipe, mud::Os::linux_os, "/s", {"a.h"});
  REQUIRE_FALSE(missing);
  CHECK(missing.error().message.find("`nothing/*.c`") != std::string::npos);

  SourcesRecipe outside = sources();
  outside.headers = {"src/internal.h"};
  auto unowned = mud::deps::expand_sources("lib", "", outside, mud::Os::linux_os, "/s", disk);
  REQUIRE_FALSE(unowned);
  CHECK(unowned.error().message.find("under no `sources.include` folder") != std::string::npos);
}

TEST_CASE("backends: the CMakeLists.txt written for a sources recipe") {
  mud::deps::SourcesLayout layout;
  layout.name = "sqlite3";
  layout.version = "3.50.4";
  layout.root = "/home/u/.mud/src/sqlite3-0123456789abcdef";
  layout.files = {"sqlite3.c"};
  layout.include = {"."};
  layout.headers = {{"sqlite3.h", ""}, {"sub/x.h", "sub"}};
  layout.defines = {"SQLITE_ENABLE_FTS5", "A=\"b c\""};
  layout.links = {"m", "dl"};
  const std::string expected =
      "# Generated by mud for sqlite3 (docs/contracts/backends.md). Do not edit: changes are "
      "overwritten.\n"
      "cmake_minimum_required(VERSION 3.28)\n"
      "project(sqlite3 LANGUAGES C CXX)\n"
      "set(MUD_SOURCE_ROOT \"/home/u/.mud/src/sqlite3-0123456789abcdef\")\n"
      "\n"
      "add_library(sqlite3 STATIC\n"
      "  \"${MUD_SOURCE_ROOT}/sqlite3.c\"\n"
      ")\n"
      "target_include_directories(sqlite3 PUBLIC\n"
      "  \"$<BUILD_INTERFACE:${MUD_SOURCE_ROOT}/.>\"\n"
      "  \"$<INSTALL_INTERFACE:include>\")\n"
      "target_compile_definitions(sqlite3 PUBLIC \"SQLITE_ENABLE_FTS5\" \"A=\\\"b c\\\"\")\n"
      "target_link_libraries(sqlite3 PUBLIC m dl)\n"
      "\n"
      "install(TARGETS sqlite3 EXPORT mud-targets ARCHIVE DESTINATION lib LIBRARY DESTINATION lib "
      "RUNTIME DESTINATION bin)\n"
      "install(FILES \"${MUD_SOURCE_ROOT}/sqlite3.h\" DESTINATION \"include\")\n"
      "install(FILES \"${MUD_SOURCE_ROOT}/sub/x.h\" DESTINATION \"include/sub\")\n"
      "install(EXPORT mud-targets NAMESPACE sqlite3:: DESTINATION lib/cmake/sqlite3 FILE "
      "sqlite3-targets.cmake)\n"
      "file(WRITE \"${CMAKE_CURRENT_BINARY_DIR}/sqlite3-config.cmake\"\n"
      "  \"include(\\\"\\${CMAKE_CURRENT_LIST_DIR}/sqlite3-targets.cmake\\\")\\n\")\n"
      "install(FILES \"${CMAKE_CURRENT_BINARY_DIR}/sqlite3-config.cmake\"\n"
      "  \"${CMAKE_CURRENT_BINARY_DIR}/sqlite3-config-version.cmake\" DESTINATION "
      "lib/cmake/sqlite3)\n"
      "include(CMakePackageConfigHelpers)\n"
      "write_basic_package_version_file(\"${CMAKE_CURRENT_BINARY_DIR}/sqlite3-config-version.cmake\" "
      "VERSION 3.50.4 COMPATIBILITY AnyNewerVersion)\n";
  CHECK(mud::deps::sources_cmakelists(layout) == expected);
  layout.shared = true;
  std::string shared = expected;
  shared.replace(shared.find(" STATIC\n"), 8, " SHARED\n");
  CHECK(mud::deps::sources_cmakelists(layout) == shared);
  layout.shared = false;

  layout.files.clear();
  layout.version.clear();
  const std::string header_only = mud::deps::sources_cmakelists(layout);
  CHECK(header_only.find("add_library(sqlite3 INTERFACE)\n") != std::string::npos);
  CHECK(header_only.find("target_link_libraries(sqlite3 INTERFACE m dl)") != std::string::npos);
  CHECK(header_only.find("config-version") == std::string::npos);
}

TEST_CASE("backends: links of a sources recipe name frameworks and packages of the platform") {
  mud::deps::SourcesLayout layout;
  layout.name = "viewer";
  layout.version = "1.0";
  layout.root = "/src/viewer";
  layout.files = {"viewer.c"};
  layout.links = {"z", "OpenGL", "-framework Cocoa", "Threads"};
  mud::deps::SourcesLayout extra;
  extra.name = "extra";
  extra.files = {"extra.c"};
  extra.links = {"X11"};
  layout.libraries.push_back(extra);
  const std::string text = mud::deps::sources_cmakelists(layout);
  CAPTURE(text);
  CHECK(text.find("set(MUD_SOURCE_ROOT \"/src/viewer\")\nfind_package(OpenGL REQUIRED)\n"
                  "find_package(Threads REQUIRED)\nfind_package(X11 REQUIRED)\n") !=
        std::string::npos);
  CHECK(text.find("target_link_libraries(viewer PUBLIC z OpenGL::GL \"-framework Cocoa\" "
                  "Threads::Threads)\n") != std::string::npos);
  CHECK(text.find("find_dependency(OpenGL)\\nfind_dependency(Threads)\\n") != std::string::npos);
  CHECK(text.find("Libs.private: -lz -lGL -Wl,-framework,Cocoa -pthread\\n") != std::string::npos);
}

TEST_CASE("backends: a sources recipe with deps looks them up and links their targets") {
  mud::deps::SourcesLayout layout;
  layout.name = "implot";
  layout.version = "1.1";
  layout.root = "/src/implot";
  layout.files = {"implot.cpp"};
  layout.include = {"."};
  layout.finds = {{"imgui", false, {}}, {"SDL3", true, {"Headers"}}};
  layout.dep_targets = {"imgui::imgui", "SDL3::Headers"};
  const std::string text = mud::deps::sources_cmakelists(layout);
  CAPTURE(text);
  CHECK(text.find("set(MUD_SOURCE_ROOT \"/src/implot\")\n"
                  "find_package(\"imgui\" CONFIG REQUIRED)\n"
                  "find_package(\"SDL3\" MODULE COMPONENTS \"Headers\" REQUIRED)\n") !=
        std::string::npos);
  CHECK(text.find("target_link_libraries(implot PUBLIC \"imgui::imgui\" \"SDL3::Headers\")\n") !=
        std::string::npos);
  // Its config file looks them up before it names their targets.
  CHECK(text.find("  \"include(CMakeFindDependencyMacro)\\nfind_dependency(\\\"imgui\\\" CONFIG)\\n"
                  "find_dependency(\\\"SDL3\\\" MODULE COMPONENTS \\\"Headers\\\")\\n"
                  "include(\\\"\\${CMAKE_CURRENT_LIST_DIR}/implot-targets.cmake\\\")\\n\")\n") !=
        std::string::npos);
  layout.files.clear();
  CHECK(mud::deps::sources_cmakelists(layout).find("target_link_libraries(implot INTERFACE") !=
        std::string::npos);
}

TEST_CASE("backends: more libraries of one sources entry, as inih ships") {
  // inih: libinih from ini.c, and libINIReader from cpp/INIReader.cpp, which uses it.
  const std::vector<std::string> inih_disk = {"ini.c", "ini.h", "cpp/INIReader.cpp",
                                              "cpp/INIReader.h", "examples/x.c"};
  SourcesRecipe recipe;
  recipe.all.files = {"ini.c"};
  recipe.include = {"."};
  recipe.headers = {"ini.h"};
  recipe.libraries["INIReader"].all.files = {"cpp/INIReader.cpp"};
  recipe.libraries["INIReader"].all.defines = {"INI_CPP"};
  recipe.libraries["INIReader"].include = {"cpp"};
  auto layout =
      mud::deps::expand_sources("inih", "63", recipe, mud::Os::linux_os, "/s/inih", inih_disk);
  REQUIRE(layout);
  CHECK(layout->files == std::vector<std::string>{"ini.c"});
  CHECK(layout->headers == std::vector<std::pair<std::string, std::string>>{{"ini.h", ""}});
  REQUIRE(layout->libraries.size() == 1);
  const mud::deps::SourcesLayout& reader = layout->libraries.front();
  CHECK(reader.name == "INIReader");
  CHECK(reader.files == std::vector<std::string>{"cpp/INIReader.cpp"});
  CHECK(reader.include == std::vector<std::string>{"cpp"});
  CHECK(reader.headers ==
        std::vector<std::pair<std::string, std::string>>{{"cpp/INIReader.h", ""}});

  const std::string text = mud::deps::sources_cmakelists(*layout);
  CHECK(text.find("add_library(INIReader STATIC\n  \"${MUD_SOURCE_ROOT}/cpp/INIReader.cpp\"\n)\n") !=
        std::string::npos);
  CHECK(text.find("target_link_libraries(INIReader PUBLIC inih)\n") != std::string::npos);
  CHECK(text.find("install(TARGETS INIReader EXPORT mud-targets") != std::string::npos);
  CHECK(text.find("install(FILES \"${MUD_SOURCE_ROOT}/cpp/INIReader.h\" DESTINATION "
                  "\"include\")\n") != std::string::npos);
  // One package, `inih::inih` and `inih::INIReader`, and a .pc file for each.
  CHECK(text.find("install(EXPORT mud-targets NAMESPACE inih:: ") != std::string::npos);
  CHECK(text.find("file(WRITE \"${CMAKE_CURRENT_BINARY_DIR}/inih.pc\" "
                  "\"prefix=${CMAKE_INSTALL_PREFIX}\\nlibdir=\\${prefix}/lib\\n") !=
        std::string::npos);
  CHECK(text.find("Name: INIReader\\nDescription: INIReader, built by mud from its "
                  "sources\\nVersion: 63\\nRequires: inih\\nCflags: -I\\${includedir} "
                  "-DINI_CPP\\nLibs: -L\\${libdir} -lINIReader\\n\")\n") != std::string::npos);
  CHECK(text.find("install(FILES \"${CMAKE_CURRENT_BINARY_DIR}/INIReader.pc\" DESTINATION "
                  "lib/pkgconfig)\n") != std::string::npos);

  // An entry of one library writes no .pc file, as before.
  recipe.libraries.clear();
  auto single =
      mud::deps::expand_sources("inih", "63", recipe, mud::Os::linux_os, "/s/inih", inih_disk);
  REQUIRE(single);
  CHECK(mud::deps::sources_cmakelists(*single).find(".pc") == std::string::npos);

  // A library named as its main one, a glob that matches nothing, and the rules.
  recipe.libraries["INIH"].all.files = {"cpp/INIReader.cpp"};
  auto same = mud::deps::expand_sources("inih", "63", recipe, mud::Os::linux_os, "/s", inih_disk);
  REQUIRE_FALSE(same);
  CHECK(same.error().message.find("the name of its main library") != std::string::npos);
  recipe.libraries.clear();
  recipe.libraries["INIReader"].all.files = {"cpp/nothing.cpp"};
  auto none = mud::deps::expand_sources("inih", "63", recipe, mud::Os::linux_os, "/s", inih_disk);
  REQUIRE_FALSE(none);
  CHECK(none.error().message.find("`cpp/nothing.cpp`") != std::string::npos);

  Settings settings;
  settings.build = "sources";
  settings.sources = recipe;
  CHECK(mud::check_build_settings(settings).empty());
  settings.sources->libraries["Bad Name"] = {};
  CHECK(mud::check_build_settings(settings).find("`sources.libraries.Bad Name`") !=
        std::string::npos);
  settings.sources->libraries.erase("Bad Name");
  settings.sources->libraries["inireader"] = {};
  CHECK(mud::check_build_settings(settings).find("only in case") != std::string::npos);
  settings.sources->libraries.erase("inireader");
  settings.sources->libraries["INIReader"].include = {"../up"};
  CHECK(mud::check_build_settings(settings).find("`sources.libraries.INIReader.include`") !=
        std::string::npos);
}

TEST_CASE("backends: placeholders") {
  auto names = mud::placeholders_in("--prefix={prefix}:{deps.zlib}");
  REQUIRE(names);
  CHECK(*names == std::vector<std::string>{"prefix", "deps.zlib"});
  CHECK(mud::placeholders_in("${{HOME}}")->empty());
  CHECK_FALSE(mud::placeholders_in("{prefix"));
  CHECK_FALSE(mud::placeholders_in("a}b"));
  CHECK_FALSE(mud::placeholders_in("{}"));

  const std::map<std::string, std::string> values = {{"prefix", "/p"}, {"jobs", "8"}};
  CHECK(mud::expand_placeholders("--prefix={prefix}", values).value() == "--prefix=/p");
  CHECK(mud::expand_placeholders("-j{jobs} ${{X}}", values).value() == "-j8 ${X}");
  auto unknown = mud::expand_placeholders("{cc}", values);
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message.find("`{cc}`") != std::string::npos);

  auto command =
      mud::deps::expand_command({"make", "CFLAGS={prefix} -O2", "-j{jobs}"}, values);
  REQUIRE(command);
  CHECK(*command == std::vector<std::string>{"make", "CFLAGS=/p -O2", "-j8"});
}

TEST_CASE("backends: a path has `/` for every program but cmd") {
  const std::string path = "C:\\Users\\me/.mud";
  for (const char* program : {"cmake", "perl", "nmake", "powershell", "{source}/Configure"}) {
    CAPTURE(program);
    CHECK(mud::deps::command_path(path, program, mud::Os::windows) == "C:/Users/me/.mud");
  }
  for (const char* program : {"cmd", "CMD", "{source}/build.bat", "{source}/build.cmd"}) {
    CAPTURE(program);
    CHECK(mud::deps::command_path(path, program, mud::Os::windows) == "C:\\Users\\me\\.mud");
  }
  CHECK(mud::deps::command_path("/a\\b", "cmake", mud::Os::linux_os) == "/a\\b"); // a file name
}

TEST_CASE("backends: the rules of the build setting") {
  CHECK(mud::check_build_settings(Settings{}).empty());
  CHECK(mud::check_build_settings(with_commands(commands())).empty());

  Settings unknown;
  unknown.build = "meson";
  CHECK(mud::check_build_settings(unknown).find("`build` must be") != std::string::npos);

  Settings missing;
  missing.build = "sources";
  CHECK(mud::check_build_settings(missing).find("needs a `sources` table") != std::string::npos);

  Settings stray;
  stray.sources = sources();
  CHECK(mud::check_build_settings(stray).find("needs `build = \"sources\"`") != std::string::npos);

  Settings with_options = with_commands(commands());
  with_options.options["X"] = "ON";
  CHECK(mud::check_build_settings(with_options).find("`options` cannot") != std::string::npos);
  with_options.options = {{"BUILD_SHARED_LIBS", "ON"}}; // which asks nothing of a configure
  CHECK(mud::check_build_settings(with_options).empty());
  // In an index it would stop every mud 0.1.1 from reading the whole of it.
  CHECK(mud::check_build_settings(with_options, true).find("`options` cannot") != std::string::npos);

  CommandsRecipe bad_placeholder = commands();
  bad_placeholder.build = {{"make", "{nope}"}};
  CHECK(mud::check_build_settings(with_commands(bad_placeholder)).find("`{nope}`") !=
        std::string::npos);

  CommandsRecipe bad_dep = commands();
  bad_dep.install = {{"make", "{deps.openssl}"}};
  CHECK(mud::check_build_settings(with_commands(bad_dep)).find("no package in `commands.deps`") !=
        std::string::npos);

  Settings bad_sources_dep;
  bad_sources_dep.build = "sources";
  bad_sources_dep.sources = sources();
  bad_sources_dep.sources->deps = {"ImGui"};
  CHECK(mud::check_build_settings(bad_sources_dep) ==
        "`sources.deps`: `ImGui` is not a package name");

  CommandsRecipe undeclared = commands();
  undeclared.build = {{"cmake", "--build", "."}};
  CHECK(mud::check_build_settings(with_commands(undeclared)).find("`cmake` is not in") !=
        std::string::npos);

  CommandsRecipe script = commands();
  script.configure = {{"{source}/configure", "--prefix={prefix}"}};
  CHECK(mud::check_build_settings(with_commands(script)).empty());

  // The library's own script stays in its folder: `{source}/..` would reach any program.
  for (const char* program : {"{source}/../../../../bin/sh", "{build}/x/../../y", "{source}/",
                              "{source}//bin/sh", "{source}/{prefix}/x", "{build}/a\\b"}) {
    CAPTURE(program);
    CommandsRecipe outside = commands();
    outside.build = {{program, "-c", "true"}};
    CHECK(mud::check_build_settings(with_commands(outside))
              .starts_with("`commands.build`: the program `" + std::string(program) + "` "));
  }
  CommandsRecipe nested = commands();
  nested.build = {{"{build}/tools/./gen.sh"}};
  CHECK(mud::check_build_settings(with_commands(nested)).empty());

  // `subdir` is checked here too, for any source of settings.
  Settings subdir;
  subdir.subdir = "build/../..";
  CHECK(mud::check_build_settings(subdir) == "`subdir` must not contain `..`: `build/../..`");
  subdir.subdir = "build/cmake";
  CHECK(mud::check_build_settings(subdir).empty());

  CommandsRecipe no_install = commands();
  no_install.install.clear();
  CHECK_FALSE(mud::check_build_settings(with_commands(no_install)).empty());

  Settings escaping;
  escaping.build = "sources";
  escaping.sources = sources();
  escaping.sources->all.files = {"../outside.c"};
  CHECK(mud::check_build_settings(escaping).find("`..`") != std::string::npos);

  Settings platform = escaping;
  platform.sources = sources();
  platform.sources->platform["beos"] = {};
  CHECK(mud::check_build_settings(platform).find("not a platform") != std::string::npos);
}

TEST_CASE("backends: profile flags") {
  mud::Profile profile;
  profile.os = mud::Os::macos;
  profile.build_type = "RelWithDebInfo";
  profile.debug_info = false;
  profile.cpp = 20;
  profile.compiler.sysroot = "/sdk";
  profile.macos_deployment_target = "14.0";
  profile.sanitizers = {"undefined", "address"};
  const mud::deps::CompilerFlags flags = mud::deps::profile_flags(profile, "-std=c++2a");
  CHECK(flags.cflags ==
        "-O2 -fPIC -fsanitize=address,undefined -isysroot /sdk -mmacosx-version-min=14.0");
  CHECK(flags.cxxflags == flags.cflags + " -std=c++2a");
  CHECK(flags.ldflags == "-fsanitize=address,undefined -isysroot /sdk -mmacosx-version-min=14.0");
  profile.build_type = "Release";
  CHECK(mud::deps::profile_flags(profile, "-std=c++20").cflags.starts_with("-O3 -DNDEBUG -fPIC"));

  mud::Profile linux_profile;
  linux_profile.os = mud::Os::linux_os;
  linux_profile.build_type = "Debug";
  CHECK(mud::deps::profile_flags(linux_profile, "-std=c++20").cflags == "-g -fPIC");
  CHECK(mud::deps::profile_flags(linux_profile, "-std=c++20").ldflags.empty());
}

namespace {

// Linux arm64 from Linux x86-64, as CMake resolves the file of a cross compiler.
Profile cross_profile() {
  Profile profile;
  profile.os = mud::Os::linux_os;
  profile.compiler.id = profile.compiler.c_id = "GNU";
  profile.compiler.frontend = "gnu";
  profile.compiler.cc = "/usr/bin/aarch64-linux-gnu-gcc";
  profile.compiler.cxx = "/usr/bin/aarch64-linux-gnu-g++";
  profile.build_type = "RelWithDebInfo";
  profile.debug_info = false;
  profile.cpp = 20;
  mud::ToolchainTarget target;
  target.file = "/p/arm64.cmake";
  target.system = "Linux";
  target.name = "Linux arm64";
  target.foreign = true;
  target.emulator = {"/usr/bin/qemu-aarch64", "-L", "/usr/aarch64-linux-gnu"};
  mud::TargetCommands& commands = target.commands;
  commands.cc = {"--sysroot=/an sdk", "-mcpu=cortex-a72"};
  commands.cxx = {"--sysroot=/an sdk", "-std=gnu++17"};
  commands.link_program = {"-Wl,--gc-sections"};
  commands.link_shared = {"-Wl,-z,defs"};
  commands.build_types = {{"C_RELWITHDEBINFO", {"-O2", "-g", "-DNDEBUG"}},
                          {"CXX_RELWITHDEBINFO", {"-O2", "-g", "-DNDEBUG"}}};
  commands.tools = {{"AR", "/usr/bin/aarch64-linux-gnu-ar"}, {"LINKER", "/usr/bin/aarch64-linux-gnu-ld"}};
  commands.triple = "aarch64-linux-gnu";
  commands.processor = "arm64";
  commands.crosses = true;
  commands.own_cc = {"/usr/bin/cc"};
  commands.own_cxx = {"/usr/bin/c++"};
  commands.own_triple = "x86_64-linux-gnu";
  profile.compiler.target = target;
  return profile;
}

CommandsRecipe recipe_of(const std::string& build) {
  const auto entry = mud::parse_index_entry(
      "name = \"x\"\ngit = \"https://e/x\"\nrev = \"" + std::string(40, 'a') + "\"\nversion = \"1.0\"\nbuild = \"" + build + "\"\n",
      "x.toml");
  REQUIRE(entry);
  return *entry->settings.commands;
}

} // namespace

TEST_CASE("backends: a configure script for another system") {
  using mud::deps::BuildSystem;
  const Profile profile = cross_profile();
  const mud::deps::CompilerFlags flags = mud::deps::profile_flags(profile, "-std=c++20");
  CHECK(flags.cflags == "-O2 -fPIC");
  CHECK(flags.cxxflags == "-O2 -fPIC"); // the toolchain file chose the standard
  CHECK(flags.ldflags == "-Wl,--gc-sections");
  CHECK(mud::deps::profile_flags(profile, "-std=c++20", true).ldflags == "-Wl,-z,defs");
  Profile without = profile;
  without.compiler.target->commands.cxx = {"--sysroot=/an sdk"};
  CHECK(mud::deps::profile_flags(without, "-std=c++2a").cxxflags == "-O2 -fPIC -std=c++2a");
  const mud::deps::Aim aim =
      mud::deps::aim(BuildSystem::autoconf, profile, flags, "-L/store/z/lib " + flags.ldflags, {}, {});
  CHECK(aim.args == std::vector<std::string>{"--host=aarch64-linux-gnu", "--build=x86_64-linux-gnu"});
  CHECK(aim.cross_file.empty());
  CHECK(aim.environment.at("CC") ==
        "/usr/bin/aarch64-linux-gnu-gcc '--sysroot=/an sdk' -mcpu=cortex-a72");
  CHECK(aim.environment.at("AR") == "/usr/bin/aarch64-linux-gnu-ar");
  CHECK(aim.environment.at("LD") == "/usr/bin/aarch64-linux-gnu-ld");
  CHECK(aim.environment.at("CC_FOR_BUILD") == "/usr/bin/cc");

  // Two of one name: the script finds out by itself. This machine's own system: nothing is said.
  Profile same = profile;
  same.compiler.target->commands.own_triple = "aarch64-linux-gnu";
  CHECK(mud::deps::aim(BuildSystem::autoconf, same, flags, "", {}, {}).args ==
        std::vector<std::string>{"--host=aarch64-linux-gnu"});
  same.compiler.target->commands.crosses = false;
  const mud::deps::Aim here = mud::deps::aim(BuildSystem::autoconf, same, flags, "", {}, {});
  CHECK(here.args.empty());
  CHECK_FALSE(here.environment.contains("CC_FOR_BUILD"));
}

TEST_CASE("backends: a Meson build for another system") {
  using mud::deps::BuildSystem;
  const Profile profile = cross_profile();
  const mud::deps::CompilerFlags flags = mud::deps::profile_flags(profile, "-std=c++20");
  const mud::deps::Aim aim = mud::deps::aim(BuildSystem::meson, profile, flags,
                                            "-L\"/a home/z/lib\" -Wl,--gc-sections", "/b/target.ini", "/h/pkg-config");
  CHECK(aim.args == std::vector<std::string>{"--cross-file=/b/target.ini"});
  for (const char* line :
       {"\nc = '/usr/bin/aarch64-linux-gnu-gcc'\n", "\nar = '/usr/bin/aarch64-linux-gnu-ar'\n",
        "\npkg-config = '/h/pkg-config'\n",
        "\nexe_wrapper = ['/usr/bin/qemu-aarch64', '-L', '/usr/aarch64-linux-gnu']\n",
        "\nc_args = ['--sysroot=/an sdk', '-mcpu=cortex-a72', '-O2', '-fPIC']\n",
        "\nc_link_args = ['--sysroot=/an sdk', '-mcpu=cortex-a72', '-L/a home/z/lib', '-Wl,--gc-sections']\n",
        "\nneeds_exe_wrapper = true\n", "\nsystem = 'linux'\ncpu_family = 'aarch64'\ncpu = 'aarch64'\nendian = 'little'\n"}) {
    CAPTURE(line);
    CHECK(aim.cross_file.find(line) != std::string::npos);
  }
  // The key says what the target is, and not where the packages are, whose keys say it.
  CHECK(aim.identity == mud::deps::aim(BuildSystem::meson, profile, flags, flags.ldflags, {}, {}).identity);
  Profile other = profile;
  other.compiler.target->commands.cc.push_back("-DX");
  CHECK(aim.identity != mud::deps::aim(BuildSystem::meson, other, flags, flags.ldflags, {}, {}).identity);
}

TEST_CASE("backends: the shared library of an autotools or a meson recipe") {
  using mud::deps::BuildSystem;
  const auto has = [](const CommandsRecipe& recipe, const std::string& word) {
    const auto& words = recipe.configure.front();
    return std::find(words.begin(), words.end(), word) != words.end();
  };
  CommandsRecipe recipe = recipe_of("autotools");
  CHECK(mud::deps::build_system(recipe) == BuildSystem::autoconf);
  CHECK(mud::deps::with_arguments(recipe, {}, false) == recipe);
  recipe = mud::deps::with_arguments(recipe, {"--host=x"}, true);
  CHECK(has(recipe, "--enable-shared"));
  CHECK(has(recipe, "--disable-static"));
  CHECK_FALSE(has(recipe, "--disable-shared"));
  CHECK_FALSE(has(recipe, "--enable-static"));
  CHECK(recipe.configure.front().back() == "--host=x");
  recipe = recipe_of("meson");
  CHECK(mud::deps::build_system(recipe) == BuildSystem::meson);
  recipe = mud::deps::with_arguments(recipe, {}, true);
  CHECK(has(recipe, "--default-library=shared"));
  CHECK_FALSE(has(recipe, "--default-library=static"));
  // OpenSSL's `Configure` is no script of autoconf's, nor is what a shell is given to run.
  recipe.configure = {{"perl", "{source}/Configure"}, {"sh", "-ec", "{source}/configure"}};
  CHECK(mud::deps::build_system(recipe) == BuildSystem::other);

  CHECK(mud::deps::made_by_autoconf("#! /bin/sh\n# Guess values.\n# Generated by GNU Autoconf 2.72 for x.\n"));
  CHECK(mud::deps::made_by_autoconf("#! /bin/sh\n# Generated by Autoconf 2.52.20250126.\n"));
  CHECK_FALSE(mud::deps::made_by_autoconf("#!/bin/sh\n# FFmpeg configure script, not autoconf's\n"));
  CHECK(mud::deps::run_path_flags({}).empty());
  CHECK(mud::deps::run_path_flags({"/s/a/lib", "/s/b/lib"}) == "-Wl,-rpath,/s/a/lib -Wl,-rpath,/s/b/lib");
}

TEST_CASE("backends: a .pdb file that a library installs may be missing") {
  using mud::deps::with_optional_pdb;
  const std::string head = "  file(INSTALL DESTINATION \"${CMAKE_INSTALL_PREFIX}/bin\" TYPE FILE";
  const std::string pdb = " FILES \"C:/b/glew32d.pdb\")\nendif()\n";
  CHECK(with_optional_pdb(head + pdb) == head + " OPTIONAL" + pdb);
  const std::string list = " FILES\n    \"C:/b/a.dll\"\n    \"C:/b/a.pdb\"\n    )\nendif()\n";
  CHECK(with_optional_pdb(head + list) == head + " OPTIONAL" + list);
  const std::string crlf = " FILES \"C:/b/glew32d.pdb\")\r\nendif()\r\n";
  CHECK(with_optional_pdb(head + crlf) == head + " OPTIONAL" + crlf);
  // Any other call stays, before and after it too.
  for (const std::string& same :
       std::vector<std::string>{
        head + " OPTIONAL" + pdb, head + " FILES \"C:/b/a.dll\")\n",
        "  file(INSTALL DESTINATION \"x\" TYPE DIRECTORY FILES \"C:/b/a (1).pdb/\")\n",
        "include(\"C:/b/a.pdb\")\n", ""}) {
    CHECK(with_optional_pdb(same) == same);
    CHECK(with_optional_pdb(same + head + pdb + same) == same + head + " OPTIONAL" + pdb + same);
  }
}

TEST_CASE("backends: profile flags for cl") {
  mud::Profile profile;
  profile.os = mud::Os::windows;
  profile.compiler.frontend = "msvc";
  profile.build_type = "Debug";
  profile.cpp = 20;
  profile.msvc_runtime = "MDd";
  mud::deps::CompilerFlags flags = mud::deps::profile_flags(profile, "-std:c++20");
  CHECK(flags.cflags == "/Z7 /Ob0 /Od /RTC1 /MDd");
  CHECK(flags.cxxflags == "/Z7 /Ob0 /Od /RTC1 /MDd /EHsc -std:c++20");
  CHECK(flags.ldflags.empty());
  profile.debug_info = false;
  CHECK(mud::deps::profile_flags(profile, "-std=c++20").cflags == "/O2 /Ob2 /MDd");

  profile.build_type = "Release";
  profile.msvc_runtime = "MT";
  profile.cpp = 23;
  profile.sanitizers = {"address"};
  flags = mud::deps::profile_flags(profile, "-std:c++latest");
  CHECK(flags.cflags == "/O2 /Ob2 /DNDEBUG /MT /fsanitize=address");
  CHECK(flags.cxxflags == flags.cflags + " /EHsc -std:c++latest");
  CHECK(flags.ldflags.empty());

  // cl has no flag for C++11.
  CHECK(mud::deps::profile_flags(profile, "").cxxflags.ends_with(" /EHsc"));
}

TEST_CASE("backends: index and manifest read the same tables") {
  const std::string rev = "cd952f49f95bb27154ae77dbb103032d95f6e580";
  const std::string recipe =
      "build = \"commands\"\n"
      "[commands]\n"
      "tools = [\"perl\", \"make\"]\n"
      "configure = [[\"perl\", \"{source}/Configure\", \"--prefix={prefix}\"]]\n"
      "build = [[\"make\", \"-j{jobs}\"]]\n"
      "install = [[\"make\", \"install_sw\"]]\n";
  auto entry = mud::parse_index_entry("name = \"openssl\"\nversion = \"3.5.0\"\ngit = "
                                      "\"https://github.com/openssl/openssl\"\nrev = \"" +
                                          rev + "\"\n" + recipe,
                                      "openssl.toml");
  REQUIRE(entry);
  REQUIRE(entry->settings.commands);
  CHECK(entry->settings.build == "commands");
  CHECK(entry->settings.commands->build ==
        std::vector<CommandsRecipe::Command>{{"make", "-j{jobs}"}});

  auto manifest = mud::parse_manifest(
      "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[dependencies]\n"
      "openssl = { build = \"commands\", commands = { tools = [\"perl\", \"make\"], "
      "configure = [[\"perl\", \"{source}/Configure\", \"--prefix={prefix}\"]], "
      "build = [[\"make\", \"-j{jobs}\"]], install = [[\"make\", \"install_sw\"]] } }\n",
      "mud.toml");
  REQUIRE(manifest);
  CHECK(manifest->dependencies.at(0).settings.commands == entry->settings.commands);

  auto with_deps = mud::parse_index_entry(
      "name = \"implot\"\nversion = \"1.1\"\ngit = \"https://e.org/implot\"\nrev = \"" + rev +
          "\"\nbuild = \"sources\"\n[sources]\nfiles = [\"implot.cpp\"]\ninclude = [\".\"]\n"
          "deps = [\"imgui\"]\n",
      "implot.toml");
  REQUIRE(with_deps);
  CHECK(with_deps->settings.sources->deps == std::vector<std::string>{"imgui"});
  auto manifest_deps = mud::parse_manifest(
      "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[dependencies]\n"
      "implot = { build = \"sources\", sources = { files = [\"implot.cpp\"], include = [\".\"], "
      "deps = [\"imgui\"] } }\n",
      "mud.toml");
  REQUIRE(manifest_deps);
  CHECK(manifest_deps->dependencies.at(0).settings.sources == with_deps->settings.sources);

  auto bad = mud::parse_index_entry("name = \"x\"\nversion = \"1\"\ngit = \"https://e.org/x\"\n"
                                    "rev = \"" + rev + "\"\nbuild = \"sources\"\n"
                                    "[sources]\ninclude = [\".\"]\nfile = [\"a.c\"]\n",
                                    "x.toml");
  REQUIRE_FALSE(bad);
  CHECK(bad.error().message.find("unknown key `sources.file`") != std::string::npos);

  auto wrong_shape = mud::parse_index_entry(
      "name = \"x\"\nversion = \"1\"\ngit = \"https://e.org/x\"\nrev = \"" + rev +
          "\"\nbuild = \"commands\"\n[commands]\ntools = []\nbuild = [\"make\"]\ninstall = []\n",
      "x.toml");
  REQUIRE_FALSE(wrong_shape);
  CHECK(wrong_shape.error().message.find("`commands.build` must be an array of commands") !=
        std::string::npos);
}

TEST_CASE("backends: autotools and meson are commands recipes that say only what differs") {
  const std::string head = "name = \"x\"\nversion = \"1\"\ngit = \"https://e.org/x\"\nrev = \"" +
                           std::string(40, 'a') + "\"\n";
  auto plain = mud::parse_index_entry(head + "build = \"autotools\"\n", "x.toml");
  REQUIRE(plain);
  CHECK(plain->settings.build == "commands");
  REQUIRE(plain->settings.commands);
  const CommandsRecipe autotools = *plain->settings.commands;
  CHECK(autotools.tools == std::vector<std::string>{"sh", "make"});
  REQUIRE(autotools.configure.size() == 1);
  CHECK(autotools.configure.front().at(1) == "{source}/configure");
  CHECK(autotools.build == std::vector<CommandsRecipe::Command>{{"make", "-j{jobs}"}});
  CHECK(autotools.install ==
        std::vector<CommandsRecipe::Command>{{"make", "install", "DESTDIR={destdir}"}});

  // Arguments and tools are added; a step it gives replaces the recipe's.
  auto more = mud::parse_index_entry(
      head + "build = \"autotools\"\n[commands]\ntools = [\"m4\"]\ndeps = [\"zlib\"]\n"
             "args = [\"--with-zlib={deps.zlib}\"]\ninstall = [[\"make\", \"install-static\"]]\n",
      "x.toml");
  REQUIRE(more);
  CommandsRecipe expected = autotools;
  expected.tools = {"sh", "make", "m4"};
  expected.deps = {"zlib"};
  expected.configure.front().push_back("--with-zlib={deps.zlib}");
  expected.install = {{"make", "install-static"}};
  CHECK(more->settings.commands == expected);

  // In a system table too, where it replaces the top level's recipe, and in a manifest.
  const std::string both = head + "build = \"autotools\"\n[windows]\nbuild = \"meson\"\n"
                                  "[windows.commands]\nargs = [\"-Dx=enabled\"]\n";
  auto windows = mud::parse_index_entry(both, "x.toml", "windows");
  REQUIRE(windows);
  REQUIRE(windows->settings.commands);
  CHECK(windows->settings.commands->tools == std::vector<std::string>{"meson", "ninja"});
  CHECK(windows->settings.commands->configure.front().back() == "-Dx=enabled");
  auto linux_entry = mud::parse_index_entry(both, "x.toml", "linux");
  REQUIRE(linux_entry);
  CHECK(linux_entry->settings.commands == autotools);
  auto manifest = mud::parse_manifest("[package]\nname = \"app\"\nversion = \"0.1.0\"\n"
                                      "[dependencies]\nx = { git = \"https://e.org/x\", "
                                      "build = \"autotools\" }\n",
                                      "mud.toml");
  REQUIRE(manifest);
  CHECK(manifest->dependencies.at(0).settings.commands == autotools);

  // `args` has no `configure` to be added to.
  for (const std::string& stray :
       {std::string("build = \"commands\"\n[commands]\nargs = [\"-x\"]\n"),
        std::string("build = \"meson\"\n[commands]\nargs = [\"-x\"]\nconfigure = []\n")}) {
    auto refused = mud::parse_index_entry(head + stray, "x.toml");
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message.find("`commands.args` is added to") != std::string::npos);
  }
}

TEST_CASE("backends: sources.libraries is read from an index file and a manifest alike") {
  const std::string rev = "611ab51f8dd7ec583543815b0de693495045fbf8";
  auto entry = mud::parse_index_entry(
      "name = \"inih\"\nversion = \"63\"\ngit = \"https://github.com/benhoyt/inih\"\n"
      "rev = \"" + rev + "\"\nbuild = \"sources\"\n[sources]\nfiles = [\"ini.c\"]\n"
      "include = [\".\"]\n[sources.libraries.INIReader]\nfiles = [\"cpp/INIReader.cpp\"]\n"
      "include = [\"cpp\"]\nheaders = [\"cpp/INIReader.h\"]\n",
      "inih.toml");
  REQUIRE(entry);
  REQUIRE(entry->settings.sources);
  const auto& libraries = entry->settings.sources->libraries;
  REQUIRE(libraries.contains("INIReader"));
  CHECK(libraries.at("INIReader").all.files == std::vector<std::string>{"cpp/INIReader.cpp"});
  CHECK(libraries.at("INIReader").headers == std::vector<std::string>{"cpp/INIReader.h"});

  auto manifest = mud::parse_manifest(
      "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[dependencies]\n"
      "inih = { git = \"https://github.com/benhoyt/inih\", rev = \"" + rev + "\", "
      "build = \"sources\", sources = { files = [\"ini.c\"], include = [\".\"], libraries = "
      "{ INIReader = { files = [\"cpp/INIReader.cpp\"], include = [\"cpp\"], "
      "headers = [\"cpp/INIReader.h\"] } } } }\n",
      "mud.toml");
  REQUIRE(manifest);
  CHECK(manifest->dependencies.at(0).settings.sources == entry->settings.sources);

  auto unknown = mud::parse_index_entry(
      "name = \"inih\"\nversion = \"63\"\ngit = \"https://github.com/benhoyt/inih\"\n"
      "rev = \"" + rev + "\"\nbuild = \"sources\"\n[sources]\nfiles = [\"ini.c\"]\n"
      "include = [\".\"]\n[sources.libraries.INIReader]\nlinux = {}\n",
      "inih.toml");
  REQUIRE_FALSE(unknown);
  CHECK(unknown.error().message.find("sources.libraries.INIReader.linux") != std::string::npos);
}

TEST_CASE("the Meson a library asks for is read from its own meson.build") {
  using mud::deps::meson_needed;
  CHECK(meson_needed("project('glib', 'c',\n  version : '2.90.3',\n  meson_version : '>= 1.4.0',\n"
                     "  default_options : ['b_ndebug=if-release'])\n") == "1.4.0");
  CHECK(meson_needed("project('x', 'c', meson_version: '>=0.54.0')") == "0.54.0");
  CHECK(meson_needed("project('x', 'c', meson_version: ['>= 1.3', '< 2'])") == "1.3");
  CHECK(meson_needed("# meson_version : '>= 9.0'\nproject('x', 'c')\n").empty());
  CHECK(meson_needed("project('x', 'c', meson_version: '< 2')\nif v.version_compare('>= 3')\n")
            .empty());
  CHECK(meson_needed("").empty());
  using mud::deps::new_meson_help;
  // The distribution's own first, unless that is what is too old.
  CHECK(new_meson_help("1.4.0", mud::Os::linux_os, "ID=fedora\n", false)
            .starts_with("sudo dnf install meson; if that is older than 1.4.0, pipx install meson"));
  CHECK(new_meson_help("1.4.0", mud::Os::linux_os, "ID=fedora\n", true).find("1.4.0 or newer") !=
        std::string::npos);
  CHECK(new_meson_help("1.4.0", mud::Os::linux_os, "ID=gentoo\n", false).find("1.4.0 or newer") !=
        std::string::npos);
}

TEST_CASE("backends: the help for a missing tool names an install that the search reaches") {
  using mud::Os;
  using mud::deps::tool_install_help;
  const std::string bison_line = "`from-machine = [\"BISON\"]`";
  // A recipe's `tools` are looked for in the user's PATH too: Homebrew's copy is found. nasm is
  // not one of the Xcode command line tools (FreeRDP and vcmi, for the index's ffmpeg).
  CHECK(tool_install_help("nasm", Os::macos, "", "") ==
        "install it, for example with `brew install nasm`");
  CHECK(tool_install_help("flex", Os::macos, "", "").find("xcode-select --install") !=
        std::string::npos);
  // A configure's lookup sees /usr/bin and /bin only: the Xcode command line tools, or
  // Homebrew's copy with the line that leaves it to the machine.
  const std::string configure = tool_install_help("bison", Os::macos, "", bison_line);
  CHECK(configure.find("xcode-select --install") != std::string::npos);
  CHECK(configure.find(bison_line) != std::string::npos);
  CHECK(tool_install_help("doxygen", Os::macos, "", "`from-machine = [\"Doxygen\"]`") ==
        "install it with `brew install doxygen`, and add `from-machine = [\"Doxygen\"]` under "
        "[cmake]: builds see only /usr/bin and /bin");
  CHECK(tool_install_help("msgfmt", Os::macos, "", "").find("brew install gettext") !=
        std::string::npos);
  // Linux: the distribution's package, by the program's package where its name differs
  // (Cataclysm-DDA's msgfmt), and the line for a copy outside /usr/bin and /bin.
  CHECK(tool_install_help("flex", Os::linux_os, "ID=ubuntu\n", "") == "sudo apt install flex");
  CHECK(tool_install_help("msgfmt", Os::linux_os, "ID=ubuntu\n", "") ==
        "sudo apt install gettext");
  CHECK(tool_install_help("gperf", Os::linux_os, "ID=ubuntu\n",
                          "`variables-from-machine = [\"GPERF_EXECUTABLE\"]`") ==
        "sudo apt install gperf; if this machine has it outside /usr/bin and /bin, add "
        "`variables-from-machine = [\"GPERF_EXECUTABLE\"]` under [cmake]");
  CHECK(tool_install_help("hg", Os::linux_os, "ID=fedora\n", "") ==
        "sudo dnf install mercurial");
  CHECK(tool_install_help("msgfmt", Os::linux_os, "ID=\"opensuse-leap\"\nID_LIKE=\"suse\"\n", "") ==
        "sudo zypper install gettext-tools");
  CHECK(tool_install_help("make", Os::linux_os, "ID=alpine\n", "") == "apk add make");
  CHECK(tool_install_help("make", Os::linux_os, "ID=nixos\nHOME_URL=\"https://a/search\"\n", "") ==
        "install `make` with your system's package manager");
  // Python, by each system's name for it.
  CHECK(tool_install_help("python3", Os::linux_os, "ID=ubuntu\n", "") == "sudo apt install python3");
  CHECK(tool_install_help("python3", Os::linux_os, "ID=arch\n", "") == "sudo pacman -S python");
  CHECK(tool_install_help("python", Os::windows, "", "").starts_with(
      "install Python from https://www.python.org/downloads/windows"));
  CHECK(mud::deps::dependency_tool_help("python3", Os::macos, "").find("xcode-select --install") !=
        std::string::npos);
  // Windows: winget and choco, flex and bison from WinFlexBison (thrift), gperf (TDLib), nasm,
  // gettext; Perl from winget, nmake from Visual Studio's C++ tools.
  for (const std::string_view tool : {"flex", "bison"}) {
    CHECK(tool_install_help(tool, Os::windows, "", bison_line).find(
              "winget install WinFlexBison.win_flex_bison") != std::string::npos);
  }
  CHECK(tool_install_help("gperf", Os::windows, "", "").find("choco install gperf") !=
        std::string::npos);
  CHECK(tool_install_help("nasm", Os::windows, "", "").find("winget install NASM.NASM") !=
        std::string::npos);
  CHECK(tool_install_help("msgfmt", Os::windows, "", "").find("winget install mlocati.GetText") !=
        std::string::npos);
  CHECK(tool_install_help("perl", Os::windows, "", "").find(
            "winget install StrawberryPerl.StrawberryPerl") != std::string::npos);
  CHECK(tool_install_help("nmake", Os::windows, "", "").find("Visual Studio") !=
        std::string::npos);
  CHECK(tool_install_help("ragel", Os::windows, "", "") ==
        "install `ragel` (winget search ragel or choco search ragel finds a package) and put it "
        "on PATH");
  CHECK(tool_install_help("make", Os::windows, "", "").find("not one for Windows") !=
        std::string::npos);
  // A dependency's configure: no [cmake] line reaches it, and Homebrew's copy is not seen.
  using mud::deps::dependency_tool_help;
  CHECK(dependency_tool_help("doxygen", Os::linux_os, "ID=ubuntu\n") == "sudo apt install doxygen");
  CHECK(dependency_tool_help("bison", Os::macos, "").find("xcode-select") != std::string::npos);
  const std::string mac = dependency_tool_help("doxygen", Os::macos, "");
  CHECK(mac.find("`options`") != std::string::npos);
  CHECK(mac.find("brew install") == std::string::npos);
}

namespace {

// The build key of an entry's settings on one system, as the engine fills it in.
std::string key_on(const std::string& toml, std::string_view system) {
  const auto entry = mud::parse_index_entry(toml, "lib.toml", system);
  REQUIRE_MESSAGE(entry.has_value(), (entry ? std::string() : entry.error().message));
  const Settings& settings = entry->settings;
  mud::KeyInput input;
  input.name = entry->name;
  input.source = mud::source_identity(entry->source);
  input.settings = settings;
  input.options = settings.options;
  input.profile = "profile";
  return mud::build_key(input);
}

} // namespace

TEST_CASE("build key: a system table changes the key on that system only") {
  const std::string top = "name = \"lib\"\nversion = \"1\"\ngit = \"https://e.com/lib\"\n"
                          "rev = \"78e480f5e138acdc05f76c55a2716718cd846364\"\n"
                          "options = { A = 1, FLAGS = \"-Wno-x\" }\n";
  const std::string windows_a = top + "[windows]\noptions = { FLAGS = { unset = true } }\n";
  const std::string windows_b = top + "[windows]\noptions = { B = true }\nsubdir = \"cmake\"\n";
  for (const std::string_view other : {"linux", "macos"}) {
    CAPTURE(other);
    CHECK(key_on(windows_a, other) == key_on(top, other));
    CHECK(key_on(windows_b, other) == key_on(top, other));
  }
  CHECK(key_on(windows_a, "windows") != key_on(top, "windows"));
  CHECK(key_on(windows_b, "windows") != key_on(windows_a, "windows"));

  // The same holds for a recipe's own part for one system.
  const std::string recipe = "name = \"lib\"\nversion = \"1\"\ngit = \"https://e.com/lib\"\n"
                             "rev = \"78e480f5e138acdc05f76c55a2716718cd846364\"\n"
                             "build = \"sources\"\n[sources]\nfiles = [\"*.c\"]\n"
                             "include = [\".\"]\n";
  const std::string with_windows = recipe + "[sources.windows]\nlinks = [\"ws2_32\"]\n";
  CHECK(key_on(with_windows, "linux") == key_on(recipe, "linux"));
  CHECK(key_on(with_windows, "windows") != key_on(recipe, "windows"));
}

TEST_CASE("backends: a public header without an extension is known by how it begins") {
  test::TempDir dir;
  test::put(dir.path / "include/armadillo",
            "// SPDX-License-Identifier: Apache-2.0\n/* Copyright\n * ... */\n\n"
            "#ifndef ARMA_INCLUDES\n#define ARMA_INCLUDES\n#endif\n");
  test::put(dir.path / "include/Dense", "#include \"Core\"\n");
  test::put(dir.path / "include/armadillo_bits/x.hpp", "");
  test::put(dir.path / "include/LICENSE", "Apache License\n#include it with copies\n");
  test::put(dir.path / "include/configure", "#! /bin/sh\n# if you\n#include <stdio.h>\n");
  test::put(dir.path / "include/Makefile", "# include flags\nCC = cc\n");
  SourcesRecipe recipe;
  recipe.include = {"include"};
  const auto layout = mud::deps::expand_sources(
      "armadillo", "", recipe, mud::Os::linux_os, dir.path,
      {"include/armadillo", "include/Dense", "include/armadillo_bits/x.hpp", "include/LICENSE",
       "include/configure", "include/Makefile"});
  REQUIRE(layout);
  CHECK(layout->headers == std::vector<std::pair<std::string, std::string>>{
                               {"include/Dense", ""},
                               {"include/armadillo", ""},
                               {"include/armadillo_bits/x.hpp", "armadillo_bits"}});
}

TEST_CASE("backends: a definition of a recipe that no compiler could be given is refused") {
  SourcesRecipe recipe = sources();
  Settings settings;
  settings.build = "sources";
  recipe.all.defines = {"A=C:\\"};
  settings.sources = recipe;
  CHECK(mud::check_build_settings(settings).find("ends in `\\`") != std::string::npos);
  recipe.all.defines = {"A=1\nB"};
  settings.sources = recipe;
  CHECK(mud::check_build_settings(settings).find("line break") != std::string::npos);
  recipe.all.defines = {"A=\"#1\\\\\""};
  settings.sources = recipe;
  CHECK(mud::check_build_settings(settings) == "");
}

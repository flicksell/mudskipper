// The intercept module outside CMake: the hook file, its input and log, and the configure
// arguments and environment of interception.md.
#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "intercept/intercept.hpp"
#include "intercept/system_pkgconfig.hpp"
#include "util/embedded.hpp"
#include "util/hash.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using mud::Os;

TEST_CASE("install_hook writes the embedded hook under its content's id") {
  test::TempDir temp;
  const auto path = mud::install_hook(temp.path);
  REQUIRE(path.has_value());
  const std::string hook(*mud::embedded_file("src/intercept/mud-hook.cmake"));
  const std::string id = mud::sha256_hex(hook).substr(0, 16);
  CHECK(*path == temp.path / "hook" / ("mud-hook-" + id + ".cmake"));
  CHECK(test::get(*path) == hook);

  const auto again = mud::install_hook(temp.path);
  REQUIRE(again.has_value());
  CHECK(*again == *path);
  CHECK(test::names_in(temp.path / "hook").size() == 1);
}

TEST_CASE("write_hook_state removes the previous log; read_requests reads what is there") {
  test::TempDir temp;
  const fs::path dir = temp.path / "a" / "hook";
  test::put(dir / "requests.jsonl", "");
  REQUIRE(mud::write_hook_state(dir, mud::HookState{}).has_value());
  CHECK_FALSE(fs::exists(dir / "requests.jsonl"));

  const auto none = mud::read_requests(dir);
  REQUIRE(none.has_value());
  CHECK(none->empty());

  test::put(dir / "requests.jsonl",
            R"({"index":0,"kind":"FetchContent","name":"fmt","required":true,"quiet":false,"mode":"",)"
            R"("version":"","url":"https://github.com/fmtlib/fmt","from":"/p/CMakeLists.txt",)"
            R"("answer":"store","found":true,"targets":["fmt::fmt"]})");
  const auto one = mud::read_requests(dir);
  REQUIRE(one.has_value());
  REQUIRE(one->size() == 1);
  CHECK((*one)[0].kind == mud::Request::Kind::fetch_content);
  CHECK((*one)[0].url == "https://github.com/fmtlib/fmt");
  CHECK((*one)[0].targets == std::vector<std::string>{"fmt::fmt"});

  // A lookup the library's own Find module answered: its own answer when it was found, a refusal
  // when it was not. A reason is read when there is one.
  test::put(dir / "requests.jsonl",
            R"({"index":0,"kind":"find_package","name":"CMath","required":true,"quiet":false,)"
            R"("mode":"default","version":"","url":"","from":"","answer":"library",)"
            R"("found":true,"targets":[],"reason":""})" "\n"
            R"({"index":1,"kind":"find_package","name":"Own","required":false,"quiet":false,)"
            R"("mode":"default","version":"","url":"","from":"","answer":"library",)"
            R"("found":false,"targets":[]})" "\n"
            R"({"index":2,"kind":"find_package","name":"PNG","required":true,"quiet":false,)"
            R"("mode":"default","version":"","url":"","from":"","answer":"store-rejected",)"
            R"("found":false,"targets":[],"reason":"PNG::PNG uses /usr/lib/libpng.a"})");
  const auto three = mud::read_requests(dir);
  REQUIRE(three.has_value());
  REQUIRE(three->size() == 3);
  CHECK((*three)[0].answer == mud::Request::Answer::library);
  CHECK((*three)[1].answer == mud::Request::Answer::not_found);
  CHECK((*three)[2].answer == mud::Request::Answer::store_rejected);
  CHECK((*three)[2].reason == "PNG::PNG uses /usr/lib/libpng.a");

  // Written when it starts and again when it ends: the last line counts.
  const std::string start = R"({"index":0,"kind":"find_package","name":"Z","required":false,)"
                            R"("quiet":false,"mode":"","version":"","url":"","from":"",)";
  test::put(dir / "requests.jsonl",
            start + R"("answer":"store-rejected","found":false,"targets":[]})" + "\r\n" + start +
                R"("answer":"store","found":true,"targets":["Z::z"]})" + "\r\n");
  const auto twice = mud::read_requests(dir);
  REQUIRE(twice.has_value());
  REQUIRE(twice->size() == 1);
  CHECK((*twice)[0].answer == mud::Request::Answer::store);
  CHECK((*twice)[0].targets == std::vector<std::string>{"Z::z"});

  test::put(dir / "requests.jsonl", "{\"index\":0,\"kind\":\"find_package\"");
  CHECK_FALSE(mud::read_requests(dir).has_value());
  test::put(dir / "requests.jsonl",
            R"({"index":0,"kind":"find_package","name":"x","required":true,"quiet":false,"mode":"",)"
            R"("version":"","url":"","from":"","answer":"maybe","found":true,"targets":[]})");
  CHECK_FALSE(mud::read_requests(dir).has_value());
}

TEST_CASE("write_hook_state refuses what the hook could not tell apart") {
  test::TempDir temp;
  mud::HookState twice;
  twice.known.resize(2);
  twice.known[0].name = "jpeg";
  twice.known[0].names = {{"JPEG", {}, false}};
  twice.known[1].name = "libjpeg-turbo";
  twice.known[1].names = {{"jpeg", {}, false}};
  CHECK_FALSE(mud::write_hook_state(temp.path, twice).has_value());

  mud::HookState separator;
  separator.system_allowlist = {"a;b"};
  CHECK_FALSE(mud::write_hook_state(temp.path, separator).has_value());
}

TEST_CASE("hook_arguments name the hook, its folder and the prefixes in order") {
  const fs::path hook = "/h/hook/mud-hook-0123456789abcdef.cmake";
  CHECK(mud::hook_arguments(hook, "/h/build/x.hook", {"/s/a", "/s/b"}) ==
        std::vector<std::string>{"-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=" + hook.string(),
                                 "-DMUD_HOOK_DIR=/h/build/x.hook",
                                 "-DCMAKE_PREFIX_PATH=/s/a;/s/b"});
  CHECK(mud::hook_arguments(hook, "/h/build/x.hook", {}).size() == 2);
}

TEST_CASE("hook_environment joins the .pc folders, or names an empty one") {
  test::TempDir temp;
  const auto some =
      mud::hook_environment(temp.path, {"/s/a/lib/pkgconfig", "/s/b/share/pkgconfig"});
  REQUIRE(some.has_value());
#ifdef __APPLE__
  // macOS has no pkg-config of its own: PKG_CONFIG names mud's, a link to this program.
  REQUIRE(some->size() == 2);
  const fs::path program = some->at("PKG_CONFIG");
  CHECK(program == temp.path / "pkgconfig" / "bin" / "pkg-config");
  CHECK(fs::is_symlink(program));
  const auto self = mud::current_executable();
  REQUIRE(self.has_value());
  CHECK(fs::read_symlink(program) == *self);
#else
  REQUIRE(some->size() == 1);
#endif
  const std::string joined = some->at("PKG_CONFIG_LIBDIR");
#ifdef __linux__
  // On Linux the folder of allowlisted system .pc files comes last.
  CHECK(joined == "/s/a/lib/pkgconfig:/s/b/share/pkgconfig:" +
                      (temp.path / "pkgconfig" / "system").string());
#elif defined(_WIN32)
  CHECK(joined == "/s/a/lib/pkgconfig;/s/b/share/pkgconfig"); // ';' separates them on Windows
#else
  CHECK(joined == "/s/a/lib/pkgconfig:/s/b/share/pkgconfig");
#endif

  const auto none = mud::hook_environment(temp.path, {});
  REQUIRE(none.has_value());
  const fs::path empty = none->at("PKG_CONFIG_LIBDIR");
  CHECK(empty.string().starts_with(temp.path.string()));
  CHECK(fs::is_directory(empty));
#ifndef __linux__
  // On Linux this is the system folder, which holds whatever the machine has installed.
  CHECK(fs::is_empty(empty));
#endif
}

TEST_CASE("mud's own pkg-config runs, and is made once") {
  test::TempDir temp;
  const auto own = mud::own_pkg_config(temp.path);
  REQUIRE(own.has_value());
  CHECK(own->stem() == "pkg-config");
  CHECK(test::names_in(own->parent_path()).size() == 1);
  mud::Command version;
  version.program = *own;
  version.args = {"--version"};
  const auto ran = mud::capture(version);
  REQUIRE(ran.has_value());
  CHECK(ran->exit_code == 0);
  CHECK(ran->out.starts_with("0.29.2"));
  CHECK(mud::own_pkg_config(temp.path) == *own);

  // One that another mud left is replaced.
  fs::remove(*own);
  test::put(*own, "old");
  REQUIRE(mud::own_pkg_config(temp.path).has_value());
  CHECK(test::get(*own).size() > 3);
  CHECK(test::names_in(own->parent_path()).size() == 1);
}

TEST_CASE("the machine's pkg-config is the first on PATH") {
  test::TempDir temp;
#ifdef _WIN32
  const fs::path program = temp.path / "b" / "pkg-config.exe";
  const std::string separator = ";";
  const std::string name = "Path"; // as Windows spells it
#else
  const fs::path program = temp.path / "b" / "pkg-config";
  const std::string separator = ":";
  const std::string name = "PATH";
#endif
  test::put(program, "");
  const std::string path =
      (temp.path / "a").string() + separator + (temp.path / "b").string();
  CHECK(mud::machine_pkg_config_program({{name, path}}) == program);
  CHECK(mud::machine_pkg_config_program({{name, (temp.path / "a").string()}}).empty());
  CHECK(mud::machine_pkg_config_program({}).empty());
}

TEST_CASE("dependency_default_options are the contract's, with Python only when chosen") {
  const std::map<std::string, std::string> base = {
      {"BUILD_SHARED_LIBS", "OFF"},
      {"BUILD_TESTING", "OFF"},
      {"CMAKE_INSTALL_INCLUDEDIR", "include"},
      {"CMAKE_INSTALL_LIBDIR", "lib"},
      {"CMAKE_POLICY_VERSION_MINIMUM", "3.5"},
      {"CMAKE_EXPORT_NO_PACKAGE_REGISTRY", "ON"},
      {"CMAKE_EXPORT_PACKAGE_REGISTRY", "OFF"},
      {"CPM_USE_LOCAL_PACKAGES", "ON"},
      {"FETCHCONTENT_FULLY_DISCONNECTED", "ON"},
  };
  CHECK(mud::dependency_default_options({}) == base);
  std::map<std::string, std::string> with_python = base;
  for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
    with_python[name] = "/usr/bin/python3";
  }
  CHECK(mud::dependency_default_options("/usr/bin/python3") == with_python);
}

TEST_CASE("offline_environment points every proxy at a closed port and git at local files") {
  test::TempDir temp;
  const auto env = mud::offline_environment(temp.path);
  for (const char* name :
       {"HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"}) {
    CHECK(env.at(name) == "http://mud-offline.invalid:99999");
  }
  CHECK(env.at("GIT_ALLOW_PROTOCOL") == "file");
  CHECK(env.at("GIT_CEILING_DIRECTORIES") == temp.path.string());
}

TEST_CASE("the allowlists") {
  CHECK(mud::system_allowlist(Os::macos) ==
        std::vector<std::string>{"Threads", "OpenGL", "OpenMP", "Iconv", "Intl", "Backtrace",
                                 "Vulkan", "UUID", "Curses", "Cups", "GLUT", "OpenCL", "BLAS",
                                 "LAPACK"});
  CHECK(mud::system_allowlist(Os::linux_os).size() == 18);
  CHECK(mud::system_machine_allowlist() == std::vector<std::string>{"Vulkan"});
  CHECK(mud::system_allowlist(Os::linux_os).back() == "xkbcommon");
  // Every CMake module that finds programs only, and the compiler caches; Python only with an
  // interpreter.
  const std::vector<std::string> without = mud::tool_allowlist(false);
  const std::vector<std::string> with = mud::tool_allowlist(true);
  for (const char* name : {"PkgConfig", "Git", "Perl", "FLEX", "BISON", "Doxygen", "Gettext",
                           "Java", "SWIG", "Wget", "Patch", "CCache", "ccache", "sccache"}) {
    CAPTURE(name);
    CHECK(std::ranges::find(without, name) != without.end());
    CHECK(std::ranges::find(with, name) != with.end());
  }
  for (const char* name : {"Python3", "Python", "PythonInterp"}) {
    CAPTURE(name);
    CHECK(std::ranges::find(without, name) == without.end());
    CHECK(std::ranges::find(with, name) != with.end());
  }
  CHECK(with.size() == without.size() + 3);
  // In a dependency's build, what only makes extras is given when the library requires it.
  const std::vector<std::string> required = mud::tools_when_required();
  for (const char* name : {"Doxygen", "SWIG", "Java", "LATEX", "Gettext"}) {
    CAPTURE(name);
    CHECK(std::ranges::find(required, name) != required.end());
  }
  for (const char* name : {"PkgConfig", "Git", "Perl", "FLEX", "BISON", "PythonInterp"}) {
    CAPTURE(name);
    CHECK(std::ranges::find(required, name) == required.end());
  }
  CHECK(mud::tool_program("Gettext", Os::linux_os) == "msgfmt");
  CHECK(mud::tool_program("Subversion", Os::macos) == "svn");
  CHECK(mud::tool_program("Python3", Os::windows) == "python");
  CHECK(mud::tool_program("Python3", Os::linux_os) == "python3");
  CHECK(mud::tool_program("PowerShell", Os::windows) == "powershell");
}

// The Find modules CMake ships that are not tools: each finds a library, headers or flags, or is
// a helper. With cmake_tool_modules(), every module of the CMake that built these tests is in one
// of the two lists, so a CMake release that adds a module fails this test until it is
// classified: a tool when it finds programs only (read the module: find_program and no
// find_library, find_path or find_package), else here.
TEST_CASE("every Find module of CMake is classified as a tool or not") {
  const std::set<std::string> not_tools = {
      "ALSA", "ASPELL", "AVIFile", "Armadillo", "BLAS", "BZip2", "Backtrace", "Boost", "Bullet",
      "CABLE", "CUDA", "CUDAToolkit", "CURL", "Coin3D", "Cups", "Curses", "CxxTest", "DCMTK",
      "Dart", "DevIL", "EXPAT", "FLTK", "FLTK2", "Fontconfig", "Freetype", "GDAL", "GIF", "GLEW",
      "GLU", "GLUT", "GSL", "GTK", "GTK2", "GTest", "GnuTLS", "HDF5", "HSPELL", "HTMLHelp", "ICU",
      "Ice", "Iconv", "ImageMagick", "Intl", "JNI", "JPEG", "Jasper", "KDE3", "KDE4", "LAPACK",
      "LTTngUST", "LibArchive", "LibLZMA", "LibXml2", "LibXslt", "Libinput", "Lua", "Lua50",
      "Lua51", "MFC", "MPEG", "MPEG2", "MPI", "Matlab", "Motif", "ODBC", "OpenACC", "OpenAL",
      "OpenCL", "OpenGL", "OpenMP", "OpenSP", "OpenSSL", "OpenSceneGraph", "OpenThreads", "PHP4",
      "PNG", "PackageHandleStandardArgs", "PackageMessage", "PerlLibs", "PhysFS", "Pike",
      "PostgreSQL", "Producer", "Protobuf", "Python", "Python2", "Python3", "PythonLibs", "Qt",
      "Qt3", "Qt4", "QuickTime", "RTI", "Ruby", "SDL", "SDL_gfx", "SDL_image", "SDL_mixer",
      "SDL_net", "SDL_sound", "SDL_ttf", "SQLite3", "TCL", "TIFF", "TclStub", "Threads",
      "Vulkan", "X11", "XCTest", "XMLRPC", "XalanC", "XercesC", "ZLIB", "osg", "osgAnimation",
      "osgDB", "osgFX", "osgGA", "osgIntrospection", "osgManipulator", "osgParticle",
      "osgPresentation", "osgProducer", "osgQt", "osgShadow", "osgSim", "osgTerrain", "osgText",
      "osgUtil", "osgViewer", "osgVolume", "osgWidget", "osg_functions", "wxWidgets",
      "wxWindows"};
  std::set<std::string> tools;
  for (const mud::ToolModule& module : mud::cmake_tool_modules()) {
    CHECK(tools.emplace(module.name).second);
    CHECK_FALSE(not_tools.contains(std::string(module.name)));
  }
  const fs::path modules = fs::path(MUD_TEST_CMAKE_MODULES);
  REQUIRE(fs::is_directory(modules));
  std::size_t seen = 0;
  for (const fs::directory_entry& entry : fs::directory_iterator(modules)) {
    const std::string file = entry.path().filename().string();
    if (!file.starts_with("Find") || !file.ends_with(".cmake")) continue;
    const std::string name = file.substr(4, file.size() - 4 - 6);
    CAPTURE(name);
    CHECK((tools.contains(name) || not_tools.contains(name)));
    ++seen;
  }
  CHECK(seen > 100);
}

TEST_CASE("the system .pc folder: the allowlist's .pc files and what they require") {
  test::TempDir temp;
  const fs::path first = temp.path / "usr" / "lib" / "pkgconfig";
  const fs::path second = temp.path / "usr" / "share" / "pkgconfig";
  test::put(first / "x11.pc", "Name: X11\n"
                              "Requires: xproto kbproto\n"
                              "Requires.private: xcb >= 1.11.1\n");
  test::put(first / "xcb.pc", "Requires.private: xau>=0.99.2, xdmcp\n");
  test::put(first / "xcb-randr.pc", "Requires: xcb\n");
  test::put(first / "xau.pc", "");
  test::put(first / "alsa.pc", "  Requires: \n");
  test::put(first / "zlib.pc", "");      // not the platform's: never linked
  test::put(first / "freetype2.pc", ""); // nor this, though it is there
  test::put(second / "xproto.pc", "");
  test::put(second / "kbproto.pc", "");
  test::put(second / "x11.pc", "Requires: zlib\n"); // shadowed by the first folder's
  test::put(second / "xdmcp.pc", "Requires: ${missing}\n");

  const auto files = mud::system_pc_files({first, second, temp.path / "absent"});
  std::vector<std::string> names;
  for (const auto& [name, path] : files) {
    names.push_back(name);
  }
  CHECK(names == std::vector<std::string>{"alsa", "kbproto", "x11", "xau", "xcb", "xcb-randr",
                                          "xdmcp", "xproto"});
  CHECK(files.at("x11") == first / "x11.pc");
  CHECK(files.at("xproto") == second / "xproto.pc");

  // Linking twice gives the same folder; what does not belong is removed.
  const fs::path folder = temp.path / "home" / "pkgconfig" / "system";
  test::put(folder / "zlib.pc", "");
  REQUIRE(mud::link_pc_files(folder, files).has_value());
  REQUIRE(mud::link_pc_files(folder, files).has_value());
  CHECK(test::names_in(folder) == std::vector<std::string>{"alsa.pc", "kbproto.pc", "x11.pc",
                                                           "xau.pc", "xcb-randr.pc", "xcb.pc",
                                                           "xdmcp.pc", "xproto.pc"});
  CHECK(fs::read_symlink(folder / "x11.pc") == first / "x11.pc");
  CHECK(test::get(folder / "xcb.pc") == "Requires.private: xau>=0.99.2, xdmcp\n");
}

// Windows: pkg-config's POSIX search path, with `:` between folders.
TEST_CASE("the system .pc folders are pkg-config's own, kept to the platform" *
          test::unix_only) {
  CHECK(mud::system_pc_folders(std::string("/usr/local/lib/x86_64-linux-gnu/pkgconfig:"
                                           "/usr/local/share/pkgconfig:"
                                           "/usr/lib/x86_64-linux-gnu/pkgconfig:"
                                           "/usr/share/pkgconfig:/opt/x/pkgconfig:relative:"
                                           "/lib64/pkgconfig:/usr/share/pkgconfig\n")) ==
        std::vector<fs::path>{"/usr/lib/x86_64-linux-gnu/pkgconfig", "/usr/share/pkgconfig",
                              "/lib64/pkgconfig"});
  const std::vector<fs::path> standard = mud::system_pc_folders(std::nullopt);
  CHECK(std::ranges::find(standard, fs::path("/usr/share/pkgconfig")) != standard.end());
  CHECK(mud::system_pc_folders(std::string("")) == standard);
  // A pkg-config that is not the platform's names none of the platform's folders.
  CHECK(mud::system_pc_folders(std::string("/home/linuxbrew/.linuxbrew/lib/pkgconfig:"
                                           "/home/linuxbrew/.linuxbrew/share/pkgconfig")) ==
        standard);
}

TEST_CASE("a .pc link another process made the same way is kept; a different one is not") {
  test::TempDir temp;
  const fs::path target = temp.path / "usr" / "lib" / "pkgconfig" / "x11.pc";
  test::put(target, "");
  const fs::path link = temp.path / "system" / "x11.pc";
  fs::create_directories(link.parent_path());
  REQUIRE(mud::link_pc_file(link, target).has_value());
  CHECK(mud::link_pc_file(link, target).has_value());
  CHECK(fs::read_symlink(link) == target);
  CHECK_FALSE(mud::link_pc_file(link, temp.path / "other.pc").has_value());
}

TEST_CASE("the system allowlist's headers come from the same table as its .pc files") {
  const std::vector<std::string> headers = mud::system_header_names();
  for (const char* name : {"X11", "xcb", "GL", "EGL", "KHR", "alsa", "pulse", "libudev.h",
                           "dbus-1.0", "xkbcommon", "wayland-*"}) {
    CHECK(std::ranges::find(headers, std::string(name)) != headers.end());
  }
  CHECK(std::ranges::find(headers, std::string("brotli")) == headers.end());
  CHECK(mud::system_pc_dir("/home/me/.mud") == fs::path("/home/me/.mud/pkgconfig/system"));
}

TEST_CASE("machine pkg-config: the listed modules and what they require, relocatable") {
  const test::TempDir temp;
  const fs::path machine = temp.path / "machine" / "lib" / "pkgconfig";
  const fs::path empty = temp.path / "empty";
  fs::create_directories(empty);
  test::put(machine / "gtk-x.pc",
            "prefix=${pcfiledir}/../..\nincludedir=${prefix}/include\n"
            "Name: gtk-x\nVersion: 1\nDescription: d\nRequires: glib-x >= 2\n"
            "Libs: -L${prefix}/lib -lgtkx\nCflags: -I${includedir}/gtk-x\n");
  test::put(machine / "glib-x.pc", "prefix=/opt/m\nName: glib-x\nVersion: 2\nDescription: d\n"
                                   "Libs: -lglibx\nCflags: -I${prefix}/include/glib-x\n");
  test::put(machine / "other.pc", "Name: other\nVersion: 1\nDescription: d\n");
  // Continued lines, as poppler-glib.pc writes its Requires.private.
  test::put(machine / "poppler-x.pc", "Name: poppler-x\nVersion: 1\nDescription: d\n"
                                      "Requires.private: glib-x >= 2 \\\n    core-x = 1\n");
  test::put(machine / "core-x.pc", "Name: core-x\nVersion: 1\nDescription: d\nLibs: -lcorex\n");

  const std::map<std::string, std::string> environment = {
      {"PKG_CONFIG_PATH", machine.string()}, {"PKG_CONFIG_LIBDIR", empty.string()}};
  const fs::path folder = temp.path / "machine-pc";
  test::put(folder / "stale.pc", "Name: stale\n");
  const auto made = mud::machine_pkg_config(folder, {"gtk*"}, environment);
  REQUIRE(made.has_value());
  CHECK(made->modules == std::vector<std::string>{"glib-x", "gtk-x"});
  CHECK(test::names_in(folder) == std::vector<std::string>{"glib-x.pc", "gtk-x.pc"});
  const std::string copy = test::get(folder / "gtk-x.pc");
  CHECK(copy.find("${pcfiledir}") == std::string::npos);
  CHECK(copy.find(machine.generic_string()) != std::string::npos);
  std::vector<std::string> libraries = made->libraries;
  std::sort(libraries.begin(), libraries.end());
  CHECK(libraries == std::vector<std::string>{"glibx", "gtkx"});
  std::vector<std::string> headers = made->headers;
  std::sort(headers.begin(), headers.end());
  CHECK(headers == std::vector<std::string>{"glib-x", "gtk-x"});

  const auto continued = mud::machine_pkg_config(folder, {"poppler-x"}, environment);
  REQUIRE(continued.has_value());
  CHECK(continued->modules == std::vector<std::string>{"core-x", "glib-x", "poppler-x"});
}

TEST_CASE("a lookup that ended the configure gets its reason from CMake's error") {
  std::vector<mud::Request> log(2);
  log[0].name = "Qt6";
  log[0].required = true;
  log[1].name = "Qt6Svg";
  log[1].depth = 1;
  // As CMake prints it: wrapped, with the package's own text below.
  mud::add_reasons(log,
                   "CMake Error at CMakeLists.txt:3 (find_package):\n"
                   "  Found package configuration file:\n\n"
                   "    /store/qt/lib/cmake/Qt6/Qt6Config.cmake\n\n"
                   "  but it set Qt6_FOUND to FALSE so package \"Qt6\" is considered to be NOT\n"
                   "  FOUND.  Reason given by package:\n\n"
                   "  Failed to find Qt component \"Svg\", which is a part that has a\n"
                   "  long explanation.\n\n"
                   "  Expected Config file at \"/x\" does NOT exist\n\n\n\n");
  CHECK(log[0].message ==
        "Failed to find Qt component \"Svg\", which is a part that has a long explanation");
  CHECK(log[1].message.empty());
  mud::add_reasons(log, "CMake Error: anything else\n");

  // What a Find module says of what it lacks.
  std::vector<mud::Request> module(1);
  module[0].name = "SDL2";
  module[0].required = true;
  mud::add_reasons(module,
                   "CMake Error at /c/Modules/FindPackageHandleStandardArgs.cmake:290 (message):\n"
                   "  Could NOT find SDL2 (missing: SDL2_LIBRARY) (Required is at least version\n"
                   "  \"2.0\")\nCall Stack (most recent call first):\n  CMakeLists.txt:3 (find_package)\n");
  CHECK(module[0].message ==
        "Could NOT find SDL2 (missing: SDL2_LIBRARY) (Required is at least version \"2.0\")");
}

TEST_CASE("the reason of a failed lookup follows the packages it names") {
  std::vector<mud::Request> log(5);
  const auto set = [&](std::size_t i, int depth, std::string name, std::string message) {
    log[i].depth = depth;
    log[i].name = std::move(name);
    log[i].message = std::move(message);
  };
  set(0, 0, "Qt6", "");
  set(1, 1, "Qt6Gui", "Qt6Gui could not be found because dependency XKB could not be found");
  set(2, 2, "Qt6GuiPrivate", "not this one");
  set(3, 2, "XKB", "XKB needs libxkbcommon");
  set(4, 0, "Other", "of another lookup");
  std::vector<const mud::Request*> requests;
  for (const mud::Request& request : log) {
    requests.push_back(&request);
  }
  CHECK(mud::not_found_chain(requests, 0) ==
        "Qt6Gui could not be found because dependency XKB could not be found; XKB needs "
        "libxkbcommon");
  CHECK(mud::not_found_chain(requests, 4) == "of another lookup");
  log[1].message.clear();
  log[2].message.clear();
  log[3].message.clear();
  CHECK(mud::not_found_chain(requests, 0).empty());
}

TEST_CASE("platform_file judges a library and a header by their names") {
  mud::HookState platform;
  platform.platform_roots = {"/usr"};
  platform.platform_libraries = {"m", "X11", "xcb*"};
  platform.platform_headers = {"X11", "math.h"};
  CHECK(mud::platform_file("/usr/lib/x86_64-linux-gnu/libX11.so", platform));
  CHECK(mud::platform_file("/usr/lib/libm.so.6", platform));
  CHECK(mud::platform_file("/usr/lib/libxcb-shm.a", platform));
  CHECK_FALSE(mud::platform_file("/usr/lib/libfmt.a", platform));
  CHECK_FALSE(mud::platform_file("/usr/lib/libm.sort.a", platform)); // no libm
  CHECK(mud::platform_file("/usr/include/X11/Xlib.h", platform));
  CHECK(mud::platform_file("/usr/include/x86_64-linux-gnu/math.h", platform));
  CHECK_FALSE(mud::platform_file("/usr/include/fmt/core.h", platform));
}

// Windows: links, which a user there may not make.
TEST_CASE("a platform package installed since has another identity once its links are made anew" *
          test::unix_only) {
  test::TempDir temp;
  const fs::path machine = temp.path / "machine";
  const fs::path links = temp.path / "links";
  test::put(machine / "x11.pc", "Name: X11\nVersion: 1.8.7\nLibs: -lX11\n");
  REQUIRE(mud::link_pc_files(links, mud::system_pc_files({machine})).has_value());
  const std::string before = mud::system_package_identity("X11", links);

  test::put(machine / "xcb-cursor.pc", "Name: xcb-cursor\nVersion: 1\nLibs: -lxcb-cursor\n");
  CHECK(mud::system_package_identity("X11", links) == before);
  REQUIRE(mud::link_pc_files(links, mud::system_pc_files({machine})).has_value());
  CHECK(mud::system_package_identity("X11", links) != before);
}

TEST_CASE("a platform package's identity: its .pc files and those they require") {
  test::TempDir temp;
  CHECK(mud::system_package_identity("X11", temp.path).empty()); // not installed
  test::put(temp.path / "x11.pc", "Name: X11\nVersion: 1.8.7\nRequires: xproto\nLibs: -lX11\n");
  test::put(temp.path / "xproto.pc", "Name: Xproto\nVersion: 7\n");
  test::put(temp.path / "alsa.pc", "Name: alsa\nVersion: 1\n");
  const std::string first = mud::system_package_identity("X11", temp.path);
  CHECK(first.starts_with("sha256:"));
  CHECK(first.size() == 7 + 16);
  CHECK(mud::system_package_identity("x11", temp.path) == first);
  CHECK(mud::system_package_identity("Threads", temp.path).empty()); // has no .pc file
  CHECK(mud::system_package_identity("zlib", temp.path).empty());    // no platform package

  test::put(temp.path / "alsa.pc", "Name: alsa\nVersion: 2\n");
  CHECK(mud::system_package_identity("X11", temp.path) == first);
  test::put(temp.path / "xproto.pc", "Name: Xproto\nVersion: 8\n");
  CHECK(mud::system_package_identity("X11", temp.path) != first);
}

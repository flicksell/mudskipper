// What mud says about lookups it answered "not found" (wrapped.md, "Lookups answered not
// found"): which of the hook's lookups are the project's, their order, and the lookups a failed
// build's missing headers and libraries could be explained by. Against the built-in index.
#include "doctest/doctest.h"

#include <string>
#include <vector>

#include "driver/driver.hpp"
#include "driver/uses.hpp"
#include "intercept/intercept.hpp"
#include "util/fs.hpp"

using mud::MissingFile;
using mud::MissingLookup;
using mud::Request;

namespace {

Request lookup(std::string name, int depth, std::string from, Request::Answer answer,
               bool required, bool found = false) {
  Request request;
  request.name = std::move(name);
  request.depth = depth;
  request.from = std::move(from);
  request.answer = answer;
  request.required = required;
  request.found = found;
  return request;
}

std::vector<std::string> names_of(const std::vector<MissingLookup>& missing) {
  std::vector<std::string> names;
  for (const MissingLookup& m : missing) names.push_back(m.name);
  return names;
}

} // namespace

TEST_CASE("missing: a lookup nested in the project's own Find module is the project's") {
  // RPCS3: find_package(ZLIB QUIET REQUIRED) runs its own FindZLIB.cmake, which looks ZLIB up
  // again; the hook answers that one "not found" and records the outer one as found, since the
  // module let it through.
  const std::vector<Request> requests = {
      lookup("ZLIB", 0, "/src/rpcs3/3rdparty/zlib/CMakeLists.txt", Request::Answer::library, true,
             true),
      lookup("ZLIB", 1, "/src/rpcs3/buildfiles/cmake/FindZLIB.cmake", Request::Answer::not_found,
             false),
      // Nested in a store entry's config file, or in CMake's own modules: not the project's.
      lookup("BZip2", 1, "/home/u/.mud/store/png-0123/lib/cmake/PNG/PNGConfig.cmake",
             Request::Answer::not_found, true),
      lookup("Threads", 0, "/src/rpcs3/CMakeLists.txt", Request::Answer::not_found, false),
  };
  const std::vector<MissingLookup> missing =
      mud::project_lookups_not_found(requests, "/src/rpcs3");
  REQUIRE(names_of(missing) == std::vector<std::string>{"ZLIB", "Threads"});
  // Required, as the lookup it is nested in, of the same name, is.
  CHECK(missing[0].required);
  CHECK_FALSE(missing[1].required);
  // Without the source folder only the outermost lookups count.
  CHECK(names_of(mud::project_lookups_not_found(requests, "")) ==
        std::vector<std::string>{"Threads"});
  // A folder whose name starts the same is another folder.
  CHECK(names_of(mud::project_lookups_not_found(requests, "/src/rpcs")) ==
        std::vector<std::string>{"Threads"});
}

TEST_CASE("missing: within each group, a lookup the index answers comes first") {
  // notcurses: pkg_search_module(tinfo ncursesw); only ncursesw is an index package's.
  std::vector<MissingLookup> missing = {
      {MissingLookup::Kind::pkg_config, "tinfo", {"tinfo"}, false, "", true},
      {MissingLookup::Kind::pkg_config, "ncursesw", {"ncursesw"}, false, "ncurses", true},
      {MissingLookup::Kind::find_package, "Lua", {}, true, "lua", false},
      {MissingLookup::Kind::find_package, "Gpm", {}, false, "", false},
      {MissingLookup::Kind::find_package, "Zlib", {}, false, "zlib", false},
  };
  CHECK(names_of(mud::likely_first(missing)) ==
        std::vector<std::string>{"ncursesw", "tinfo", "Lua", "Zlib", "Gpm"});
}

TEST_CASE("missing: the headers and libraries a failed build could not find") {
  const std::string output =
      "[3/9] Building CXX object CMakeFiles/a.dir/TSSLSocket.cpp.o\n"
      "FAILED: CMakeFiles/a.dir/TSSLSocket.cpp.o\n"
      "/s/thrift/src/TSSLSocket.h:27:10: fatal error: openssl/ssl.h: No such file or directory\n"
      "/s/a.c:1:10: fatal error: 'zlib.h' file not found\r\n"
      "C:\\s\\b.c(2): fatal error C1083: Cannot open include file: 'png.h': No such file or "
      "directory\n"
      "/s/c.c:1:10: fatal error: 'zlib.h' file not found\n"
      "/usr/bin/ld: cannot find -lcrypto: No such file or directory\n"
      "ld.lld: error: unable to find library -lbz2\n"
      "ld: library 'lzma' not found\n"
      "ld: library not found for -lzstd\n"
      "LINK : fatal error LNK1104: cannot open file 'sqlite3.lib'\n"
      "LINK : fatal error LNK1181: cannot open input file 'IxTern.lib'\n"
      "/s/d.c:3: error: expected ';' before '}' token\n";
  const std::vector<MissingFile> files = mud::missing_files(output);
  std::vector<std::string> names;
  for (const MissingFile& file : files) {
    names.push_back((file.library ? "lib " : "header ") + file.name);
  }
  CHECK(names == std::vector<std::string>{"header openssl/ssl.h", "header zlib.h", "header png.h",
                                          "lib crypto", "lib bz2", "lib lzma", "lib zstd",
                                          "lib sqlite3", "lib IxTern"});
  CHECK(mud::missing_files("ninja: build stopped: subcommand failed.\n").empty());

  // GCC with a German and a French locale, the second in colour.
  const std::vector<MissingFile> translated = mud::missing_files(
      "/s/a.cpp:1:10: fatal error: fmt/core.h: Datei oder Verzeichnis nicht gefunden\n"
      "    1 | #include <fmt/core.h>\n"
      "      |          ^~~~~~~~~~~~\n"
      "/s/b.cpp:12:11: \x1b[01;31m\x1b[Kerreur fatale : \x1b[m\x1b[Kzlib.h : Aucun fichier ou dossier\n"
      "   12 | # include \x1b[01;31m\x1b[K\"zlib.h\"\x1b[m\x1b[K\n"
      "/s/c.cpp:3:1: error: expected ';'\n"
      "    3 | #include <vector>\n");
  REQUIRE(translated.size() == 2);
  CHECK(translated[0].name == "fmt/core.h");
  CHECK(translated[1].name == "zlib.h");
}

TEST_CASE("missing: the lookups a failed build could be explained by, in the order it names them") {
  REQUIRE_FALSE(mud::get_env("MUD_REGISTRY").has_value());
  // thrift: OpenSSL optional and not found, then its TLS sources do not compile.
  const std::vector<MissingLookup> missing = {
      {MissingLookup::Kind::find_package, "ZLIB", {}, false, "zlib", false},
      {MissingLookup::Kind::find_package, "OpenSSL", {}, false, "openssl", false},
      {MissingLookup::Kind::library, "BZ_LIBRARY", {"bz2", "bzip2"}, false, "bzip2", false},
      {MissingLookup::Kind::path, "PNG_INCLUDE", {"png.h"}, false, "", false},
  };
  CHECK(names_of(mud::explaining_lookups(missing, {{false, "openssl/ssl.h"}})) ==
        std::vector<std::string>{"OpenSSL"});
  CHECK(names_of(mud::explaining_lookups(
            missing, {{false, "zlib.h"}, {true, "bz2"}, {false, "openssl/err.h"}})) ==
        std::vector<std::string>{"ZLIB", "BZ_LIBRARY", "OpenSSL"});
  // By the name it looked for, whatever the index has.
  CHECK(names_of(mud::explaining_lookups(missing, {{false, "png.h"}})) ==
        std::vector<std::string>{"PNG_INCLUDE"});
  // A header no lookup's package installs explains nothing.
  CHECK(mud::explaining_lookups(missing, {{false, "thrift/config.h"}}).empty());
  CHECK(mud::explaining_lookups(missing, {}).empty());
}

TEST_CASE("missing: a part of a library that another package provides, by its component") {
  std::vector<Request> requests = {
      lookup("Qt6", 0, "/src/app/CMakeLists.txt", Request::Answer::store_rejected, true),
      lookup("Qt6Core", 1, "/home/u/.mud/store/qt-01/lib/cmake/Qt6/Qt6Config.cmake",
             Request::Answer::store, true, true),
      lookup("Qt6Svg", 1, "/home/u/.mud/store/qt-01/lib/cmake/Qt6/Qt6Config.cmake",
             Request::Answer::not_found, false),
  };
  requests[0].components = {"Core", "Svg"};
  const mud::PackageNamer namer;
  const std::vector<MissingLookup> missing = mud::split_parts_not_found(requests, namer);
  REQUIRE(names_of(missing) == std::vector<std::string>{"Qt6Svg"});
  CHECK(missing[0].package == "qtsvg");
  requests[0].found = true;
  CHECK(mud::split_parts_not_found(requests, namer).empty());
}

#include "doctest/doctest.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "deps/plan.hpp"
#include "index/index.hpp"
#include "lockfile/lockfile.hpp"
#include "spec/spec.hpp"
#include "util/embedded.hpp"
#include "util/fs.hpp"

// The index compiled into the binary must always load: a bad file under registry/ would
// otherwise only show up when a user runs `mud add`.
TEST_CASE("the built-in index loads") {
  REQUIRE_FALSE(mud::get_env("MUD_REGISTRY").has_value());
  const auto index = mud::load_index();
  REQUIRE_MESSAGE(index.has_value(), (index ? std::string() : index.error().message));
  CHECK(index->find("zlib") != nullptr);
  CHECK(index->find("fmt") != nullptr);
}

// Every tag of the index spells its version, by the rule a lockfile's other versions are held to
// (lockfile.md, "Behaviour"), and no other version.
TEST_CASE("the tags of the built-in index are their versions' and no others'") {
  const auto index = mud::load_index();
  REQUIRE(index.has_value());
  int tags = 0;
  for (const mud::IndexEntry& entry : index->entries) {
    if (entry.source.ref_kind != "tag") {
      continue;
    }
    ++tags;
    CAPTURE(entry.name + " " + entry.version + " " + entry.source.ref);
    const auto spec = mud::deps::combine(entry.name, nullptr, &entry);
    REQUIRE(spec);
    const auto fits = [&](const std::string& version) {
      const auto answer = mud::deps::ask_lockfile(
          {entry.name, &*spec}, mud::LockedPackage{entry.name, version, entry.source});
      REQUIRE(answer);
      return answer->package.has_value();
    };
    CHECK(fits("0" + entry.version)); // the same version, written as another
    CHECK_FALSE(fits(entry.version + ".1"));
    CHECK_FALSE(fits("9" + entry.version));
    CHECK_FALSE(fits("1." + entry.version));
    // Each part of it alone.
    const std::string& all = entry.version;
    for (std::size_t dot = all.find('.'); dot != std::string::npos; dot = all.find('.', dot + 1)) {
      if (mud::compare_versions(all.substr(0, dot), all) != 0) {
        CHECK_FALSE(fits(all.substr(0, dot)));
      }
      if (mud::compare_versions(all.substr(dot + 1), all) != 0) {
        CHECK_FALSE(fits(all.substr(dot + 1)));
      }
    }
  }
  CHECK(tags > 100);
}

// OpenSSL is built with its own configure on every system: on Windows with Perl and nmake, with
// the same recipe as before on Linux and macOS.
TEST_CASE("the built-in openssl entry has a recipe for each system") {
  const auto text = mud::embedded_file("registry/openssl.toml");
  REQUIRE(text.has_value());
  for (const char* system : {"linux", "macos", "windows"}) {
    CAPTURE(system);
    const auto entry = mud::parse_index_entry(*text, "openssl.toml", system);
    REQUIRE_MESSAGE(entry.has_value(), (entry ? std::string() : entry.error().message));
    REQUIRE(entry->settings.commands.has_value());
    CHECK(entry->settings.build == "commands");
    const bool windows = std::string_view(system) == "windows";
    CHECK(entry->settings.commands->tools ==
          (windows ? std::vector<std::string>{"perl", "nmake"}
                   : std::vector<std::string>{"perl", "make"}));
    const std::vector<std::string>& configure = entry->settings.commands->configure.at(0);
    CHECK((std::find(configure.begin(), configure.end(), "VC-WIN64A") != configure.end()) ==
          windows);
  }
}

// What entries install (index.md, "What entries install") is measured by a Library Corpus run:
// a row whose entry is gone or has changed version is out of date, and so is the table.
TEST_CASE("the table of what the built-in entries install is current") {
  const auto text = mud::embedded_file("registry/installs.txt");
  REQUIRE(text.has_value());
  const auto index = mud::load_index();
  REQUIRE(index.has_value());
  const std::vector<mud::Installs> rows = mud::parse_installs(*text);
  CHECK(rows.size() > index->entries.size() / 2);
  for (const mud::Installs& row : rows) {
    CAPTURE(row.package);
    const mud::IndexEntry* entry = index->find(row.package);
    REQUIRE_MESSAGE(entry != nullptr,
                    "registry/installs.txt has a row for an entry the index does not have: "
                    "run tests/corpus/installs.py on a Library Corpus run's results");
    CHECK_MESSAGE(entry->version == row.version,
                  "registry/installs.txt was measured at another version of this entry: run the "
                  "Library Corpus workflow for it and tests/corpus/installs.py on its results");
  }
  // The names notcurses asks pkg-config for (docs/notes/held-out-projects.md, N7).
  CHECK(mud::packages_installing_module(rows, "ncursesw") == std::vector<std::string>{"ncurses"});
  CHECK(mud::packages_installing_module(rows, "libavcodec") == std::vector<std::string>{"ffmpeg"});
  // gRPC installs an `openssl` folder too: the folder's own name then decides
  // (missing_test.cpp).
  const std::vector<std::string> ssl = mud::packages_installing_header(rows, "openssl/ssl.h");
  CHECK(std::find(ssl.begin(), ssl.end(), "openssl") != ssl.end());
}

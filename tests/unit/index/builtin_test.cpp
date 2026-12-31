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

// The index compiled into the binary must always load: a bad file under index/ would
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
  std::vector<mud::IndexFile> files;
  for (const std::string_view name : mud::embedded_files("index/libraries/openssl/")) {
    files.push_back({std::string(name.substr(6)), std::string(*mud::embedded_file(name))});
  }
  for (const char* system : {"linux", "macos", "windows"}) {
    CAPTURE(system);
    const auto index = mud::read_index(files, "", system);
    REQUIRE_MESSAGE(index.has_value(), (index ? std::string() : index.error().message));
    const mud::IndexEntry* entry = index->find("openssl");
    REQUIRE(entry != nullptr);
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

// What a lockfile records of an entry reads as the entry does.
TEST_CASE("every built-in entry reads the same in one piece") {
  const auto index = mud::load_index();
  REQUIRE(index.has_value());
  for (const mud::IndexEntry& entry : index->entries) {
    CAPTURE(entry.name + " " + entry.version);
    const auto recorded = mud::read_index_entry(entry.text, "mud.lock");
    REQUIRE_MESSAGE(recorded, (recorded ? std::string() : recorded.error().message));
    CHECK(recorded->settings == entry.settings);
    CHECK(recorded->source == entry.source);
    CHECK(recorded->repositories == entry.repositories);
    CHECK(recorded->systems == entry.systems);
    CHECK(recorded->changes == entry.changes);
  }
}

// What versions install (index.md, "What versions install") is measured by the index's builds, so
// the table may be behind the index.
TEST_CASE("the table of what the built-in libraries install") {
  const auto text = mud::embedded_file("index/measured/installs.txt");
  REQUIRE(text.has_value());
  const auto index = mud::load_index();
  REQUIRE(index.has_value());
  const std::vector<mud::Installs> rows = mud::parse_installs(*text);
  CHECK(rows.size() > index->libraries().size() / 2);
  // The names notcurses asks pkg-config for (docs/notes/held-out-projects.md, N7).
  CHECK(mud::packages_installing_module(rows, "ncursesw") == std::vector<std::string>{"ncurses"});
  CHECK(mud::packages_installing_module(rows, "libavcodec") == std::vector<std::string>{"ffmpeg"});
  // gRPC installs an `openssl` folder too: the folder's own name then decides
  // (missing_test.cpp).
  const std::vector<std::string> ssl = mud::packages_installing_header(rows, "openssl/ssl.h");
  CHECK(std::find(ssl.begin(), ssl.end(), "openssl") != ssl.end());
}

TEST_CASE("what the built-in libraries need, as measured") {
  const auto text = mud::embedded_file("index/measured/results.json");
  REQUIRE(text.has_value());
  const mud::MeasuredNeeds needs = mud::parse_measured_needs(*text);
  const auto index = mud::load_index();
  REQUIRE(index.has_value());
  CHECK(needs.size() > index->libraries().size() / 2);
  const mud::IndexEntry* spdlog = index->newest("spdlog");
  REQUIRE(spdlog != nullptr);
  const auto row = needs.find({"spdlog", spdlog->version});
  REQUIRE(row != needs.end());
  CHECK(row->second.contains("fmt"));
}

#include "doctest/doctest.h"

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "deps/plan.hpp"

using mud::Request;
using mud::deps::Lookup;
using mud::deps::PassInput;

namespace {

using Answer = Request::Answer;

mud::NameMap name_map() {
  mud::NameMap map;
  map.by_find = {{"zlib", "zlib"}, {"png", "libpng"}, {"libpng", "libpng"}, {"curl", "curl"},
                 {"fmt", "fmt"},   {"cpr", "cpr"}};
  map.by_url = {{"github.com/madler/zlib", {{"zlib", ""}}}, {"github.com/curl/curl", {{"curl", ""}}}};
  return map;
}

Lookup find(std::string name, bool required, Answer answer = Answer::not_found) {
  Lookup lookup;
  lookup.request.kind = Request::Kind::find_package;
  lookup.request.name = std::move(name);
  lookup.request.required = required;
  lookup.request.answer = answer;
  lookup.request.found = answer == Answer::store || answer == Answer::system;
  lookup.package = mud::deps::package_for(lookup.request, "", name_map());
  return lookup;
}

Lookup fetch(std::string name, std::string url_key) {
  Lookup lookup;
  lookup.request.kind = Request::Kind::fetch_content;
  lookup.request.name = std::move(name);
  lookup.request.url = url_key.empty() ? "" : "https://" + url_key;
  lookup.request.required = true;
  lookup.url_key = std::move(url_key);
  lookup.package = mud::deps::package_for(lookup.request, lookup.url_key, name_map());
  return lookup;
}

PassInput pass(std::string self, std::vector<Lookup> lookups, bool failed = false) {
  PassInput input;
  input.self = std::move(self);
  input.lookups = std::move(lookups);
  input.configure_failed = failed;
  return input;
}

std::vector<std::string> added(const mud::deps::PassDecision& decision) {
  std::vector<std::string> out;
  for (const auto& addition : decision.added) {
    out.push_back(addition.package);
  }
  return out;
}

} // namespace

// ---------------------------------------------------------------------------- mapping

TEST_CASE("package_for: find_package by name, ignoring case") {
  Request request;
  request.name = "PNG";
  CHECK(mud::deps::package_for(request, "", name_map()) == "libpng");
  request.name = "Nothing";
  CHECK_FALSE(mud::deps::package_for(request, "", name_map()));
}

TEST_CASE("package_for: a lookup with NAMES by the first of them that means a package") {
  Request request;
  request.name = "Image";
  request.names = {"PNGStatic", "PNG", "ZLIB"};
  CHECK(mud::deps::package_for(request, "", name_map()) == "libpng");

  // And a recorded one, so that the record stays valid.
  mud::deps::Resolution resolution;
  resolution.deps = {"libpng"};
  Lookup lookup;
  lookup.request = request;
  lookup.request.required = true;
  lookup.package = "libpng";
  const auto decision = mud::deps::decide_pass(pass("viewer", {lookup}, true));
  REQUIRE(decision);
  CHECK(added(*decision) == std::vector<std::string>{"libpng"});
  resolution.lookups = decision->record;
  const auto back = mud::deps::parse_resolutions(mud::deps::resolutions_json({resolution}));
  REQUIRE(back.size() == 1);
  CHECK(back[0] == resolution);
  CHECK(mud::deps::resolution_valid(back[0], name_map(), {}));
}

TEST_CASE("package_for: FetchContent by its URL, by name only when it declares none") {
  CHECK(fetch("whatever", "github.com/madler/zlib").package == "zlib");
  // cpr declares zlib-ng under the name `zlib`: the URL decides, and it matches nothing.
  CHECK_FALSE(fetch("zlib", "github.com/zlib-ng/zlib-ng").package);
  CHECK(fetch("zlib", "").package == "zlib");
}

// ---------------------------------------------------------------------------- one pass

TEST_CASE("pass: a required lookup that maps to a package adds it") {
  const auto decision = mud::deps::decide_pass(pass("libpng", {find("ZLIB", true)}, true));
  REQUIRE(decision);
  CHECK(added(*decision) == std::vector<std::string>{"zlib"});
  CHECK(decision->record[0].decision == "added");
  CHECK_FALSE(decision->configure_error);
}

TEST_CASE("pass: an optional lookup is satisfied only by a root name") {
  PassInput input = pass("cpr", {find("ZLIB", false), find("CURL", false)});
  input.roots = {"curl"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(added(*decision) == std::vector<std::string>{"curl"});
  CHECK(decision->optional_not_found == std::vector<std::string>{"ZLIB"});
  CHECK(decision->record[0].decision == "refused");
}

TEST_CASE("pass: an optional lookup that maps to nothing is left not found and recorded") {
  const auto decision = mud::deps::decide_pass(pass("libpng", {find("BZip2", false)}));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->optional_not_found == std::vector<std::string>{"BZip2"});
  CHECK_FALSE(decision->configure_error);
}

TEST_CASE("pass: lookups answered by the hook, of the package itself or of a dependency are "
          "skipped") {
  PassInput input = pass("libpng", {find("Threads", true, Answer::system), find("PNG", false),
                                    find("ZLIB", true, Answer::store), find("zlib", false)});
  input.deps = {"zlib"};
  input.roots = {"libpng", "zlib"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->optional_not_found.empty());
  CHECK(decision->record[0].decision == "answered");
  CHECK(decision->record[1].decision == "skipped");
  CHECK(decision->record[3].decision == "skipped");
}

TEST_CASE("pass: a required lookup that maps to nothing stops with an error") {
  const auto decision = mud::deps::decide_pass(pass("app", {find("OpenSSL", true)}, true));
  REQUIRE_FALSE(decision);
  CHECK(decision.error().message ==
        "`app` requires the CMake package `OpenSSL`, which is neither a dependency nor in the "
        "index");
  CHECK(decision.error().help.find("options") != std::string::npos);
  CHECK(decision.error().exit_code == mud::exit_failure);
}

TEST_CASE("pass: an unmapped FetchContent request names its URL and offers vendor") {
  const auto decision =
      mud::deps::decide_pass(pass("cpr", {fetch("zlib", "github.com/zlib-ng/zlib-ng")}, true));
  REQUIRE_FALSE(decision);
  CHECK(decision.error().message.find("`zlib`") != std::string::npos);
  CHECK(decision.error().message.find("https://github.com/zlib-ng/zlib-ng") != std::string::npos);
  CHECK(decision.error().help.find("vendor") != std::string::npos);
  CHECK(decision.error().exit_code == mud::exit_failure);
}

TEST_CASE("pass: a required lookup the store's copy rejects names the version asked for") {
  Lookup lookup = find("PNG", true, Answer::store_rejected);
  lookup.request.version = "1.7";
  const auto decision = mud::deps::decide_pass(pass("app", {lookup}, true));
  REQUIRE_FALSE(decision);
  CHECK(decision.error().message ==
        "`app` requires `PNG` version 1.7, which the built `libpng` does not satisfy");
  CHECK(decision.error().exit_code == mud::exit_failure);
}

TEST_CASE("pass: a required lookup the store's copy rejects names the components asked for") {
  Lookup lookup = find("PNG", true, Answer::store_rejected);
  lookup.request.components = {"apng", "extra"};
  const auto decision = mud::deps::decide_pass(pass("app", {lookup}, true));
  REQUIRE_FALSE(decision);
  CHECK(decision.error().message == "`app` requires `PNG` with components apng, extra, which "
                                    "the built `libpng` does not satisfy");
}

TEST_CASE("pass: an optional lookup the store's copy rejects is left not found") {
  const auto decision =
      mud::deps::decide_pass(pass("app", {find("PNG", false, Answer::store_rejected)}));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->optional_not_found == std::vector<std::string>{"PNG"});
}

TEST_CASE("pass: after a failed configure the last refused optional lookup is promoted") {
  PassInput input = pass("cpr", {find("ZLIB", false), find("BZip2", false), find("CURL", false),
                                 find("Nothing", false)},
                         true);
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  REQUIRE(decision->added.size() == 1);
  CHECK(decision->added[0].package == "curl");
  CHECK(decision->added[0].promoted);
  CHECK(decision->record[2].decision == "promoted");
  CHECK(decision->optional_not_found == std::vector<std::string>{"BZip2", "Nothing", "ZLIB"});
  REQUIRE(decision->warnings.size() == 1);
  CHECK(decision->warnings[0].find("guessing") != std::string::npos);
  CHECK(decision->warnings[0].find("`curl`") != std::string::npos);
}

TEST_CASE("pass: only a refused optional lookup that the CMake error names is promoted") {
  PassInput input = pass("cpr", {find("ZLIB", false), find("CURL", false)}, true);
  input.configure_errors = "CMake Warning at CMakeLists.txt:3 (find_package):\n  CURL is old\n\n"
                           "CMake Error at CMakeLists.txt:9 (message):\n"
                           "  zlib was not found\n";
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  REQUIRE(decision->added.size() == 1);
  CHECK(decision->added[0].package == "zlib");
  CHECK(decision->added[0].promoted);
}

TEST_CASE("pass: a CMake error that names no refused lookup is the error, with no guess") {
  // Boost 1.89's own error with this CMake: nothing it looked up optionally would fix it.
  PassInput input = pass("boost", {find("ZLIB", false), find("CURL", false)}, true);
  input.configure_errors =
      "CMake Error at libs/locale/CMakeLists.txt:236 (source_group):\n"
      "  source_group \"/b/libs/locale/include/boost/locale\" is not a prefix of file\n"
      "  \"/b/libs/locale/include/boost/locale.hpp\"\n";
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->warnings.empty());
  CHECK(decision->configure_error);
}

TEST_CASE("pass: nothing is promoted when the configure succeeded") {
  const auto decision = mud::deps::decide_pass(pass("cpr", {find("CURL", false)}, false));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK_FALSE(decision->configure_error);
}

TEST_CASE("pass: nothing is promoted when a required lookup explains the failure") {
  Lookup threads = find("Threads", true, Answer::system);
  threads.request.found = false;
  const auto decision =
      mud::deps::decide_pass(pass("cpr", {find("CURL", false), threads}, true));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->configure_error);
}

TEST_CASE("pass: a failed configure with nothing to add or promote is the error") {
  const auto decision = mud::deps::decide_pass(pass("lib", {find("Nothing", false)}, true));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->configure_error);
}

TEST_CASE("pass: a package in the graph but not a root name is not offered, with a warning") {
  const auto decision = mud::deps::decide_pass(pass("app", {find("ZLIB", false)}));
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->warnings.empty());
  const std::map<std::string, std::vector<mud::deps::RecordedLookup>> lookups = {
      {"app", decision->record}};
  CHECK(mud::deps::not_offered_warnings(lookups, {"app"}, {"app"}).empty());
  const auto warnings = mud::deps::not_offered_warnings(lookups, {"app", "zlib"}, {"app"});
  REQUIRE(warnings.size() == 1);
  CHECK(warnings[0].find("`app` looked for `ZLIB`") != std::string::npos);
  CHECK(warnings[0].find("add `zlib` to [dependencies]") != std::string::npos);
  CHECK(mud::deps::not_offered_warnings(lookups, {"app", "zlib"}, {"app", "zlib"}).empty());
}

// ---------------------------------------------------------------------------- cycles

TEST_CASE("cycle: a required lookup of a package being resolved names the cycle") {
  PassInput input = pass("b", {find("cpr", true)}, true);
  input.stack = {"app", "cpr"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE_FALSE(decision);
  CHECK(decision.error().message == "dependency cycle: `cpr` -> `b` -> `cpr`");
  CHECK(decision.error().exit_code == mud::exit_failure);
}

TEST_CASE("cycle: an optional lookup of a package being resolved is cut with a warning") {
  PassInput input = pass("curl", {find("cpr", false)});
  input.stack = {"cpr"};
  input.roots = {"cpr"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->cut);
  CHECK(decision->optional_not_found == std::vector<std::string>{"cpr"});
  REQUIRE(decision->warnings.size() == 1);
  CHECK(decision->warnings[0].find("`curl` is built without `cpr`") != std::string::npos);
}

TEST_CASE("cycle: a package being resolved is never promoted") {
  PassInput input = pass("curl", {find("cpr", false)}, true);
  input.stack = {"cpr"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(decision->added.empty());
  CHECK(decision->configure_error);
}

// ---------------------------------------------------------------------------- recorded resolutions

namespace {

mud::deps::RecordedLookup find_record(std::string name, bool required, std::string decision) {
  mud::deps::RecordedLookup record;
  record.package = mud::deps::package_for(find(name, required).request, "", name_map());
  record.name = std::move(name);
  record.required = required;
  record.decision = std::move(decision);
  return record;
}

mud::deps::Resolution recorded_png() {
  PassInput input = pass("libpng", {find("ZLIB", true), find("BZip2", false), find("CURL", false),
                                    find("Threads", false, Answer::system)},
                         true);
  input.roots = {"libpng"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  return mud::deps::Resolution{{"zlib"}, decision->record};
}

} // namespace

TEST_CASE("resolution: valid under the same name map and root names") {
  CHECK(mud::deps::resolution_valid(recorded_png(), name_map(), {"libpng"}));
}

TEST_CASE("resolution: invalid when a lookup maps to another package now") {
  mud::NameMap map = name_map();
  map.by_find["zlib"] = "zlib-ng";
  CHECK_FALSE(mud::deps::resolution_valid(recorded_png(), map, {"libpng"}));
  map = name_map();
  map.by_find["bzip2"] = "bzip2"; // was unmapped
  CHECK_FALSE(mud::deps::resolution_valid(recorded_png(), map, {"libpng"}));
}

TEST_CASE("resolution: invalid when a refused optional lookup would now be satisfied") {
  CHECK_FALSE(mud::deps::resolution_valid(recorded_png(), name_map(), {"libpng", "curl"}));
}

TEST_CASE("resolution: invalid when an optional lookup was added for a root that is gone") {
  PassInput input = pass("cpr", {find("CURL", false)});
  input.roots = {"curl"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  const mud::deps::Resolution resolution{{"curl"}, decision->record};
  CHECK(mud::deps::resolution_valid(resolution, name_map(), {"curl"}));
  CHECK_FALSE(mud::deps::resolution_valid(resolution, name_map(), {}));
}

TEST_CASE("resolution: a promoted lookup stays valid without being a root") {
  const auto decision = mud::deps::decide_pass(pass("cpr", {find("CURL", false)}, true));
  REQUIRE(decision);
  const mud::deps::Resolution resolution{{"curl"}, decision->record};
  CHECK(mud::deps::resolution_valid(resolution, name_map(), {}));
}

TEST_CASE("resolution: a set that only an optional lookup answered from the store accounts for "
          "needs that package to be a root name") {
  // What a pass that starts from a recorded set sees: the lookup is answered from the store.
  PassInput input = pass("cpr", {find("CURL", false, Answer::store)});
  input.deps = {"curl"};
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  const mud::deps::Resolution resolution{{"curl"}, decision->record};
  CHECK(mud::deps::resolution_valid(resolution, name_map(), {"curl"}));
  CHECK_FALSE(mud::deps::resolution_valid(resolution, name_map(), {"cpr"}));

  // A required lookup or a promotion keeps it in the set whatever the roots are.
  mud::deps::Resolution required = resolution;
  required.lookups.push_back(find_record("CURL", true, "added"));
  CHECK(mud::deps::resolution_valid(required, name_map(), {}));
  mud::deps::Resolution promoted = resolution;
  promoted.lookups.push_back(find_record("CURL", false, "promoted"));
  CHECK(mud::deps::resolution_valid(promoted, name_map(), {}));

  // A package outside the set (in its closure) is left to the build key.
  const mud::deps::Resolution transitive{{"zlib"}, decision->record};
  CHECK(mud::deps::resolution_valid(transitive, name_map(), {}));
}

TEST_CASE("resolution: the file round-trips, and one that does not parse is no record") {
  std::vector<mud::deps::Resolution> records;
  mud::deps::add_resolution(records, recorded_png());
  const std::string text = mud::deps::resolutions_json(records);
  CHECK(mud::deps::parse_resolutions(text) == records);
  CHECK(mud::deps::parse_resolutions("not json").empty());
  CHECK(mud::deps::parse_resolutions(R"([{"deps": 3}])").empty());
}

TEST_CASE("resolution: what trimming switched and what the machine gave round-trip") {
  mud::deps::Resolution trimmed = recorded_png();
  trimmed.trimmed = {{"PNG_TESTS", "OFF"}, {"PNG_TOOLS", "OFF"}};
  trimmed.machine = {"$VULKAN_SDK", "/usr/lib/libX11.so", "package X11"};
  std::vector<mud::deps::Resolution> records;
  mud::deps::add_resolution(records, trimmed);
  CHECK(mud::deps::parse_resolutions(mud::deps::resolutions_json(records)) == records);

  // One that does not say what the machine gave cannot tell whether that is still there.
  CHECK(mud::deps::parse_resolutions(R"([{"deps": ["zlib"], "lookups": []}])").empty());
}

TEST_CASE("resolution: a record for the same set replaces the old one, duplicates go") {
  std::vector<mud::deps::Resolution> records;
  mud::deps::Resolution first = recorded_png();
  first.lookups.push_back(first.lookups.front());
  mud::deps::add_resolution(records, first);
  CHECK(records[0].lookups.size() == 4);
  mud::deps::add_resolution(records, mud::deps::Resolution{{"zlib"}, {}});
  REQUIRE(records.size() == 1);
  CHECK(records[0].lookups.empty());
  mud::deps::add_resolution(records, mud::deps::Resolution{{"curl", "zlib"}, {}});
  CHECK(records.size() == 2);
}

// ---------------------------------------------------------------------------- system packages

TEST_CASE("tools: a required tool the machine lacks is named, not a generic failure") {
  Lookup doxygen = find("Doxygen", true, Answer::tool);
  doxygen.request.found = false;
  const auto decision = mud::deps::decide_pass(pass("lib", {doxygen}, true));
  REQUIRE(decision);
  REQUIRE(decision->missing_tool);
  CHECK(*decision->missing_tool == "Doxygen");
  // Not when the configure went on without it, nor for an optional one.
  CHECK_FALSE(mud::deps::decide_pass(pass("lib", {doxygen}))->missing_tool);
  doxygen.request.required = false;
  CHECK_FALSE(mud::deps::decide_pass(pass("lib", {doxygen}, true))->missing_tool);
}

TEST_CASE("tools: a required Python is named on a machine without one") {
  // SPIRV-Tools. Its names are on the allowlist only where there is a Python, so the lookup is
  // answered as that of a library is.
  for (const char* name : {"Python3", "Python", "PythonInterp"}) {
    CAPTURE(name);
    const auto decision =
        mud::deps::decide_pass(pass("spirv-tools", {find(name, true, Answer::not_found)}, true));
    REQUIRE(decision);
    CHECK(decision->missing_tool == name);
  }
  CHECK_FALSE(
      mud::deps::decide_pass(pass("lib", {find("Python3", false, Answer::not_found)}))->missing_tool);
  // An interpreter does not bring the development files.
  Lookup embeds = find("Python3", true, Answer::not_found);
  embeds.request.components = {"Interpreter", "Development.Module"};
  CHECK_FALSE(mud::deps::decide_pass(pass("lib", {embeds}, true)));
}

TEST_CASE("system: a required system package the machine lacks is named, not a generic failure") {
  Lookup x11 = find("X11", true, Answer::system);
  x11.request.found = false;
  const auto decision = mud::deps::decide_pass(pass("sdl3", {x11}, true));
  REQUIRE(decision);
  REQUIRE(decision->missing_system);
  CHECK(*decision->missing_system == "X11");

  Lookup optional = find("X11", false, Answer::system);
  optional.request.found = false;
  const auto quiet = mud::deps::decide_pass(pass("sdl3", {optional}));
  REQUIRE(quiet);
  CHECK_FALSE(quiet->missing_system);
  CHECK_FALSE(mud::deps::decide_pass(pass("sdl3", {find("X11", true, Answer::system)}))
                  ->missing_system);
}

TEST_CASE("system: the install command follows the distribution in /etc/os-release") {
  CHECK(mud::deps::system_install_help("X11", "NAME=\"Ubuntu\"\nID=ubuntu\nID_LIKE=debian\n") ==
        "sudo apt install libx11-dev");
  CHECK(mud::deps::system_install_help("ALSA", "ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n") ==
        "sudo apt install libasound2-dev");
  CHECK(mud::deps::system_install_help("Wayland", "ID=fedora\n") ==
        "sudo dnf install wayland-devel");
  CHECK(mud::deps::system_install_help("PulseAudio", "ID=\"rocky\"\nID_LIKE=\"rhel centos fedora\"\n") ==
        "sudo dnf install pulseaudio-libs-devel");
  CHECK(mud::deps::system_install_help("xkbcommon", "ID=arch\n") ==
        "sudo pacman -S libxkbcommon");
  CHECK(mud::deps::system_install_help("udev", "ID=endeavouros\nID_LIKE=arch\n") ==
        "sudo pacman -S systemd-libs");
  CHECK(mud::deps::system_install_help("ALSA", "ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n") ==
        "sudo zypper install alsa-devel");
  CHECK(mud::deps::system_install_help("X11", "ID=alpine\n") == "apk add libx11-dev");
  CHECK(mud::deps::system_install_help("UUID", "ID=fedora\n") == "sudo dnf install libuuid-devel");
  // The name as the library spelt it: SFML's FindUDev.
  CHECK(mud::deps::system_install_help("UDev", "ID=ubuntu\n") == "sudo apt install libudev-dev");
  const std::string unknown = mud::deps::system_install_help("DBus1", "ID=gentoo\n");
  CHECK(unknown.find("libdbus-1-dev") != std::string::npos);
  CHECK(unknown.find("dbus-devel") != std::string::npos);
  CHECK(mud::deps::system_install_help("OpenMP", "ID=debian\n").find("`OpenMP`") !=
        std::string::npos);
}

TEST_CASE("resolution: a system or library answer is invalid once its name means a package") {
  for (const Answer answer : {Answer::system, Answer::library}) {
    mud::deps::RecordedLookup record;
    record.name = "Snappy";
    record.answer = answer;
    record.decision = "answered";
    const mud::deps::Resolution resolution{{}, {record}};
    CHECK(mud::deps::resolution_valid(resolution, name_map(), {}));
    mud::NameMap map = name_map();
    map.by_find["snappy"] = "snappy";
    CHECK_FALSE(mud::deps::resolution_valid(resolution, map, {}));
  }
}

TEST_CASE("resolution: a name the library answered itself stays valid while it means one package") {
  // A library with its own config file for a package the index has.
  const auto decision =
      mud::deps::decide_pass(pass("own", {find("ZLIB", true, Answer::library),
                                          find("CURL", false, Answer::system)}));
  REQUIRE(decision);
  const mud::deps::Resolution resolution{{}, decision->record};
  CHECK(mud::deps::resolution_valid(resolution, name_map(), {"own"}));
  mud::NameMap map = name_map();
  map.by_find["zlib"] = "zlib-ng";
  CHECK_FALSE(mud::deps::resolution_valid(resolution, map, {"own"}));
}

// ---------------------------------------------------------------------------- split libraries

namespace {

// find_package(Qt6 REQUIRED COMPONENTS <components>) against a store that has qt alone.
std::vector<Request> qt_lookup(std::vector<std::string> components) {
  Request outer;
  outer.name = "Qt6";
  outer.required = true;
  outer.answer = Answer::store_rejected;
  outer.components = std::move(components);
  std::vector<Request> log = {outer};
  for (const char* name : {"Qt6Core", "Qt6Svg", "WrapThing"}) {
    Request inner;
    inner.name = name;
    inner.depth = 1;
    inner.answer = name == std::string("Qt6Core") ? Answer::store : Answer::not_found;
    inner.found = inner.answer == Answer::store;
    log.push_back(inner);
  }
  return log;
}

mud::NameMap qt_names() {
  mud::NameMap map;
  map.by_find = {{"qt6", "qt"}, {"qt6core", "qt"}, {"qt6svg", "qtsvg"},
                 {"qt6linguisttools", "qttools"}, {"wrapthing", "thing"}};
  return map;
}

std::vector<const Request*> pointers(const std::vector<Request>& log) {
  std::vector<const Request*> out;
  for (const Request& request : log) {
    out.push_back(&request);
  }
  return out;
}

} // namespace

TEST_CASE("split: a lookup that lacks a component needs the package that provides it") {
  using mud::deps::MissingPart;
  // CMake stops at Svg: LinguistTools, which it did not reach, is named with it.
  const std::vector<Request> log = qt_lookup({"Core", "Svg", "LinguistTools"});
  CHECK(mud::deps::missing_parts(pointers(log), 0, qt_names()) ==
        std::vector<MissingPart>{{"Qt6Svg", "qtsvg"}, {"Qt6LinguistTools", "qttools"}});
  // Without components, what the config file itself looked up and did not get.
  const std::vector<Request> bare = qt_lookup({});
  CHECK(mud::deps::missing_parts(pointers(bare), 0, qt_names()) ==
        std::vector<MissingPart>{{"Qt6Svg", "qtsvg"}, {"WrapThing", "thing"}});
  // A component no package provides is not a missing part.
  mud::NameMap without = qt_names();
  without.by_find.erase("qt6svg");
  without.by_find.erase("wrapthing");
  CHECK(mud::deps::missing_parts(pointers(qt_lookup({"Core", "Svg"})), 0, without).empty());
}

TEST_CASE("pass: the part of a library that a required lookup lacks is a dependency") {
  std::vector<Lookup> lookups;
  for (Request& request : qt_lookup({"Core", "Svg"})) {
    Lookup lookup;
    lookup.package = mud::deps::package_for(request, "", qt_names());
    lookup.request = std::move(request);
    lookups.push_back(std::move(lookup));
  }
  PassInput input = pass("app", std::move(lookups), true);
  input.deps = {"qt"};
  input.names = qt_names();
  const auto decision = mud::deps::decide_pass(input);
  REQUIRE(decision);
  CHECK(added(*decision) == std::vector<std::string>{"qtsvg"});
  // Once it is in the set and the lookup still fails, the error says why.
  input.deps = {"qt", "qtsvg"};
  input.lookups[2].request.message = "Qt6Svg could not be found because of X";
  const auto failed = mud::deps::decide_pass(input);
  REQUIRE_FALSE(failed);
  CHECK(failed.error().message.find("Qt6Svg could not be found because of X") !=
        std::string::npos);
}

TEST_CASE("pass: what the library's own modules found on the machine is its own lookup") {
  Lookup xkb = find("XKB", true, Answer::library);
  xkb.request.found = true;
  Lookup missing = find("Tslib", false, Answer::library);
  const auto decision = mud::deps::decide_pass(pass("qt", {xkb, missing}));
  REQUIRE(decision);
  CHECK(decision->own_lookups == std::vector<std::string>{"XKB"});
}

TEST_CASE("discovery: the platform's libraries a dependency looked for and the machine lacks") {
  const std::vector<mud::MissingFind> missing = {
      {"library", "XCB_ICCCM", {"xcb-icccm"}},
      {"library", "XCB_CURSOR", {"cursor", "xcb-cursor"}},
      {"library", "XI", {"Xi"}},
      // Found by a later find, on the machine all the same, no library of the platform's, and a
      // header.
      {"library", "XCB", {"xcb"}},
      {"library", "X11", {"X11"}},
      {"library", "TERN", {"tern"}},
      {"path", "SYNC", {"xcb-sync"}},
  };
  const std::string cache = "# x\nXCB:FILEPATH=/usr/lib/libxcb.so\nXI:FILEPATH=XI-NOTFOUND\n"
                            "XCB_ICCCM:FILEPATH=XCB_ICCCM-NOTFOUND\r\n";
  CHECK(mud::deps::platform_lacks(missing, cache, {"c", "X11"}) ==
        std::vector<std::string>{"Xi", "xcb-cursor", "xcb-icccm"});
  CHECK(mud::deps::platform_lacks({}, "", {}).empty());

  CHECK(mud::deps::platform_lacks_text({"a", "b"}) == "`a`, `b`");
  CHECK(mud::deps::platform_lacks_text({"a", "b", "c", "d", "e", "f", "g", "h"}) ==
        "`a`, `b`, `c`, `d`, `e`, `f` and 2 more");
  CHECK(mud::deps::platform_lacks_help({"xcb-cursor"}, "ID=ubuntu\nID_LIKE=debian\n") ==
        "install the development packages of those it needs (named like `libxcb-cursor-dev`), and "
        "mud builds it again with them");
  CHECK(mud::deps::platform_lacks_help({"xcb-cursor"}, "ID=fedora\n").find(
            "`sudo dnf install 'pkgconfig(xcb-cursor)'`") != std::string::npos);
}

TEST_CASE("a library uses Python when it looks it up or names it, not when it is given it") {
  using mud::deps::uses_python;
  const std::filesystem::path python = "/usr/bin/python3";
  const std::string given = "Python3_EXECUTABLE:UNINITIALIZED=/usr/bin/python3\n"
                            "Python_EXECUTABLE:UNINITIALIZED=/usr/bin/python3\n"
                            "PYTHON_EXECUTABLE:UNINITIALIZED=/usr/bin/python3\n";
  const std::string ninja = "build a.o: CXX_COMPILER a.cpp\n";
  CHECK_FALSE(uses_python({}, given, ninja, python));
  mud::Request lookup;
  lookup.kind = mud::Request::Kind::find_package;
  lookup.name = "PythonInterp";
  CHECK(uses_python({lookup}, given, ninja, python));
  CHECK(uses_python({lookup}, "", ninja, {})); // it would, if there were one
  CHECK(uses_python({}, given + "PY:FILEPATH=/usr/bin/python3\r\n", ninja, python));
  CHECK(uses_python({}, given, ninja + "  COMMAND = /usr/bin/python3 gen.py\n", python));
  CHECK(uses_python({}, "", "  COMMAND = \"C$:\\My$ Tools\\python.exe\" gen.py\n",
                    "C:/My Tools/python.exe"));
}

// The build key (store.md, "Build key"), and that nothing a build is driven by is missing from
// it: each structure is listed here field by field, with a change to each.
#include "doctest/doctest.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "deps/plan.hpp"
#include "store/store.hpp"
#include "util/hash.hpp"

namespace fs = std::filesystem;
using mud::CommandsRecipe;
using mud::KeyInput;
using mud::Settings;
using mud::SourcesLibrary;
using mud::SourcesPart;
using mud::SourcesRecipe;

namespace {

KeyInput sources_input() {
  KeyInput input;
  input.name = "libpng";
  input.source = "git+https://github.com/pnggroup/libpng#<commit>";
  input.settings.build = "sources";
  input.settings.sources.emplace();
  input.settings.sources->platform["linux"] = {};
  input.settings.sources->libraries["extra"] = {};
  input.profile = "<profile key>";
  return input;
}

KeyInput commands_input() {
  KeyInput input = sources_input();
  input.settings.build = "commands";
  input.settings.sources.reset();
  input.settings.commands.emplace();
  return input;
}

template <class T> struct Field {
  const char* name;
  std::function<void(T&)> change;
  const char* left_out = nullptr; // why the key does not change with it
};

// Changes each field of the `T` that `in` finds in `base`, one at a time. `count` is how many
// fields `T` has.
template <class T>
void check_fields(const KeyInput& base, const std::function<T&(KeyInput&)>& in, std::size_t count,
                  const std::vector<Field<T>>& fields) {
  CHECK(fields.size() == count); // a field without a line below
  const std::string key = mud::build_key(base);
  for (const Field<T>& field : fields) {
    const std::string name = field.name;
    CAPTURE(name);
    KeyInput changed = base;
    field.change(in(changed));
    CHECK((mud::build_key(changed) == key) == (field.left_out != nullptr));
  }
}

void check_part(const KeyInput& base, const std::function<SourcesPart&(KeyInput&)>& in) {
  // A field added to a structure does not compile here, as in key.cpp, until it is named; the
  // number then asks for its line in the list.
  [[maybe_unused]] const auto& [files, defines, links] = SourcesPart{};
  check_fields<SourcesPart>(base, in, 3,
                            {{"files", [](SourcesPart& p) { p.files = {"a.c"}; }},
                             {"defines", [](SourcesPart& p) { p.defines = {"A=1"}; }},
                             {"links", [](SourcesPart& p) { p.links = {"m"}; }}});
}

} // namespace

TEST_CASE("build key: every field of the settings is in it, or left out for a reason") {
  [[maybe_unused]] const auto& [options, unset_options, targets, subdir, find, module_only,
                                components, aliases, find_variables, vendor, submodules, cpp, trim,
                                build, deps, sources, commands] = Settings{};
  KeyInput base = sources_input();
  base.settings.sources.reset();
  base.settings.build.clear();
  check_fields<Settings>(
      base, [](KeyInput& input) -> Settings& { return input.settings; }, 17,
      {{"options", [](Settings& s) { s.options["A"] = "1"; }, "in KeyInput::options, as passed"},
       {"unset_options", [](Settings& s) { s.unset_options = {"A"}; }, "the same"},
       {"targets", [](Settings& s) { s.targets = {"a::a"}; }, "says how the entry is used"},
       {"subdir", [](Settings& s) { s.subdir = "cmake"; }},
       {"find", [](Settings& s) { s.find = {"PNG"}; }},
       {"module_only", [](Settings& s) { s.module_only = {"PNG"}; }},
       {"components", [](Settings& s) { s.components = {"Window"}; }},
       {"aliases", [](Settings& s) { s.aliases["png"] = "PNG::PNG"; }},
       {"find_variables", [](Settings& s) { s.find_variables["ZLIB_ROOT"] = "/x"; }},
       {"vendor", [](Settings& s) { s.vendor["fmt"] = {}; }, "in KeyInput::vendor, as pinned"},
       {"submodules", [](Settings& s) { s.submodules.all = true; }, "in KeyInput::source"},
       {"cpp", [](Settings& s) { s.cpp = 23; }, "in KeyInput::profile"},
       {"trim", [](Settings& s) { s.trim = false; }, "in KeyInput::trimmed, as done"},
       {"build", [](Settings& s) { s.build = "sources"; }},
       {"deps", [](Settings& s) { s.deps = {"zlib"}; }},
       {"sources", [](Settings& s) { s.sources.emplace(); }},
       {"commands", [](Settings& s) { s.commands.emplace(); }}});
}

TEST_CASE("build key: every field of a recipe is in it") {
  {
    [[maybe_unused]] const auto& [all, include, headers, platform, libraries, deps] =
        SourcesRecipe{};
    check_fields<SourcesRecipe>(
        sources_input(),
        [](KeyInput& input) -> SourcesRecipe& { return *input.settings.sources; }, 6,
        {{"all", [](SourcesRecipe& r) { r.all.files = {"a.c"}; }},
         {"include", [](SourcesRecipe& r) { r.include = {"include"}; }},
         {"headers", [](SourcesRecipe& r) { r.headers = {"*.h"}; }},
         {"platform", [](SourcesRecipe& r) { r.platform["macos"] = {}; }},
         {"libraries", [](SourcesRecipe& r) { r.libraries["more"] = {}; }},
         {"deps", [](SourcesRecipe& r) { r.deps = {"zlib"}; }}});
  }
  check_part(sources_input(),
             [](KeyInput& input) -> SourcesPart& { return input.settings.sources->all; });
  check_part(sources_input(), [](KeyInput& input) -> SourcesPart& {
    return input.settings.sources->platform.at("linux");
  });
  check_part(sources_input(), [](KeyInput& input) -> SourcesPart& {
    return input.settings.sources->libraries.at("extra").all;
  });
  {
    [[maybe_unused]] const auto& [all, include, headers] = SourcesLibrary{};
    check_fields<SourcesLibrary>(
        sources_input(),
        [](KeyInput& input) -> SourcesLibrary& {
          return input.settings.sources->libraries.at("extra");
        },
        3,
        {{"all", [](SourcesLibrary& l) { l.all.links = {"m"}; }},
         {"include", [](SourcesLibrary& l) { l.include = {"include"}; }},
         {"headers", [](SourcesLibrary& l) { l.headers = {"*.h"}; }}});
  }
  {
    [[maybe_unused]] const auto& [tools, deps, configure, build, install] = CommandsRecipe{};
    check_fields<CommandsRecipe>(
        commands_input(),
        [](KeyInput& input) -> CommandsRecipe& { return *input.settings.commands; }, 5,
        {{"tools", [](CommandsRecipe& r) { r.tools = {"make"}; }},
         {"deps", [](CommandsRecipe& r) { r.deps = {"zlib"}; }},
         {"configure", [](CommandsRecipe& r) { r.configure = {{"make", "x"}}; }},
         {"build", [](CommandsRecipe& r) { r.build = {{"make", "x"}}; }},
         {"install", [](CommandsRecipe& r) { r.install = {{"make", "x"}}; }}});
  }
}

TEST_CASE("build key: every input is in it; the resolution id leaves out what configuring finds") {
  [[maybe_unused]] const auto& [name, source, settings, options, vendor, tools, generated, profile,
                                deps, given, trimmed, machine, host_programs] = KeyInput{};
  const std::vector<Field<KeyInput>> known = {
      {"name", [](KeyInput& in) { in.name = "png"; }},
      {"source", [](KeyInput& in) { in.source += "1"; }},
      {"settings", [](KeyInput& in) { in.settings.subdir = "cmake"; }},
      {"options", [](KeyInput& in) { in.options["PNG_SHARED"] = "ON"; }},
      {"vendor", [](KeyInput& in) { in.vendor["fmt"] = "git+u#c"; }},
      {"tools", [](KeyInput& in) { in.tools["perl"] = "sha256:01"; }},
      {"generated", [](KeyInput& in) { in.generated["CMakeLists.txt"] = "<hash>"; }},
      {"profile", [](KeyInput& in) { in.profile = "other"; }},
  };
  const std::vector<Field<KeyInput>> found = {
      {"deps", [](KeyInput& in) { in.deps["zlib"] = "<key>"; }},
      {"given", [](KeyInput& in) { in.given["zlib"] = R"({"targets":["ZLIB::ZLIB"]})"; }},
      {"trimmed", [](KeyInput& in) { in.trimmed.emplace()["PNG_TESTS"] = "OFF"; }},
      {"machine", [](KeyInput& in) { in.machine["/usr/lib/libm.so"] = "sha256:01"; }},
      {"host_programs", [](KeyInput& in) { in.host_programs["protobuf"] = "<key>"; }},
  };
  std::vector<Field<KeyInput>> all = known;
  all.insert(all.end(), found.begin(), found.end());
  KeyInput base = sources_input();
  base.trimmed.emplace();
  check_fields<KeyInput>(base, [](KeyInput& input) -> KeyInput& { return input; }, 13, all);

  const std::string id = mud::resolution_id(base);
  CHECK(id != mud::build_key(base));
  for (const Field<KeyInput>& field : known) {
    KeyInput changed = base;
    field.change(changed);
    CHECK(mud::resolution_id(changed) != id);
  }
  for (const Field<KeyInput>& field : found) {
    KeyInput changed = base;
    field.change(changed);
    CHECK(mud::resolution_id(changed) == id);
  }
}

TEST_CASE("build key: what a build is told about a package it sees") {
  using mud::ResolvedPackage;
  [[maybe_unused]] const auto& [name, label, pin, settings, key, prefix, source_dir, urls, meta,
                                deps, link_targets, declared, url_hash, in_tree, populate,
                                vulkan_sdk, host_prefix, shared] = ResolvedPackage{};
  const ResolvedPackage base;
  const std::string text = mud::deps::given_json(base);
  const std::vector<Field<ResolvedPackage>> fields = {
      {"name", [](ResolvedPackage& p) { p.name = "zlib"; }, "the member's name"},
      {"label", [](ResolvedPackage& p) { p.label = "zlib 1"; }, "for messages"},
      {"pin", [](ResolvedPackage& p) { p.pin.url = "u"; }, "in its key"},
      {"settings", [](ResolvedPackage& p) { p.settings.find = {"ZLIB"}; }, "in its key"},
      {"key", [](ResolvedPackage& p) { p.key = "k"; }, "in KeyInput::deps, for a direct one, and "
                                                       "in the key of what needs it"},
      {"prefix", [](ResolvedPackage& p) { p.prefix = "/p"; }, "named by its key"},
      {"source_dir", [](ResolvedPackage& p) { p.source_dir = "/s"; }, "named by its source"},
      {"urls", [](ResolvedPackage& p) { p.urls = {{"github.com/madler/zlib"}}; }},
      {"meta", [](ResolvedPackage& p) { p.meta.version = "1"; }, "what its key made"},
      {"deps", [](ResolvedPackage& p) { p.deps = {"x"}; }, "in its key"},
      {"link_targets", [](ResolvedPackage& p) { p.link_targets = {"ZLIB::ZLIB"}; }},
      {"declared", [](ResolvedPackage& p) { p.declared = true; }, "told to the project only"},
      {"url_hash", [](ResolvedPackage& p) { p.url_hash = "md5=0"; }, "told to the project only"},
      {"in_tree", [](ResolvedPackage& p) { p.in_tree = true; }},
      {"populate", [](ResolvedPackage& p) { p.populate = "zlib"; }},
      {"vulkan_sdk", [](ResolvedPackage& p) { p.vulkan_sdk = true; }, "in its key"},
      {"host_prefix", [](ResolvedPackage& p) { p.host_prefix = "/h"; }, "told to the project only"},
      {"shared", [](ResolvedPackage& p) { p.shared = {"/p/lib/libz.so"}; }, "what its key made"},
  };
  CHECK(fields.size() == 18);
  for (const Field<ResolvedPackage>& field : fields) {
    const std::string field_name = field.name;
    CAPTURE(field_name);
    ResolvedPackage changed = base;
    field.change(changed);
    CHECK((mud::deps::given_json(changed) == text) == (field.left_out != nullptr));
  }
}

TEST_CASE("build key: the object as the contract gives it") {
  KeyInput input;
  input.name = "libpng";
  input.source = "git+https://github.com/pnggroup/libpng#<commit>";
  input.settings.find = {"PNG"};
  input.options = {{"BUILD_SHARED_LIBS", "OFF"}, {"PNG_SHARED", "OFF"}};
  input.profile = "<profile key>";
  input.deps = {{"zlib", "<zlib's build key>"}};
  input.given = {{"zlib", R"({"targets":["ZLIB::ZLIB"]})"}};
  input.trimmed.emplace()["PNG_TESTS"] = "OFF";
  input.machine = {{"/usr/lib/libm.so", "sha256:0123456789abcdef"}, {"$VULKAN_SDK", ""}};
  CHECK(mud::build_key_json(input) ==
        R"({"deps":{"zlib":"<zlib's build key>"},"generated":{},)"
        R"("given":{"zlib":{"targets":["ZLIB::ZLIB"]}},)"
        R"("machine":{"/usr/lib/libm.so":"sha256:0123456789abcdef"},"mud_abi":18,"name":"libpng",)"
        R"("options":{"BUILD_SHARED_LIBS":"OFF","PNG_SHARED":"OFF"},"profile":"<profile key>",)"
        R"("settings":{"aliases":{},"build":"cmake","components":[],"deps":[],"find":["PNG"],)"
        R"("find_variables":{},"module_only":[],"subdir":""},)"
        R"("source":"git+https://github.com/pnggroup/libpng#<commit>","tools":{},)"
        R"("trimmed":{"PNG_TESTS":"OFF"},"vendor":{}})");
  CHECK(mud::build_key(input) == mud::sha256_hex(mud::build_key_json(input)));
  CHECK(mud::build_key(input).size() == 64);
}

TEST_CASE("build key: a library asked for as a shared one is another entry, for its users too") {
  KeyInput fixed;
  fixed.options = {{"BUILD_SHARED_LIBS", "OFF"}};
  KeyInput shared = fixed;
  shared.options["BUILD_SHARED_LIBS"] = "ON";
  CHECK(mud::build_key(shared) != mud::build_key(fixed));
  CHECK(mud::resolution_id(shared) != mud::resolution_id(fixed));
  KeyInput user;
  user.deps["otter"] = mud::build_key(fixed);
  KeyInput user_of_shared = user;
  user_of_shared.deps["otter"] = mud::build_key(shared);
  CHECK(mud::build_key(user_of_shared) != mud::build_key(user));
}

TEST_CASE("build key: lists without an order, and what changes nothing") {
  KeyInput a = sources_input();
  a.settings.find = {"PNG", "libpng"};
  a.settings.module_only = {"PNG", "ZLIB"};
  KeyInput b = a;
  b.settings.find = {"libpng", "PNG", "PNG"};
  b.settings.module_only = {"ZLIB", "PNG"};
  CHECK(mud::build_key(a) == mud::build_key(b));
  CHECK(mud::resolution_id(a) == mud::resolution_id(b));

  // "cmake" is what no `build` means.
  KeyInput plain;
  KeyInput cmake;
  cmake.settings.build = "cmake";
  CHECK(mud::build_key(plain) == mud::build_key(cmake));

  // Trimming that switched nothing is the build without it, but a record made with it is not
  // used without it.
  KeyInput nothing = plain;
  nothing.trimmed.emplace();
  CHECK(mud::build_key(nothing) == mud::build_key(plain));
  CHECK(mud::resolution_id(nothing) != mud::resolution_id(plain));
  // The same option passed by the user is an option, not a trimmed one: another key.
  KeyInput trimmed = plain;
  trimmed.trimmed.emplace()["PNG_TESTS"] = "OFF";
  KeyInput user = plain;
  user.options["PNG_TESTS"] = "OFF";
  CHECK(mud::build_key(user) != mud::build_key(trimmed));

  // What the machine does not have gives the key of a machine that never had it.
  KeyInput gone = plain;
  gone.machine["/usr/lib/libX11.so"] = "";
  CHECK(mud::build_key(gone) == mud::build_key(plain));
}

TEST_CASE("tool_identity: the same program in another folder is the same tool") {
  test::TempDir temp;
  const fs::path one = temp.path / "one/ninja";
  const fs::path two = temp.path / "two/ninja";
  test::put(one, "1.13");
  test::put(two, "1.13");
  CHECK(mud::tool_identity(one) == mud::file_identity(one));
  CHECK(mud::tool_identity(two) == mud::tool_identity(one));
  test::put(two, "1.14");
  CHECK(mud::tool_identity(two) != mud::tool_identity(one));
  // Nothing but their paths tells these apart.
  fs::remove(one);
  fs::remove(two);
  CHECK(mud::tool_identity(two) != mud::tool_identity(one));
}

TEST_CASE("file_identity: changes with the content, and when the file goes") {
  test::TempDir temp;
  const fs::path file = temp.path / "libX11.so.6.4.0";
  test::put(file, "one");
  const std::string one = mud::file_identity(file);
  CHECK(one == "sha256:" + mud::sha256_hex("one").substr(0, 16));
  test::put(file, "two");
  CHECK(mud::file_identity(file) != one);
  CHECK(mud::file_identity(temp.path) == "folder");
#ifndef _WIN32
  const fs::path link = temp.path / "libX11.so";
  fs::create_symlink(file, link);
  CHECK(mud::file_identity(link) == mud::file_identity(file)); // what it leads to
#endif
  fs::remove(file);
  CHECK(mud::file_identity(file).empty());
#ifndef _WIN32
  CHECK(mud::file_identity(link).empty());
#endif
}

TEST_CASE("an entry whose own nested build took a file of the machine that changed is not used") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};
  const fs::path file = temp.path / "libX11.so";
  test::put(file, "one");
  mud::EntryMeta meta;
  meta.name = "lib";
  meta.key = std::string(64, 'a');
  meta.nested_machine[file.string()] = mud::file_identity(file);
  fs::create_directories(layout.entry_dir(meta.name, meta.key));
  REQUIRE(mud::commit_entry(layout, meta).has_value());
  auto same = mud::read_entry(layout, meta.name, meta.key);
  REQUIRE(same.has_value());
  REQUIRE(same->has_value());
  CHECK(**same == meta);

  for (const bool gone : {false, true}) {
    gone ? (void)fs::remove(file) : test::put(file, "two");
    auto changed = mud::read_entry(layout, meta.name, meta.key);
    REQUIRE_FALSE(changed.has_value());
    CHECK(changed.error().message.find("libX11.so of this machine, which has changed since") !=
          std::string::npos);
    CHECK(changed.error().help.find("delete ") == 0);
  }
}

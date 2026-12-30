#include "doctest/doctest.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../util/test_support.hpp"
#include "store/store.hpp"
#include "util/hash.hpp"

namespace fs = std::filesystem;
using mud::EntryMeta;
using mud::KeyInput;
using mud::Layout;

namespace {

const std::string zlib_key(64, 'a');

KeyInput libpng_input() {
  KeyInput input;
  input.name = "libpng";
  input.source = "git+https://github.com/pnggroup/libpng#<commit>";
  input.options = {{"BUILD_SHARED_LIBS", "OFF"}, {"BUILD_TESTING", "OFF"}, {"PNG_SHARED", "OFF"}};
  input.settings.find = {"PNG"};
  input.profile = "<profile key>";
  input.deps = {{"zlib", "<zlib's build key>"}};
  return input;
}

EntryMeta libpng_meta(const std::string& key) {
  EntryMeta meta;
  meta.name = "libpng";
  meta.version = "1.6.59";
  meta.key = key;
  meta.source = "git+https://github.com/pnggroup/libpng#0123";
  meta.deps = {{"zlib", zlib_key}};
  meta.packages = {{"PNG",
                    false,
                    "lib/cmake/PNG",
                    {{"PNG::PNG", "STATIC_LIBRARY", ""},
                     {"PNG::png_static", "STATIC_LIBRARY", ""}}},
                   {"ZLIB", true, "", {{"ZLIB::ZLIB", "STATIC_LIBRARY", "PNG::png_static"}}}};
  meta.broken_configs = {{"Broken", "CMake Error at x.cmake:1", {}}};
  meta.default_targets = {"PNG::PNG"};
  meta.optional_not_found = {"BZip2"};
  meta.vendored = {"fmt"};
  meta.tools_used = {{"AWK", "/usr/bin/awk"}};
  meta.system_paths = {{"ZLIB_LIBRARY", "/usr/lib/libz.so"}};
  meta.programs_link = {{"tools/pngview", "/usr/lib/libsndfile.so.1"}};
  meta.pkgconfig_dirs = {"lib/pkgconfig"};
  return meta;
}

// Runs the install step as CMake would with DESTDIR: puts `relative` under the final prefix
// inside the staging folder.
void install(const Layout& layout, const std::string& name, const std::string& key,
             const std::string& relative, const std::string& content = "x") {
  const fs::path stage = mud::stage_dir(layout, name, key);
  test::put(stage / layout.entry_dir(name, key).relative_path() / relative, content);
}

#ifndef _WIN32

// A test that waits for a lock hangs when locking is broken; this ends the binary instead.
struct Watchdog {
  Watchdog() { alarm(120); }
  ~Watchdog() { alarm(0); }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;
};

struct Pipe {
  int ends[2] = {-1, -1};
  Pipe() { REQUIRE(pipe(ends) == 0); }
  ~Pipe() {
    close(ends[0]);
    close(ends[1]);
  }
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;

  void send(char byte) const { (void)!write(ends[1], &byte, 1); }
  char receive() const {
    pollfd waiting = {ends[0], POLLIN, 0};
    char byte = 0;
    if (poll(&waiting, 1, 60000) != 1 || read(ends[0], &byte, 1) != 1) {
      return 0;
    }
    return byte;
  }
};

// Forks; the child runs `body` and leaves with _exit, never returning into the test framework.
pid_t spawn(const std::function<void()>& body) {
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    body();
    _exit(0);
  }
  return pid;
}

bool reap(pid_t pid) {
  int status = -1;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

#endif

} // namespace

// ---------------------------------------------------------------------------- layout

TEST_CASE("layout paths") {
  const Layout layout{"/h"};
  const std::string key = "0123456789abcdef" + std::string(48, 'f');
  CHECK(mud::short_key(key) == "0123456789abcdef");
  CHECK(layout.entry_dir("zlib", key) == fs::path("/h/store/zlib-0123456789abcdef"));
  CHECK(layout.build_dir("zlib", key) == fs::path("/h/build/zlib-0123456789abcdef"));
  CHECK(layout.hook_dir("zlib", key) == fs::path("/h/build/zlib-0123456789abcdef.hook"));
  CHECK(layout.log_file("zlib", key) == fs::path("/h/build/zlib-0123456789abcdef.log"));
  CHECK(layout.toolchain_file(key) == fs::path("/h/toolchain/0123456789abcdef.cmake"));
  CHECK(mud::stage_dir(layout, "zlib", key) ==
        fs::path("/h/store/zlib-0123456789abcdef.tmp-" + std::to_string(test::process_id())));
}

// ---------------------------------------------------------------------------- metadata

TEST_CASE("metadata round trip") {
  const EntryMeta meta = libpng_meta(std::string(64, 'b'));
  const std::string text = mud::meta_json(meta);
  CHECK(text.find(R"("mode": "module")") != std::string::npos);
  CHECK(text.find(R"("alias_of": "PNG::png_static")") != std::string::npos);
  CHECK(text.find("alias_of") == text.rfind("alias_of")); // only where set
  const auto parsed = mud::parse_meta(text);
  REQUIRE(parsed.has_value());
  CHECK(*parsed == meta);

  const EntryMeta empty;
  const auto parsed_empty = mud::parse_meta(mud::meta_json(empty));
  REQUIRE(parsed_empty.has_value());
  CHECK(*parsed_empty == empty);
}

TEST_CASE("metadata round trip of unresolved .pc requirements, written only where there are any") {
  EntryMeta meta = libpng_meta(std::string(64, 'e'));
  CHECK(mud::meta_json(meta).find("unresolved_requires") == std::string::npos);
  CHECK(mud::meta_json(meta).find("static_only") == std::string::npos);
  meta.static_only = true;
  meta.unresolved_requires = {{"lib/pkgconfig/grpc++.pc", "openssl"}};
  const std::string text = mud::meta_json(meta);
  CHECK(text.find(R"("module": "openssl")") != std::string::npos);
  const auto parsed = mud::parse_meta(text);
  REQUIRE(parsed.has_value());
  CHECK(*parsed == meta);
}

TEST_CASE("metadata round trip of what the platform lacks, written only where there is any") {
  EntryMeta meta = libpng_meta(std::string(64, 'e'));
  CHECK(mud::meta_json(meta).find("platform_lacks") == std::string::npos);
  meta.platform_lacks = {"xcb-cursor", "xcb-icccm"};
  const auto parsed = mud::parse_meta(mud::meta_json(meta));
  REQUIRE(parsed.has_value());
  CHECK(*parsed == meta);
}

TEST_CASE("metadata round trip of a library's own lookups, written only where there are any") {
  EntryMeta meta = libpng_meta(std::string(64, 'a'));
  CHECK(mud::meta_json(meta).find("own_lookups") == std::string::npos);
  meta.own_lookups = {"GSSAPI", "XKB"};
  const auto parsed = mud::parse_meta(mud::meta_json(meta));
  REQUIRE(parsed);
  CHECK(parsed->own_lookups == meta.own_lookups);
}

TEST_CASE("metadata round trip of targets with components") {
  EntryMeta meta = libpng_meta(std::string(64, 'd'));
  meta.packages = {{"SFML", false, "lib/cmake/SFML",
                    {{"SFML::System", "STATIC_LIBRARY", "", "System"},
                     {"SFML::Window", "STATIC_LIBRARY", "", "Window"}}}};
  const std::string text = mud::meta_json(meta);
  CHECK(text.find(R"("component": "Window")") != std::string::npos);
  const auto parsed = mud::parse_meta(text);
  REQUIRE(parsed.has_value());
  CHECK(*parsed == meta);
  // Written only where set.
  CHECK(mud::meta_json(libpng_meta(std::string(64, 'd'))).find("component") == std::string::npos);
}

TEST_CASE("metadata round trip of a generated package and a broken one's targets") {
  EntryMeta meta = libpng_meta(std::string(64, 'c'));
  meta.broken_configs.push_back(
      {"Half", "target Half::Half has the include folder /x, which does not exist",
       {{"Half::Half", "STATIC_LIBRARY", ""}}});
  meta.generated = mud::GeneratedPackage{"libpng", "pkg-config", {"lib/pkgconfig/libpng.pc"}};
  const std::string text = mud::meta_json(meta);
  CHECK(text.find(R"("generated")") != std::string::npos);
  const auto parsed = mud::parse_meta(text);
  REQUIRE(parsed.has_value());
  CHECK(*parsed == meta);
  CHECK(mud::meta_json(libpng_meta(std::string(64, 'c'))).find("generated") == std::string::npos);
}

TEST_CASE("the contract's metadata example parses") {
  const auto meta = mud::parse_meta(R"({
    "name": "libpng", "version": "1.6.59", "key": "k", "source": "s",
    "deps": { "zlib": "z" },
    "packages": [ { "find": "PNG", "mode": "config", "config_dir": "lib/cmake/PNG",
      "targets": [ { "name": "PNG::PNG", "type": "STATIC_LIBRARY" } ] } ],
    "broken_configs": [], "default_targets": ["PNG::PNG"], "optional_not_found": ["BZip2"],
    "vendored": [], "tools_used": [{ "entry": "AWK", "path": "/usr/bin/awk" }],
    "system_paths": [], "pkgconfig_dirs": ["lib/pkgconfig"] })");
  REQUIRE(meta.has_value());
  CHECK(meta->deps.at("zlib") == "z");
  REQUIRE(meta->packages.size() == 1);
  CHECK_FALSE(meta->packages[0].module_mode);
  CHECK(meta->packages[0].targets[0].alias_of.empty());
  CHECK(meta->tools_used[0].path == "/usr/bin/awk");
}

TEST_CASE("invalid metadata is an error") {
  std::string valid = mud::meta_json(libpng_meta("k"));
  const auto replaced = [&](const std::string& from, const std::string& to) {
    std::string text = valid;
    text.replace(text.find(from), from.size(), to);
    return text;
  };
  for (const std::string& text :
       {std::string("not json"), std::string("[]"), replaced(R"("name": "libpng",)", ""),
        replaced(R"("mode": "config")", R"("mode": "other")"),
        replaced(R"("vendored": [)", R"("vendored": [1,)"),
        replaced(R"("deps": {)", R"("deps": 3, "x": {)")}) {
    CAPTURE(text);
    const auto meta = mud::parse_meta(text);
    REQUIRE_FALSE(meta.has_value());
    CHECK(meta.error().message.starts_with("invalid entry metadata: "));
  }
}

// ---------------------------------------------------------------------------- entries

TEST_CASE("an entry appears only when committed, then is read back") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const std::string key = mud::build_key(libpng_input());
  const fs::path entry = layout.entry_dir("libpng", key);

  auto lock = mud::lock_entry(layout, "libpng", key);
  REQUIRE(lock.has_value());
  CHECK(fs::exists(layout.locks() / ("libpng-" + mud::short_key(key) + ".lock")));
  REQUIRE(mud::reset_entry(layout, "libpng", key).has_value());

  install(layout, "libpng", key, "include/png.h", "header");
  install(layout, "libpng", key, "lib/libpng.a");
  REQUIRE(mud::adopt_stage(layout, "libpng", key).has_value());
  CHECK(test::get(entry / "include/png.h") == "header");
  CHECK_FALSE(fs::exists(mud::stage_dir(layout, "libpng", key)));
  CHECK(test::names_in(layout.store()) == std::vector<std::string>{entry.filename().string()});

  // Installed but not committed: not an entry yet.
  auto before = mud::read_entry(layout, "libpng", key);
  REQUIRE(before.has_value());
  CHECK_FALSE(before->has_value());

  const EntryMeta meta = libpng_meta(key);
  REQUIRE(mud::commit_entry(layout, meta).has_value());
  auto after = mud::read_entry(layout, "libpng", key);
  REQUIRE(after.has_value());
  REQUIRE(after->has_value());
  CHECK(**after == meta);
  CHECK(test::names_in(entry) == std::vector<std::string>{".mud-files", ".mud-meta.json", "include", "lib"});

  // Written once: a second commit is refused, and reset and discard leave it alone.
  CHECK_FALSE(mud::commit_entry(layout, meta).has_value());
  REQUIRE(mud::reset_entry(layout, "libpng", key).has_value());
  REQUIRE(mud::discard_entry(layout, "libpng", key).has_value());
  CHECK(fs::exists(entry / "lib/libpng.a"));
  CHECK(mud::read_entry(layout, "libpng", key)->has_value());
}

TEST_CASE("the .pc files of an entry say where it is from where they are") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const std::string key = mud::build_key(libpng_input());
  const std::string entry = layout.entry_dir("libpng", key).generic_string();
  install(layout, "libpng", key, "lib/pkgconfig/libpng.pc",
          "prefix=" + entry + "\nlibdir=" + entry + "/lib\nName: libpng\nCflags: -I/opt/other\n");
  install(layout, "libpng", key, "lib/libpng.a");
  REQUIRE(mud::adopt_stage(layout, "libpng", key).has_value());
  // As Catch2 installs its own: Windows replaces no read-only file.
  fs::permissions(fs::path(entry) / "lib/pkgconfig/libpng.pc", fs::perms::owner_read);
  EntryMeta meta = libpng_meta(key);
  meta.pkgconfig_dirs = {"lib/pkgconfig"};
  REQUIRE(mud::commit_entry(layout, meta).has_value());
  CHECK(test::get(fs::path(entry) / "lib/pkgconfig/libpng.pc") ==
        "prefix=${pcfiledir}/../..\nlibdir=${pcfiledir}/../../lib\nName: libpng\n"
        "Cflags: -I/opt/other\n");
  CHECK(mud::entry_whole(entry)); // the list of files has the sizes of what is there now
}

TEST_CASE("an entry that was damaged is none, and is removed before it is built again") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const EntryMeta meta = libpng_meta(std::string(64, 'a'));
  const fs::path entry = layout.entry_dir(meta.name, meta.key);
  const auto whole = [&] {
    const auto found = mud::read_entry(layout, meta.name, meta.key);
    REQUIRE(found.has_value());
    CHECK(found->has_value() == mud::entry_whole(entry));
    return found->has_value();
  };
  const std::vector<std::pair<std::string, std::function<void()>>> damages = {
      {"no metadata", [&] { test::put(entry / ".mud-meta.json", ""); }},
      {"half its metadata",
       [&] {
         const std::string text = test::get(entry / ".mud-meta.json");
         test::put(entry / ".mud-meta.json", text.substr(0, text.size() / 2));
       }},
      {"a file gone", [&] { fs::remove(entry / "lib/libpng.a"); }},
      {"a file emptied", [&] { test::put(entry / "include/png.h", ""); }},
      {"the list of its files gone", [&] { fs::remove(entry / ".mud-files"); }},
      {"everything gone",
       [&] {
         fs::remove_all(entry);
         fs::create_directory(entry);
       }},
  };
  for (const auto& [name, damage] : damages) {
    CAPTURE(name);
    install(layout, meta.name, meta.key, "include/png.h", "header");
    install(layout, meta.name, meta.key, "lib/libpng.a", "code");
    REQUIRE(mud::adopt_stage(layout, meta.name, meta.key).has_value());
    REQUIRE(mud::commit_entry(layout, meta).has_value());
    CHECK(whole());
    damage();
    CHECK_FALSE(whole());
    REQUIRE(mud::reset_entry(layout, meta.name, meta.key).has_value());
    CHECK_FALSE(fs::exists(entry));
  }

}

TEST_CASE("the files of an entry are no older than what was linked before it was built") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const EntryMeta meta = libpng_meta(std::string(64, 'a'));
  const fs::path program = temp.path / "program";
  test::put(program, "linked with the entry that was there");
  install(layout, meta.name, meta.key, "lib/libpng.a");
  REQUIRE(mud::adopt_stage(layout, meta.name, meta.key).has_value());
  const fs::path library = layout.entry_dir(meta.name, meta.key) / "lib" / "libpng.a";
  // As CMake installs it: with its time cut to the second.
  fs::last_write_time(library, fs::last_write_time(program) - std::chrono::milliseconds(900));
  REQUIRE(mud::commit_entry(layout, meta).has_value());
  CHECK(fs::last_write_time(library) >= fs::last_write_time(program));
}

TEST_CASE("an entry that is not there, and errors reading one") {
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key(64, 'c');
  auto missing = mud::read_entry(layout, "zlib", key);
  REQUIRE(missing.has_value());
  CHECK_FALSE(missing->has_value());

  const fs::path meta_file = layout.entry_dir("zlib", key) / ".mud-meta.json";
  test::put(meta_file, "{");
  auto corrupt = mud::read_entry(layout, "zlib", key);
  REQUIRE(corrupt.has_value());
  CHECK_FALSE(corrupt->has_value()); // no entry: it is built again

  // Same 16 characters, different key.
  EntryMeta other;
  other.name = "zlib";
  other.key = std::string(16, 'c') + std::string(48, 'd');
  test::put(meta_file, mud::meta_json(other));
  test::put(meta_file.parent_path() / ".mud-files", "");
  CHECK_FALSE(mud::read_entry(layout, "zlib", key).has_value());
}

TEST_CASE("an entry is used only when it is this user's own folder, of the source asked for") {
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key(64, 'c');
  EntryMeta meta;
  meta.name = "zlib";
  meta.key = key;
  meta.source = "url+https://e/zlib.tgz#sha256=" + std::string(64, 'a');
  const fs::path entry = layout.entry_dir("zlib", key);
  test::put(entry / ".mud-meta.json", mud::meta_json(meta));
  test::put(entry / ".mud-files", "");
  CHECK(mud::read_entry(layout, "zlib", key, meta.source)->has_value());

  // Another source under the same key.
  auto other_source = mud::read_entry(layout, "zlib", key, "git+https://e/zlib#" + std::string(40, 'b'));
  REQUIRE_FALSE(other_source.has_value());
  CHECK(other_source.error().message.find("was built from") != std::string::npos);

#ifndef _WIN32
  // A link to a folder made elsewhere, as another user could plant.
  const fs::path elsewhere = temp.path / "elsewhere";
  fs::rename(entry, elsewhere);
  fs::create_directory_symlink(elsewhere, entry);
  auto linked = mud::read_entry(layout, "zlib", key, meta.source);
  REQUIRE_FALSE(linked.has_value());
  CHECK(linked.error().message.find("is a symbolic link") != std::string::npos);
  fs::remove(entry);
  fs::create_directory(entry);
  test::put(entry / ".mud-files", "");
  fs::create_symlink(elsewhere / ".mud-meta.json", entry / ".mud-meta.json");
  CHECK_FALSE(mud::read_entry(layout, "zlib", key, meta.source).has_value());
#endif
}

TEST_CASE("committing without an entry folder is an error") {
  test::TempDir temp;
  const Layout layout{temp.path};
  CHECK_FALSE(mud::commit_entry(layout, libpng_meta(std::string(64, 'e'))).has_value());
}

TEST_CASE("adopt_stage refuses an empty install and files outside the prefix") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const std::string key(64, '1');
  const fs::path stage = mud::stage_dir(layout, "zlib", key);

  SUBCASE("no staging folder") {
    const auto adopted = mud::adopt_stage(layout, "zlib", key);
    REQUIRE_FALSE(adopted.has_value());
    CHECK(adopted.error().message == "`zlib` installs nothing");
  }
  SUBCASE("only empty folders") {
    fs::create_directories(stage / layout.entry_dir("zlib", key).relative_path() / "lib");
    const auto adopted = mud::adopt_stage(layout, "zlib", key);
    REQUIRE_FALSE(adopted.has_value());
    CHECK(adopted.error().message == "`zlib` installs nothing");
  }
  SUBCASE("a file outside the prefix") {
    install(layout, "zlib", key, "lib/libz.a");
    test::put(stage / "etc/zlib.conf", "");
    const auto adopted = mud::adopt_stage(layout, "zlib", key);
    REQUIRE_FALSE(adopted.has_value());
    CHECK(adopted.error().message.find("installs /etc/zlib.conf, outside its prefix") !=
          std::string::npos);
  }
  CHECK_FALSE(fs::exists(stage));
  CHECK_FALSE(fs::exists(layout.entry_dir("zlib", key)));
}

TEST_CASE("check_install accepts an install into the entry and refuses the rest") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const std::string key(64, '8');
  const fs::path entry = layout.entry_dir("zlib", key);
  const fs::path manifest = temp.path / "build" / "install_manifest.txt";

  SUBCASE("files in the entry") {
    test::put(entry / "lib/zlib.lib", "archive");
    test::put(entry / "include/zlib.h", "hdr");
    test::put(manifest, (entry / "lib/zlib.lib").generic_string() + "\n" +
                            (entry / "include/zlib.h").generic_string());
    REQUIRE(mud::check_install(layout, "zlib", key, manifest).has_value());
    CHECK(test::get(entry / "lib/zlib.lib") == "archive");
  }
  SUBCASE("files written by an install script, not in the manifest") {
    test::put(entry / "lib/pkgconfig/zlib.pc", "pc");
    test::put(manifest, "");
    REQUIRE(mud::check_install(layout, "zlib", key, manifest).has_value());
  }
  SUBCASE("nothing installed") {
    fs::create_directories(entry / "lib");
    const auto checked = mud::check_install(layout, "zlib", key, manifest);
    REQUIRE_FALSE(checked.has_value());
    CHECK(checked.error().message == "`zlib` installs nothing");
    CHECK_FALSE(fs::exists(entry));
  }
  SUBCASE("a file outside the prefix") {
    test::put(entry / "lib/zlib.lib", "archive");
    const fs::path outside = temp.path / "etc" / "zlib.conf";
    test::put(manifest, (entry / "lib/zlib.lib").generic_string() + "\r\n" +
                            outside.generic_string() + "\r\n");
    const auto checked = mud::check_install(layout, "zlib", key, manifest);
    REQUIRE_FALSE(checked.has_value());
    CHECK(checked.error().message.find("installs " + outside.generic_string() +
                                       ", outside its prefix") != std::string::npos);
    CHECK_FALSE(fs::exists(entry));
  }
  SUBCASE("a sibling entry is outside the prefix") {
    test::put(entry / "lib/zlib.lib", "archive");
    test::put(manifest, entry.generic_string() + "-other/lib/zlib.lib");
    CHECK_FALSE(mud::check_install(layout, "zlib", key, manifest).has_value());
  }
#ifdef _WIN32
  SUBCASE("the prefix in another case") {
    test::put(entry / "lib/zlib.lib", "archive");
    std::string upper = (entry / "lib/zlib.lib").generic_string();
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) {
      return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    });
    test::put(manifest, upper);
    CHECK(mud::check_install(layout, "zlib", key, manifest).has_value());
  }
#endif
}

TEST_CASE("adopt_stage handles non-normalised home paths") {
  test::TempDir temp;
  const std::string key(64, '6');
  const fs::path clean_home = temp.path / "home";
  const fs::path clean_entry = Layout{clean_home}.entry_dir("zlib", key);

  SUBCASE("dot-dot segment in home path") {
    fs::create_directories(temp.path / "sub");
    const Layout layout{temp.path / "sub" / ".." / "home"};
    const fs::path stage = mud::stage_dir(layout, "zlib", key);
    // CMake normalises CMAKE_INSTALL_PREFIX before prepending DESTDIR.
    test::put(stage / clean_entry.relative_path() / "lib/libz.a", "archive");
    REQUIRE(mud::adopt_stage(layout, "zlib", key).has_value());
    CHECK(test::get(clean_entry / "lib/libz.a") == "archive");
    CHECK_FALSE(fs::exists(stage));
  }
  SUBCASE("trailing dot segment in home path") {
    const Layout layout{clean_home / "."};
    const fs::path stage = mud::stage_dir(layout, "zlib", key);
    test::put(stage / clean_entry.relative_path() / "lib/libz.a", "archive");
    REQUIRE(mud::adopt_stage(layout, "zlib", key).has_value());
    CHECK(test::get(clean_entry / "lib/libz.a") == "archive");
    CHECK_FALSE(fs::exists(stage));
  }
  SUBCASE("relative home path with ./ and .") {
    struct ScopedCwd {
      fs::path saved = fs::current_path();
      explicit ScopedCwd(const fs::path& to) { fs::current_path(to); }
      ~ScopedCwd() { fs::current_path(saved); }
    };
    const fs::path work = fs::canonical(temp.path);
    const fs::path rel_home = work / "myhome";
    const fs::path rel_entry = Layout{rel_home}.entry_dir("zlib", key);
    ScopedCwd in_work(work);

    const Layout layout{"./myhome"};
    const fs::path stage = mud::stage_dir(layout, "zlib", key);
    test::put(stage / rel_entry.relative_path() / "include/zlib.h", "hdr");
    REQUIRE(mud::adopt_stage(layout, "zlib", key).has_value());
    CHECK(test::get(rel_entry / "include/zlib.h") == "hdr");
    CHECK_FALSE(fs::exists(stage));

    // A file genuinely outside the normalised prefix is still rejected.
    const std::string key2(64, '7');
    const fs::path rel_entry2 = Layout{rel_home}.entry_dir("zlib", key2);
    const fs::path stage2 = mud::stage_dir(layout, "zlib", key2);
    test::put(stage2 / rel_entry2.relative_path() / "lib/libz.a", "ok");
    test::put(stage2 / "etc/zlib.conf", "bad");
    const auto bad = mud::adopt_stage(layout, "zlib", key2);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().message.find("outside its prefix") != std::string::npos);
  }
}

TEST_CASE("reset_entry removes what an earlier attempt left") {
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key(64, '2');
  const std::string other_key(64, '3');
  test::put(layout.entry_dir("zlib", key) / "lib/libz.a", "half");
  test::put(layout.store() / ("zlib-" + mud::short_key(key) + ".tmp-999999") / "f", "");
  test::put(mud::stage_dir(layout, "zlib", key) / "f", "");
  test::put(layout.build_dir("zlib", key) / "CMakeCache.txt", "");
  test::put(layout.hook_dir("zlib", key) / "input.cmake", "");
  test::put(layout.log_file("zlib", key), "log");
  test::put(layout.entry_dir("zlib", other_key) / "lib/libz.a", "other build");
  test::put(layout.build_dir("zlib", other_key) / "CMakeCache.txt", "");

  REQUIRE(mud::reset_entry(layout, "zlib", key).has_value());
  CHECK(test::names_in(layout.store()) ==
        std::vector<std::string>{layout.entry_dir("zlib", other_key).filename().string()});
  CHECK(test::names_in(layout.build()) ==
        std::vector<std::string>{layout.build_dir("zlib", other_key).filename().string()});

  // On an empty home it does nothing.
  test::TempDir empty;
  CHECK(mud::reset_entry(Layout{empty.path}, "zlib", key).has_value());
}

TEST_CASE("discard_entry removes an unfinished entry") {
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key(64, '4');
  test::put(layout.entry_dir("zlib", key) / "lib/libz.a", "");
  REQUIRE(mud::discard_entry(layout, "zlib", key).has_value());
  CHECK_FALSE(fs::exists(layout.entry_dir("zlib", key)));
  CHECK(mud::discard_entry(layout, "zlib", key).has_value()); // nothing there: no error
}

namespace {

// What the engine does for one entry: lock, use it if it is there, else build and commit.
// 'f' found, 'b' built, '!' failed. A build leaves a file named for the process in `builds`.
char obtain_entry(const Layout& layout, const std::string& key, const fs::path& builds,
                  const std::function<void()>& on_wait,
                  const std::function<void()>& before_build) {
  auto lock = mud::lock_entry(layout, "libpng", key, on_wait);
  if (!lock) {
    return '!';
  }
  if (auto found = mud::read_entry(layout, "libpng", key); found && found->has_value()) {
    return 'f';
  }
  before_build();
  test::put(builds / std::to_string(test::process_id()), "");
  const bool built = mud::reset_entry(layout, "libpng", key) &&
                     (install(layout, "libpng", key, "lib/libpng.a"), true) &&
                     mud::adopt_stage(layout, "libpng", key) &&
                     mud::commit_entry(layout, libpng_meta(key));
  return built ? 'b' : '!';
}

// A process that staged an install and a source fetch, then crashed.
void stage_and_crash(const Layout& layout, const std::string& key) {
  install(layout, "zlib", key, "lib/libz.a");
  test::put(layout.src() / ("zlib-0123456789abcdef.tmp-" + std::to_string(test::process_id())) /
                "f",
            "");
}

} // namespace

#ifdef _WIN32

// Child processes of the tests below: <home> <key> [<builds>].
TEST_CHILD(store_stage_and_crash) {
  stage_and_crash(Layout{args.at(0)}, args.at(1));
  return 9;
}

TEST_CHILD(store_obtain_first) {
  test::child_send(obtain_entry(Layout{args.at(0)}, args.at(1), args.at(2), {}, [] {
    test::child_send('l'); // holds the lock and is about to build
    test::child_receive();
  }));
  return 0;
}

TEST_CHILD(store_obtain_second) {
  test::child_send(obtain_entry(
      Layout{args.at(0)}, args.at(1), args.at(2), [] { test::child_send('w'); }, [] {}));
  return 0;
}

#endif

TEST_CASE("sweep_stale removes the staging folders whose lock is free") {
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key(64, '5');

  // A process that is gone, whatever its id says here.
#ifdef _WIN32
  {
    test::Child crashed("store_stage_and_crash", {temp.path.string(), key});
    REQUIRE(crashed.started());
    CHECK_FALSE(crashed.wait());
  }
#else
  const pid_t crashed = spawn([&] {
    stage_and_crash(layout, key);
    _exit(9);
  });
  CHECK_FALSE(reap(crashed));
#endif
  // Work of processes whose ids mean nothing here, as those of another container: locked.
  const std::string used(64, '6');
  const std::string used_stage = "zlib-" + mud::short_key(used) + ".tmp-1";
  const std::string free_stage = "zlib-" + mud::short_key(key) + ".tmp-" +
                                 std::to_string(test::process_id());
  fs::create_directories(layout.store() / used_stage);
  fs::create_directories(layout.store() / free_stage);
  fs::create_directories(layout.src() / "zlib-00ff.tmp-1");
  fs::create_directories(layout.store() / "zlib-0123456789abcdef.tmp-notapid");
  test::put(layout.entry_dir("zlib", key) / "lib/libz.a", "");
  auto entry_lock = mud::lock_entry(layout, "zlib", used);
  auto source_lock = mud::lock_file(layout.locks() / "src-zlib-00ff.lock");
  REQUIRE(entry_lock.has_value());
  REQUIRE(source_lock.has_value());

  mud::sweep_stale(layout);
  std::vector<std::string> kept = {layout.entry_dir("zlib", key).filename().string(),
                                   "zlib-0123456789abcdef.tmp-notapid", used_stage};
  std::sort(kept.begin(), kept.end());
  CHECK(test::names_in(layout.store()) == kept);
  CHECK(test::names_in(layout.src()) == std::vector<std::string>{"zlib-00ff.tmp-1"});

  entry_lock->release();
  source_lock->release();
  mud::sweep_stale(layout);
  CHECK_FALSE(fs::exists(layout.store() / used_stage));
  CHECK(test::names_in(layout.src()).empty());

  mud::sweep_stale(Layout{temp.path / "missing"}); // nothing to sweep: no effect
}

TEST_CASE("two processes that need one entry build it once") {
#ifdef _WIN32
  test::Watchdog watchdog;
#else
  Watchdog watchdog;
#endif
  test::TempDir temp;
  const Layout layout{temp.path};
  const std::string key = mud::build_key(libpng_input());
  const fs::path builds = temp.path / "builds";

#ifdef _WIN32
  test::Child first("store_obtain_first", {temp.path.string(), key, builds.string()});
  REQUIRE(first.receive() == 'l');
  test::Child second("store_obtain_second", {temp.path.string(), key, builds.string()});
  CHECK(second.receive() == 'w'); // the second waits for the first
  first.send('g');
  CHECK(first.receive() == 'b');  // the first built it
  CHECK(second.receive() == 'f'); // the second found it
  CHECK(first.wait());
  CHECK(second.wait());
#else
  Pipe to_test;
  Pipe to_first;
  const pid_t first = spawn([&] {
    to_test.send(obtain_entry(layout, key, builds, {}, [&] {
      to_test.send('l'); // holds the lock and is about to build
      to_first.receive();
    }));
  });
  REQUIRE(to_test.receive() == 'l');

  const pid_t second = spawn([&] {
    to_test.send(obtain_entry(layout, key, builds, [&] { to_test.send('w'); }, [] {}));
  });
  CHECK(to_test.receive() == 'w'); // the second waits for the first

  to_first.send('g');
  // The first built it and the second found it. Which of them says so first is open: the entry is
  // there to be found before the first returns.
  const std::set<char> ends = {to_test.receive(), to_test.receive()};
  CHECK(ends == std::set<char>{'b', 'f'});
  CHECK(reap(first));
  CHECK(reap(second));
#endif
  CHECK(test::names_in(builds).size() == 1);
  auto entry = mud::read_entry(layout, "libpng", key);
  REQUIRE(entry.has_value());
  CHECK(entry->has_value());
}

TEST_CASE("remove_path_entries removes what was built from a folder, and what was built with it") {
  test::TempDir temp;
  const Layout layout{temp.path / "home"};
  const auto commit = [&](const char* name, char digit, const std::string& source,
                          std::vector<std::pair<std::string, std::string>> deps) {
    EntryMeta meta;
    meta.name = name;
    meta.key = std::string(64, digit);
    meta.source = source;
    for (auto& [dep, key] : deps) {
      meta.deps.emplace(dep, key);
    }
    install(layout, name, meta.key, "lib/x.a");
    REQUIRE(mud::adopt_stage(layout, name, meta.key).has_value());
    REQUIRE(mud::commit_entry(layout, meta).has_value());
    return layout.entry_dir(name, meta.key);
  };
  const std::string git = "git+https://example.com/x#" + std::string(40, '0');
  const fs::path leaf = commit("leaf", 'a', git, {});
  const fs::path mine = commit("mine", 'b', "path+" + std::string(64, '1'), {{"leaf", std::string(64, 'a')}});
  const fs::path above = commit("above", 'c', git, {{"mine", std::string(64, 'b')}});
  const fs::path top = commit("top", 'd', git, {{"above", std::string(64, 'c')}});
  const fs::path other = commit("other", 'e', "path+" + std::string(64, '2'), {});
  // Not of the store: a folder elsewhere, whatever it holds.
  const fs::path foreign = temp.path / "elsewhere" / mine.filename();
  test::put(foreign / ".mud-meta.json", test::get(mine / ".mud-meta.json"));

  const auto prefix = [](const fs::path& path) { return path.generic_string(); };
  const auto removed = mud::remove_path_entries(
      layout, {prefix(leaf), prefix(mine), prefix(above), prefix(top), prefix(foreign),
               prefix(layout.store() / ".." / "store" / other.filename()),
               prefix(layout.store() / "gone-0123456789abcdef"), "", "/"});
  REQUIRE(removed.has_value());
  CHECK(*removed == std::vector<std::string>{"above", "mine", "top"});
  CHECK(fs::exists(leaf));
  CHECK_FALSE(fs::exists(mine));
  CHECK_FALSE(fs::exists(above));
  CHECK_FALSE(fs::exists(top));
  CHECK(fs::exists(other)); // another project's
  CHECK(fs::exists(foreign));
}

#include "doctest/doctest.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "util/fs.hpp"
#include "util/win32.hpp" // nothing elsewhere

namespace fs = std::filesystem;

using test::names_in;

namespace {

// The folder the per-user folder is made in when MUD_HOME is not set, and its name there.
#ifdef _WIN32
constexpr const char* parent_variable = "LOCALAPPDATA";
constexpr const char* home_folder = "mud";
#else
constexpr const char* parent_variable = "HOME";
constexpr const char* home_folder = ".mud";
#endif

// An absolute path written as on POSIX, as this platform spells it: on Windows on the current
// drive, with backslashes.
fs::path native(const std::string& posix) {
#ifdef _WIN32
  return (fs::current_path().root_name() / posix).make_preferred();
#else
  return posix;
#endif
}

} // namespace

TEST_CASE("read_file returns the exact bytes") {
  test::TempDir temp;
  const std::string content =
      std::string("line one\r\nline two\n\0binary\xff", 27) + std::string(200000, 'x');
  test::put(temp.path / "file.bin", content);
  auto read = mud::read_file(temp.path / "file.bin");
  REQUIRE(read.has_value());
  CHECK(*read == content);

  test::put(temp.path / "empty", "");
  auto empty = mud::read_file(temp.path / "empty");
  REQUIRE(empty.has_value());
  CHECK(empty->empty());
}

TEST_CASE("read_file fails for a missing file or a folder, naming the path") {
  test::TempDir temp;
  auto missing = mud::read_file(temp.path / "missing.txt");
  REQUIRE_FALSE(missing.has_value());
  CHECK(missing.error().message.find((temp.path / "missing.txt").string()) != std::string::npos);

  auto folder = mud::read_file(temp.path);
  REQUIRE_FALSE(folder.has_value());
  CHECK(folder.error().message.find(temp.path.string()) != std::string::npos);
}

TEST_CASE("write_file writes the exact bytes, creating parent folders and replacing old content") {
  test::TempDir temp;
  const fs::path file = temp.path / "a" / "b" / "file.txt";
  const std::string content = std::string("one\r\ntwo\n\0three", 15);
  REQUIRE(mud::write_file(file, content).has_value());
  CHECK(test::get(file) == content);

  REQUIRE(mud::write_file(file, "short").has_value());
  CHECK(test::get(file) == "short");

  REQUIRE(mud::write_file(file, "").has_value());
  CHECK(test::get(file).empty());
  CHECK(names_in(file.parent_path()) == std::vector<std::string>{"file.txt"});
}

TEST_CASE("write_file replaces the file by renaming, never by writing into it") {
  test::TempDir temp;
  const fs::path file = temp.path / "file.txt";
  const fs::path other_name = temp.path / "other-name.txt";
  test::put(file, "old content");
  fs::create_hard_link(file, other_name);

  REQUIRE(mud::write_file(file, "new content").has_value());
  CHECK(test::get(file) == "new content");
  // The old file is still whole under its other name: a reader never sees a half-written file.
  CHECK(test::get(other_name) == "old content");
  CHECK(names_in(temp.path) == std::vector<std::string>{"file.txt", "other-name.txt"});
}

TEST_CASE("write_file replaces a symbolic link, never writing through it") {
  test::TempDir temp;
  fs::create_directory(temp.path / "outside");
  const fs::path target = temp.path / "outside" / "target.txt";
  test::put(target, "theirs");
  fs::create_directory(temp.path / "project");
  const fs::path link = temp.path / "project" / "mud.toml";
  fs::create_symlink(target, link);

  REQUIRE(mud::write_file(link, "ours").has_value());
  CHECK(test::get(target) == "theirs");
  CHECK(fs::is_regular_file(fs::symlink_status(link)));
  CHECK(test::get(link) == "ours");

  // A link to nothing is replaced too, and nothing is made where it pointed.
  const fs::path dangling = temp.path / "project" / "compile_commands.json";
  fs::create_symlink(temp.path / "outside" / "missing.json", dangling);
  REQUIRE(mud::write_file_if_changed(dangling, "[]").has_value());
  CHECK(fs::is_regular_file(fs::symlink_status(dangling)));
  CHECK_FALSE(fs::exists(temp.path / "outside" / "missing.json"));
}

TEST_CASE("check_no_links names the first part that is a link or of the wrong kind") {
  test::TempDir temp;
  const fs::path root = temp.path / "project";
  fs::create_directories(root / ".mud" / "build" / "dev");
  fs::create_directory(temp.path / "outside");
  test::put(root / ".mud" / "state.json", "{}");
  fs::create_directory_symlink(temp.path / "outside", root / ".mud" / "gen");
  fs::create_symlink(temp.path / "outside" / "x", root / ".mud" / "lock");

  using mud::PathKind;
  CHECK(mud::check_no_links(root, ".mud/build/dev", PathKind::folder).has_value());
  CHECK(mud::check_no_links(root, ".mud/build/release/.mud-hook", PathKind::folder).has_value());
  CHECK(mud::check_no_links(root, ".mud/state.json", PathKind::file).has_value());
  CHECK(mud::check_no_links(root, ".mud/missing.json", PathKind::file).has_value());

  const auto gen = mud::check_no_links(root, ".mud/gen/CMakeLists.txt", PathKind::file);
  REQUIRE_FALSE(gen.has_value());
  CHECK(gen.error().message.starts_with("`.mud/gen` in " + root.string() +
                                        " is a symbolic link to "));
  CHECK_FALSE(gen.error().help.empty());
  const auto lock = mud::check_no_links(root, ".mud/lock", PathKind::file);
  REQUIRE_FALSE(lock.has_value());
  CHECK(lock.error().message.starts_with("`.mud/lock` in " + root.string() +
                                         " is a symbolic link"));

  const auto not_folder = mud::check_no_links(root, ".mud/state.json/x", PathKind::file);
  REQUIRE_FALSE(not_folder.has_value());
  CHECK(not_folder.error().message == "`.mud/state.json` in " + root.string() + " is not a folder");
  const auto not_file = mud::check_no_links(root, ".mud/build", PathKind::file);
  REQUIRE_FALSE(not_file.has_value());
  CHECK(not_file.error().message == "`.mud/build` in " + root.string() + " is not a file");
}

TEST_CASE("write_file fails cleanly when the file cannot be put in place") {
  test::TempDir temp;
  const fs::path occupied = temp.path / "occupied";
  test::put(occupied / "inside.txt", "keep");

  auto onto_folder = mud::write_file(occupied, "content"); // a non-empty folder is in the way
  REQUIRE_FALSE(onto_folder.has_value());
  CHECK(onto_folder.error().message.find(occupied.string()) != std::string::npos);
  CHECK(names_in(temp.path) == std::vector<std::string>{"occupied"});
  CHECK(test::get(occupied / "inside.txt") == "keep");

  auto under_file =
      mud::write_file(occupied / "inside.txt" / "below.txt", "content"); // parent is a file
  CHECK_FALSE(under_file.has_value());
  CHECK(names_in(occupied) == std::vector<std::string>{"inside.txt"});
}

TEST_CASE("write_file_if_changed leaves an unchanged file untouched") {
  test::TempDir temp;
  const fs::path file = temp.path / "gen" / "CMakeLists.txt";

  auto first = mud::write_file_if_changed(file, "content");
  REQUIRE(first.has_value());
  CHECK(*first == true);
  CHECK(test::get(file) == "content");

  // Give the file a recognisable old modification time, so no test depends on the clock.
  fs::last_write_time(file, fs::last_write_time(file) - std::chrono::hours(24));
  const auto old_time = fs::last_write_time(file); // read back: file systems round times

  auto second = mud::write_file_if_changed(file, "content");
  REQUIRE(second.has_value());
  CHECK(*second == false);
  CHECK(fs::last_write_time(file) == old_time);
  CHECK(names_in(file.parent_path()) == std::vector<std::string>{"CMakeLists.txt"});

  auto third = mud::write_file_if_changed(file, "other content");
  REQUIRE(third.has_value());
  CHECK(*third == true);
  CHECK(test::get(file) == "other content");
  CHECK(fs::last_write_time(file) != old_time);

  // Same length, different bytes.
  auto fourth = mud::write_file_if_changed(file, "other CONTENT");
  REQUIRE(fourth.has_value());
  CHECK(*fourth == true);
  CHECK(test::get(file) == "other CONTENT");
}

TEST_CASE("home_dir prefers MUD_HOME, then falls back to HOME/.mud") {
  {
    test::ScopedEnv mud_home("MUD_HOME", "/somewhere/custom");
    test::ScopedEnv home(parent_variable, "/somewhere/someone");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == native("/somewhere/custom"));
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", std::nullopt);
    test::ScopedEnv home(parent_variable, "/somewhere/someone");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == native("/somewhere/someone") / home_folder);
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", ""); // set but empty counts as not set
    test::ScopedEnv home(parent_variable, "/somewhere/someone");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == native("/somewhere/someone") / home_folder);
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", std::nullopt);
    test::ScopedEnv home(parent_variable, std::nullopt);
    auto dir = mud::home_dir();
    REQUIRE_FALSE(dir.has_value());
    CHECK(dir.error().help.find("MUD_HOME") != std::string::npos);
  }
}

TEST_CASE("a MUD_HOME that a shell should have changed is an error, not a folder of that name") {
  for (const char* value : {"\"/somewhere/mud\"", "~/mud", "~"}) {
    CAPTURE(value);
    test::ScopedEnv mud_home("MUD_HOME", value);
    const auto dir = mud::home_dir();
    REQUIRE_FALSE(dir.has_value());
    CHECK(dir.error().message.find("MUD_HOME is set to `" + std::string(value) + "`, w") == 0);
    CHECK(dir.error().help.find("without quotes") != std::string::npos);
  }
  CHECK_FALSE(mud::internal::unexpanded("%LOCALAPPDATA%\\mud", true).empty());
  CHECK(mud::internal::unexpanded("/home/100%/mud", true).empty());
  CHECK(mud::internal::unexpanded("/home/%a%/mud", false).empty());
  CHECK(mud::internal::unexpanded("C:\\Users\\RUNNER~1\\mud", true).empty());
}

TEST_CASE("a path on a share of the network is told from one of a drive") {
  CHECK(mud::on_share("//server/share/app"));
  CHECK_FALSE(mud::on_share("C:/work/app"));
  CHECK_FALSE(mud::on_share("/home/ada/app"));
  CHECK_FALSE(mud::on_share("//?/C:/work/app"));
}

TEST_CASE("home_dir returns a clean normalised absolute path") {
  const auto check_clean = [](const fs::path& dir, const fs::path& expected) {
    CHECK(dir == expected);
    CHECK(dir.string() == expected.string());
    for (const fs::path& part : dir) {
      CHECK(part != ".");
      CHECK(part != "..");
    }
  };
  const fs::path cwd = fs::current_path();
  {
    test::ScopedEnv mud_home("MUD_HOME", ".");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, cwd);
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", "./myhome");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, cwd / "myhome");
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", "./a/../myhome/");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, cwd / "myhome");
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", "/a/b/../c/./d/");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, native("/a/c/d"));
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", "/");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, native("/"));
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", std::nullopt);
    test::ScopedEnv home(parent_variable, "/somewhere/someone/sub/..");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    check_clean(*dir, native("/somewhere/someone") / home_folder);
  }
}

TEST_CASE("home_dir resolves symbolic links, including when the folder does not exist yet") {
  test::TempDir temp;
  const fs::path real = temp.path / "real" / "nested";
  fs::create_directories(real);
  const fs::path link = temp.path / "link";
  fs::create_directory_symlink(real, link);

  {
    test::ScopedEnv mud_home("MUD_HOME", link.string());
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == real);
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", (link / "not-yet" / "mud-home").string() + "/");
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == real / "not-yet" / "mud-home");
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", (link / ".." / "sibling").string());
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    // Windows reads ".." before it follows the link; POSIX follows the link first.
    CHECK(*dir == (test::on_windows ? temp.path / "sibling" : temp.path / "real" / "sibling"));
  }
  {
    test::ScopedEnv mud_home("MUD_HOME", std::nullopt);
    test::ScopedEnv home(parent_variable, link.string());
    auto dir = mud::home_dir();
    REQUIRE(dir.has_value());
    CHECK(*dir == real / home_folder);
  }
}

TEST_CASE("find_project_root walks up to the nearest folder with a manifest") {
  test::TempDir temp;
  const fs::path outer = temp.path / "outer";
  const fs::path inner = outer / "vendor" / "inner";
  test::put(outer / "mud.toml", "");
  test::put(inner / "mud.toml", "");
  fs::create_directories(outer / "src" / "deep" / "deeper");
  fs::create_directories(inner / "src");
  fs::create_directories(temp.path / "elsewhere" /
                         "mud.toml"); // a folder with that name is no manifest

  CHECK(mud::find_project_root(outer) == outer);
  CHECK(mud::find_project_root(outer / "src" / "deep" / "deeper") == outer);
  CHECK(mud::find_project_root(outer / "vendor") == outer);
  CHECK(mud::find_project_root(inner / "src") == inner);
  CHECK(mud::find_project_root(outer / "not" / "created" / "yet") == outer);
  CHECK(mud::find_project_root(fs::path(outer.string() + "/src/")) == outer);
  CHECK(mud::find_project_root(outer / "src" / "deep" / ".." / ".") == outer);

  // Nothing between this folder and the file system root has a manifest.
  CHECK(mud::find_project_root(temp.path / "elsewhere") == std::nullopt);
  CHECK(mud::find_project_root(temp.path) == std::nullopt);
}

TEST_CASE("find_project_root passes over a manifest of another user above the start") {
  test::TempDir temp;
  const fs::path shared = temp.path / "shared"; // as /tmp: another user's, or root's
  const fs::path mine = shared / "x" / "y";
  fs::create_directories(mine);
  test::put(shared / "mud.toml", "");
  std::map<fs::path, std::string> owners;
  const auto owner = [&](const fs::path& path) -> std::optional<std::string> {
    if (!fs::exists(path)) {
      return std::nullopt;
    }
    const auto it = owners.find(path);
    return it == owners.end() ? "1000" : it->second;
  };
  const auto find = [&](const fs::path& start, const std::string& user, fs::path* refused = nullptr) {
    return mud::internal::find_project_root(start, user, owner, refused);
  };
  CHECK(find(mine, "1000") == shared);

  // The folder is root's and the manifest somebody's.
  owners = {{shared, "0"}, {shared / "mud.toml", "1001"}};
  fs::path refused;
  CHECK(find(mine, "1000", &refused) == std::nullopt);
  CHECK(refused == shared / "mud.toml");
  CHECK(find(mine / "not" / "made", "1000") == std::nullopt);
  // In the folder itself the user chose it.
  CHECK(find(shared, "1000") == shared);
  // The user's own manifest in a folder of root's, and a stranger's in the user's own folder.
  owners = {{shared, "0"}, {shared / "mud.toml", "1000"}};
  CHECK(find(mine, "1000") == std::nullopt);
  owners = {{shared / "mud.toml", "1001"}};
  CHECK(find(mine, "1000") == std::nullopt);
  // Root in a container, on a project of a user of the host.
  owners.clear();
  CHECK(find(mine, "0") == shared);
  owners = {{shared / "mud.toml", "1001"}};
  CHECK(find(mine, "0") == std::nullopt);
}

TEST_CASE("find_project_root goes on past a folder that is not wanted") {
  test::TempDir temp;
  const fs::path outer = temp.path / "outer";
  const fs::path inner = outer / "inner";
  test::put(outer / "mud.toml", "");
  test::put(inner / "mud.toml", "");
  const auto above = [&](const fs::path& folder) { return folder != inner; };
  CHECK(mud::find_project_root(inner, nullptr, above) == outer);
  CHECK(mud::find_project_root(inner, nullptr, [](const fs::path&) { return false; }) ==
        std::nullopt);
  // The first folder is no longer where the project is, so what is above it is checked.
  const auto owner = [&](const fs::path& path) -> std::optional<std::string> {
    return path == outer / "mud.toml" ? "1001" : "1000";
  };
  CHECK(mud::internal::find_project_root(inner, "1000", owner, nullptr, above) == std::nullopt);
}

#ifdef _WIN32
TEST_CASE("what the system and the administrators own on Windows is the user's") {
  const std::string user = mud::win32::current_user();
  CHECK(user.starts_with("S-1-"));
  const fs::path system = *mud::get_env("SystemRoot");
  CHECK(mud::win32::owner_of(system, "me") == "me");
  CHECK(mud::win32::owner_of(system.root_path(), "me") == "me");
  test::TempDir temp;
  test::put(temp.path / "file", "");
  CHECK(mud::win32::owner_of(temp.path / "file", user) == user);
  CHECK(mud::win32::owner_of(temp.path, user) == user);
  CHECK(mud::win32::owner_of(temp.path / "missing", user) == std::nullopt);
  CHECK(mud::win32::owner_of(temp.path / "missing" / "file", user) == std::nullopt);
}
#endif

TEST_CASE("list_files lists regular files recursively, sorted, without hidden ones") {
  test::TempDir temp;
  const fs::path root = temp.path / "project";
  for (const char* file :
       {"src/main.cpp", "src/zeta.cpp", "src/alpha/deep/file.cpp", "src/alpha.cpp",
        "include/game/world.hpp", "b.txt", "a.txt", "Zebra.txt", "name with space.txt", ".hidden",
        ".git/config", ".mud/build/out.o", "src/.secret", "src/.cache/x"}) {
    test::put(root / file, "x");
  }
  fs::create_directories(root / "empty-folder");
  fs::create_symlink(root / "does-not-exist", root / "dangling-link");

  // Sorted by byte value, so upper case comes first and "alpha.cpp" before "alpha/".
  const std::vector<std::string> expected = {"Zebra.txt",
                                             "a.txt",
                                             "b.txt",
                                             "include/game/world.hpp",
                                             "name with space.txt",
                                             "src/alpha.cpp",
                                             "src/alpha/deep/file.cpp",
                                             "src/main.cpp",
                                             "src/zeta.cpp"};
  CHECK(mud::list_files(root) == expected);
  CHECK(mud::list_files(fs::path(root.string() + "/")) == expected);
  CHECK(mud::list_files(root / "src" / "alpha") == std::vector<std::string>{"deep/file.cpp"});
}

TEST_CASE("list_files follows links to folders in the folders it is told to, each folder once") {
  test::TempDir temp;
  const fs::path root = temp.path / "project";
  const auto link = [&](const char* to, const char* name) {
    fs::create_directory_symlink(to, root / name);
  };
  for (const char* file : {"src/v2/x.cpp", "src/.impl/y.cpp", "lib/z.cpp", "tests/t.cpp"}) {
    test::put(root / file, "");
  }
  test::put(temp.path / "other/deep/o.cpp", "");
  link("v2", "src/latest");                // listed under its own name
  link(".impl", "src/impl");               // its own name is hidden
  link("../lib", "src/lib");               // elsewhere in the project
  link("..", "src/up");                    // holds the project
  link("../../other", "src/other");        // outside it
  link("../../other/deep", "src/z-deep");  // already listed below src/other
  link("..", "lib/round");                 // holds the project
  fs::create_directory_symlink("..", temp.path / "other/deep/round"); // leads to src/other again
  link("src", "include");                  // a folder of the root that is a link itself

  CHECK(mud::list_files(root) == std::vector<std::string>{"lib/z.cpp", "src/v2/x.cpp",
                                                          "tests/t.cpp"});
  CHECK(mud::list_files(root, {"src"}) ==
        std::vector<std::string>{"lib/z.cpp", "src/impl/y.cpp", "src/lib/z.cpp",
                                 "src/other/deep/o.cpp", "src/v2/x.cpp", "tests/t.cpp"});
  CHECK(mud::list_files(root, {"include"}) ==
        std::vector<std::string>{"include/impl/y.cpp", "include/lib/z.cpp",
                                 "include/other/deep/o.cpp", "include/v2/x.cpp", "lib/z.cpp",
                                 "src/v2/x.cpp", "tests/t.cpp"});
}

TEST_CASE("list_files gives an empty list for a missing or empty root") {
  test::TempDir temp;
  CHECK(mud::list_files(temp.path / "missing").empty());
  CHECK(mud::list_files(temp.path).empty());
  test::put(temp.path / "file.txt", "x");
  CHECK(mud::list_files(temp.path / "file.txt").empty()); // not a folder
}

TEST_CASE("generic_relative gives a path relative to the base with forward slashes") {
  CHECK(mud::generic_relative("/a/b/c/file.txt", "/a/b") == "c/file.txt");
  CHECK(mud::generic_relative("/a/b/file.txt", "/a/b/") == "file.txt");
  CHECK(mud::generic_relative("/a/b", "/a/b") == ".");
  CHECK(mud::generic_relative("/a/x/file.txt", "/a/b") == "../x/file.txt");
  CHECK(mud::generic_relative("src/main.cpp", "src") == "main.cpp");
  CHECK(mud::generic_relative(fs::path("project") / "src" / "main.cpp", "project") ==
        "src/main.cpp");
}

TEST_CASE("get_env distinguishes unset from empty") {
  {
    test::ScopedEnv variable("MUD_TEST_VARIABLE", "some value");
    CHECK(mud::get_env("MUD_TEST_VARIABLE") == "some value");
  }
  {
    test::ScopedEnv variable("MUD_TEST_VARIABLE", "");
    CHECK(mud::get_env("MUD_TEST_VARIABLE") == "");
  }
  {
    test::ScopedEnv variable("MUD_TEST_VARIABLE", std::nullopt);
    CHECK(mud::get_env("MUD_TEST_VARIABLE") == std::nullopt);
  }
}

TEST_CASE("make_read_only takes write permission from a tree, and copy_tree gives a writable copy") {
  test::TempDir temp;
  const fs::path tree = temp.path / "tree";
  test::put(tree / "a.txt", "a\n");
  test::put(tree / "sub" / "b.txt", "b\n");
  REQUIRE(mud::make_read_only(tree));
  CHECK(mud::is_read_only(tree));
  CHECK(mud::is_read_only(tree / "sub"));
  CHECK(mud::is_read_only(tree / "a.txt"));
  CHECK(mud::is_read_only(tree / "sub" / "b.txt"));
  CHECK_FALSE(mud::is_read_only(temp.path / "missing"));
#ifndef _WIN32
  // A read-only folder refuses a new file (Windows ignores the attribute on folders).
  std::ofstream(tree / "sub" / "new.txt") << "x";
  CHECK_FALSE(fs::exists(tree / "sub" / "new.txt"));
#endif

  const fs::path copy = temp.path / "copy";
  auto copied = mud::copy_tree(tree, copy);
  REQUIRE_MESSAGE(copied, (copied ? std::string() : copied.error().message));
  CHECK(test::get(copy / "a.txt") == "a\n");
  CHECK(test::get(copy / "sub" / "b.txt") == "b\n");
  CHECK_FALSE(mud::is_read_only(copy / "sub"));
  CHECK_FALSE(mud::is_read_only(copy / "sub" / "b.txt"));
  test::put(copy / "sub" / "b.txt", "changed\n");
  test::put(copy / "sub" / "c.txt", "c\n");
  CHECK(test::get(tree / "sub" / "b.txt") == "b\n");
  CHECK_FALSE(fs::exists(tree / "sub" / "c.txt"));
  // The destination must not exist.
  CHECK_FALSE(mud::copy_tree(tree, copy));
}

TEST_CASE("copy_tree keeps the modification times of files and makes the destination's parent folders") {
  test::TempDir temp;
  const fs::path tree = temp.path / "tree";
  test::put(tree / "configure.ac", "ac\n");
  test::put(tree / "sub" / "aclocal.m4", "m4\n");
  // Older than now, and the file made from the other one older than it, as in a release archive.
  const fs::file_time_type old = fs::last_write_time(tree / "configure.ac") - std::chrono::hours(48);
  fs::last_write_time(tree / "configure.ac", old - std::chrono::hours(1));
  fs::last_write_time(tree / "sub" / "aclocal.m4", old);
  REQUIRE(mud::make_read_only(tree));

  const fs::path copy = temp.path / "not" / "there" / "copy";
  auto copied = mud::copy_tree(tree, copy);
  REQUIRE_MESSAGE(copied, (copied ? std::string() : copied.error().message));
  CHECK(fs::last_write_time(copy / "configure.ac") == old - std::chrono::hours(1));
  CHECK(fs::last_write_time(copy / "sub" / "aclocal.m4") == old);
  CHECK_FALSE(mud::is_read_only(copy / "sub" / "aclocal.m4"));
}

#ifdef _WIN32
TEST_CASE("a file that another program has open is waited for, then named") {
  test::TempDir temp;
  const fs::path tree = temp.path / "tree";
  test::put(tree / "a" / "gone.txt", "");
  test::put(tree / "b" / "held.txt", "");
  const auto hold = [&] { // as a scanner or an editor may: nobody can delete it
    return CreateFileW((tree / "b" / "held.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                       OPEN_EXISTING, 0, nullptr);
  };
  HANDLE held = hold();
  REQUIRE(held != INVALID_HANDLE_VALUE);
  auto removed = mud::remove_folder(tree);
  REQUIRE_FALSE(removed.has_value());
  CHECK(removed.error().message.starts_with("cannot remove " + (tree / "b" / "held.txt").string() + ": "));
  CHECK(removed.error().help.starts_with("a program has it open"));
  CHECK_FALSE(fs::exists(tree / "a" / "gone.txt"));

  std::thread closer([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CloseHandle(held);
  });
  removed = mud::remove_folder(tree);
  closer.join();
  CHECK(removed.has_value());
  CHECK_FALSE(fs::exists(tree));
}

TEST_CASE("a file that another program holds is no file to write, and says why") {
  test::TempDir temp;
  const fs::path file = temp.path / "held.txt";
  CHECK(mud::check_not_held(file).has_value()); // not there
  test::put(file, "a\n");
  CHECK(mud::check_not_held(file).has_value());
  HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  REQUIRE(held != INVALID_HANDLE_VALUE);
  for (const auto& refused : {mud::check_not_held(file), mud::write_file(file, "b\n")}) {
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().message.starts_with("cannot write " + file.string() + ": "));
    CHECK(refused.error().help.starts_with("a program has it open"));
  }
  CloseHandle(held);
  CHECK(mud::check_not_held(file).has_value());
}

TEST_CASE("what cannot be written for the length of its path says so") {
  CHECK(mud::long_path_help("C:/short", 247).empty());
  CHECK(mud::long_path_help("C:/" + std::string(300, 'a'), 247).starts_with("the path has 303 characters, but"));
  CHECK(mud::long_path_help("C:/" + std::string(180, 'a'), 160).starts_with("the build folder's path has 183 characters"));
}
#endif

TEST_CASE("remove_tree removes read-only files and folders, and links without following them") {
  test::TempDir temp;
  const fs::path tree = temp.path / "tree";
  test::put(tree / "a.txt", "a\n");
  test::put(tree / "sub" / "deep" / "b.txt", "b\n");
  const fs::path outside = temp.path / "outside";
  test::put(outside / "c.txt", "c\n");
  REQUIRE(mud::make_read_only(outside));
#ifndef _WIN32
  fs::create_directory_symlink(outside, tree / "sub" / "link");
  test::put(tree / "closed" / "d.txt", "d\n");
#endif
  REQUIRE(mud::make_read_only(tree));
#ifndef _WIN32
  // A folder that cannot even be listed.
  fs::permissions(tree / "closed", fs::perms::none);
#endif

  CHECK_FALSE(mud::remove_tree(tree));
  CHECK_FALSE(fs::exists(fs::symlink_status(tree)));
  CHECK(test::get(outside / "c.txt") == "c\n");
  CHECK(mud::is_read_only(outside / "c.txt"));
  CHECK(mud::is_read_only(outside));
  // A missing folder is no error.
  CHECK_FALSE(mud::remove_tree(tree));
  // `outside` is read-only too.
  CHECK_FALSE(mud::remove_tree(outside));
  CHECK_FALSE(fs::exists(outside));
}

TEST_CASE("case_on_disk gives each part of a path the case it has on disk, on Windows") {
  test::TempDir temp;
  test::put(temp.path / "Some" / "Folder" / "a.txt", "a\n");
  // The temporary folder may itself be given in another case.
  const fs::path real = mud::case_on_disk(temp.path) / "Some" / "Folder";
  CHECK(mud::case_on_disk(real).native() == real.native());
  const fs::path missing = real / "not There" / "x";
  CHECK(mud::case_on_disk(missing).native() == missing.native());
#ifdef _WIN32
  const fs::path other = mud::case_on_disk(temp.path) / "sOME" / "fOLDER";
  CHECK(mud::case_on_disk(other).native() == real.native());
  std::wstring lower = real.native();
  if (lower.size() > 1 && lower[1] == L':') {
    lower[0] = static_cast<wchar_t>(lower[0] | 0x20);
    CHECK(mud::case_on_disk(lower).native() == real.native());
  }
  CHECK(mud::case_on_disk("c:\\").native() == L"C:\\");
  CHECK(mud::case_on_disk(real / "?").native() == (real / "?").native());
#else
  CHECK(mud::case_on_disk("/A/b").native() == "/A/b");
#endif
}

TEST_CASE("damaged_file finds the first file of a list that is gone or has another size") {
  test::TempDir temp;
  const fs::path root = temp.path / "tree";
  test::put(root / "a.h", "one");
  test::put(root / "lib" / "b c.a", "archive");
  test::put(root / "empty", "");
  const auto list = mud::file_list(root);
  REQUIRE(list.has_value());
  CHECK(*list == "3\ta.h\n0\tempty\n7\tlib/b c.a\n");
  CHECK(mud::damaged_file(root, *list) == "");
  CHECK(mud::damaged_file(root, "") == ""); // no list says nothing

  test::put(root / "added", "x");
  CHECK(mud::damaged_file(root, *list) == "");
  test::put(root / "lib" / "b c.a", "");
  CHECK(mud::damaged_file(root, *list) == "lib/b c.a");
  fs::remove(root / "a.h");
  CHECK(mud::damaged_file(root, *list) == "a.h");
  fs::remove_all(root);
  CHECK(mud::damaged_file(root, *list) == "a.h");
}

TEST_CASE("whether a path is inside a folder, by what the two say") {
  const auto inside = [](const char* path, const char* folder) {
    const auto found = mud::path_inside(path, folder);
    return found ? found->generic_string() : std::string("no");
  };
  CHECK(inside("/p/a/b", "/p") == "a/b");
  CHECK(inside("/p/a/b", "/p/") == "a/b");
  CHECK(inside("/p/a/", "/p/./a") == ".");
  CHECK(inside("/p/..data/x", "/p") == "..data/x");
  CHECK(inside("/p", "/") == "p");
  CHECK(inside("/pq", "/p") == "no");
  CHECK(inside("/", "/p") == "no");
  CHECK(inside("/p/../q", "/p") == "no");
  CHECK(inside("a/../b", ".") == "b");
  CHECK(inside(".", ".") == ".");
  CHECK(inside("../b", ".") == "no");
  CHECK(inside("..", ".") == "no");
  CHECK(inside("/a", ".") == "no");
  CHECK(inside("a", "/p") == "no");
  CHECK(inside("../../b", "..") == "no");
  CHECK(inside("/p//a/./b", "/p") == "a/b");
  CHECK(inside("/p/.mud/..x/...", "/p") == ".mud/..x/...");
  CHECK(inside("a/b", ".") == "a/b");
  CHECK(inside(".mud/a", ".") == ".mud/a");
  CHECK(inside("../a/b", "../a") == "b");
  CHECK(inside("/", "/") == ".");
  CHECK(inside("", "/p") == "no");
  CHECK(inside("/p", "") == "no");
#ifdef _WIN32
  CHECK(inside("C:\\P\\Sub\\a.h", "c:/p") == "Sub/a.h");
  CHECK(inside("D:/p/a", "C:/p") == "no");
  CHECK(inside("C:/p", "C:\\") == "p");
  CHECK(inside("\\\\server\\share\\a", "//server/share") == "a");
  CHECK(mud::path_inside("C:/p/a/b", "C:/p")->string() == "a\\b");
#else
  CHECK(inside("/P/a", "/p") == "no");
#endif
}

TEST_CASE("disk_help says what to do about a full disk and a per-user folder that is not writable") {
  test::TempDir temp;
  const test::ScopedEnv home("MUD_HOME", (temp.path / "home").string());
  CHECK(mud::disk_help("cannot write /x/y: No space left on device").starts_with("the disk is full"));
  const std::string inside = mud::home_dir()->string();
  CHECK(mud::disk_help("cannot create folder " + inside + "/projects: Permission denied")
            .find("MUD_HOME") != std::string::npos);
  CHECK(mud::disk_help("cannot open lock file " + inside + "/locks/x: Read-only file system") != "");
  CHECK(mud::disk_help("cannot create folder " + inside + "/projects: Not a directory") != "");
  CHECK(mud::disk_help("cannot remove " + inside + "/x: access is denied") != ""); // Windows
  CHECK(mud::disk_help("cannot write /elsewhere/x: Permission denied") == "");
  CHECK(mud::disk_help("configuring failed, see " + inside + "/build/x.log") == "");
  CHECK(mud::disk_help("cannot read " + inside + "/x: it is a folder") == "");
  // A part of the project's own folder that belongs to root, after a mud that ran with sudo.
  CHECK(mud::disk_help("cannot write /p/.mud/build/release/.mud-hook/state.cmake: Permission denied")
            .find("writable for you") != std::string::npos);
  CHECK(mud::disk_help("cannot run /p/.mud/build/dev/bin/app: Permission denied") == "");
}

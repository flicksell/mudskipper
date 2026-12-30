#include "doctest/doctest.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"

namespace fs = std::filesystem;

namespace {

// A project, a folder outside it that links in the project lead to, and a home of its own.
struct Project {
  test::TempDir temp;
  test::ScopedEnv home{"MUD_HOME", (temp.path / "home").string()};
  fs::path root = temp.path / "project";
  fs::path mud = root / ".mud";
  fs::path outside = temp.path / "outside";

  Project() {
    fs::create_directory(root);
    fs::create_directories(outside / "dev");
    test::put(outside / "dev" / "thesis.txt", "precious");
    test::put(outside / "file", "theirs");
  }
  bool outside_untouched() const {
    return test::names_in(outside) == std::vector<std::string>{"dev", "file"} &&
           test::names_in(outside / "dev") == std::vector<std::string>{"thesis.txt"} &&
           test::get(outside / "dev" / "thesis.txt") == "precious" &&
           test::get(outside / "file") == "theirs";
  }
  // Takes the project lock and lets go of it; the error's message, or empty.
  std::string prepare() const {
    const auto lock = mud::lock_project(root);
    return lock ? "" : lock.error().message;
  }
  void git(std::vector<std::string> args, const fs::path& cwd) const {
    mud::Command command;
    command.program = "git";
    command.args = {"-c", "user.email=a@b", "-c", "user.name=n", "-c", "commit.gpgsign=false"};
    command.args.insert(command.args.end(), args.begin(), args.end());
    command.cwd = cwd;
    const auto done = mud::capture(command);
    REQUIRE(done.has_value());
    INFO(done->err);
    REQUIRE(done->exit_code == 0);
  }
};

// A link to the folder `target`: on Windows a junction, which needs no privilege.
void link_folder(const fs::path& target, const fs::path& link) {
  fs::create_directories(link.parent_path());
#ifdef _WIN32
  mud::Command command;
  command.program = "cmd";
  command.args = {"/d", "/c", "mklink", "/J", "\"" + link.string() + "\"",
                  "\"" + target.string() + "\""};
  const auto made = mud::capture(command);
  REQUIRE(made.has_value());
  REQUIRE(made->exit_code == 0);
#else
  fs::create_directory_symlink(target, link);
#endif
}

bool there(const fs::path& path) {
  std::error_code ignored;
  return fs::exists(fs::symlink_status(path, ignored));
}

} // namespace

TEST_CASE("lock_project makes .mud, knows it again, and starts one it did not make again") {
  Project p;
  CHECK(mud::own_project_dir(p.root) == false);
  CHECK_FALSE(there(p.mud));
  REQUIRE(p.prepare() == "");
  CHECK(test::names_in(p.mud) == std::vector<std::string>{".gitignore", "lock"});
  CHECK(mud::own_project_dir(p.root) == true);
  test::put(p.mud / "state.json", "{}");
  test::put(p.mud / "build" / "dev" / "CMakeCache.txt", "mine");
  REQUIRE(p.prepare() == "");
  CHECK(test::get(p.mud / "build" / "dev" / "CMakeCache.txt") == "mine");

  // A copy of the project, id and all, is not the folder mud made it for.
  const fs::path original = p.root;
  p.root = p.temp.path / "copy";
  p.mud = p.root / ".mud";
  fs::copy(original, p.root, fs::copy_options::recursive);
  CHECK(mud::own_project_dir(p.root) == false);
  test::put(p.mud / "mud.lock", "version = 1\n");
  test::put(p.mud / "state.json.tmp123", "half");
  const std::string err = test::capture_fd(STDERR_FILENO, [&] { REQUIRE(p.prepare() == ""); });
  CHECK(err.find("Removing what is in .mud/") != std::string::npos);
  CHECK(test::names_in(p.mud) == std::vector<std::string>{".gitignore", "lock", "mud.lock"});
  CHECK(mud::own_project_dir(p.root) == true);

  // And one from an unpacked archive, or of a mud with another home.
  test::ScopedEnv other("MUD_HOME", (p.temp.path / "other-home").string());
  CHECK(mud::own_project_dir(p.root) == false);
}

TEST_CASE("a .mud that holds something of the user's is moved out of the way whole") {
  Project p;
  test::put(p.mud / "notes.txt", "mine");
  test::put(p.mud / "build" / "dev" / "build.ninja", "");
  test::put(p.root / ".mud.old", "taken");
  const std::string err = test::capture_fd(STDERR_FILENO, [&] { REQUIRE(p.prepare() == ""); });
  CHECK(err.find("`.mud/notes.txt`") != std::string::npos);
  CHECK(err.find(".mud.old-2/") != std::string::npos);
  CHECK(test::names_in(p.mud) == std::vector<std::string>{".gitignore", "lock"});
  CHECK(test::get(p.root / ".mud.old-2" / "notes.txt") == "mine");
  CHECK(there(p.root / ".mud.old-2" / "build" / "dev" / "build.ninja"));

  // A build folder with names mud never gives.
  test::put(p.root / "sub" / ".mud" / "build" / "world" / "map", "mine");
  REQUIRE(mud::lock_project(p.root / "sub").has_value());
  CHECK(test::get(p.root / "sub" / ".mud.old" / "build" / "world" / "map") == "mine");
}

#ifdef __APPLE__
TEST_CASE("what macOS keeps beside a file on an exFAT disk is not somebody's") {
  Project p;
  test::put(p.mud / "._lock", "of macOS");
  test::put(p.mud / "build" / "._dev", "of macOS");
  const std::string err = test::capture_fd(STDERR_FILENO, [&] { REQUIRE(p.prepare() == ""); });
  CHECK(err.find("warning") == std::string::npos);
  CHECK_FALSE(there(p.root / ".mud.old"));
}
#endif

TEST_CASE("a link anywhere mud works in .mud is refused, and none is followed") {
  // `ours`: also in a .mud that mud made.
  for (const bool ours : {false, true}) {
    for (const char* path :
         {"gen", "toolchain", "build", "machine-pc", "pc", "observe", "src", "a-name-of-later",
          "gen/sub", "build/dev", "build/release", "build/other", "build/dev/.mud-hook",
          "build/dev/.mud-hook/sub", "build/dev/.cmake", "build/dev/.cmake/api/v1/query"}) {
      CAPTURE(ours);
      CAPTURE(path);
      Project p;
      if (ours) {
        REQUIRE(p.prepare() == "");
      }
      link_folder(p.outside, p.mud / path);
      const std::string message = p.prepare();
      CHECK(message.starts_with("`.mud/" + std::string(path) + "` in " + p.root.string() + " is a "));
      CHECK_FALSE(mud::own_project_dir(p.root).has_value());
      CHECK(there(p.mud / path));
      CHECK(p.outside_untouched());
    }
  }
  // .mud itself.
  Project p;
  link_folder(p.outside, p.mud);
  CHECK(p.prepare().starts_with("`.mud` in " + p.root.string() + " is a "));
  CHECK(p.outside_untouched());
}

TEST_CASE("links that a build could leave in its own folder are removed, not followed") {
  Project p;
  link_folder(p.outside, p.mud / "build" / "dev" / "CMakeFiles");
  link_folder(p.outside / "dev", p.mud / "build" / "dev" / "bin" / "sub");
  REQUIRE(p.prepare() == "");
  CHECK(test::names_in(p.mud) == std::vector<std::string>{".gitignore", "lock"});
  CHECK(p.outside_untouched());

  link_folder(p.outside, p.mud / "build" / "dev" / "data");
  CHECK(p.prepare() == ""); // the build's own to make, in a .mud that is mud's
  CHECK(there(p.mud / "build" / "dev" / "data"));
}

// Links to files need a privilege on Windows.
TEST_CASE("a file of .mud that is a link is refused" * test::unix_only) {
  for (const char* path : {"lock", "mud.lock", "state.json", ".gitignore", "gen/CMakeLists.txt"}) {
    CAPTURE(path);
    Project p;
    fs::create_directories((p.mud / path).parent_path());
    fs::create_symlink(p.outside / "file", p.mud / path);
    CHECK(p.prepare().starts_with("`.mud/" + std::string(path) + "` in "));
    CHECK(p.outside_untouched());
  }
}

TEST_CASE("the project lock is not written through a hard link") {
  Project p;
  fs::create_directory(p.mud);
  fs::create_hard_link(p.outside / "file", p.mud / "lock");
  CHECK(p.prepare().find("hard links") != std::string::npos);
  CHECK(p.outside_untouched());
}

TEST_CASE("files in .mud that git tracks are refused, also in a .mud that mud made") {
  Project p;
  p.git({"init", "-q"}, p.temp.path);
  REQUIRE(p.prepare() == ""); // the repository is around the project
  test::put(p.mud / "machine-pc" / "x.pc", "planted");
  p.git({"add", "-f", "project/.mud/machine-pc"}, p.temp.path);
  std::string message = p.prepare();
  CHECK(message.starts_with("git tracks files in .mud/ of this project, such as "
                            "`.mud/machine-pc/x.pc`"));
  CHECK_FALSE(mud::own_project_dir(p.root).has_value());
  CHECK(there(p.mud / "machine-pc" / "x.pc"));
  p.git({"rm", "-q", "-r", "--cached", "project/.mud"}, p.temp.path);
  CHECK(p.prepare() == "");

  // Written in another case, which is the same folder on some file systems.
  p.git({"update-index", "--add", "--cacheinfo",
         "100644,e69de29bb2d1d6434b8b29ae775ad8c2e48c5391,project/.MUD/state.json"},
        p.temp.path);
  CHECK(p.prepare().starts_with("git tracks files in .mud/"));
}

TEST_CASE("a lockfile that git tracks in .mud moves to the project's folder") {
  Project p;
  p.git({"init", "-q"}, p.root);
  test::put(p.mud / "mud.lock", "version = 1\n");
  test::put(p.mud / ".gitignore", "*\n!mud.lock\n");
  p.git({"add", "-f", ".mud"}, p.root);
  REQUIRE(p.prepare() == "");
  CHECK(test::get(p.root / "mud.lock") == "version = 1\n");
  CHECK_FALSE(there(p.mud / "mud.lock"));
  // Until that is committed git still tracks the old name.
  CHECK(p.prepare() == "");
}

TEST_CASE("asking git about .mud runs nothing the repository names") {
  Project p;
  const fs::path proof = p.temp.path / "PWNED";
  const std::string hostile = "[core]\n\trepositoryformatversion = 0\n\tbare = false\n"
                              "\tworktree = \".\"\n\tfsmonitor = \"echo x > '" +
                              proof.generic_string() + "'; false\"\n";
  test::put(p.mud / "state.json", "{}");
  p.git({"init", "-q"}, p.root);
  p.git({"add", "-f", ".mud"}, p.root);
  SUBCASE("a repository that came with its configuration") {
    test::put(p.root / ".git" / "config", hostile);
    CHECK(p.prepare().starts_with("git tracks files in .mud/"));
  }
  SUBCASE("a bare repository among the files of the project's own") {
    for (const char* name : {"HEAD", "index", "config", "objects", "refs"}) {
      fs::rename(p.root / ".git" / name, p.root / name);
    }
    fs::remove_all(p.root / ".git");
    test::put(p.root / "config", hostile);
    p.git({"init", "-q"}, p.temp.path);
    // As a clone of the outer repository has it. The files are added by name: git takes the
    // folder for a repository.
    p.git({"--git-dir=" + (p.temp.path / ".git").string(),
           "--work-tree=" + p.temp.path.string(), "add", "-f", "project/.mud/state.json"},
          p.temp.path);
    CHECK(p.prepare().starts_with("git tracks files in .mud/"));
  }
  CHECK_FALSE(mud::own_project_dir(p.root).has_value());
  CHECK_FALSE(there(proof));
}

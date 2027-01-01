// [workspace]: the table, finding the members, and their manifests taken together. Rules:
// docs/contracts/workspace.md.
#include "manifest/workspace.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "helpers.hpp"
#include "util/fs.hpp"

namespace fs = std::filesystem;
using manifest_test::has;
using manifest_test::package;
using manifest_test::parse_error;
using manifest_test::parse_ok;

namespace {

using Strings = std::vector<std::string>;

std::string pkg(const std::string& name, const std::string& rest = "") {
  return "[package]\nname = \"" + name + "\"\nversion = \"1.0.0\"\n" + rest;
}

struct Tree {
  test::TempDir temp;
  fs::path root = fs::weakly_canonical(temp.path) / "ws";

  explicit Tree(const std::string& root_manifest) { write("mud.toml", root_manifest); }
  Tree& write(const std::string& path, const std::string& text) {
    REQUIRE(mud::write_file(root / path, text).has_value());
    return *this;
  }
  Tree& member(const std::string& dir, const std::string& rest = "") {
    return write(dir + "/mud.toml", pkg(fs::path(dir).filename().string(), rest));
  }
  mud::Workspace load() const {
    auto loaded = mud::load_workspace(root);
    REQUIRE_MESSAGE(loaded.has_value(), (loaded ? std::string() : loaded.error().message));
    return *loaded;
  }
  mud::Error error() const {
    auto loaded = mud::load_workspace(root);
    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error().exit_code == mud::exit_usage);
    CHECK(loaded.error().message.find('\n') == std::string::npos);
    return loaded.error();
  }
};

Strings dirs(const mud::Workspace& workspace) {
  Strings out;
  for (const mud::Member& member : workspace.members) out.push_back(member.dir);
  return out;
}

Strings names(const std::vector<mud::Dependency>& deps) {
  Strings out;
  for (const mud::Dependency& dep : deps) out.push_back(dep.name);
  return out;
}

const std::string both = "[workspace]\nmembers = [\"a\", \"b\"]\n";

} // namespace

TEST_CASE("workspace: the table beside a package and without one") {
  const mud::Manifest beside =
      parse_ok(package + "[workspace]\nmembers = [\"./a/\", \"b/*\"]\nexclude = [\"b/old\"]\n");
  REQUIRE(beside.workspace);
  CHECK(beside.workspace->members == Strings{"a", "b/*"});
  CHECK(beside.workspace->exclude == Strings{"b/old"});
  CHECK(beside.name == "game");

  const mud::Manifest alone = parse_ok(both + "[overrides]\nzlib = \"1.3\"\n");
  CHECK(alone.name.empty());
  CHECK(names(alone.overrides) == Strings{"zlib"});

  CHECK_FALSE(parse_ok(package).workspace);
  CHECK(parse_error("[build]\n").message == "mud.toml: missing required table [package]");
}

TEST_CASE("workspace: what the table may not say") {
  CHECK(parse_error("[workspace]\n").message ==
        "mud.toml:1: missing required key `workspace.members`");
  CHECK(has(parse_error("[workspace]\nmembers = \"a\"\n").message, "must be an array of strings"));
  CHECK(has(parse_error("[workspace]\nmembers = [\"../a\"]\n").message,
            "must stay inside the project"));
  CHECK(has(parse_error("[workspace]\nmembers = [\"a\\\\b\"]\n").message,
            "must use `/` as the separator"));
  CHECK(has(parse_error("[workspace]\nmembers = [\"/a\"]\n").message, "must be relative"));
  CHECK(has(parse_error("[workspace]\nmembers = [\"\"]\n").message, "must not be empty"));
  CHECK(has(parse_error("[workspace]\nmembers = [\".\"]\n").message, "the workspace's own folder"));
  CHECK(has(parse_error("[workspace]\nmembers = [\"**/a\"]\n").message, "cannot use `**`"));
  CHECK(parse_error("[workspace]\nmembers = []\ndependencies = {}\n").message ==
        "mud.toml:3: unknown key `dependencies` in [workspace]");
  CHECK(parse_error("[workspace]\nmembers = []\n[dependencies]\nfmt = \"12\"\n").message ==
        "mud.toml:3: [dependencies] needs [package], which this workspace root lacks");
}

TEST_CASE("workspace: patterns name the folders with a mud.toml, less the excluded ones") {
  Tree tree("[workspace]\nmembers = [\"greet\", \"apps/*\", \"libs/x-*\"]\n"
            "exclude = [\"apps/old\"]\n");
  tree.member("greet").member("apps/one").member("apps/two").member("apps/.hidden");
  tree.member("apps/old").member("apps/deep/inner").write("apps/notes/readme.txt", "");
  tree.member("libs/x-log").member("libs/other");
  const mud::Workspace workspace = tree.load();
  CHECK(dirs(workspace) == Strings{"greet", "apps/one", "apps/two", "libs/x-log"});
  CHECK(workspace.manifest.name == "workspace");
  CHECK(workspace.at("apps/two") == workspace.find("two"));
  CHECK(workspace.find("old") == nullptr);
  CHECK(workspace.member("old").error().help == "its members: greet, one, two, x-log");
  CHECK(workspace.member("gret").error().help ==
        "did you mean `greet`? If not, its members: greet, one, two, x-log");
}

TEST_CASE("workspace: a pattern with no member is an error, as is a workspace with none") {
  Tree tree(both);
  tree.member("a");
  CHECK(has(tree.error().message,
            "/ws/mud.toml: `workspace.members` names `b`, which is not a folder with a mud.toml"));
  tree.write("mud.toml", "[workspace]\nmembers = [\"a\", \"x/*\"]\n");
  CHECK(has(tree.error().message, "`x/*`, which matches no folder with a mud.toml"));
  tree.write("mud.toml", "[workspace]\nmembers = []\n");
  CHECK(has(tree.error().message, "has no members"));
  tree.write("mud.toml", pkg("top", "[workspace]\nmembers = []\n"));
  CHECK(dirs(tree.load()) == Strings{"."});
}

TEST_CASE("workspace: a member is a folder and no link to one") {
  Tree tree("[workspace]\nmembers = [\"a\", \"links/*\"]\n");
  tree.member("a").member("links/real");
  fs::create_directory_symlink(tree.root / "a", tree.root / "links" / "a");
  CHECK(dirs(tree.load()) == Strings{"a", "links/real"});
  tree.write("mud.toml", "[workspace]\nmembers = [\"links/a\"]\n");
  CHECK(has(tree.error().message, "`links/a`, which is, or is below, a symbolic link"));
}

TEST_CASE("workspace: what a member may not have") {
  Tree tree(both);
  tree.member("a").member("b", "[workspace]\nmembers = []\n");
  CHECK(has(tree.error().message, "b/mud.toml: a member of a workspace cannot have a [workspace]"));
  tree.member("b", "[overrides]\nzlib = \"1\"\n");
  CHECK(has(tree.error().message, "b/mud.toml: a member of a workspace cannot have [overrides]"));
  CHECK(has(tree.error().help, "root's mud.toml"));
  tree.member("b", "[cmake]\nroot = \"CMakeLists.txt\"\n");
  CHECK(has(tree.error().message, "b/mud.toml: a project with its own CMakeLists.txt"));
  tree.write("b/mud.toml", pkg("a"));
  CHECK(tree.error().message.starts_with("two members are named `a`: "));
  CHECK(tree.error().message.ends_with("/ws/b/mud.toml"));
  tree.member("b", "[package.x]\n");
  CHECK(has(tree.error().message, "b/mud.toml:4: "));
}

TEST_CASE("workspace: a path that lands on a member means the member") {
  Tree tree(both);
  tree.member("a", "[dependencies]\nb = { path = \"../b\" }\nnear = { path = \"../../near\" }\n"
                   "[dev-dependencies]\nfmt = \"12\"\n")
      .member("b", "[dependencies]\nnear = { path = \"../../near/\" }\nfmt = \"11\"\n");
  const mud::Workspace workspace = tree.load();
  const mud::Member& a = *workspace.find("a");
  CHECK(a.uses == Strings{"b"});
  CHECK(names(a.manifest.dependencies) == Strings{"near"});
  // One graph: each package once, its folder relative to the root, for all when one needs it so.
  CHECK(names(workspace.manifest.dependencies) == Strings{"fmt", "near"});
  CHECK(workspace.manifest.dev_dependencies.empty());
  CHECK(workspace.manifest.dependencies[0].version == "12");
  CHECK(std::get<mud::PathSource>(*workspace.manifest.dependencies[1].source).path == "../near");
  CHECK(workspace.dependencies_first() == std::vector<std::size_t>{1, 0});
}

TEST_CASE("workspace: entries that mean a member in a wrong way") {
  Tree tree(both);
  tree.member("b");
  tree.member("a", "[dependencies]\nb = \"1.0\"\n");
  CHECK(has(tree.error().message, "`b` is the name of a member"));
  CHECK(has(tree.error().help, "b = { path = \"../b\" }"));
  tree.member("a", "[dependencies]\nc = { path = \"../b\" }\n");
  CHECK(has(tree.error().message, "`c` is the mud package `b`"));
  tree.member("a", "[dependencies]\nb = { path = \"../b\", cpp = 17 }\n");
  CHECK(has(tree.error().message, "has settings"));
  tree.member("a", "[dependencies]\na = { path = \".\" }\n");
  CHECK(has(tree.error().message, "depends on itself"));
  tree.member("a", "[dependencies]\nb = { path = \"../b\" }\n");
  tree.member("b", "[dependencies]\na = { path = \"../a\" }\n");
  CHECK(tree.error().message == "members of the workspace depend on each other: a -> b -> a");
  // Tests may use what uses the library they test.
  tree.member("b", "[dev-dependencies]\na = { path = \"../a\" }\n");
  CHECK(tree.load().find("b")->dev_uses == Strings{"a"});
}

TEST_CASE("workspace: members agree on a package, or the root's overrides settle it") {
  Tree tree(both);
  tree.member("a", "[dependencies]\nfmt = \"12\"\n");
  tree.member("b", "[dependencies]\nfmt = { version = \"12\", options = { X = true } }\n");
  CHECK(tree.error().message == "`a` and `b` ask for `fmt` in different ways");
  tree.write("mud.toml", both + "[overrides]\nfmt = { path = \"../fmt\" }\nzlib = \"1.3\"\n");
  const mud::Workspace workspace = tree.load();
  REQUIRE(names(workspace.manifest.dependencies) == Strings{"fmt"});
  CHECK(workspace.manifest.dependencies[0].source.has_value());
  // Settled, so no longer an override that waits for a use.
  CHECK(names(workspace.manifest.overrides) == Strings{"zlib"});
}

TEST_CASE("workspace: settings of the one configure") {
  Tree tree(both);
  tree.member("a", "cpp = 23\nc = 99\n[cmake]\noptions = { X = 1, Y = true }\n");
  tree.member("b", "cpp = 17\nc = 11\n[cmake]\noptions = { X = 1 }\n");
  const mud::Workspace workspace = tree.load();
  CHECK(workspace.manifest.cpp == 23);
  CHECK(workspace.manifest.c == 11);
  CHECK(workspace.manifest.cmake_options.size() == 2);
  CHECK_FALSE(workspace.manifest.debug_dependencies);
  // One member that asks for the libraries' debug information is enough.
  tree.member("b", "[build]\ndebug-dependencies = true\n");
  CHECK(tree.load().manifest.debug_dependencies);
  tree.member("b", "[cmake]\noptions = { X = 2 }\n");
  CHECK(has(tree.error().message, "`X` different values"));
  tree.member("b", "[build]\nmsvc-runtime = \"static\"\n");
  CHECK(has(tree.error().message, "`msvc-runtime`"));
}

TEST_CASE("workspace: found from a member, and not from what is no member") {
  Tree tree("[workspace]\nmembers = [\"a\", \"nest/*\"]\nexclude = [\"nest/out\"]\n");
  tree.member("a").member("nest/in").member("nest/out").member("stray").member("a/below");
  tree.write("nest/mud.toml", pkg("nest"));
  const auto root_of = [&](const std::string& dir) {
    auto found = mud::workspace_root(tree.root / dir);
    REQUIRE(found.has_value());
    return *found;
  };
  CHECK(root_of("a") == tree.root);
  CHECK(root_of("nest/in") == tree.root); // past nest/mud.toml, which has no [workspace]
  CHECK_FALSE(root_of("nest/out"));
  CHECK_FALSE(root_of("stray"));
  CHECK_FALSE(root_of("a/below"));
  auto itself = mud::workspace_root(tree.root);
  REQUIRE(itself.has_value());
  CHECK(*itself == tree.root);

  // A file above that is no manifest of a workspace changes nothing for a project below it.
  tree.write("mud.toml", "not TOML\n");
  CHECK_FALSE(root_of("a"));
  tree.write("mud.toml", "[workspace]\nmembers = 1\n");
  CHECK_FALSE(mud::workspace_root(tree.root / "a").has_value());
}

TEST_CASE("workspace: a manifest is checked as it is about to be written") {
  Tree tree(both);
  tree.member("a").member("b");
  const mud::EditedManifest edited{"a", pkg("a", "[dependencies]\nb = { path = \"../b\" }\n")};
  auto loaded = mud::load_workspace(tree.root, edited);
  REQUIRE(loaded.has_value());
  CHECK(loaded->find("a")->uses == Strings{"b"});
  CHECK(tree.load().find("a")->uses.empty());
}

TEST_CASE("workspace: a member's own lockfile is noticed") {
  Tree tree(both);
  tree.member("a").member("b").write("b/mud.lock", "").write("mud.lock", "");
  const Strings ignored = tree.load().ignored_lockfiles;
  REQUIRE(ignored.size() == 1);
  CHECK(ignored[0].ends_with("/ws/b/mud.lock"));
}

TEST_CASE("workspace: libraries that mud does not build") {
  const std::string ssl = "[dependencies]\nopenssl = { from-machine = true }\n";
  Tree tree(both);
  tree.member("a", ssl + "sdk = { path = \"sdk\", libs = [\"x.a\"] }\n")
      .member("b", "[dev-dependencies]\nopenssl = { from-machine = true }\n"
                   "[cmake]\nfrom-machine = [\"Foo\"]\nenvironment = [\"WORD\"]\n");
  const mud::Workspace workspace = tree.load();
  REQUIRE(workspace.manifest.unbuilt.size() == 2);
  CHECK(workspace.manifest.unbuilt[0].name == "openssl");
  CHECK_FALSE(workspace.manifest.unbuilt[0].dev); // one member links it into its programs
  CHECK(workspace.manifest.unbuilt[1].path == "a/sdk");
  CHECK(workspace.manifest.from_machine == Strings{"Foo"});
  CHECK(workspace.manifest.environment == Strings{"WORD"});

  tree.member("b", "[dependencies]\nopenssl = { from-machine = true, find = [\"OpenSSL\"] }\n");
  CHECK(has(tree.error().message, "ask for `openssl` in different ways"));
  tree.member("b", "[dependencies]\nopenssl = \"3\"\n");
  CHECK(has(tree.error().message, "`a` and `b` ask for `openssl` in different ways"));
  tree.member("b", "[dependencies]\na = { from-machine = true, find = [\"A\"] }\n");
  CHECK(has(tree.error().message, "`a` is the name of a member"));
  tree.write("mud.toml", both + "[overrides]\nopenssl = \"3\"\n").member("b");
  CHECK(has(tree.error().message, "`openssl` is not built by mud here"));
}

TEST_CASE("workspace: each member has a dependency in its own profiles") {
  Tree tree(both);
  tree.member("a", "[dependencies]\nfmt = { version = \"12\", profiles = [\"dev\"] }\n"
                   "tracy = { version = \"1\", profiles = [\"dev\"] }\n"
                   "b = { path = \"../b\", profiles = [\"dev\"] }\n");
  tree.member("b", "[lib]\n[dev-dependencies]\nfmt = \"13\"\n");
  auto release = mud::load_workspace(tree.root, {}, "release");
  REQUIRE(release);
  CHECK(release->manifest.by_profile);
  // `b` has fmt in every profile, for its tests; the higher version counts in each.
  CHECK(release->manifest.dependencies.empty());
  REQUIRE(names(release->manifest.dev_dependencies) == Strings{"fmt"});
  CHECK(release->manifest.dev_dependencies[0].version == "13");
  CHECK(names(release->manifest.left_out) == Strings{"tracy"});
  const mud::Member& a = *release->find("a");
  CHECK(a.manifest.dependencies.empty());
  CHECK(a.uses.empty());
  CHECK(names(a.manifest.left_out) == Strings{"b", "fmt", "tracy"});

  auto dev = mud::load_workspace(tree.root, {}, "dev");
  REQUIRE(dev);
  CHECK(names(dev->manifest.dependencies) == Strings{"fmt", "tracy"});
  CHECK(dev->manifest.left_out.empty());
  CHECK(dev->find("a")->uses == Strings{"b"});

  // Without a profile, what mud.toml says of all: fmt is in every one by `b`.
  const mud::Workspace all = tree.load();
  CHECK(all.manifest.dependencies[0].only.empty());
  CHECK(all.manifest.dependencies[1].only.profiles == Strings{"dev"});
  CHECK(all.find("a")->use_limits.at("b").profiles == Strings{"dev"});
}

TEST_CASE("workspace: options of one member, and flags that reach every member") {
  Tree tree(both);
  tree.member("a", "[cmake]\noptions = { CMAKE_UNITY_BUILD = true, CMAKE_CXX_VISIBILITY_PRESET = \"hidden\", "
                   "CMAKE_CXX_FLAGS = \"-g0\", SHADOWS = true }\n");
  tree.member("b", "[cmake]\noptions = { CMAKE_UNITY_BUILD = false }\n"); // no quarrel: each its own
  const mud::Workspace one = tree.load();
  CHECK(one.manifest.cmake_options.size() == 2);
  CHECK(one.manifest.cmake_options.contains("SHADOWS"));
  CHECK(one.manifest.cmake_options.contains("CMAKE_CXX_FLAGS"));
  CHECK(one.find("a")->manifest.cmake_options.size() == 4);
  CHECK(one.spreading_flags == std::map<std::string, std::string>{{"CMAKE_CXX_FLAGS", "a"}});
  // Meant for all: every member says so, or the root does.
  tree.member("b", "[cmake]\noptions = { CMAKE_CXX_FLAGS = \"-g0\" }\n");
  CHECK(tree.load().spreading_flags.empty());
  tree.member("b").write("mud.toml", pkg("top", "[cmake]\noptions = { CMAKE_CXX_FLAGS = \"-g0\" }\n") + both);
  CHECK(tree.load().spreading_flags.empty());
}

TEST_CASE("workspace: what to do about a folder that is no member, or is gone") {
  Tree tree("[workspace]\nmembers = [\"libs/*\", \"third/*\"]\n");
  tree.member("libs/core").write("third/noise/CMakeLists.txt", "project(noise C)\n");
  CHECK(has(tree.error().help, "`third/noise` has a CMakeLists.txt, and a CMake project cannot be a member"));
  CHECK(has(tree.error().help, "mud add noise --path third/noise -p <member>"));
  tree.write("mud.toml", "[workspace]\nmembers = [\"libs/*\", \"tools\"]\n");
  CHECK(has(tree.error().help, "`mud new <name>` makes"));

  // A package that `members` does not list, and one that it leaves out.
  tree.write("mud.toml", "[workspace]\nmembers = [\"libs/*\"]\nexclude = [\"old\"]\n").member("editor").member("old");
  const auto editor = tree.load().member("editor");
  REQUIRE_FALSE(editor.has_value());
  CHECK(has(editor.error().help, "add \"editor\" to `members`"));
  CHECK(has(editor.error().help, "ts members: core"));
  const auto old = tree.load().member("old");
  REQUIRE_FALSE(old.has_value());
  CHECK_FALSE(has(old.error().help, "add \"old\""));

  // `core` was called `base`, and its folder too.
  tree.write("libs/app/mud.toml", pkg("app", "[dependencies]\nbase = { path = \"../base\" }\n"));
  CHECK(has(tree.error().message, "`base` is to be in libs/base, a folder that does not exist"));
  CHECK(has(tree.error().help, "core = { path = \"../core\" }"));
  // Not in the way of a build that leaves it out.
  tree.write("libs/app/mud.toml",
             pkg("app", "[dependencies]\nbase = { path = \"../base\", profiles = [\"release\"] }\n"));
  CHECK(mud::load_workspace(tree.root, {}, "dev").has_value());
}

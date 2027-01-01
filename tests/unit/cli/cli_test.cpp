// The command line: parsing, help, exit codes, and `new` and `init`. Commands that build are
// the business of the end-to-end tests.
#include "doctest/doctest.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "cli/cli.hpp"
#include "manifest/manifest.hpp"
#include "store/store.hpp"
#include "util/log.hpp"
#include "util/project_dir.hpp"

namespace fs = std::filesystem;

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

struct Outcome {
  int code = 0;
  std::string out;
  std::string err;
};

// Runs `mud <args>` in `folder`. The working directory and the verbosity belong to the whole
// process, so both are put back afterwards.
Outcome mud_in(const fs::path& folder, std::vector<std::string> args) {
  const fs::path before = fs::current_path();
  fs::current_path(folder);
  args.insert(args.begin(), "mud");
  std::vector<char*> argv;
  for (std::string& arg : args) {
    argv.push_back(arg.data());
  }
  argv.push_back(nullptr);

  Outcome outcome;
  outcome.err = test::capture_fd(STDERR_FILENO, [&] {
    outcome.out = test::capture_fd(STDOUT_FILENO, [&] {
      outcome.code = mud::run_cli(static_cast<int>(args.size()), argv.data());
    });
  });
  mud::set_verbosity(mud::Verbosity::normal);
  fs::current_path(before);
  return outcome;
}

// A usage error: exit code 2, nothing on stdout, and the error format of cli.md on stderr.
// Returns stderr.
std::string usage_error(const fs::path& folder, std::vector<std::string> args) {
  std::string line;
  for (const std::string& arg : args) {
    line += arg + ' ';
  }
  CAPTURE(line);
  const Outcome outcome = mud_in(folder, std::move(args));
  CHECK(outcome.code == 2);
  CHECK(outcome.out == "");
  REQUIRE(outcome.err.starts_with("error: "));
  const std::string message = outcome.err.substr(7, outcome.err.find('\n') - 7);
  CHECK_FALSE(message.empty());
  // A message may start with a path, which on Windows starts with a drive letter.
  CHECK_FALSE((message[0] >= 'A' && message[0] <= 'Z' && message.substr(1, 1) != ":"));
  CHECK(message.back() != '.');
  // Nothing follows the message but an optional help line.
  const std::string rest = outcome.err.substr(outcome.err.find('\n') + 1);
  if (!rest.empty()) {
    CHECK(rest.starts_with("  help: "));
    CHECK(rest.find('\n') == rest.size() - 1);
  }
  return outcome.err;
}

// A folder that is a project: `clean` is the one project command that needs no tools.
fs::path project_in(const fs::path& folder) {
  test::put(folder / "mud.toml", "[package]\nname = \"demo\"\nversion = \"0.1.0\"\n");
  test::put(folder / "src/main.cpp", "int main() {}\n");
  return folder;
}

} // namespace

TEST_CASE("cli: usage goes to stdout and succeeds") {
  test::TempDir temp;
  const std::vector<std::string> all = {"new",   "init",   "build",  "run",    "test",
                                        "clean", "add",    "remove", "update", "help"};

  for (const std::vector<std::string>& args :
       {std::vector<std::string>{}, {"help"}, {"--help"}, {"-q", "--help"}}) {
    const Outcome outcome = mud_in(temp.path, args);
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "");
    CHECK(contains(outcome.out, "Usage: mud "));
    for (const std::string& command : all) {
      CHECK(contains(outcome.out, "\n  " + command + " "));
    }
    for (const std::string flag : {"-C <dir>", "--verbose", "--quiet", "--version"}) {
      CHECK(contains(outcome.out, flag));
    }
    for (const std::string var : {"MUD_HOME", "MUD_CMAKE", "MUD_NINJA", "MUD_REGISTRY", "NO_COLOR"}) {
      CHECK(contains(outcome.out, var));
    }
  }
  for (const std::string& command : all) {
    CAPTURE(command);
    const Outcome outcome = mud_in(temp.path, {"help", command});
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "");
    CHECK(contains(outcome.out, "Usage: mud " + command));
    // `--help` after a command is that command's usage.
    CHECK(mud_in(temp.path, {command, "--help"}).out == outcome.out);
  }
  CHECK(contains(mud_in(temp.path, {"help", "run"}).out, "--bin <name>"));
  CHECK(contains(mud_in(temp.path, {"help", "build"}).out, "--release"));
  CHECK(contains(mud_in(temp.path, {"help", "test"}).out, "--jobs <n>"));
  CHECK(contains(mud_in(temp.path, {"help", "init"}).out, "--name <name>"));
  CHECK(contains(mud_in(temp.path, {"help", "new"}).out, "--lib"));
  const std::string add_help = mud_in(temp.path, {"help", "add"}).out;
  for (const std::string flag :
       {"--dev", "--profile <name>", "--git <url>", "--tag <tag>", "--branch <branch>", "--rev <commit>",
        "--url <url>", "--sha256 <hash>"}) {
    CHECK(contains(add_help, flag));
  }
}

TEST_CASE("cli: --version prints the name, the version, the commit and the target") {
  test::TempDir temp;
  const Outcome outcome = mud_in(temp.path, {"--version"});
  CHECK(outcome.code == 0);
  CHECK(outcome.out.starts_with(std::string("mud ") + MUD_VERSION + " ("));
  CHECK(outcome.out.ends_with(")\n"));
  CHECK((contains(outcome.out, "x86_64-") || contains(outcome.out, "aarch64-")));
  CHECK(outcome.err == "");
}

TEST_CASE("cli: what cannot be understood is a usage error") {
  test::TempDir temp;
  const fs::path project = project_in(temp.path / "project");

  SUBCASE("unknown commands and flags") {
    CHECK(contains(usage_error(temp.path, {"frobnicate"}), "unknown command `frobnicate`"));
    CHECK(contains(usage_error(temp.path, {"list"}), "did you mean `status`? If not, "));
    CHECK(contains(usage_error(temp.path, {"uninstall", "fmt"}), "did you mean `remove`? If not, "));
    CHECK(contains(usage_error(temp.path, {"help", "frobnicate"}), "`frobnicate`"));
    CHECK(contains(usage_error(project, {"build", "--frob"}), "unknown flag `--frob`"));
    CHECK(contains(usage_error(project, {"build", "--frob=1"}), "unknown flag `--frob`"));
    CHECK(contains(usage_error(project, {"-x", "build"}), "unknown flag `-x`"));
    CHECK(contains(usage_error(project, {"build", "-h"}), "unknown flag `-h`"));
    CHECK(contains(usage_error(project, {"build", "-Cx"}), "unknown flag `-Cx`"));
  }
  SUBCASE("a flag that needs a value and has none") {
    CHECK(contains(usage_error(project, {"-C"}), "`-C` needs a value"));
    CHECK(contains(usage_error(project, {"build", "-j"}), "`-j` needs a value"));
    CHECK(contains(usage_error(project, {"build", "--jobs"}), "`--jobs` needs a value"));
    CHECK(contains(usage_error(project, {"build", "--jobs="}), "`--jobs` needs a value"));
    CHECK(contains(usage_error(project, {"run", "--bin"}), "`--bin` needs a value"));
    CHECK(contains(usage_error(project, {"run", "--bin="}), "`--bin` needs a value"));
    CHECK(contains(usage_error(project, {"init", "--name"}), "`--name` needs a value"));
    for (const std::string flag : {"--git", "--tag", "--branch", "--rev", "--url", "--sha256"}) {
      CHECK(contains(usage_error(project, {"add", "fmt", flag}), "`" + flag + "` needs a value"));
      CHECK(contains(usage_error(project, {"add", "fmt", flag + "="}),
                     "`" + flag + "` needs a value"));
    }
  }
  SUBCASE("a flag that takes no value and is given one") {
    CHECK(contains(usage_error(project, {"build", "--release=yes"}),
                   "`--release` takes no value"));
    CHECK(contains(usage_error(project, {"build", "--quiet=1"}), "`--quiet` takes no value"));
    CHECK(contains(usage_error(project, {"add", "fmt", "--dev=1"}), "`--dev` takes no value"));
  }
  SUBCASE("a number of jobs that is not 1 or more") {
    for (const std::vector<std::string>& jobs : {std::vector<std::string>{"-j", "0"},
                                                  {"-j0"},
                                                  {"--jobs", "0"},
                                                  {"--jobs=0"},
                                                  {"-j", "-2"},
                                                  {"-j", "four"},
                                                  {"-j4x"},
                                                  {"-j", "1.5"},
                                                  {"-j", "+2"},
                                                  {"-j", "99999999999999999999"}}) {
      for (const std::string command : {"build", "run", "test"}) {
        std::vector<std::string> args = {command};
        args.insert(args.end(), jobs.begin(), jobs.end());
        CHECK(contains(usage_error(project, args), "invalid number of jobs"));
      }
    }
  }
  SUBCASE("-q together with -v, in any position") {
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"-q", "-v", "clean"},
          {"clean", "-v", "-q"},
          {"--quiet", "clean", "--verbose"},
          {"-v", "--quiet"}}) {
      CHECK(contains(usage_error(project, args), "`-q` and `-v`"));
    }
    CHECK(fs::exists(project / "mud.toml"));
  }
  SUBCASE("a command's flag before the command") {
    CHECK(contains(usage_error(project, {"--release", "build"}), "must come after the command"));
    CHECK(contains(usage_error(project, {"-j", "2", "build"}), "must come after the command"));
    CHECK(contains(usage_error(project, {"--lib", "init"}), "must come after the command"));
    CHECK(contains(usage_error(project, {"--dev", "add", "fmt"}), "must come after the command"));
    CHECK(contains(usage_error(project, {"--git", "https://example.com/a.git", "add", "fmt"}),
                   "must come after the command"));
    CHECK(contains(usage_error(project, {"--url", "https://example.com/a.tar.gz", "add", "fmt"}),
                   "must come after the command"));
  }
  SUBCASE("a flag of another command") {
    CHECK(contains(usage_error(project, {"clean", "--release"}), "`mud clean`"));
    CHECK(contains(usage_error(project, {"clean", "-j", "2"}), "`mud clean`"));
    CHECK(contains(usage_error(project, {"build", "--bin", "x"}), "`mud build`"));
    CHECK(contains(usage_error(project, {"test", "--bin=x"}), "`mud test`"));
    CHECK(contains(usage_error(project, {"build", "--lib"}), "`mud build`"));
    CHECK(contains(usage_error(project, {"new", "x", "--name", "y"}), "`mud new`"));
    CHECK(contains(usage_error(project, {"init", "--release"}), "`mud init`"));
    CHECK(contains(usage_error(project, {"help", "--release"}), "`mud help`"));
    CHECK(contains(usage_error(project, {"add", "fmt", "--release"}), "`mud add`"));
    CHECK(contains(usage_error(project, {"add", "fmt", "-j", "2"}), "`mud add`"));
    CHECK(contains(usage_error(project, {"remove", "fmt", "--dev"}), "`mud remove`"));
    CHECK(contains(usage_error(project, {"remove", "fmt", "--release"}), "`mud remove`"));
    CHECK(contains(usage_error(project, {"update", "--dev"}), "`mud update`"));
    CHECK(contains(usage_error(project, {"update", "--git", "https://example.com/a.git"}),
                   "`mud update`"));
    CHECK(contains(usage_error(project, {"build", "--dev"}), "`mud build`"));
    CHECK_FALSE(fs::exists(project / "x"));
  }
  SUBCASE("arguments a command does not take") {
    CHECK(contains(usage_error(project, {"build", "extra"}), "unexpected argument `extra`"));
    CHECK(contains(usage_error(project, {"clean", "extra"}), "unexpected argument `extra`"));
    CHECK(contains(usage_error(project, {"init", "extra"}), "unexpected argument `extra`"));
    CHECK(contains(usage_error(project, {"new", "one", "two"}), "unexpected argument `two`"));
    CHECK(contains(usage_error(project, {"help", "build", "run"}), "unexpected argument `run`"));
    CHECK(contains(usage_error(project, {"build", "--", "x"}), "unexpected argument `--`"));
    // For `run` the help says where the program's arguments and its name go.
    CHECK(contains(usage_error(project, {"run", "extra"}), "after `--`"));
    CHECK(contains(usage_error(project, {"run", "extra"}), "--bin names the executable"));
    CHECK(fs::exists(project / "mud.toml"));
    CHECK_FALSE(fs::exists(project / "one"));
  }
  SUBCASE("mud new without a name") {
    CHECK(contains(usage_error(temp.path, {"new"}), "needs a package name"));
    CHECK(contains(usage_error(temp.path, {"new", "--lib"}), "needs a package name"));
  }
  SUBCASE("mud add missing name and invalid flag combinations") {
    const std::string valid_rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
    const std::string valid_sha =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

    CHECK(contains(usage_error(project, {"add"}), "needs a dependency name"));
    CHECK(contains(usage_error(project, {"add", "--dev"}), "needs a dependency name"));
    CHECK(contains(usage_error(project, {"add", "x", "--git", "https://a", "--url", "https://b"}),
                   "only one of `--git`, `--url` and `--path`"));
    CHECK(contains(usage_error(project, {"add", "x", "--git=https://a", "--url=https://b"}),
                   "only one of `--git`, `--url` and `--path`"));
    CHECK(contains(usage_error(project, {"add", "x", "--path", "../x", "--url", "https://b"}),
                   "only one of `--git`, `--url` and `--path`"));
    // Of several names, none can have a source of its own.
    CHECK(contains(usage_error(project, {"add", "x", "y", "--git", "https://a", "--tag", "v1"}),
                   "`--git` says where one library comes from, and 2 are named"));
    CHECK(contains(usage_error(project, {"add", "x", "y", "z", "--url=https://a"}),
                   "`--url` says where one library comes from, and 3 are named"));
    CHECK(contains(usage_error(project, {"add", "x", "--path", "../x", "y"}),
                   "mud add <name> --path <folder>"));
    CHECK(contains(
        usage_error(project, {"add", "x", "--git", "https://a", "--tag", "v1", "--branch", "main"}),
        "`--tag`"));
    CHECK(contains(
        usage_error(project, {"add", "x", "--git", "https://a", "--tag", "v1", "--rev", valid_rev}),
        "`--tag`"));
    CHECK(contains(usage_error(project, {"add", "x", "--git", "https://a", "--branch", "main",
                                         "--rev", valid_rev}),
                   "`--tag`"));
    CHECK(contains(
        usage_error(project, {"add", "x", "--git", "https://a", "--tag", "v1", "--tag", "v2"}),
        "`--tag`"));
    CHECK(contains(usage_error(project, {"add", "x", "--tag", "v1"}), "`--tag` needs `--git`"));
    CHECK(
        contains(usage_error(project, {"add", "x", "--branch", "main"}), "`--branch` needs `--git`"));
    CHECK(contains(usage_error(project, {"add", "x", "--rev", valid_rev}), "`--rev` needs `--git`"));
    CHECK(
        contains(usage_error(project, {"add", "x", "--sha256", valid_sha}), "`--sha256` needs `--url`"));
    CHECK(contains(usage_error(project, {"add", "x", "--git", "https://a", "--rev", "deadbeef"}),
                   "40"));
    CHECK(contains(
        usage_error(project, {"add", "x", "--git=https://a", "--rev=" + std::string(40, 'g')}),
        "40"));
    CHECK(contains(usage_error(project, {"add", "x", "--url", "https://a", "--sha256", "deadbeef"}),
                   "64"));
    CHECK(contains(
        usage_error(project, {"add", "x", "--url=https://a", "--sha256=" + std::string(64, 'g')}),
        "64"));
  }
  SUBCASE("mud remove without a name") {
    CHECK(contains(usage_error(project, {"remove"}), "needs at least one dependency name"));
    CHECK(contains(usage_error(project, {"remove", "-q"}), "needs at least one dependency name"));
  }
}

TEST_CASE("cli: -C names the folder to work in, before or after the command") {
  test::TempDir temp;
  const fs::path project = project_in(temp.path / "project");
  const fs::path elsewhere = temp.path / "elsewhere";
  fs::create_directories(elsewhere);

  for (const std::vector<std::string>& args :
       {std::vector<std::string>{"-C", project.string(), "clean"},
        {"clean", "-C", project.string()},
        {"-C", "../project/src", "clean"}}) {
    test::put(project / ".mud/state.json", "{}");
    const Outcome outcome = mud_in(elsewhere, args);
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "    Removing .mud/\n");
    CHECK(test::names_in(project / ".mud") == std::vector<std::string>{"lock"});
  }
  // The process is not left in that folder by mistake of the test, and new works there too.
  CHECK(mud_in(elsewhere, {"-C", project.string(), "new", "inner"}).code == 0);
  CHECK(fs::is_regular_file(project / "inner/mud.toml"));
  CHECK_FALSE(fs::exists(elsewhere / "inner"));

  CHECK(contains(usage_error(elsewhere, {"-C", "no-such-folder", "clean"}), "`no-such-folder`"));
  CHECK(contains(usage_error(elsewhere, {"clean", "-C", (project / "mud.toml").string()}),
                 "cannot use the folder"));
}

TEST_CASE("cli: commands that need a project refuse to run without one") {
  test::TempDir temp;
  // Things `clean` would delete, were it to run in a folder that is no project.
  test::put(temp.path / ".mud/keep", "");
  test::put(temp.path / "compile_commands.json", "[]");
  for (const std::vector<std::string>& args :
       {std::vector<std::string>{"build"},
        {"run"},
        {"test"},
        {"clean"},
        {"add", "fmt"},
        {"add", "--dev", "fmt", "--git=https://example.com/fmt.git",
         "--rev=4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90"},
        {"add", "fmt", "--url=https://example.com/fmt.tar.gz",
         "--sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"},
        {"remove", "fmt"},
        {"update"},
        {"update", "fmt"}}) {
    const std::string err = usage_error(temp.path, args);
    CHECK(contains(err, "no mud.toml found"));
    CHECK(contains(err, "  help: "));
    CHECK(contains(err, "mud init"));
    CHECK(contains(err, "mud new"));
    if (args.front() != "remove" && args.front() != "update") {
      CHECK(contains(err, "CMakeLists.txt"));
    }
  }
  CHECK(fs::exists(temp.path / ".mud/keep"));
  CHECK(fs::exists(temp.path / "compile_commands.json"));
}

TEST_CASE("cli: clean works from a subfolder, and -q silences it") {
  test::TempDir temp;
  const fs::path project = project_in(temp.path / "project");
  test::put(project / ".mud/state.json", "{}");
  test::put(project / "compile_commands.json", "[]");

  const Outcome quiet = mud_in(project / "src", {"clean", "-q"});
  CHECK(quiet.code == 0);
  CHECK(quiet.out == "");
  CHECK(quiet.err == "");
  CHECK(test::names_in(project) == std::vector<std::string>{".mud", "mud.toml", "src"});
  CHECK(test::names_in(project / ".mud") == std::vector<std::string>{"lock"});

  // Nothing to delete: still a success.
  const Outcome again = mud_in(project, {"-v", "clean"});
  CHECK(again.code == 0);
  CHECK(again.err == "    Removing nothing: there are no build files here\n");
}

TEST_CASE("cli: an error from a module is printed with its help and gives its exit code") {
  test::TempDir temp;
  const fs::path project = temp.path / "project";
  test::put(project / "mud.toml", "[package]\nname = \"demo\"\nversion = \"0.1.0\"\n\n"
                                  "[build]\nwarning = \"all\"\n");
  // Quiet does not hide errors.
  const std::string err = usage_error(project, {"-q", "build"});
  CHECK(contains(err, "warning"));
  CHECK(contains(err, "\n  help: did you mean `warnings`?\n"));
}

TEST_CASE("cli: new creates an application") {
  test::TempDir temp;
  const Outcome outcome = mud_in(temp.path, {"new", "hello-world"});
  CHECK(outcome.code == 0);
  CHECK(outcome.out == "");
  CHECK(outcome.err == "    Creating application `hello-world`\n");

  const fs::path project = temp.path / "hello-world";
  CHECK(test::names_in(project) ==
        std::vector<std::string>{".gitignore", "AGENTS.md", "mud.toml", "src"});
  CHECK(test::names_in(project / "src") == std::vector<std::string>{"main.cpp"});
  CHECK(test::get(project / "mud.toml") ==
        "[package]\nname = \"hello-world\"\nversion = \"0.1.0\"\ncpp = 20\n");
  CHECK(test::get(project / ".gitignore") == ".mud/\ncompile_commands.json\n");
  CHECK(contains(test::get(project / "src/main.cpp"), "\"Hello from hello-world!\\n\""));
  // The manifest it wrote is one the manifest module accepts.
  const auto manifest = mud::load_manifest(project / "mud.toml");
  REQUIRE(manifest.has_value());
  CHECK(manifest->name == "hello-world");
  CHECK(manifest->version == "0.1.0");
  CHECK(manifest->cpp == 20);

  SUBCASE("and refuses a folder that exists, leaving it alone") {
    test::put(project / "src/main.cpp", "mine");
    CHECK(contains(usage_error(temp.path, {"new", "hello-world"}), "already exists"));
    CHECK(contains(usage_error(temp.path, {"new", "hello-world", "--lib"}), "already exists"));
    CHECK(test::get(project / "src/main.cpp") == "mine");
    CHECK_FALSE(fs::exists(project / "include"));
    // A file of that name is in the way just the same.
    test::put(temp.path / "taken", "");
    CHECK(contains(usage_error(temp.path, {"new", "taken"}), "already exists"));
  }
  SUBCASE("-q hides the status line") {
    const Outcome quiet = mud_in(temp.path, {"-q", "new", "other"});
    CHECK(quiet.code == 0);
    CHECK(quiet.err == "");
    CHECK(fs::is_regular_file(temp.path / "other/mud.toml"));
  }
}

TEST_CASE("cli: new --lib creates a library with a test") {
  test::TempDir temp;
  const Outcome outcome = mud_in(temp.path, {"new", "my-lib", "--lib"});
  CHECK(outcome.code == 0);
  CHECK(outcome.err == "    Creating library `my-lib`\n");

  const fs::path project = temp.path / "my-lib";
  CHECK(test::names_in(project) ==
        std::vector<std::string>{".gitignore", "AGENTS.md", "include", "mud.toml", "src", "tests"});
  CHECK(test::names_in(project / "src") == std::vector<std::string>{"my-lib.cpp"});
  // The namespace is the name with `-` replaced by `_`.
  CHECK(contains(test::get(project / "include/my-lib/my-lib.hpp"),
                 "namespace my_lib {\n\nint add(int a, int b);\n"));
  CHECK(contains(test::get(project / "src/my-lib.cpp"), "#include \"my-lib/my-lib.hpp\"\n"));
  CHECK(contains(test::get(project / "src/my-lib.cpp"), "namespace my_lib {"));
  CHECK(contains(test::get(project / "tests/my-lib.cpp"), "my_lib::add("));
  CHECK(test::get(project / "mud.toml") ==
        "[package]\nname = \"my-lib\"\nversion = \"0.1.0\"\ncpp = 20\n");
}

TEST_CASE("cli: new in a workspace says when the package is no member of it yet") {
  test::TempDir temp;
  test::put(temp.path / "mud.toml", "[workspace]\nmembers = [\"libs/*\"]\nexclude = [\"old\"]\n");
  fs::create_directories(temp.path / "libs");
  CHECK(mud_in(temp.path / "libs", {"new", "core", "--lib"}).err == "    Creating library `core`\n");
  CHECK(mud_in(temp.path, {"new", "old"}).err == "    Creating application `old`\n");
  const Outcome outside = mud_in(temp.path, {"new", "editor"});
  CHECK(outside.code == 0);
  CHECK(contains(outside.err, "Note `editor` is no member of the workspace above it yet: add \"editor\" to "
                              "`members` in "));
  const Outcome path = mud_in(temp.path, {"new", "libs/render", "--lib"});
  CHECK(path.code == 2);
  CHECK(contains(path.err, "run `mud new render` in `libs`"));
}

TEST_CASE("cli: new takes a valid package name, not a path") {
  test::TempDir temp;
  const std::string longest(64, 'a');
  CHECK(mud_in(temp.path, {"new", longest}).code == 0);
  CHECK(mud_in(temp.path, {"new", "a"}).code == 0);
  CHECK(mud_in(temp.path, {"new", "a1_b-c"}).code == 0);

  fs::create_directories(temp.path / "sub");
  const std::vector<std::string> invalid = {"Hello", "1st",        "_x",  "x_Y", "sub/inner",
                                            "./x",   "..",         "a.b", "ünï", "with space",
                                            longest + "a"};
  for (const std::string& name : invalid) {
    const std::string err = usage_error(temp.path, {"new", name});
    CHECK(contains(err, "invalid package name"));
    CHECK(contains(err, "  help: "));
  }
  CHECK(test::names_in(temp.path / "sub").empty());
  CHECK(test::names_in(temp.path) == std::vector<std::string>{"a", "a1_b-c", longest, "sub"});
}

TEST_CASE("cli: init creates the project in the current folder") {
  test::TempDir temp;
  const fs::path folder = temp.path / "thing";
  fs::create_directories(folder);

  SUBCASE("named after the folder") {
    const Outcome outcome = mud_in(folder, {"init"});
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "    Creating application `thing`\n");
    CHECK(test::names_in(folder) ==
          std::vector<std::string>{".gitignore", "AGENTS.md", "mud.toml", "src"});
    CHECK(contains(test::get(folder / "mud.toml"), "name = \"thing\"\n"));
    CHECK(contains(test::get(folder / "src/main.cpp"), "Hello from thing!"));
  }
  SUBCASE("as a library, named by --name") {
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"init", "--lib", "--name", "other"},
          {"init", "--name=other", "--lib"}}) {
      fs::remove_all(folder);
      fs::create_directories(folder);
      const Outcome outcome = mud_in(folder, args);
      CHECK(outcome.code == 0);
      CHECK(outcome.err == "    Creating library `other`\n");
      CHECK(contains(test::get(folder / "mud.toml"), "name = \"other\"\n"));
      CHECK(fs::is_regular_file(folder / "include/other/other.hpp"));
      CHECK(fs::is_regular_file(folder / "src/other.cpp"));
      CHECK(fs::is_regular_file(folder / "tests/other.cpp"));
      CHECK(fs::is_regular_file(folder / ".gitignore"));
    }
  }
  SUBCASE("a folder whose name is no package name needs --name") {
    const fs::path odd = temp.path / "My Project";
    fs::create_directories(odd);
    const std::string err = usage_error(odd, {"init"});
    CHECK(contains(err, "invalid package name `My Project`"));
    CHECK(contains(err, "--name"));
    CHECK(test::names_in(odd).empty());

    CHECK(contains(usage_error(odd, {"init", "--name", "Still Bad"}), "`Still Bad`"));
    CHECK(test::names_in(odd).empty());

    CHECK(mud_in(odd, {"init", "--name", "fine"}).code == 0);
    CHECK(contains(test::get(odd / "mud.toml"), "name = \"fine\"\n"));
  }
  SUBCASE("files that exist are left alone, .gitignore included") {
    test::put(folder / "mud.toml", "mine\n");
    test::put(folder / ".gitignore", "*.o\n");
    test::put(folder / "src/main.cpp", "// mine\n");
    for (int i = 0; i < 2; ++i) {
      CHECK(mud_in(folder, {"init"}).code == 0);
      CHECK(test::get(folder / "mud.toml") == "mine\n");
      CHECK(test::get(folder / ".gitignore") == "*.o\n");
      CHECK(test::get(folder / "src/main.cpp") == "// mine\n");
    }
    // What is missing is still added.
    CHECK(mud_in(folder, {"init", "--lib"}).code == 0);
    CHECK(test::get(folder / "src/main.cpp") == "// mine\n");
    CHECK(fs::is_regular_file(folder / "include/thing/thing.hpp"));
    CHECK(fs::is_regular_file(folder / "tests/thing.cpp"));
  }
}

TEST_CASE("cli: new --lib and init --lib reject C++ keywords, while applications allow them") {
  test::TempDir temp;

  for (const std::string name : {"class", "new", "int", "namespace", "template", "co_await",
                                 "and", "not_eq", "xor", "static-cast", "co-await", "not-eq",
                                 "char8-t", "thread-local"}) {
    CAPTURE(name);
    const std::string err = usage_error(temp.path, {"new", name, "--lib"});
    CHECK(contains(err, "`" + name + "`"));
    CHECK(contains(err, "keyword"));
    CHECK(contains(err, "choose another name"));
    CHECK_FALSE(fs::exists(temp.path / name));
  }

  for (const std::string name : {"class", "static-cast"}) {
    const fs::path folder = temp.path / ("kw-" + name) / name;
    fs::create_directories(folder);
    const std::string err = usage_error(folder, {"init", "--lib"});
    CHECK(contains(err, "`" + name + "`"));
    CHECK(contains(err, "keyword"));
    CHECK(contains(err, "choose another name"));
    CHECK(contains(err, "--name"));
    CHECK(test::names_in(folder).empty());

    // Giving a non-keyword --name works inside a keyword-named folder.
    CHECK(mud_in(folder, {"init", "--lib", "--name", "safe"}).code == 0);
    CHECK(fs::is_regular_file(folder / "include/safe/safe.hpp"));
  }

  const fs::path plain = temp.path / "plain";
  fs::create_directories(plain);
  for (const std::string name : {"int", "namespace", "static-cast"}) {
    const std::string err = usage_error(plain, {"init", "--lib", "--name", name});
    CHECK(contains(err, "`" + name + "`"));
    CHECK(contains(err, "keyword"));
    CHECK(contains(err, "choose another name"));
    CHECK(contains(err, "--name"));
    CHECK(test::names_in(plain).empty());
  }

  // Without --lib, C++ keywords stay valid package names.
  CHECK(mud_in(temp.path, {"new", "class"}).code == 0);
  CHECK(fs::is_regular_file(temp.path / "class/src/main.cpp"));
  CHECK(mud_in(temp.path, {"new", "static-cast"}).code == 0);
  CHECK(fs::is_regular_file(temp.path / "static-cast/src/main.cpp"));

  const fs::path ns_dir = temp.path / "app" / "namespace";
  fs::create_directories(ns_dir);
  CHECK(mud_in(ns_dir, {"init"}).code == 0);
  CHECK(fs::is_regular_file(ns_dir / "src/main.cpp"));
  CHECK(mud_in(plain, {"init", "--name", "new"}).code == 0);
  CHECK(fs::is_regular_file(plain / "src/main.cpp"));

  // Contextual identifiers are not C++ keywords and stay allowed with --lib.
  for (const std::string name : {"final", "override", "module", "import"}) {
    CHECK(mud_in(temp.path, {"new", name, "--lib"}).code == 0);
    CHECK(fs::is_regular_file(temp.path / name / "include" / name / (name + ".hpp")));
  }
}

TEST_CASE("cli: init in a folder with CMakeLists.txt writes a wrapped manifest and no starters") {
  test::TempDir temp;

  SUBCASE("uses first project() name when valid") {
    const fs::path folder = temp.path / "folder-name";
    test::put(folder / "CMakeLists.txt",
              "cmake_minimum_required(VERSION 3.20)\nproject(cmake_name LANGUAGES CXX)\n");
    const Outcome outcome = mud_in(folder, {"init"});
    CHECK(outcome.code == 0);
    // The observing configure may download CMake and Ninja first.
    CHECK(outcome.err.starts_with("   Observing the configure of `cmake_name` on this machine\n"));
    CHECK(outcome.err.ends_with("\n    Creating mud.toml for `cmake_name`\n"));
    CHECK(test::names_in(folder) ==
          std::vector<std::string>{".gitignore", "AGENTS.md", "CMakeLists.txt", "mud.toml"});
    const auto manifest = mud::load_manifest(folder / "mud.toml");
    REQUIRE(manifest.has_value());
    CHECK(manifest->name == "cmake_name");
    CHECK(manifest->root == "CMakeLists.txt");
    CHECK_FALSE(fs::exists(folder / "src"));
  }
  SUBCASE("--name overrides project() name") {
    const fs::path folder = temp.path / "folder-name";
    test::put(folder / "CMakeLists.txt", "project(cmake_name)\n");
    const Outcome outcome = mud_in(folder, {"init", "--name", "custom"});
    CHECK(outcome.code == 0);
    const auto manifest = mud::load_manifest(folder / "mud.toml");
    REQUIRE(manifest.has_value());
    CHECK(manifest->name == "custom");
    CHECK(manifest->root == "CMakeLists.txt");
  }
  SUBCASE("falls back to folder name when project() name is not a valid package name") {
    const fs::path folder = temp.path / "valid-folder";
    test::put(folder / "CMakeLists.txt", "project(UpperCaseName)\n");
    const Outcome outcome = mud_in(folder, {"init"});
    CHECK(outcome.code == 0);
    const auto manifest = mud::load_manifest(folder / "mud.toml");
    REQUIRE(manifest.has_value());
    CHECK(manifest->name == "valid-folder");
    CHECK(manifest->root == "CMakeLists.txt");
  }
  SUBCASE("uses valid project() name even inside an invalid folder name") {
    const fs::path folder = temp.path / "My Folder";
    test::put(folder / "CMakeLists.txt", "project(from_cmake)\n");
    const Outcome outcome = mud_in(folder, {"init"});
    CHECK(outcome.code == 0);
    const auto manifest = mud::load_manifest(folder / "mud.toml");
    REQUIRE(manifest.has_value());
    CHECK(manifest->name == "from_cmake");
  }
  SUBCASE("makes a package name when neither project() nor folder name is one") {
    // devilutionX, llama.cpp: the first that can be made into one, said in the status line.
    for (const auto& [dir, project, expected, from] :
         std::vector<std::array<std::string, 4>>{
             {"devilutionX", "DevilutionX", "devilutionx", "DevilutionX"},
             {"llama.cpp", "\"llama.cpp\"", "llama-cpp", "llama.cpp"},
             {"My Folder", "42", "my-folder", "My Folder"},
             {"Odd!", "\"..Foo -- Bar++\"", "foo-bar", "..Foo -- Bar++"}}) {
      const fs::path folder = temp.path / "derived" / dir;
      test::put(folder / "CMakeLists.txt", "project(" + project + " LANGUAGES C)\n");
      const Outcome outcome = mud_in(folder, {"init"});
      CHECK(outcome.code == 0);
      CHECK(outcome.err.ends_with("    Creating mud.toml for `" + expected + "` (named after `" +
                                  from + "`)\n"));
      const auto manifest = mud::load_manifest(folder / "mud.toml");
      REQUIRE(manifest.has_value());
      CHECK(manifest->name == expected);
    }
    // An invalid --name stays an error.
    const fs::path named = temp.path / "derived" / "named";
    test::put(named / "CMakeLists.txt", "project(named)\n");
    CHECK(contains(usage_error(named, {"init", "--name", "Bad.Name"}),
                   "invalid package name `Bad.Name`"));
    CHECK_FALSE(fs::exists(named / "mud.toml"));
  }
  SUBCASE("fails with --name help when neither project() nor folder name makes a name") {
    const fs::path folder = temp.path / "9 Folder";
    test::put(folder / "CMakeLists.txt", "project(77)\n");
    const std::string err = usage_error(folder, {"init"});
    CHECK(contains(err, "invalid package name `9 Folder`"));
    CHECK(contains(err, "--name"));
    CHECK_FALSE(fs::exists(folder / "mud.toml"));
  }
  SUBCASE("leaves existing mud.toml and .gitignore alone") {
    const fs::path folder = temp.path / "existing";
    test::put(folder / "CMakeLists.txt", "project(existing)\n");
    test::put(folder / "mud.toml", "custom\n");
    test::put(folder / ".gitignore", "build/\n");
    CHECK(mud_in(folder, {"init"}).code == 0);
    CHECK(test::get(folder / "mud.toml") == "custom\n");
    CHECK(test::get(folder / ".gitignore") == "build/\n");
    CHECK_FALSE(fs::exists(folder / "src"));
  }
}

TEST_CASE("cli: new and init write AGENTS.md unless asked not to, and never over a file") {
  test::TempDir temp;
  test::ScopedEnv unset("MUD_NO_AGENTS", std::nullopt);

  CHECK(mud_in(temp.path, {"new", "app"}).code == 0);
  const std::string native = test::get(temp.path / "app/AGENTS.md");
  CHECK(native.starts_with("# app\n"));
  for (const std::string part :
       {"`mud build`", "`mud run`", "`mud test`", "`mud add <name>`", "`mud search <text>`",
        "`mud.toml`", "`.mud/`", "`cmake`", "`mud help <topic>`", "`src/main.cpp`",
        "`tests/<name>.cpp`", "`include/app/`"}) {
    CAPTURE(part);
    CHECK(contains(native, part));
  }

  const fs::path wrapped = temp.path / "wrapped";
  test::put(wrapped / "CMakeLists.txt", "project(wrapped)\n");
  CHECK(mud_in(wrapped, {"init"}).code == 0);
  const std::string text = test::get(wrapped / "AGENTS.md");
  CHECK(text.starts_with("# wrapped\n"));
  CHECK(text != native);
  for (const std::string part : {"`mud build`", "`mud add <name>`", "`mud search <text>`",
                                 "`find_package`", "`mud help existing-cmake`", "`.mud/`"}) {
    CAPTURE(part);
    CHECK(contains(text, part));
  }
  CHECK_FALSE(contains(text, "src/main.cpp"));

  SUBCASE("not with --no-agents") {
    CHECK(mud_in(temp.path, {"new", "plain", "--no-agents"}).code == 0);
    CHECK_FALSE(fs::exists(temp.path / "plain/AGENTS.md"));
    const fs::path folder = temp.path / "bare";
    fs::create_directories(folder);
    CHECK(mud_in(folder, {"init", "--lib", "--no-agents"}).code == 0);
    CHECK_FALSE(fs::exists(folder / "AGENTS.md"));
    CHECK(contains(usage_error(temp.path, {"build", "--no-agents"}), "`--no-agents`"));
  }
  SUBCASE("not with MUD_NO_AGENTS set, which counts as unset when empty") {
    {
      test::ScopedEnv set("MUD_NO_AGENTS", "1");
      CHECK(mud_in(temp.path, {"new", "quiet"}).code == 0);
      CHECK_FALSE(fs::exists(temp.path / "quiet/AGENTS.md"));
    }
    test::ScopedEnv empty("MUD_NO_AGENTS", "");
    CHECK(mud_in(temp.path, {"new", "loud"}).code == 0);
    CHECK(fs::is_regular_file(temp.path / "loud/AGENTS.md"));
  }
  SUBCASE("an existing AGENTS.md is left alone") {
    const fs::path folder = temp.path / "mine";
    test::put(folder / "AGENTS.md", "my notes\n");
    CHECK(mud_in(folder, {"init"}).code == 0);
    CHECK(test::get(folder / "AGENTS.md") == "my notes\n");
    test::put(wrapped / "AGENTS.md", "kept\n");
    fs::remove(wrapped / "mud.toml");
    CHECK(mud_in(wrapped, {"init"}).code == 0);
    CHECK(test::get(wrapped / "AGENTS.md") == "kept\n");
  }
}

TEST_CASE("cli: help <topic> prints a page of the reference, and --all prints every page") {
  test::TempDir temp;
  const std::vector<std::string> topics = {"dependencies", "errors",    "existing-cmake", "from-machine",
                                           "manifest",     "platforms", "recipes"};
  const std::string usage_text = mud_in(temp.path, {"help"}).out;
  CHECK(contains(usage_text, "Help topics"));
  CHECK(mud_in(temp.path, {"help", "help"}).code == 0);
  CHECK(contains(mud_in(temp.path, {"help", "help"}).out, "--all"));

  std::string all;
  for (const std::string& topic : topics) {
    CAPTURE(topic);
    const Outcome outcome = mud_in(temp.path, {"help", topic});
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "");
    const std::string& page = outcome.out;
    REQUIRE(page.starts_with(topic + ": "));
    CHECK(page.ends_with("\n"));
    CHECK_FALSE(page.ends_with("\n\n"));
    // The summary of the first line is the topic's line in `mud help`.
    const std::string summary = page.substr(topic.size() + 2, page.find('\n') - topic.size() - 2);
    CHECK(contains(usage_text, "\n  " + topic));
    CHECK(contains(usage_text, summary + "\n"));
    // 30 to 80 lines of ASCII, at most 80 columns wide.
    std::size_t lines = 0;
    std::size_t start = 0;
    while (start < page.size()) {
      const std::size_t end = page.find('\n', start);
      const std::string line = page.substr(start, end - start);
      CAPTURE(line);
      CHECK(line.size() <= 80);
      CHECK(std::all_of(line.begin(), line.end(),
                        [](char c) { return c >= ' ' && c <= '~'; }));
      ++lines;
      start = end + 1;
    }
    CHECK(lines >= 30);
    CHECK(lines <= 80);
    all += (all.empty() ? "" : "\n") + page;
  }

  const Outcome every = mud_in(temp.path, {"help", "--all"});
  CHECK(every.code == 0);
  CHECK(every.err == "");
  CHECK(every.out == all);

  CHECK(contains(usage_error(temp.path, {"help", "nothing-like-it"}),
                 "unknown command or help topic `nothing-like-it`"));
  CHECK(contains(usage_error(temp.path, {"help", "--all", "manifest"}), "`--all`"));
  CHECK(contains(usage_error(temp.path, {"build", "--all"}), "`--all`"));
  CHECK(contains(usage_error(temp.path, {"help", "manifest", "errors"}), "`errors`"));
}

namespace {

// An index of three libraries in `folder`, for MUD_REGISTRY.
void three_library_index(const fs::path& folder) {
  const auto put = [&](const std::string& name, const std::string& common, const std::string& own) {
    const fs::path library = folder / "libraries" / name;
    test::put(library / "library.toml", "name = \"" + name + "\"\n" + common);
    test::put(library / "versions" / "one" / "source.toml", own);
  };
  put("alpha",
      "git = \"https://example.org/team/alpha\"\n"
      "repositories = [\"https://mirror.example.net/old/alpha-lib\"]\n"
      "find = [\"AlphaLib\"]\noptions = { ALPHA_TESTS = false }\n"
      "targets = [\"alpha::core\"]\n",
      "version = \"1.2.0\"\ntag = \"v1.2.0\"\nrev = \"0123456789abcdef0123456789abcdef01234567\"\n");
  put("beta", "",
      "version = \"2.0\"\nurl = \"https://example.org/beta-2.0.tar.gz\"\nsha256 = \"" +
          std::string(64, 'a') + "\"\n");
  put("gamma",
      "git = \"https://example.org/team/gamma\"\n"
      "build = \"sources\"\n[sources]\ninclude = [\".\"]\n",
      "version = \"3\"\nrev = \"89abcdef0123456789abcdef0123456789abcdef\"\n");
}

} // namespace

TEST_CASE("cli: search lists the libraries of the index that match, one line each") {
  test::TempDir temp;
  three_library_index(temp.path / "index");
  test::ScopedEnv registry("MUD_REGISTRY", (temp.path / "index").string());

  const Outcome all = mud_in(temp.path, {"search"});
  CHECK(all.code == 0);
  CHECK(all.err == "");
  CHECK(all.out == "alpha  1.2.0  cmake     https://example.org/team/alpha\n"
                   "beta   2.0    cmake     https://example.org/beta-2.0.tar.gz\n"
                   "gamma  3      sources   https://example.org/team/gamma\n");
  // By name, by a CMake package name, by source URL and by a further URL, case ignored; a word with
  // a slash in the whole of a URL.
  for (const auto& [text, expected] : std::vector<std::pair<std::string, std::string>>{
           {"GAM", "gamma"}, {"alphalib", "alpha"}, {"beta-2.0.tar", "beta"},
           {"mirror.example.net/", "alpha"}}) {
    CAPTURE(text);
    const Outcome outcome = mud_in(temp.path, {"search", text});
    CHECK(outcome.code == 0);
    CHECK(outcome.out.starts_with(expected + "  "));
    CHECK(outcome.out.find('\n') == outcome.out.size() - 1);
  }
  CHECK(mud_in(temp.path, {"search", "team"}).out.find("beta") == std::string::npos);
  // What nearly every URL has says nothing of a library, and several words are all looked for.
  CHECK(mud_in(temp.path, {"search", "https"}).out == "");
  CHECK(mud_in(temp.path, {"search", "example.org"}).out == "");
  CHECK(mud_in(temp.path, {"search", "team", "alphalib"}).out.starts_with("alpha  "));
  CHECK(mud_in(temp.path, {"search", "gamma", "alphalib"}).out == "");

  const Outcome none = mud_in(temp.path, {"search", "nothing"});
  CHECK(none.code == 0);
  CHECK(none.out == "");
  CHECK(none.err == "warning: no library in the index matches `nothing`\n");
  CHECK(mud_in(temp.path, {"-q", "search", "nothing"}).err == "");
}

TEST_CASE("cli: info shows an index entry, and what the project pins for it") {
  test::TempDir temp;
  three_library_index(temp.path / "index");
  test::ScopedEnv registry("MUD_REGISTRY", (temp.path / "index").string());

  const Outcome alpha = mud_in(temp.path, {"info", "alpha"});
  CHECK(alpha.code == 0);
  CHECK(alpha.err == "");
  CHECK(alpha.out == "alpha 1.2.0\n"
                     "  from      the index in " + (temp.path / "index").string() +
                         " (MUD_REGISTRY)\n"
                         "  source    git https://example.org/team/alpha, tag v1.2.0\n"
                         "  commit    0123456789abcdef0123456789abcdef01234567\n"
                         "  also      https://mirror.example.net/old/alpha-lib\n"
                         "  find      alpha, AlphaLib\n"
                         "  targets   alpha::core\n"
                         "  build     cmake\n"
                         "  options   ALPHA_TESTS=OFF\n");
  const std::string beta = mud_in(temp.path, {"info", "beta"}).out;
  CHECK(contains(beta, "  source    url https://example.org/beta-2.0.tar.gz\n"));
  CHECK(contains(beta, "  sha256    " + std::string(64, 'a') + "\n"));
  CHECK(contains(beta, "  targets   chosen from what its build exports"));
  CHECK(contains(mud_in(temp.path, {"info", "gamma"}).out, "  build     sources\n"));

  SUBCASE("a name the index lacks is a usage error with a guess") {
    CHECK(contains(usage_error(temp.path, {"info", "alphalib"}),
                   "`alphalib` is not in the index\n"
                   "  help: the package is called `alpha`: mud info alpha\n"));
    CHECK(contains(usage_error(temp.path, {"info", "betta"}), "did you mean `beta`?"));
    CHECK(contains(usage_error(temp.path, {"info", "zzzzzz"}), "mud search <text>"));
    CHECK(contains(usage_error(temp.path, {"info"}), "needs a library name"));
  }
  SUBCASE("in a project, its table and its pin") {
    const fs::path project = temp.path / "project";
    test::put(project / "mud.toml",
              "[package]\nname = \"p\"\nversion = \"0.1.0\"\n\n[dev-dependencies]\nalpha = \"1\"\n"
              "own = { git = \"https://example.org/own.git\", branch = \"main\" }\n"
              "greet = { path = \"../greet\" }\n");
    test::put(project / "mud.lock",
              "# Generated by mud. Do not edit.\nversion = 1\n\n"
              "[[package]]\nname = \"alpha\"\nversion = \"1.2.0\"\n"
              "source = \"git+https://example.org/team/alpha?tag=v1.2.0#"
              "0123456789abcdef0123456789abcdef01234567\"\n\n"
              "[[package]]\nname = \"own\"\n"
              "source = \"git+https://example.org/own.git?branch=main#"
              "fedcba9876543210fedcba9876543210fedcba98\"\n\n"
              "[[package]]\nname = \"greet\"\nsource = \"path+../greet\"\n");
    fs::create_directories(project / "sub");
    const std::string in_project = mud_in(project / "sub", {"info", "alpha"}).out;
    CHECK(contains(in_project, "\nIn this project (" + project.string() + "):\n"
                               "  table     [dev-dependencies] of mud.toml\n"
                               "  pinned    1.2.0, in mud.lock\n"
                               "  source    git https://example.org/team/alpha, tag v1.2.0\n"));
    const Outcome own = mud_in(project, {"info", "own"});
    CHECK(own.code == 0);
    CHECK(own.out.starts_with("own\n  from      not in the index\n"));
    CHECK(contains(own.out, "  commit    fedcba9876543210fedcba9876543210fedcba98\n"));
    // A folder has no commit.
    CHECK(mud_in(project, {"info", "greet"})
              .out.ends_with("  pinned    in mud.lock\n  source    folder ../greet\n"));
    // Named in mud.toml, not pinned yet.
    test::put(project / "mud.lock", "# Generated by mud. Do not edit.\nversion = 1\n");
    CHECK(contains(mud_in(project, {"info", "alpha"}).out,
                   "  pinned    not yet: the next build pins it\n"));
    // The project says nothing about a package it does not name.
    CHECK_FALSE(contains(mud_in(project, {"info", "beta"}).out, "In this project"));
  }
}

namespace {

// A store entry under `home` with the metadata a build writes: `deps` name -> key.
fs::path fake_entry(const fs::path& home, const std::string& name, const std::string& version,
                    const std::map<std::string, std::string>& deps) {
  mud::EntryMeta meta;
  meta.name = name;
  meta.version = version;
  meta.key = name + "-key";
  meta.source = "git+https://example.org/" + name + "#" + std::string(40, '1');
  meta.deps = deps;
  const fs::path prefix = home / "store" / (name + "-0123456789abcdef");
  test::put(prefix / ".mud-meta.json", mud::meta_json(meta));
  return prefix;
}

} // namespace

TEST_CASE("cli: tree reads the graph the last build recorded, and builds nothing") {
  test::TempDir temp;
  const fs::path project = temp.path / "p";
  test::put(project / "mud.toml",
            "[package]\nname = \"p\"\nversion = \"0.1.0\"\n\n"
            "[dependencies]\na = \"1\"\nb = \"2\"\n\n[dev-dependencies]\ne = \"5\"\n\n"
            "[overrides]\nd = { options = { D_X = true } }\n");
  std::string lock = "# Generated by mud. Do not edit.\nversion = 1\n";
  for (const auto& [name, version] : std::vector<std::pair<std::string, std::string>>{
           {"a", "1.0"}, {"b", "2.0"}, {"c", "3.0"}, {"d", "4.0"}, {"e", "5.0"}}) {
    lock += "\n[[package]]\nname = \"" + name + "\"\nversion = \"" + version +
            "\"\nsource = \"git+https://example.org/" + name + "?tag=v1#" +
            std::string(40, name[0]) + "\"\n";
  }
  test::put(project / "mud.lock", lock);

  SUBCASE("before the first build: the direct dependencies, and a warning") {
    const Outcome outcome = mud_in(project, {"tree"});
    CHECK(outcome.code == 0);
    CHECK(outcome.out == "p v0.1.0\n  a 1.0 (not built)\n  b 2.0 (not built)\n"
                         "[dev-dependencies]\n  e 5.0 (not built)\n");
    CHECK(outcome.err == "warning: nothing has been built yet, so only the direct dependencies "
                         "are known: run `mud build` to work out what they depend on\n");
    CHECK_FALSE(fs::exists(project / ".mud/build"));
    CHECK(contains(usage_error(project, {"tree", "--why", "d"}),
                   "`d` is not in the dependency graph of `p v0.1.0`\n"
                   "  help: nothing has been built yet"));
  }
  SUBCASE("after a build: every level, the marks, and the paths to a package") {
    const fs::path home = temp.path / "home";
    const std::vector<fs::path> prefixes = {
        fake_entry(home, "d", "4.0", {}),
        fake_entry(home, "c", "3.0", {{"d", "d-key"}}),
        fake_entry(home, "a", "1.0", {{"c", "c-key"}}),
        fake_entry(home, "b", "2.0", {{"c", "c-key"}}),
        fake_entry(home, "e", "5.0", {{"d", "d-key"}}),
    };
    std::string list;
    for (const fs::path& prefix : prefixes) {
      list += (list.empty() ? "\"" : ", \"") + prefix.generic_string() + "\"";
    }
    // Only a release build was recorded: its record is used.
    REQUIRE(mud::lock_project(project).has_value()); // makes .mud
    test::put(project / ".mud/state.json", "{\"prefixes\": {\"release\": [" + list + "]}}");
    const Outcome outcome = mud_in(project, {"tree"});
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "");
    CHECK(outcome.out == "p v0.1.0\n"
                         "  a 1.0\n"
                         "    c 3.0\n"
                         "      d 4.0 (override)\n"
                         "  b 2.0\n"
                         "    c 3.0 (*)\n"
                         "[dev-dependencies]\n"
                         "  e 5.0\n"
                         "    d 4.0 (override)\n");
    fs::create_directories(project / "src");
    const Outcome why = mud_in(project / "src", {"tree", "--why", "d"});
    CHECK(why.code == 0);
    CHECK(why.out == "p v0.1.0 -> a 1.0 -> c 3.0 -> d 4.0 (override)\n"
                     "p v0.1.0 -> b 2.0 -> c 3.0 -> d 4.0 (override)\n"
                     "p v0.1.0 [dev-dependencies] -> e 5.0 -> d 4.0 (override)\n");
    CHECK(mud_in(project, {"tree", "--why", "b"}).out == "p v0.1.0 -> b 2.0\n");
    CHECK(contains(usage_error(project, {"tree", "--why", "zz"}),
                   "help: no dependency of the project was built against it"));

    // A dependency added since, and an entry deleted since, show as not built.
    fs::remove_all(prefixes[3]);
    const Outcome stale = mud_in(project, {"tree"});
    CHECK(contains(stale.out, "  b 2.0 (not built)\n"));
    CHECK(stale.err == "warning: the last build did not include `b`: run `mud build` to work "
                       "out what they depend on\n");
  }
  CHECK(contains(usage_error(project, {"tree", "--why"}), "`--why` needs a value"));
  CHECK(contains(usage_error(project, {"tree", "extra"}), "unexpected argument `extra`"));
}

TEST_CASE("cli: doctor prints one line per check, and fails only when building cannot work") {
  test::TempDir temp;
  test::ScopedEnv cmake("MUD_CMAKE", MUD_TEST_CMAKE);
  test::ScopedEnv ninja("MUD_NINJA", MUD_TEST_NINJA);
  test::ScopedEnv home("MUD_HOME", (temp.path / "home").string());
  test::put(temp.path / "home/build/scratch.txt", std::string(2048, 'x'));

  const Outcome outcome = mud_in(temp.path, {"doctor"});
  CAPTURE(outcome.out);
  CAPTURE(outcome.err);
  CHECK(outcome.code == 0);
  CHECK(outcome.err == "");
  std::vector<std::string> names;
  std::size_t start = 0;
  while (start < outcome.out.size()) {
    const std::size_t end = outcome.out.find('\n', start);
    const std::string line = outcome.out.substr(start, end - start);
    CAPTURE(line);
    REQUIRE(line.size() > 16);
    const std::string status = line.substr(0, 6);
    CHECK((status == "ok    " || status == "warn  "));
    names.push_back(line.substr(6, line.find(' ', 6) - 6));
    CHECK(contains(line, "; fix: ") == (status != "ok    "));
    start = end + 1;
  }
  std::vector<std::string> expected = {"compiler"};
#if defined(__APPLE__)
  expected.push_back("xcode");
#elif defined(_WIN32)
  expected.push_back("msvc");
#endif
  for (const std::string name : {"cmake", "ninja", "git"}) {
    expected.push_back(name);
  }
#if defined(_WIN32)
  expected.push_back("perl");
#endif
  for (const std::string name : {"home", "index", "network"}) {
    expected.push_back(name);
  }
  CHECK(names == expected);
  CHECK(contains(outcome.out, "ok    cmake     "));
  CHECK(contains(outcome.out, ", from MUD_CMAKE, "));
  CHECK(contains(outcome.out, "ok    home      "));
  CHECK(contains(outcome.out, ", writable, 2.0 KB (store/ 0 bytes, src/ 0 bytes, tools/ 0 bytes, build/ 2.0 KB); "));
  CHECK(contains(outcome.out, "ok    index     built into mud, "));
  // Nothing was downloaded or left behind but what compiler detection caches.
  CHECK(test::names_in(temp.path / "home") == std::vector<std::string>{"build", "toolchain"});

  SUBCASE("a tool that cannot be run fails the check and the command") {
    test::ScopedEnv bad("MUD_CMAKE", (temp.path / "no-such-cmake").string());
    const Outcome failed = mud_in(temp.path, {"doctor"});
    CHECK(failed.code == 1);
    CHECK(contains(failed.out, "fail  cmake     MUD_CMAKE is set to " +
                                   (temp.path / "no-such-cmake").string() +
                                   ", which is not an executable file; fix: "));
    CHECK(failed.err ==
          "error: building is not possible until the checks marked `fail` are fixed\n");
  }
  SUBCASE("a home folder that does not exist yet is fine") {
    test::ScopedEnv fresh("MUD_HOME", (temp.path / "fresh").string());
    const Outcome outcome_fresh = mud_in(temp.path, {"doctor"});
    CHECK(outcome_fresh.code == 0);
    CHECK(contains(outcome_fresh.out, "does not exist yet"));
    CHECK(test::names_in(temp.path / "fresh") == std::vector<std::string>{"toolchain"});
  }
  CHECK(contains(usage_error(temp.path, {"doctor", "now"}), "unexpected argument `now`"));
}

TEST_CASE("cli: install needs a prefix, and is of one profile") {
  test::TempDir temp;
  CHECK(contains(usage_error(temp.path, {"install"}),
                 "`mud install` needs `--prefix <folder>`, where to install to"));
  CHECK(contains(usage_error(temp.path, {"install", "--prefix", "out", "--profile", "dev",
                                         "--profile", "release"}),
                 "`--profile` can be given once"));
  CHECK(contains(usage_error(temp.path, {"install", "--release", "--prefix", "out"}),
                 "`--release` cannot be used with `mud install`"));
}

TEST_CASE("cli: completions prints a script made from the command table") {
  test::TempDir temp;
  const std::vector<std::string> all = {"new",    "init",   "build", "run",    "test",
                                        "clean",  "add",    "remove", "update", "tree",
                                        "install", "search", "info",   "doctor", "completions", "help"};
  for (const std::string shell : {"bash", "zsh", "fish", "powershell"}) {
    CAPTURE(shell);
    const Outcome outcome = mud_in(temp.path, {"completions", shell});
    CHECK(outcome.code == 0);
    CHECK(outcome.err == "");
    for (const std::string& command : all) {
      CHECK(contains(outcome.out, command));
    }
    // A command's own flags, a help topic, and the shells.
    for (const std::string word : {"lib", "no-agents", "why", "sha256", "release", "all",
                                   "existing-cmake", "powershell"}) {
      CAPTURE(word);
      CHECK(contains(outcome.out, word));
    }
  }
  CHECK(contains(mud_in(temp.path, {"completions", "bash"}).out,
                 "    tree) words=\"--why -v --verbose -q --quiet -C --help --version\" ;;\n"));
  CHECK(contains(usage_error(temp.path, {"completions"}), "needs a shell"));
  CHECK(contains(usage_error(temp.path, {"completions", "tcsh"}),
                 "unknown shell `tcsh`\n  help: choose one of bash, zsh, fish and powershell"));
}

TEST_CASE("cli: new --lib and init --lib refuse a name that CMake has for itself") {
  test::TempDir temp;
  const std::string err = usage_error(temp.path, {"new", "test", "--lib"});
  CHECK(contains(err, "cannot use `test` for a library: CMake has a target of that name"));
  CHECK_FALSE(fs::exists(temp.path / "test"));
  CHECK(contains(usage_error(temp.path, {"init", "--lib", "--name", "all"}), "--name"));
  CHECK(mud_in(temp.path, {"new", "test"}).code == 0);
}

TEST_CASE("cli: a library is shown by its title, with what it is and its versions") {
  test::TempDir temp;
  const fs::path library = temp.path / "index" / "libraries" / "delta";
  const std::string rev = "rev = \"0123456789abcdef0123456789abcdef01234567\"\n";
  test::put(library / "library.toml",
            "name = \"delta\"\ntitle = \"My amazing library #69\"\ndescription = \"Amazes\"\n"
            "licence = \"MIT\"\ngit = \"https://example.org/team/delta\"\n");
  test::put(library / "versions" / "1.9" / "source.toml", "version = \"1.9\"\n" + rev);
  test::put(library / "versions" / "1.10" / "source.toml", "version = \"1.10\"\n" + rev);
  test::put(library / "versions" / "2.0" / "source.toml",
            "version = \"2.0\"\nwithdrawn = \"it breaks\"\n" + rev);
  test::ScopedEnv registry("MUD_REGISTRY", (temp.path / "index").string());

  for (const char* text : {"AMAZING", "amazes", "delta"}) {
    CHECK(mud_in(temp.path, {"search", text}).out ==
          "delta  1.10  cmake     My amazing library #69: Amazes\n");
  }
  const std::string info = mud_in(temp.path, {"info", "delta"}).out;
  CHECK(info.starts_with("delta 1.10 (My amazing library #69)\n  about     Amazes\n  licence   MIT\n"
                         "  versions  2.0 (withdrawn), 1.10, 1.9\n"));
  const std::string old = mud_in(temp.path, {"info", "delta@2.0"}).out;
  CHECK(old.starts_with("delta 2.0 (My amazing library #69)\n"));
  CHECK(contains(old, "  withdrawn it breaks\n"));
  CHECK(contains(usage_error(temp.path, {"info", "delta@3"}),
                 "the index has no version 3 of `delta`\n  help: `mud info delta` lists those it has"));
}

#include "doctest/doctest.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../util/test_support.hpp"
#include "source/source.hpp"
#include "spec/spec.hpp"
#include "store/store.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

#ifndef _WIN32

// Guards tests that wait on a lock or child process against hanging forever.
struct Watchdog {
  Watchdog() { alarm(120); }
  ~Watchdog() { alarm(0); }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;
};

struct Pipe {
  int read_end = -1;
  int write_end = -1;

  Pipe() {
    int ends[2] = {-1, -1};
    if (pipe(ends) == 0) {
      read_end = ends[0];
      write_end = ends[1];
    }
  }
  ~Pipe() {
    if (read_end >= 0) close(read_end);
    if (write_end >= 0) close(write_end);
  }
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;

  void send(char byte) const { (void)!write(write_end, &byte, 1); }

  bool silent_for(int milliseconds) const {
    pollfd waiting = {read_end, POLLIN, 0};
    return poll(&waiting, 1, milliseconds) == 0;
  }

  char receive() const {
    char byte = 0;
    if (silent_for(60000) || read(read_end, &byte, 1) != 1) {
      return 0;
    }
    return byte;
  }
};

class Child {
public:
  template <class Body> explicit Child(Body&& body) {
    std::fflush(nullptr);
    pid_ = fork();
    if (pid_ == 0) {
      body();
      _exit(0);
    }
  }
  ~Child() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      wait();
    }
  }
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  bool wait() {
    if (pid_ < 0) {
      return false;
    }
    int status = -1;
    while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
    }
    pid_ = -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }

private:
  pid_t pid_ = -1;
};

#endif // _WIN32

// file:///C:/... on Windows.
std::string file_url(const fs::path& path) {
  return (test::on_windows ? "file:///" : "file://") + path.generic_string();
}

#ifdef _WIN32
constexpr const char* null_device = "NUL";
#else
constexpr const char* null_device = "/dev/null";
#endif

std::string trim_newline(std::string text) {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

template <class T> std::string error_of(const mud::Result<T>& res) {
  return res.has_value() ? std::string() : res.error().message;
}

// Runs git in a test fixture repository without touching user/system git config or GPG signing.
std::string run_git(const fs::path& repo, std::vector<std::string> args) {
  mud::Command cmd;
  cmd.program = "git";
  cmd.args = {"-c", "user.name=Test",       "-c", "user.email=test@example.com",
              "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false",
              "-c", "core.autocrlf=false",  "-c", "init.templateDir=",
              "-c", "protocol.file.allow=always"};
  cmd.args.insert(cmd.args.end(), args.begin(), args.end());
  cmd.cwd = repo;
  cmd.env["GIT_CONFIG_NOSYSTEM"] = "1";
  cmd.env["GIT_CONFIG_GLOBAL"] = null_device;
  cmd.env["GIT_TERMINAL_PROMPT"] = "0";
  for (const char* var : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
                          "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_COMMON_DIR"}) {
    cmd.env[var] = "";
  }
  auto res = mud::capture(cmd);
  REQUIRE_MESSAGE(res.has_value(), error_of(res));
  REQUIRE_MESSAGE(res->exit_code == 0, (res->err + res->out));
  return trim_newline(res->out);
}

// Creates a fresh git repository with the given default branch name.
fs::path init_repo(const fs::path& dir, const std::string& default_branch = "main") {
  fs::create_directories(dir);
  run_git(dir, {"init", "-q"});
  run_git(dir, {"symbolic-ref", "HEAD", "refs/heads/" + default_branch});
  return dir;
}

std::string commit_file(const fs::path& repo, const std::string& rel_path,
                        const std::string& content, const std::string& message) {
  test::put(repo / rel_path, content);
  run_git(repo, {"add", rel_path});
  run_git(repo, {"commit", "-q", "-m", message});
  return run_git(repo, {"rev-parse", "HEAD"});
}

void make_tar_gz(const fs::path& archive, const fs::path& cwd,
                 const std::vector<std::string>& entries) {
  mud::Command cmd;
  cmd.program = test::tar_program();
  cmd.args = {"-czf", archive.string()};
  cmd.args.insert(cmd.args.end(), entries.begin(), entries.end());
  cmd.cwd = cwd;
  auto res = mud::capture(cmd);
  REQUIRE_MESSAGE(res.has_value(), error_of(res));
  REQUIRE_MESSAGE(res->exit_code == 0, res->err);
}

void check_single_line_error(const mud::Error& err, std::string_view url) {
  CHECK(err.exit_code == mud::exit_failure);
  CHECK(err.message.find(url) != std::string::npos);
  CHECK(err.message.find('\n') == std::string::npos);
  CHECK(err.message.find('\r') == std::string::npos);
  CHECK_FALSE(err.message.ends_with("."));
}

} // namespace

TEST_CASE("check_pinned_commit: the commit is what its ref names, by the repository's word") {
  test::TempDir temp;
  const fs::path repo = init_repo(temp.path / "repo", "trunk");
  const std::string c1 = commit_file(repo, "version.txt", "1\n", "first");
  const std::string c2 = commit_file(repo, "version.txt", "2\n", "second");
  run_git(repo, {"tag", "v1", c1});
  run_git(repo, {"tag", "-a", "v2", "-m", "release 2", c2});
  const std::string tag_object = run_git(repo, {"rev-parse", "v2"});
  run_git(repo, {"checkout", "-q", "-b", "side", c1});
  const std::string side = commit_file(repo, "side.txt", "1\n", "side");
  // What a host keeps of a fork's: served by its hash, on no branch and no tag.
  run_git(repo, {"checkout", "-q", "--detach", c2});
  const std::string fork = commit_file(repo, "fork.txt", "1\n", "fork");
  run_git(repo, {"update-ref", "refs/pull/1/head", fork});
  run_git(repo, {"checkout", "-q", "trunk"});
  run_git(repo, {"config", "uploadpack.allowAnySHA1InWant", "true"});
  run_git(repo, {"config", "uploadpack.allowFilter", "true"});
  const std::string none(40, 'e');

  const struct {
    std::string kind;
    std::string ref;
    std::string commit;
    bool good;
  } rows[] = {
      {"tag", "v1", c1, true},          {"tag", "v1", c2, false},
      {"tag", "v2", c2, true},          {"tag", "v2", tag_object, false},
      {"tag", "v3", c1, false},         {"tag", "side", side, false},
      {"branch", "trunk", c2, true},    {"branch", "trunk", c1, true},
      {"branch", "trunk", side, false}, {"branch", "trunk", fork, false},
      {"branch", "v1", c1, false},      {"branch", "gone", c1, false},
      {"", "", c2, true},               {"", "", c1, true},
      {"", "", side, false},            {"", "", none, false},
      {"rev", c1, c1, true},            {"rev", side, side, true},
      {"rev", fork, fork, false},       {"rev", none, none, false},
  };
  for (const auto& row : rows) {
    CAPTURE(row.kind + " " + row.ref + " " + row.commit);
    mud::Pin pin;
    pin.kind = mud::Pin::Kind::git;
    pin.url = file_url(repo);
    pin.ref_kind = row.kind;
    pin.ref = row.ref;
    pin.commit = row.commit;
    const auto checked = mud::check_pinned_commit(pin);
    CHECK(checked.has_value() == row.good);
    if (!checked) {
      CHECK(checked.error().exit_code == mud::exit_usage);
      CHECK(checked.error().message.find(row.commit) != std::string::npos);
    }
  }
  // A repository that cannot be asked confirms nothing.
  mud::Pin away;
  away.kind = mud::Pin::Kind::git;
  away.url = file_url(temp.path / "away");
  away.ref_kind = "tag";
  away.ref = "v1";
  away.commit = c1;
  const auto unasked = mud::check_pinned_commit(away);
  REQUIRE_FALSE(unasked);
  CHECK(unasked.error().exit_code == mud::exit_failure);
}

TEST_CASE("resolve_git resolves tag, annotated tag, branch, default branch, and rev") {
  test::TempDir temp;
  const fs::path repo = init_repo(temp.path / "repo", "trunk");
  const std::string c1 = commit_file(repo, "version.txt", "1\n", "first");
  const std::string c2 = commit_file(repo, "version.txt", "2\n", "second");
  run_git(repo, {"tag", "v1.0", c1});
  run_git(repo, {"tag", "-a", "v2.0", "-m", "release 2", c2});
  const std::string tag_obj = run_git(repo, {"rev-parse", "v2.0"});
  REQUIRE(tag_obj != c2);

  run_git(repo, {"checkout", "-q", "-b", "feature/alpha", c1});
  const std::string c3 = commit_file(repo, "alpha.txt", "alpha\n", "alpha");
  run_git(repo, {"checkout", "-q", "trunk"});

  const std::string url = file_url(repo);

  // Lightweight tag.
  auto tag = mud::resolve_git({url, "tag", "v1.0"});
  REQUIRE_MESSAGE(tag.has_value(), error_of(tag));
  CHECK(tag->kind == mud::Pin::Kind::git);
  CHECK(tag->url == url);
  CHECK(tag->ref_kind == "tag");
  CHECK(tag->ref == "v1.0");
  CHECK(tag->commit == c1);

  // Annotated tag must peel to the commit, not the tag object SHA.
  auto annotated = mud::resolve_git({url, "tag", "v2.0"});
  REQUIRE_MESSAGE(annotated.has_value(), error_of(annotated));
  CHECK(annotated->commit == c2);
  CHECK(annotated->commit != tag_obj);

  // Branch.
  auto branch = mud::resolve_git({url, "branch", "feature/alpha"});
  REQUIRE_MESSAGE(branch.has_value(), error_of(branch));
  CHECK(branch->ref_kind == "branch");
  CHECK(branch->ref == "feature/alpha");
  CHECK(branch->commit == c3);

  // Default branch (non-standard name `trunk`).
  auto def = mud::resolve_git({url, "", ""});
  REQUIRE_MESSAGE(def.has_value(), error_of(def));
  CHECK(def->ref_kind.empty());
  CHECK(def->ref.empty());
  CHECK(def->commit == c2);

  // Rev: returned as-is without calling git or touching the URL (upper-case rev -> lower commit).
  const std::string upper_rev = "4F1C2AB3D05E6F7A8B9C0D1E2F3A4B5C6D7E8F90";
  const std::string lower_rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
  test::ScopedEnv no_path("PATH", "");
  auto rev = mud::resolve_git({"file:///does/not/exist", "rev", upper_rev});
  REQUIRE_MESSAGE(rev.has_value(), error_of(rev));
  CHECK(rev->ref_kind == "rev");
  CHECK(rev->ref == upper_rev);
  CHECK(rev->commit == lower_rev);
}

TEST_CASE("resolve_git reports missing tags and branches with up to ten existing refs") {
  test::TempDir temp;
  const fs::path repo = init_repo(temp.path / "repo", "main");
  const std::string c1 = commit_file(repo, "a.txt", "a\n", "init");

  // Create 12 tags so the cap of 10 is exercised.
  for (int i = 1; i <= 12; ++i) {
    const std::string name = std::string("t") + (i < 10 ? "0" : "") + std::to_string(i);
    run_git(repo, {"tag", name, c1});
  }
  run_git(repo, {"branch", "dev", c1});
  run_git(repo, {"branch", "release", c1});

  const std::string url = file_url(repo);

  auto missing_tag = mud::resolve_git({url, "tag", "v99"});
  REQUIRE_FALSE(missing_tag.has_value());
  check_single_line_error(missing_tag.error(), url);
  CHECK(missing_tag.error().message.find("v99") != std::string::npos);
  CHECK(missing_tag.error().help.find("t01") != std::string::npos);
  CHECK(missing_tag.error().help.find("t10") != std::string::npos);
  CHECK(missing_tag.error().help.find("t11") == std::string::npos);
  CHECK(missing_tag.error().help.find("t12") == std::string::npos);

  auto missing_branch = mud::resolve_git({url, "branch", "nonexistent"});
  REQUIRE_FALSE(missing_branch.has_value());
  check_single_line_error(missing_branch.error(), url);
  CHECK(missing_branch.error().message.find("nonexistent") != std::string::npos);
  CHECK(missing_branch.error().help.find("dev") != std::string::npos);
  CHECK(missing_branch.error().help.find("main") != std::string::npos);
  CHECK(missing_branch.error().help.find("release") != std::string::npos);
}

TEST_CASE("resolve_git reports unreachable URL, empty repo HEAD, and missing git") {
  test::TempDir temp;
  const std::string bad_url = file_url(temp.path / "no-such-repo");

  auto unreachable = mud::resolve_git({bad_url, "tag", "v1"});
  REQUIRE_FALSE(unreachable.has_value());
  check_single_line_error(unreachable.error(), bad_url);

  const fs::path empty_repo = init_repo(temp.path / "empty", "main");
  const std::string empty_url = file_url(empty_repo);
  auto no_head = mud::resolve_git({empty_url, "", ""});
  REQUIRE_FALSE(no_head.has_value());
  check_single_line_error(no_head.error(), empty_url);

  // Missing git on PATH: error names git and URL, help gives the platform install command.
  test::ScopedEnv no_path("PATH", "");
  auto no_git = mud::resolve_git({bad_url, "branch", "main"});
  REQUIRE_FALSE(no_git.has_value());
  check_single_line_error(no_git.error(), bad_url);
  CHECK(no_git.error().message.find("git") != std::string::npos);
  CHECK_FALSE(no_git.error().help.empty());
#if defined(__APPLE__)
  CHECK(no_git.error().help.find("xcode-select") != std::string::npos);
#elif defined(_WIN32)
  CHECK(no_git.error().help.find("winget") != std::string::npos);
#else
  CHECK(no_git.error().help.find("git") != std::string::npos);
#endif
}

TEST_CASE("pin_archive hashes a file:// archive and reports unreachable URLs") {
  test::TempDir temp;
  const fs::path archive = temp.path / "pkg-1.0.zip";
  test::put(archive, test::make_zip({{"pkg-1.0/hello.txt", "hello\n"}}));
  const auto expected_hash = mud::sha256_file(archive);
  REQUIRE(expected_hash.has_value());

  const std::string url = file_url(archive);
  auto pinned = mud::pin_archive(url);
  REQUIRE_MESSAGE(pinned.has_value(), error_of(pinned));
  CHECK(pinned->kind == mud::Pin::Kind::url);
  CHECK(pinned->url == url);
  CHECK(pinned->sha256 == *expected_hash);
  CHECK(pinned->ref_kind.empty());
  CHECK(pinned->commit.empty());

  const std::string missing_url = file_url(temp.path / "missing.tar.gz");
  auto failed = mud::pin_archive(missing_url);
  REQUIRE_FALSE(failed.has_value());
  check_single_line_error(failed.error(), missing_url);
}

TEST_CASE("ensure_source fetches git commits, non-tip commits, strips .git, skips submodules, and preserves EOL") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};

  // Small submodule repo to verify submodules are not fetched.
  const fs::path sub_repo = init_repo(temp.path / "sub", "main");
  commit_file(sub_repo, "sub.txt", "submodule content\n", "sub init");

  const fs::path repo = init_repo(temp.path / "repo", "main");
  const std::string c1 = commit_file(repo, "data.txt", "line1\r\nline2\r\n", "first with crlf");
  commit_file(repo, "lf.txt", "a\nb\n", "second");
  run_git(repo, {"submodule", "add", "-q", file_url(sub_repo), "third_party/sub"});
  run_git(repo, {"commit", "-q", "-m", "add submodule"});
  const std::string c_mid = run_git(repo, {"rev-parse", "HEAD"});
  const std::string c_tip = commit_file(repo, "data.txt", "tip\n", "tip");
  run_git(repo, {"tag", "-a", "v1", "-m", "annotated", c_tip});

  const std::string url = file_url(repo);

  // 1. Fetch a commit that is not a branch tip (c1), with core.autocrlf=true in the user env
  //    to prove end-of-line conversion is forced off.
  {
    test::ScopedEnv crlf_env("GIT_CONFIG_PARAMETERS", "'core.autocrlf=true'");
    auto rev_pin = mud::resolve_git({url, "rev", c1});
    REQUIRE(rev_pin.has_value());
    auto src = mud::ensure_source(layout, "mylib", *rev_pin);
    REQUIRE_MESSAGE(src.has_value(), error_of(src));
    CHECK(src->fetched);
    CHECK(src->dir == layout.source_dir("mylib", *rev_pin));
    CHECK(test::get(src->dir / "data.txt") == "line1\r\nline2\r\n");
    CHECK_FALSE(fs::exists(fs::symlink_status(src->dir / ".git")));
    CHECK_FALSE(fs::exists(src->dir / "lf.txt"));
  }

  // 2. Fetch an untagged non-tip commit (c_mid) under protocol.version=0 so the remote rejects
  //    direct unadvertised SHA wants and the full-fetch fallback is exercised, and check
  //    submodules are not fetched.
  {
    test::ScopedEnv proto0("GIT_CONFIG_PARAMETERS", "'protocol.version=0'");
    auto mid_pin = mud::resolve_git({url, "rev", c_mid});
    REQUIRE(mid_pin.has_value());
    auto src = mud::ensure_source(layout, "mylib", *mid_pin);
    REQUIRE_MESSAGE(src.has_value(), error_of(src));
    CHECK(src->fetched);
    CHECK(fs::is_regular_file(src->dir / ".gitmodules"));
    CHECK_FALSE(fs::exists(src->dir / "third_party" / "sub" / "sub.txt"));
    CHECK(test::get(src->dir / "lf.txt") == "a\nb\n");
    CHECK_FALSE(fs::exists(fs::symlink_status(src->dir / ".git")));
  }

  // 3. Fetch via annotated tag.
  {
    auto tag_pin = mud::resolve_git({url, "tag", "v1"});
    REQUIRE(tag_pin.has_value());
    auto src = mud::ensure_source(layout, "mylib", *tag_pin);
    REQUIRE_MESSAGE(src.has_value(), error_of(src));
    CHECK(src->fetched);
    CHECK(test::get(src->dir / "data.txt") == "tip\n");
    CHECK_FALSE(fs::exists(fs::symlink_status(src->dir / ".git")));
  }

  // 4. Fetch via branch.
  {
    run_git(repo, {"checkout", "-q", "-b", "alt", c1});
    const std::string c_alt = commit_file(repo, "alt.txt", "alt\n", "alt branch");
    auto branch_pin = mud::resolve_git({url, "branch", "alt"});
    REQUIRE(branch_pin.has_value());
    CHECK(branch_pin->commit == c_alt);
    auto src = mud::ensure_source(layout, "mylib", *branch_pin);
    REQUIRE_MESSAGE(src.has_value(), error_of(src));
    CHECK(src->fetched);
    CHECK(test::get(src->dir / "alt.txt") == "alt\n");
    CHECK_FALSE(fs::exists(fs::symlink_status(src->dir / ".git")));
  }

  // No staging folders left behind in src/.
  for (const std::string& entry : test::names_in(layout.src())) {
    CHECK(entry.find(".tmp-") == std::string::npos);
  }
}

TEST_CASE("a git source has the line ends its own attributes ask for, and is else as committed") {
  test::TempDir temp;
  struct File {
    std::string name;
    std::string committed;
    std::string checked_out;
  };
  const auto same = [](const std::string& name, const std::string& content) {
    return File{name, content, content};
  };
  const std::vector<File> files = {
      same("a.c", "int a = 1;\n"),
      {"run.bat", "echo 1\n", "echo 1\r\n"},
      same("mixed.txt", "1\r\n2\n"),
      same("auto.md", "1\n"),
      same("id.h", "// $Id$\n"),
      same("wide.rc", "1\n"),
      same("version.txt", "$Format:%H$\n"),
      {"deep/b.c", "int b = 1;\n", "int b = 1;\r\n"},
      same("deep/dos.c", "int c = 1;\r\n"),
      same("deep/data", std::string("\0\n", 2)),
      same("deep/raw.bat", "echo 1\n")};
  const std::string attributes = "*.c filter=swap\n*.bat text eol=crlf\nmixed.txt text\n"
                                 "*.h ident\n*.rc text working-tree-encoding=UTF-16LE\n"
                                 "version.txt export-subst\n*.md text=auto\n";
  // The attributes come last, so that what is committed is what is written here.
  const auto fill = [&](const fs::path& repo) {
    for (const File& file : files) {
      commit_file(repo, file.name, file.committed, file.name);
    }
    commit_file(repo, "deep/.gitattributes",
                "* text=auto eol=crlf filter=swap ident\nraw.bat -text\n", "deep");
    return commit_file(repo, ".gitattributes", attributes, "attributes");
  };
  const fs::path sub = init_repo(temp.path / "sub");
  fill(sub);
  const fs::path repo = init_repo(temp.path / "repo");
  fill(repo);
  run_git(repo, {"submodule", "add", "-q", file_url(sub), "sub"});
  run_git(repo, {"commit", "-q", "-m", "submodule"});
  const std::string commit = run_git(repo, {"rev-parse", "HEAD"});

  test::put(temp.path / "settings",
            "[filter \"swap\"]\n\tsmudge = sed s/1/7/\n\tclean = cat\n\trequired = true\n"
            "[core]\n\tautocrlf = true\n\teol = crlf\n\tattributesFile = " +
                (temp.path / "attributes").generic_string() + "\n[attr]\n\ttree = nothing\n");
  test::put(temp.path / "attributes", "* filter=swap ident text eol=crlf\n");
  const test::ScopedEnv settings("GIT_CONFIG_GLOBAL", (temp.path / "settings").string());

  const auto check = [&](const fs::path& dir) {
    for (const File& file : files) {
      CAPTURE((dir / file.name).string());
      CHECK(test::get(dir / file.name) == file.checked_out);
    }
    CHECK(test::get(dir / ".gitattributes") == attributes);
  };
  auto pin = mud::resolve_git({file_url(repo), "rev", commit});
  REQUIRE(pin.has_value());
  pin->submodules.all = true;
  const auto source = mud::ensure_source(mud::Layout{temp.path / "home"}, "lib", *pin);
  REQUIRE_MESSAGE(source.has_value(), error_of(source));
  check(source->dir);
  check(source->dir / "sub");

  // The index too, whole or a folder of a repository.
  const auto any = [](std::string_view) { return true; };
  const auto whole = mud::fetch_git_folder(file_url(repo), "", "", {"/*"}, any, temp.path / "whole");
  REQUIRE_MESSAGE(whole.has_value(), error_of(whole));
  CHECK(*whole == commit);
  check(temp.path / "whole");
  const auto folder = mud::fetch_git_folder(file_url(repo), "main", "deep", {"/b.c", "/raw.bat"}, any,
                                            temp.path / "deep");
  REQUIRE_MESSAGE(folder.has_value(), error_of(folder));
  CHECK(test::get(temp.path / "deep" / "b.c") == "int b = 1;\r\n");
  CHECK(test::get(temp.path / "deep" / "raw.bat") == "echo 1\n");
}

TEST_CASE("unfetched_submodules lists the empty folders of submodules, nested ones too") {
  test::TempDir temp;
  const fs::path dir = temp.path;
  CHECK(mud::unfetched_submodules(dir).empty());
  test::put(dir / ".gitmodules", "[submodule \"a\"]\n\tpath = deps/a\n\turl = ../a\n"
                                 "[submodule \"b\"]\r\n\tpath=b\r\n[submodule \"gone\"]\n"
                                 "\tpath = gone\n[submodule \"up\"]\n\tpath = ../up\n");
  fs::create_directories(dir / "deps" / "a");
  fs::create_directories(dir / "empty");
  test::put(dir / "b" / ".gitmodules", "[submodule \"c\"]\n\tpath = c\n");
  fs::create_directories(dir / "b" / "c");
  CHECK(mud::unfetched_submodules(dir) == std::vector<std::string>{"b/c", "deps/a"});
}

TEST_CASE("lfs_pointer names a file that Git LFS holds elsewhere") {
  test::TempDir temp;
  const std::string pointer = "version https://git-lfs.github.com/spec/v1\noid sha256:" +
                              std::string(64, 'a') + "\nsize 12345\n";
  test::put(temp.path / "data" / "b.bin", pointer);
  test::put(temp.path / "data" / "a.bin", "the file itself\n");
  CHECK(mud::lfs_pointer(temp.path).empty()); // only text, without the attribute
  test::put(temp.path / "data" / ".gitattributes", "*.bin filter=lfs diff=lfs merge=lfs -text\n");
  CHECK(mud::lfs_pointer(temp.path) == "data/b.bin");
  fs::remove(temp.path / "data" / "b.bin");
  CHECK(mud::lfs_pointer(temp.path).empty());
}

TEST_CASE("ensure_source rejects missing or non-commit git SHAs and unreachable git URLs") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};
  const fs::path repo = init_repo(temp.path / "repo", "main");
  const std::string c1 = commit_file(repo, "a.txt", "a\n", "init");
  run_git(repo, {"tag", "-a", "v1", "-m", "annotated", c1});
  const std::string tag_obj = run_git(repo, {"rev-parse", "v1"});
  const std::string url = file_url(repo);

  // Missing commit SHA.
  mud::Pin missing_commit;
  missing_commit.kind = mud::Pin::Kind::git;
  missing_commit.url = url;
  missing_commit.ref_kind = "rev";
  missing_commit.ref = "0123456789abcdef0123456789abcdef01234567";
  missing_commit.commit = missing_commit.ref;
  auto res_missing = mud::ensure_source(layout, "bad", missing_commit);
  REQUIRE_FALSE(res_missing.has_value());
  check_single_line_error(res_missing.error(), url);
  CHECK_FALSE(fs::exists(layout.source_dir("bad", missing_commit)));

  // Annotated tag object SHA passed as commit (not a commit).
  mud::Pin tag_as_commit;
  tag_as_commit.kind = mud::Pin::Kind::git;
  tag_as_commit.url = url;
  tag_as_commit.ref_kind = "rev";
  tag_as_commit.ref = tag_obj;
  tag_as_commit.commit = tag_obj;
  auto res_tag = mud::ensure_source(layout, "badtag", tag_as_commit);
  REQUIRE_FALSE(res_tag.has_value());
  check_single_line_error(res_tag.error(), url);
  CHECK_FALSE(fs::exists(layout.source_dir("badtag", tag_as_commit)));

  // Unreachable URL.
  const std::string bad_url = file_url(temp.path / "gone");
  mud::Pin unreachable;
  unreachable.kind = mud::Pin::Kind::git;
  unreachable.url = bad_url;
  unreachable.commit = c1;
  auto res_unreachable = mud::ensure_source(layout, "gone", unreachable);
  REQUIRE_FALSE(res_unreachable.has_value());
  check_single_line_error(res_unreachable.error(), bad_url);

  // Missing git when source is not cached yet.
  {
    test::ScopedEnv no_path("PATH", "");
    mud::Pin uncached;
    uncached.kind = mud::Pin::Kind::git;
    uncached.url = url;
    uncached.commit = c1;
    auto res_no_git = mud::ensure_source(layout, "nogit", uncached);
    REQUIRE_FALSE(res_no_git.has_value());
    check_single_line_error(res_no_git.error(), url);
    CHECK(res_no_git.error().message.find("git") != std::string::npos);
    CHECK_FALSE(res_no_git.error().help.empty());
  }

  if (fs::exists(layout.src())) {
    CHECK(test::names_in(layout.src()).empty());
  }
}

TEST_CASE("ensure_source fetches archives, strips single top-level folder, and checks sha256") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};

  // 1. .tar.gz with a single top-level folder -> stripped so contents are at the source root.
  const fs::path tar_src = temp.path / "tar-src";
  test::put(tar_src / "libfoo-1.2" / "CMakeLists.txt", "project(foo)\n");
  test::put(tar_src / "libfoo-1.2" / "src" / "foo.cpp", "int foo() { return 1; }\n");
  const fs::path tar_file = temp.path / "libfoo-1.2.tar.gz";
  make_tar_gz(tar_file, tar_src, {"libfoo-1.2"});

  auto tar_pin = mud::pin_archive(file_url(tar_file));
  REQUIRE(tar_pin.has_value());
  auto unpacked_tar = mud::ensure_source(layout, "foo", *tar_pin);
  REQUIRE_MESSAGE(unpacked_tar.has_value(), error_of(unpacked_tar));
  CHECK(unpacked_tar->fetched);
  CHECK(unpacked_tar->dir == layout.source_dir("foo", *tar_pin));
  CHECK(test::names_in(unpacked_tar->dir) == std::vector<std::string>{"CMakeLists.txt", "src"});
  CHECK(test::get(unpacked_tar->dir / "src" / "foo.cpp") == "int foo() { return 1; }\n");

  // 2. .zip with multiple top-level entries -> kept as-is, no stripping.
  const fs::path zip_file = temp.path / "flat.zip";
  test::put(zip_file, test::make_zip({
                          {"CMakeLists.txt", "project(flat)\n"},
                          {"include/flat.hpp", "#pragma once\n"},
                      }));
  auto zip_pin = mud::pin_archive(file_url(zip_file));
  REQUIRE(zip_pin.has_value());
  auto unpacked_zip = mud::ensure_source(layout, "flat", *zip_pin);
  REQUIRE_MESSAGE(unpacked_zip.has_value(), error_of(unpacked_zip));
  CHECK(unpacked_zip->fetched);
  CHECK(test::names_in(unpacked_zip->dir) == std::vector<std::string>{"CMakeLists.txt", "include"});

  // 2b. .zip with a single top-level file (not a folder) -> kept as-is.
  const fs::path single_file_zip = temp.path / "onefile.zip";
  test::put(single_file_zip, test::make_zip({{"only.hpp", "#pragma once\n"}}));
  auto single_pin = mud::pin_archive(file_url(single_file_zip));
  REQUIRE(single_pin.has_value());
  auto unpacked_single = mud::ensure_source(layout, "onefile", *single_pin);
  REQUIRE_MESSAGE(unpacked_single.has_value(), error_of(unpacked_single));
  CHECK(test::names_in(unpacked_single->dir) == std::vector<std::string>{"only.hpp"});

  // 3. Wrong SHA-256 -> error naming the URL, download deleted, nothing left in src/.
  mud::Pin wrong_hash = *tar_pin;
  wrong_hash.sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
  auto bad_hash = mud::ensure_source(layout, "wrong", wrong_hash);
  REQUIRE_FALSE(bad_hash.has_value());
  check_single_line_error(bad_hash.error(), wrong_hash.url);
  CHECK_FALSE(fs::exists(layout.source_dir("wrong", wrong_hash)));

  // 4. Unreachable archive URL.
  mud::Pin missing_url;
  missing_url.kind = mud::Pin::Kind::url;
  missing_url.url = file_url(temp.path / "absent.tar.gz");
  missing_url.sha256 = tar_pin->sha256;
  auto bad_url = mud::ensure_source(layout, "absent", missing_url);
  REQUIRE_FALSE(bad_url.has_value());
  check_single_line_error(bad_url.error(), missing_url.url);

  // 5. Corrupt archive whose SHA-256 matches -> unpack error names the URL, leaves nothing behind.
  const fs::path corrupt_file = temp.path / "corrupt.zip";
  test::put(corrupt_file, "not a zip archive");
  auto corrupt_pin = mud::pin_archive(file_url(corrupt_file));
  REQUIRE(corrupt_pin.has_value());
  auto bad_unpack = mud::ensure_source(layout, "corrupt", *corrupt_pin);
  REQUIRE_FALSE(bad_unpack.has_value());
  check_single_line_error(bad_unpack.error(), corrupt_pin->url);
  CHECK_FALSE(fs::exists(layout.source_dir("corrupt", *corrupt_pin)));

  // Only the three successful source folders exist in src/, each with the list of its files.
  CHECK(test::names_in(layout.src()).size() == 6);

  // One that was damaged since is fetched again: a file gone or cut short, in a folder that is
  // still read-only.
  for (const bool gone : {true, false}) {
    CAPTURE(gone);
    const fs::path folder = unpacked_tar->dir / "src";
    fs::permissions(folder, fs::perms::owner_write, fs::perm_options::add);
    fs::permissions(folder / "foo.cpp", fs::perms::owner_write, fs::perm_options::add);
    if (gone) {
      fs::remove(folder / "foo.cpp");
    } else {
      test::put(folder / "foo.cpp", "");
    }
    fs::permissions(folder, fs::perms::owner_write, fs::perm_options::remove);
    const auto again = mud::ensure_source(layout, "foo", *tar_pin);
    REQUIRE_MESSAGE(again.has_value(), error_of(again));
    CHECK(again->fetched);
    CHECK(test::get(folder / "foo.cpp") == "int foo() { return 1; }\n");
    CHECK_FALSE(mud::ensure_source(layout, "foo", *tar_pin)->fetched);
  }
}

TEST_CASE("ensure_source judges an archive's links where they are once its top folder is hoisted") {
  if (test::on_windows) {
    return; // the archive is made with the system tar from links on disk, a POSIX matter
  }
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};
  // `top/up -> ..` leads to the folder the archive is unpacked into, inside it; once `top` is
  // the source folder, it leads to the store's src/ and every other package's source.
  const fs::path src = temp.path / "hoist-src";
  test::put(src / "top" / "CMakeLists.txt", "project(top)\n");
  fs::create_directory_symlink("..", src / "top" / "up");
  fs::create_directory_symlink("../top/sub", src / "top" / "inside");
  fs::create_directory(src / "top" / "sub");
  const fs::path archive = temp.path / "hoist.tar.gz";
  make_tar_gz(archive, src, {"top"});

  auto pin = mud::pin_archive(file_url(archive));
  REQUIRE(pin.has_value());
  auto fetched = mud::ensure_source(layout, "hoist", *pin);
  REQUIRE_FALSE(fetched.has_value());
  check_single_line_error(fetched.error(), pin->url);
  CHECK(fetched.error().message.find("entry up is a symbolic link to ..") != std::string::npos);
  CHECK_FALSE(fs::exists(layout.source_dir("hoist", *pin)));

  // Without it the same archive is hoisted, and its link that stays in `top` is kept.
  fs::remove(src / "top" / "up");
  make_tar_gz(temp.path / "fine.tar.gz", src, {"top"});
  auto fine_pin = mud::pin_archive(file_url(temp.path / "fine.tar.gz"));
  REQUIRE(fine_pin.has_value());
  auto fine = mud::ensure_source(layout, "fine", *fine_pin);
  REQUIRE_MESSAGE(fine.has_value(), error_of(fine));
  CHECK(fs::is_symlink(fine->dir / "inside"));
}

TEST_CASE("ensure_source fetching twice is a no-op and needs neither remote nor git") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};
  const fs::path repo = init_repo(temp.path / "repo", "main");
  const std::string c1 = commit_file(repo, "hello.txt", "world\n", "init");
  run_git(repo, {"tag", "v1", c1});

  auto pin_tag = mud::resolve_git({file_url(repo), "tag", "v1"});
  REQUIRE(pin_tag.has_value());

  auto first = mud::ensure_source(layout, "hello", *pin_tag);
  REQUIRE_MESSAGE(first.has_value(), error_of(first));
  CHECK(first->fetched);
  CHECK(test::get(first->dir / "hello.txt") == "world\n");

  // Delete the remote repository and clear PATH: the second call must still succeed as a no-op.
  fs::remove_all(repo);
  test::ScopedEnv no_path("PATH", "");

  auto second = mud::ensure_source(layout, "hello", *pin_tag);
  REQUIRE_MESSAGE(second.has_value(), error_of(second));
  CHECK_FALSE(second->fetched);
  CHECK(second->dir == first->dir);
  CHECK(test::get(second->dir / "hello.txt") == "world\n");
  // Shared by every build, so read-only.
  CHECK(mud::is_read_only(second->dir));
  CHECK(mud::is_read_only(second->dir / "hello.txt"));

  // A different ref_kind pointing to the same (url, commit) has the same source_id and reuses it.
  mud::Pin pin_rev = *pin_tag;
  pin_rev.ref_kind = "rev";
  pin_rev.ref = c1;
  auto third = mud::ensure_source(layout, "hello", pin_rev);
  REQUIRE_MESSAGE(third.has_value(), error_of(third));
  CHECK_FALSE(third->fetched);
  CHECK(third->dir == first->dir);
}

#ifdef _WIN32

// Child processes of the test below.

// <home> <archive url> <sha256>: waits for the source lock, then uses what the holder fetched.
TEST_CHILD(source_waiter) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::url;
  pin.url = args.at(1);
  pin.sha256 = args.at(2);
  int waits = 0;
  auto res = mud::ensure_source(mud::Layout{args.at(0)}, "waitpkg", pin, [&] {
    ++waits;
    test::child_send('w');
  });
  const bool ok = res.has_value() && !res->fetched && waits == 1 &&
                  test::get(res->dir / "file.txt") == "from-holder\n";
  test::child_send(ok ? 'o' : '!');
  return 0;
}

// <home> <git url> <commit>: fetches it when the test says go.
TEST_CHILD(source_racer) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::git;
  pin.url = args.at(1);
  pin.commit = args.at(2);
  test::child_send('r');
  if (test::child_receive() != 'g') {
    return 1;
  }
  auto src = mud::ensure_source(mud::Layout{args.at(0)}, "race", pin);
  if (!src || test::get(src->dir / "lib.hpp") != "#pragma once\n" ||
      fs::exists(fs::symlink_status(src->dir / ".git"))) {
    test::child_send('!');
    return 1;
  }
  test::child_send(src->fetched ? 'F' : 'R');
  return 0;
}

#endif // _WIN32

TEST_CASE("two processes fetching the same source at once both succeed and fetch once") {
#ifdef _WIN32
  test::Watchdog watchdog;
#else
  Watchdog watchdog;
#endif
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};

  // Part 1: verify on_wait fires when the source lock is held, and the waiter reuses the folder.
  {
    const fs::path archive = temp.path / "wait.zip";
    test::put(archive, test::make_zip({{"wait-1/file.txt", "from-holder\n"}}));
    auto pin = mud::pin_archive(file_url(archive));
    REQUIRE(pin.has_value());

    const std::string folder_name = "waitpkg-" + mud::source_id(*pin);
    const fs::path lock_path = layout.locks() / ("src-" + folder_name + ".lock");
    auto held = mud::lock_file(lock_path);
    REQUIRE(held.has_value());

#ifdef _WIN32
    test::Child child("source_waiter", {layout.home.string(), pin->url, pin->sha256});
    test::Child& to_parent = child;
#else
    Pipe to_parent;
    Child child([&] {
      int waits = 0;
      auto res = mud::ensure_source(layout, "waitpkg", *pin, [&] {
        ++waits;
        to_parent.send('w');
      });
      const bool ok = res.has_value() && !res->fetched && waits == 1 &&
                      test::get(res->dir / "file.txt") == "from-holder\n";
      to_parent.send(ok ? 'o' : '!');
    });
#endif

    CHECK(to_parent.receive() == 'w');
    CHECK(to_parent.silent_for(150));

    // Populate the source directory atomically while holding the lock, then release.
    const fs::path stage = layout.src() / (folder_name + ".holder-tmp");
    test::put(stage / "file.txt", "from-holder\n");
    fs::rename(stage, layout.source_dir("waitpkg", *pin));
    REQUIRE(mud::make_read_only(layout.source_dir("waitpkg", *pin))); // as a fetch leaves it
    held->release();

    CHECK(to_parent.receive() == 'o');
    CHECK(child.wait());
  }

  // Part 2: two real processes race on ensure_source for the same git repository.
  {
    const fs::path repo = init_repo(temp.path / "race-repo", "main");
    const std::string c1 = commit_file(repo, "lib.hpp", "#pragma once\n", "init");
    auto pin = mud::resolve_git({file_url(repo), "", ""});
    REQUIRE(pin.has_value());
    REQUIRE(pin->commit == c1);

#ifdef _WIN32
    test::Child child("source_racer", {layout.home.string(), pin->url, pin->commit});
    const test::Child& ready = child;
    const test::Child& go = child;
    const test::Child& result = child;
#else
    Pipe ready;
    Pipe go;
    Pipe result;
    Child child([&] {
      ready.send('r');
      if (go.receive() != 'g') {
        _exit(1);
      }
      auto src = mud::ensure_source(layout, "race", *pin);
      if (!src || test::get(src->dir / "lib.hpp") != "#pragma once\n" ||
          fs::exists(fs::symlink_status(src->dir / ".git"))) {
        result.send('!');
        _exit(1);
      }
      result.send(src->fetched ? 'F' : 'R');
    });
#endif

    REQUIRE(ready.receive() == 'r');
    go.send('g');
    auto parent_src = mud::ensure_source(layout, "race", *pin);
    REQUIRE_MESSAGE(parent_src.has_value(), error_of(parent_src));
    CHECK(test::get(parent_src->dir / "lib.hpp") == "#pragma once\n");
    CHECK_FALSE(fs::exists(fs::symlink_status(parent_src->dir / ".git")));

    const char child_outcome = result.receive();
    CHECK(child.wait());
    REQUIRE((child_outcome == 'F' || child_outcome == 'R'));
    const bool child_fetched = child_outcome == 'F';
    // Exactly one process performed the fetch; the other waited and reused it.
    CHECK(parent_src->fetched != child_fetched);

    // No leftover .tmp-* staging directories.
    for (const std::string& entry : test::names_in(layout.src())) {
      CHECK(entry.find(".tmp-") == std::string::npos);
    }
  }
}

TEST_CASE("resolve_submodule_url resolves ./ and ../ against the parent's URL as git does") {
  struct Row {
    const char* parent;
    const char* url;
    const char* expected;
  };
  for (const Row& row : std::vector<Row>{
           {"https://github.com/grpc/grpc", "../grpc-proto.git",
            "https://github.com/grpc/grpc-proto.git"},
           {"https://github.com/grpc/grpc.git/", "../../other/x", "https://github.com/other/x"},
           {"https://github.com/grpc/grpc", "./sub", "https://github.com/grpc/grpc/sub"},
           {"git@github.com:grpc/grpc.git", "../x.git", "git@github.com:grpc/x.git"},
           {"git@github.com:grpc/grpc.git", "../../x.git", "git@github.com:x.git"},
           {"file:///tmp/repos/parent", "../sub", "file:///tmp/repos/sub"},
           {"/tmp/repos/parent", "../sub", "/tmp/repos/sub"},
           {"https://github.com/grpc/grpc", "https://example.com/abs.git",
            "https://example.com/abs.git"},
       }) {
    CAPTURE(row.parent);
    CAPTURE(row.url);
    auto resolved = mud::resolve_submodule_url(row.parent, row.url);
    REQUIRE_MESSAGE(resolved.has_value(), error_of(resolved));
    CHECK(*resolved == row.expected);
  }
  CHECK_FALSE(mud::resolve_submodule_url("https://github.com/grpc", "../../../x").has_value());
}

TEST_CASE("ensure_source fetches listed submodules at their gitlinks, all of them recursively, "
          "and names a path that is not a submodule") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};

  // leaf <- inner (third_party/leaf) ; outer has inner at third_party/inner and other at
  // third_party/other, the latter through a relative URL.
  const fs::path repos = temp.path / "repos";
  const fs::path leaf = init_repo(repos / "leaf");
  commit_file(leaf, "leaf.txt", "leaf\n", "leaf");
  const fs::path inner = init_repo(repos / "inner");
  commit_file(inner, "inner.txt", "inner\n", "inner");
  run_git(inner, {"submodule", "add", "-q", file_url(leaf), "third_party/leaf"});
  run_git(inner, {"commit", "-q", "-m", "add leaf"});
  const fs::path other = init_repo(repos / "other");
  commit_file(other, "other.txt", "old\n", "old");

  const fs::path outer = init_repo(repos / "outer");
  commit_file(outer, "outer.txt", "outer\n", "outer");
  run_git(outer, {"submodule", "add", "-q", file_url(inner), "third_party/inner"});
  run_git(outer, {"submodule", "add", "-q", file_url(other), "third_party/other"});
  run_git(outer, {"config", "-f", ".gitmodules", "submodule.third_party/other.url", "../other"});
  run_git(outer, {"add", ".gitmodules"});
  run_git(outer, {"commit", "-q", "-m", "add submodules"});
  const std::string outer_commit = run_git(outer, {"rev-parse", "HEAD"});
  // The submodule moves on; the fetch must still give the commit the parent records.
  commit_file(other, "other.txt", "new\n", "new");

  mud::Pin pin = *mud::resolve_git({file_url(outer), "rev", outer_commit});
  const auto no_git_folders = [](const fs::path& dir) {
    for (auto it = fs::recursive_directory_iterator(dir); it != fs::recursive_directory_iterator();
         ++it) {
      if (it->path().filename() == ".git") {
        return false;
      }
    }
    return true;
  };

  // Listed: only that one, and not its own submodules.
  pin.submodules.paths = {"third_party/other"};
  auto listed = mud::ensure_source(layout, "outer", pin);
  REQUIRE_MESSAGE(listed.has_value(), error_of(listed));
  CHECK(test::get(listed->dir / "third_party/other/other.txt") == "old\n");
  CHECK_FALSE(fs::exists(listed->dir / "third_party/inner/inner.txt"));
  CHECK(no_git_folders(listed->dir));

  // All, recursively: another source folder.
  pin.submodules = mud::Submodules{true, {}};
  auto all = mud::ensure_source(layout, "outer", pin);
  REQUIRE_MESSAGE(all.has_value(), error_of(all));
  CHECK(all->dir != listed->dir);
  CHECK(test::get(all->dir / "third_party/other/other.txt") == "old\n");
  CHECK(test::get(all->dir / "third_party/inner/inner.txt") == "inner\n");
  CHECK(test::get(all->dir / "third_party/inner/third_party/leaf/leaf.txt") == "leaf\n");
  CHECK(no_git_folders(all->dir));

  // None: the folder of a pin without submodules, as before.
  pin.submodules = {};
  auto none = mud::ensure_source(layout, "outer", pin);
  REQUIRE_MESSAGE(none.has_value(), error_of(none));
  CHECK_FALSE(fs::exists(none->dir / "third_party/other/other.txt"));

  // A path that is not a submodule of that commit.
  pin.submodules.paths = {"third_party/nope"};
  auto wrong = mud::ensure_source(layout, "outer", pin);
  REQUIRE_FALSE(wrong.has_value());
  CHECK(wrong.error().message.find("`third_party/nope` is not a submodule of") !=
        std::string::npos);
  CHECK(wrong.error().help.find("third_party/inner, third_party/other") != std::string::npos);
  CHECK_FALSE(fs::exists(layout.source_dir("outer", pin)));
  for (const std::string& entry : test::names_in(layout.src())) {
    CHECK(entry.find(".tmp-") == std::string::npos);
  }
}

TEST_CASE("path_fingerprint: names, sizes and times of the files, without hidden and build folders") {
  test::TempDir tmp;
  const fs::path dir = tmp.path / "lib";
  test::put(dir / "src" / "a.cpp", "int a() { return 1; }\n");
  test::put(dir / "include" / "a.hpp", "int a();\n");
  const auto first = mud::path_fingerprint(dir);
  REQUIRE(first);
  CHECK(first->size() == 64);
  CHECK(*mud::path_fingerprint(dir) == *first); // nothing changed, nothing read twice differs

  // What mud, git and a CMake build write into the folder is not its content.
  test::put(dir / ".mud" / "build" / "dev" / "x.o", "object");
  test::put(dir / ".git" / "HEAD", "ref");
  test::put(dir / "build" / "CMakeCache.txt", "cache");
  test::put(dir / "build" / "a.o", "object");
  CHECK(*mud::path_fingerprint(dir) == *first);

  // An edit that changes the size, a new file, a removed file.
  test::put(dir / "src" / "a.cpp", "int a() { return 22; }\n");
  const auto edited = mud::path_fingerprint(dir);
  CHECK(*edited != *first);
  test::put(dir / "src" / "b.cpp", "");
  const auto added = mud::path_fingerprint(dir);
  CHECK(*added != *edited);
  fs::remove(dir / "src" / "b.cpp");
  CHECK(*mud::path_fingerprint(dir) == *edited);

  // The same size written later: the modification time tells it apart.
  const auto before = fs::last_write_time(dir / "src" / "a.cpp");
  test::put(dir / "src" / "a.cpp", "int a() { return 33; }\n");
  fs::last_write_time(dir / "src" / "a.cpp", before + std::chrono::seconds(5));
  CHECK(*mud::path_fingerprint(dir) != *edited);

  const auto missing = mud::path_fingerprint(tmp.path / "nowhere");
  REQUIRE_FALSE(missing);
  CHECK(missing.error().message.find("is not a folder") != std::string::npos);
}

TEST_CASE("in_path_fingerprint: which files of a folder its fingerprint covers") {
  test::TempDir tmp;
  const fs::path dir = tmp.path / "lib";
  test::put(dir / "build" / "CMakeCache.txt", "cache");
  test::put(dir / "sub" / "out" / "CMakeCache.txt", "cache");
  test::put(dir / "CMakeCache.txt", "cache"); // of the folder itself, which is read all the same
  for (const char* covered : {"CMakeLists.txt", "sub/a.cpp", "sub/deep/a.cpp", "build.cmake"}) {
    CAPTURE(covered);
    CHECK(mud::in_path_fingerprint(dir, covered));
  }
  for (const char* left_out : {".hidden", ".cmake/a.cmake", "sub/.a/b", "build/gen.h",
                               "build/deep/gen.h", "sub/out/gen.h"}) {
    CAPTURE(left_out);
    CHECK_FALSE(mud::in_path_fingerprint(dir, left_out));
  }
}

TEST_CASE("ensure_source fetches again a source folder that is not read-only") {
  test::TempDir temp;
  const mud::Layout layout{temp.path / "home"};
  const fs::path tar_src = temp.path / "tar-src";
  test::put(tar_src / "lib" / "CMakeLists.txt", "project(lib)\n");
  const fs::path tar_file = temp.path / "lib.tar.gz";
  make_tar_gz(tar_file, tar_src, {"lib"});
  auto pin = mud::pin_archive(file_url(tar_file));
  REQUIRE(pin.has_value());

  // What an older mud left, or a build changed: a writable folder with a file it wrote.
  const fs::path dest = layout.source_dir("lib", *pin);
  test::put(dest / "CMakeLists.txt", "project(changed)\n");
  test::put(dest / "generated.h", "#define X 1\n");
  auto fetched = mud::ensure_source(layout, "lib", *pin);
  REQUIRE_MESSAGE(fetched.has_value(), error_of(fetched));
  CHECK(fetched->fetched);
  CHECK(test::get(dest / "CMakeLists.txt") == "project(lib)\n");
  CHECK_FALSE(fs::exists(dest / "generated.h"));
  CHECK(mud::is_read_only(dest));
}

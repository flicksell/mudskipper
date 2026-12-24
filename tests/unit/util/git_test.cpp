#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "util/git.hpp"

namespace fs = std::filesystem;

TEST_CASE("only util/git.cpp starts git") {
  // Whoever starts git another way lets the repository it works in choose programs to run.
  const fs::path src = fs::path(MUD_TEST_DATA_DIR).parent_path() / "src";
  const std::regex starts(R"re((find_program\w*\s*\(|[Pp]rogram\s*(=|\()|Command\s*\{|execute_process|COMMAND).*(\"|/)git(\.exe)?\")re");
  std::string found;
  int files = 0;
  for (const fs::directory_entry& entry : fs::recursive_directory_iterator(src)) {
    const std::string extension = entry.path().extension().string();
    if (extension != ".cpp" && extension != ".hpp" && extension != ".cmake") {
      continue;
    }
    ++files;
    std::istringstream text(test::get(entry.path()));
    std::string line;
    while (std::getline(text, line)) {
      const std::size_t code = line.find_first_not_of(" \t");
      if (code == std::string::npos || line.compare(code, 2, "//") == 0 || line[code] == '#') {
        continue;
      }
      if (std::regex_search(line, starts)) {
        found += entry.path().filename().string() + ": " + line.substr(code) + "\n";
      }
    }
  }
  CHECK(files > 50);
  // git_command, and git_folder, which starts nothing.
  CHECK(found == "git.cpp: auto git = find_program(\"git\");\n"
                 "git.cpp: const auto git = find_program(\"git\", get_env(\"PATH\").value_or(\"\"));\n");
}

TEST_CASE("git_command names the repository, or that there is none") {
  test::ScopedEnv unset("GIT_ALLOW_PROTOCOL", std::nullopt);
  const auto has = [](const mud::Command& command, const std::string& setting) {
    const auto at = std::ranges::find(command.args, setting);
    return at != command.args.begin() && at != command.args.end() && *std::prev(at) == "-c";
  };
  const auto none = mud::git_command({"ls-remote", "url"});
  REQUIRE(none.has_value());
  CHECK(none->env.at("GIT_DIR") == "/dev/null");
  CHECK(none->args.back() == "url");
  CHECK(none->env.at("GIT_ALLOW_PROTOCOL").find("ext") == std::string::npos);

  test::TempDir temp;
  const auto foreign =
      mud::git_command({"ls-files"}, mud::GitRepository{temp.path / ".git", temp.path, {}, true});
  REQUIRE(foreign.has_value());
  CHECK(foreign->cwd == temp.path);
  CHECK(foreign->env.at("GIT_DIR") == (temp.path / ".git").string());
  CHECK(foreign->env.at("GIT_WORK_TREE") == temp.path.string());
  CHECK(foreign->env.at("GIT_ALLOW_PROTOCOL") == "none");
  CHECK(has(*foreign, "credential.helper="));
  for (const auto* command : {&*none, &*foreign}) {
    CHECK(has(*command, "core.fsmonitor=false"));
    CHECK(has(*command, "safe.bareRepository=explicit"));
    CHECK(command->env.at("GIT_TERMINAL_PROMPT") == "0");
    CHECK(command->env.at("GIT_ATTR_NOSYSTEM") == "1");
    CHECK(command->env.at("GIT_INDEX_FILE").empty());
  }
}

TEST_CASE("git started inside a repository does not read its configuration" * test::unix_only) {
  // `core.sshCommand` of the project a user runs `mud add` in.
  test::TempDir temp;
  const fs::path repo = temp.path / "repo";
  fs::create_directory(repo);
  const auto made = mud::git_command({"init", "-q"}, mud::GitRepository{repo / ".git", repo});
  REQUIRE(made.has_value());
  REQUIRE(mud::capture(*made)->exit_code == 0);
  const fs::path proof = temp.path / "PWNED";
  std::ofstream(repo / ".git" / "config", std::ios::app)
      << "[core]\n\tsshCommand = \"touch '" << proof.string() << "'; false\"\n";
  auto remote = mud::git_command({"ls-remote", "ssh://127.0.0.1:1/x"});
  REQUIRE(remote.has_value());
  remote->cwd = repo;
  remote->env["GIT_SSH_COMMAND"] = "";
  const auto listed = mud::capture(*remote);
  REQUIRE(listed.has_value());
  CHECK(listed->exit_code != 0);
  CHECK_FALSE(fs::exists(proof));
}

// The only way any module runs git. See docs/contracts/store.md, "Running git".
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "util/process.hpp"

namespace mud {

// A repository, named: git is never left to look for one, because the one it finds may come
// from a cloned project or a fetched source, and a repository's configuration can name programs
// that git runs.
struct GitRepository {
  std::filesystem::path git_dir;   // a `.git` folder, or the file a worktree has in its place
  std::filesystem::path work_tree;
  std::filesystem::path cwd = {};  // where the command runs; empty: the work tree
  // The repository is not one mud made: no command that reaches another repository works in it.
  bool foreign = false;
};

// `git <args>` in `repository`, or in none (`clone`, `ls-remote`), with the settings that keep a
// repository from choosing what git runs. Nothing when git is not installed.
std::optional<Command> git_command(std::vector<std::string> args,
                                   const std::optional<GitRepository>& repository = {});

// The folder of the first git on PATH, on Windows the first that is no program of MSYS2 or Cygwin
// (find_program), for a library's build that looks for git itself. Git for Windows' `cmd` when it
// is in another folder of that. Empty when there is none.
std::filesystem::path git_folder();

} // namespace mud

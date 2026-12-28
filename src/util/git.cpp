#include "util/git.hpp"

#include <iterator>
#include <system_error>
#include <utility>

#include "util/fs.hpp"

namespace mud {
namespace {

#ifdef _WIN32
constexpr const char* null_device = "NUL";
#else
constexpr const char* null_device = "/dev/null";
#endif

} // namespace

std::optional<Command> git_command(std::vector<std::string> args,
                                   const std::optional<GitRepository>& repository) {
  auto git = find_program("git");
  if (!git) {
    return std::nullopt;
  }
  Command command;
  command.program = std::move(*git);
  // What is given with -c stands above every configuration file. The user's own ssh command and
  // credential helpers stay: they are read only from the user's files, since a repository that
  // reaches the network is one mud made, or none.
  const std::string null(null_device);
  for (const std::string& setting :
       {"core.hooksPath=" + null, std::string("core.fsmonitor=false"),
        std::string("core.pager=cat"), std::string("diff.external="),
        std::string("init.templateDir="), std::string("safe.bareRepository=explicit"),
        std::string("submodule.recurse=false"), std::string("advice.detachedHead=false"),
        // Files are checked out the same whatever the user or the system sets: with the line ends
        // they are committed with, but where the repository's own .gitattributes asks for others.
        // The rest of what it asks for is switched off where it is checked out (source.cpp).
        std::string("core.autocrlf=false"), std::string("core.eol=lf"),
        "core.attributesFile=" + null, std::string("core.longpaths=true"),
        // A server that sends nothing more is given up on, as in download() (fetch.cpp).
        std::string("http.lowSpeedLimit=1"), std::string("http.lowSpeedTime=60"),
#ifdef _WIN32
        // Whether a link can be made depends on the user's rights there: always the file git
        // writes in its place.
        std::string("core.symlinks=false"),
#endif
        }) {
    command.args.insert(command.args.end(), {"-c", setting});
  }
  if (repository && repository->foreign) {
    command.args.insert(command.args.end(), {"-c", "credential.helper="});
  }
  command.args.insert(command.args.end(), std::make_move_iterator(args.begin()),
                      std::make_move_iterator(args.end()));

  // What a git that runs mud (a hook, an alias) says about its own repository.
  for (const char* name :
       {"GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY", "GIT_ALTERNATE_OBJECT_DIRECTORIES",
        "GIT_COMMON_DIR", "GIT_NAMESPACE", "GIT_PREFIX", "GIT_EXTERNAL_DIFF",
        "GIT_ATTR_SOURCE"}) {
    command.env[name] = "";
  }
  command.env["GIT_TERMINAL_PROMPT"] = "0";
  command.env["GIT_ATTR_NOSYSTEM"] = "1";
  if (repository) {
    command.cwd = repository->cwd.empty() ? repository->work_tree : repository->cwd;
    std::error_code ignored;
    command.env["GIT_DIR"] = std::filesystem::absolute(repository->git_dir, ignored).string();
    command.env["GIT_WORK_TREE"] = std::filesystem::absolute(repository->work_tree, ignored).string();
  } else {
    // Names no repository, so git does not look for one from the current folder up.
    command.env["GIT_DIR"] = "/dev/null";
    command.env["GIT_WORK_TREE"] = "";
  }
  if (repository && repository->foreign) {
    command.env["GIT_ALLOW_PROTOCOL"] = "none";
    command.env["GIT_NO_LAZY_FETCH"] = "1";
    command.env["GIT_OPTIONAL_LOCKS"] = "0";
  } else if (get_env("GIT_ALLOW_PROTOCOL").value_or("").empty()) {
    // Without `ext`, which runs a command named in the URL, and other helpers.
    command.env["GIT_ALLOW_PROTOCOL"] = "file:git:http:https:ssh";
  }
  return command;
}

std::filesystem::path git_folder() {
  const auto git = find_program("git", get_env("PATH").value_or(""));
  if (!git) {
    return {};
  }
  const std::filesystem::path folder = git->parent_path();
  // Git for Windows' mingw64\bin or ucrt64\bin, first on PATH in its own shell, holds curl, openssl
  // and more. Its cmd holds git.
  for (const std::filesystem::path& root :
       {folder.parent_path(), folder.parent_path().parent_path()}) {
    std::error_code error;
    if (std::filesystem::is_regular_file(root / "cmd" / "git.exe", error)) {
      return root / "cmd";
    }
  }
  return folder;
}

} // namespace mud

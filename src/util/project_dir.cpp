#include "util/project_dir.hpp"

#include <string>
#include <system_error>
#include <vector>

#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// What mud makes in .mud, below .mud: generated-cmake.md, "Files in the project".
struct Made {
  const char* path;
  PathKind kind;
};
constexpr Made made_in_project_dir[] = {
    {"lock", PathKind::file},      {"mud.lock", PathKind::file}, {"state.json", PathKind::file},
    {"gen", PathKind::folder},     {"toolchain", PathKind::folder},
    {"build", PathKind::folder},   {".gitignore", PathKind::file},
};
// What mud makes in each build folder .mud/build/<profile>: the hook folder, and in wrapped
// mode the File API query (wrapped.md).
constexpr Made made_in_build_dir[] = {
    {".mud-hook", PathKind::folder},
    {".cmake/api/v1/query/client-mud", PathKind::folder},
};

// Whether the project is inside a git work tree: a `.git` in it or a folder above it.
bool in_git_work_tree(const fs::path& project_root) {
  std::error_code ignored;
  for (fs::path folder = project_root;; folder = folder.parent_path()) {
    if (fs::exists(fs::symlink_status(folder / ".git", ignored))) {
      return true;
    }
    if (folder.parent_path() == folder || folder.parent_path().empty()) {
      return false;
    }
  }
}

// .mud is mud's own and is ignored by git (`mud new` writes .gitignore). Files of it that git
// tracks came with the repository, and mud would take them for its own.
void warn_when_tracked(const fs::path& project_root) {
  if (!in_git_work_tree(project_root)) {
    return;
  }
  const auto git = find_program("git");
  if (!git) {
    return;
  }
  Command list;
  list.program = *git;
  list.args = {"ls-files", "--", std::string(names::project_dir)};
  list.cwd = project_root;
  auto listed = capture(list);
  if (listed && listed->exit_code == 0 && !listed->out.empty()) {
    warning("git tracks files in " + std::string(names::project_dir) + "/ in this project: " +
            std::string(names::tool) + " takes them for its own, so they decide what it builds "
            "and runs; remove them from git with `git rm -r --cached " +
            std::string(names::project_dir) + "` and add `" + std::string(names::project_dir) +
            "/` to .gitignore");
  }
}

} // namespace

Result<void> prepare_project_dir(const fs::path& project_root) {
  const fs::path dir = project_root / names::project_dir;
  if (auto checked = check_no_links(project_root, names::project_dir, PathKind::folder);
      !checked) {
    return checked;
  }
  std::error_code error;
  const bool existed = fs::exists(fs::symlink_status(dir, error));
  if (!existed) {
    fs::create_directory(dir, error);
    if (error) {
      return fail("cannot create " + dir.string() + ": " + os_message(error));
    }
  }
  const fs::path project_dir(names::project_dir);
  for (const Made& made : made_in_project_dir) {
    if (auto checked = check_no_links(project_root, project_dir / made.path, made.kind);
        !checked) {
      return checked;
    }
  }
  // Every folder in .mud/build, whatever profile it is for.
  std::vector<fs::path> profiles;
  for (fs::directory_iterator it(dir / "build", error), end; !error && it != end;
       it.increment(error)) {
    profiles.push_back(project_dir / "build" / it->path().filename());
  }
  for (const fs::path& profile : profiles) {
    if (auto checked = check_no_links(project_root, profile, PathKind::folder); !checked) {
      return checked;
    }
    for (const Made& made : made_in_build_dir) {
      if (auto checked = check_no_links(project_root, profile / made.path, made.kind); !checked) {
        return checked;
      }
    }
  }
  if (existed) {
    warn_when_tracked(project_root);
  }
  // Git leaves .mud alone in a repository that says nothing of mud, whose .gitignore is not
  // mud's to edit.
  const fs::path ignore = dir / ".gitignore";
  if (!fs::exists(ignore, error)) {
    if (auto written = write_file(ignore, "*\n"); !written) {
      return written;
    }
  }
  return {};
}

Result<FileLock> lock_project(const fs::path& project_root) {
  if (auto prepared = prepare_project_dir(project_root); !prepared) {
    return std::unexpected(prepared.error());
  }
  return lock_file(project_root / names::project_dir / names::project_lock, [] {
    status("Waiting", "for another mud process to finish with this project");
  });
}

} // namespace mud

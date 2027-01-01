#include "util/project_dir.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "util/fs.hpp"
#include "util/git.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

const fs::path project_dir(names::project_dir);
const std::string shown_dir = std::string(names::project_dir) + "/";

// What mud makes directly in .mud. A list only of what may be removed when .mud is started
// again: anything else is somebody's, and is moved out of the way.
const std::map<std::string, PathKind, std::less<>> made_by_mud = {
    {std::string(names::project_lock), PathKind::file},
    {std::string(names::lockfile), PathKind::file},
    {".gitignore", PathKind::file},
    {"state.json", PathKind::file},
    {std::string(names::moved_file), PathKind::file},
    {"gen", PathKind::folder},
    {"toolchain", PathKind::folder},
    {"build", PathKind::folder},
    {"machine-pc", PathKind::folder},
    {"pc", PathKind::folder},
    {"observe", PathKind::folder},
    {"observe-plain", PathKind::folder},
    {"src", PathKind::folder},
    {std::string(names::targets_dir), PathKind::folder},
    {std::string(names::host_dir), PathKind::folder},
    {std::string(names::pure_dir), PathKind::folder},
    {std::string(names::last_target), PathKind::file},
};

// Kept when .mud is started again: the lock, which is held; what git reads; and the lockfile of a
// project without mud.toml, which is checked like every lockfile, wherever it comes from.
// Also under another spelling (`LOCK`), where the file system takes it for the same file.
bool is_kept(const fs::path& entry) {
  const auto lower = [](std::string text) {
    for (char& c : text) {
      c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return text;
  };
  const std::string name = entry.filename().string();
  for (const std::string_view kept : {names::project_lock, names::lockfile,
                                      std::string_view(".gitignore")}) {
    std::error_code error;
    if (name == kept || (lower(name) == kept &&
                         fs::equivalent(entry, entry.parent_path() / kept, error) && !error)) {
      return true;
    }
  }
  return false;
}

// `state.json.tmp123`: what write_file leaves when it is stopped half-way.
std::string_view without_temporary(std::string_view name) {
  const std::size_t at = name.rfind(".tmp");
  if (at == std::string_view::npos || at + 4 == name.size() ||
      name.find_first_not_of("0123456789", at + 4) != std::string_view::npos) {
    return name;
  }
  return name.substr(0, at);
}

// No link may be where mud itself reads, writes or deletes: that is everywhere in .mud but in what
// a build puts in its own build folder, and in the sources copied for it.
Result<void> check_entries(const fs::path& project_root) {
  for (const auto& [name, kind] : made_by_mud) {
    if (auto checked = check_no_links(project_root, project_dir / name, kind); !checked) {
      return checked;
    }
  }
  std::error_code error;
  for (fs::recursive_directory_iterator it(project_root / project_dir, error), end;
       !error && it != end; it.increment(error)) {
    const fs::path relative = it->path().lexically_relative(project_root / project_dir);
    std::vector<fs::path> parts(relative.begin(), relative.end());
    if (parts.front() == names::targets_dir && parts.size() > 2) {
      parts.erase(parts.begin(), parts.begin() + 2); // the same as in .mud itself
    } else if ((parts.front() == names::host_dir || parts.front() == names::pure_dir) &&
               parts.size() > 1) {
      parts.erase(parts.begin()); // here too
    }
    if (parts.front() == "observe" || parts.front() == "observe-plain" || parts.front() == "src") {
      it.disable_recursion_pending();
    } else if (parts.front() == "build" && parts.size() == 3 &&
               parts[2] != names::project_hook_dir && parts[2] != ".cmake") {
      it.disable_recursion_pending();
      continue;
    }
    std::error_code ignored;
    const fs::file_status status = it->symlink_status(ignored);
    if (fs::is_regular_file(status) || status.type() == fs::file_type::not_found) {
      continue;
    }
    // Links and junctions, and what is neither a file nor a folder.
    if (auto checked = check_no_links(project_root, project_dir / relative, PathKind::folder);
        !checked) {
      return checked;
    }
  }
  if (error && error != std::errc::no_such_file_or_directory) {
    return fail("cannot read " + (project_root / project_dir).string() + ": " +
                os_message(error));
  }
  return {};
}

fs::path resolved(const fs::path& path) {
  std::error_code error;
  fs::path real = fs::weakly_canonical(path, error);
  return error ? fs::absolute(path, error) : real;
}

// The files in .mud that git tracks, relative to the project. They come from the repository,
// also when mud made the folder: a later `git pull` writes into it. Asked of the nearest
// repository around the project that git can read; none, or no git, tracks nothing.
std::vector<std::string> tracked_files(const fs::path& project_root) {
  const fs::path root = resolved(project_root);
  for (fs::path folder = root;; folder = folder.parent_path()) {
    std::error_code ignored;
    if (fs::exists(fs::symlink_status(folder / ".git", ignored))) {
      // On a file system that ignores case, git writes a tracked `.MUD` into .mud; on Windows
      // also what is tracked under its short name.
      std::vector<std::string> args = {"ls-files", "-z", "--",
                                       ":(icase)" + std::string(names::project_dir)};
#ifdef _WIN32
      args.push_back(":(icase,glob)" + std::string(names::project_dir).substr(1) + "~[0-9]*/**");
#endif
      const auto command = git_command(std::move(args), GitRepository{folder / ".git", folder,
                                                                      root, true});
      if (!command) {
        return {};
      }
      if (const auto listed = capture(*command); listed && listed->exit_code == 0) {
        std::vector<std::string> files;
        for (std::size_t start = 0; start < listed->out.size();) {
          const std::size_t end = std::min(listed->out.find('\0', start), listed->out.size());
          files.push_back(listed->out.substr(start, end - start));
          start = end + 1;
        }
        return files;
      }
    }
    if (folder.parent_path() == folder || folder.parent_path().empty()) {
      return {};
    }
  }
}

Result<void> check_untracked(const std::vector<std::string>& tracked) {
  for (const std::string& file : tracked) {
    if (file != shown_dir + std::string(names::lockfile) && file != shown_dir + ".gitignore") {
      return fail("git tracks files in " + shown_dir + " of this project, such as `" + file +
                      "`: " + std::string(names::tool) + " uses only what it made there itself",
                  "take them out of git with `git rm -r --cached " +
                      std::string(names::project_dir) + "`, and add `" + shown_dir +
                      "` to .gitignore");
    }
  }
  return {};
}

// Where the id of the .mud of a project is written a second time: in the per-user folder, which
// no project can write to before it is built.
Result<fs::path> record_file(const fs::path& project_root) {
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  return *home / "projects" /
         sha256_hex(resolved(project_root).generic_string()).substr(0, 32);
}

std::string first_line(const fs::path& file) {
  const std::string text = read_file(file).value_or("");
  return text.substr(0, text.find('\n'));
}

// The id is in the lock file, which is never deleted or replaced.
Result<bool> is_marked(const fs::path& project_root) {
  const auto record = record_file(project_root);
  if (!record) {
    return std::unexpected(record.error());
  }
  const std::string id = first_line(project_root / project_dir / names::project_lock);
  return !id.empty() && id == first_line(*record);
}

Result<void> mark(const fs::path& project_root) {
  const auto record = record_file(project_root);
  if (!record) {
    return std::unexpected(record.error());
  }
  std::random_device random;
  std::string bytes;
  for (int i = 0; i < 8; ++i) {
    bytes += std::to_string(random()) + ' ';
  }
  const std::string id = sha256_hex(bytes).substr(0, 32);
  if (auto written = write_file(*record, id + "\n" + resolved(project_root).generic_string() + "\n");
      !written) {
    return written;
  }
  // In place and over the last one, which is as long: the lock belongs to this very file.
  const fs::path lock = project_root / project_dir / names::project_lock;
  std::error_code error;
  if (fs::hard_link_count(lock, error) > 1 && !error) {
    return fail("`" + shown_dir + std::string(names::project_lock) + "` in " +
                    project_root.string() + " is a file with other names (hard links)",
                "remove it; the file stays under its other names");
  }
  std::fstream out(lock, std::ios::binary | std::ios::in | std::ios::out);
  out << id << '\n';
  out.close();
  if (!out) {
    return fail("cannot write " + lock.string());
  }
  return {};
}

// Empties a .mud that this mud did not make here, but for what is_kept keeps. What mud makes is
// removed, links in it with it; when there is anything else, all of it is moved to `.mud.old`.
Result<void> start_again(const fs::path& project_root) {
  const fs::path dir = project_root / project_dir;
  std::error_code error;
  std::vector<fs::path> entries;
  std::string other;
  const auto look = [&](const fs::path& folder, auto&& known, bool collect) {
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      if (collect && is_kept(it->path())) {
        continue;
      }
#ifdef __APPLE__
      // What macOS keeps beside a file on a disk that has no place for it (exFAT): it goes with it.
      if (it->path().filename().string().starts_with("._")) {
        continue;
      }
#endif
      if (!known(it->path().filename().string()) && other.empty()) {
        other = generic_relative(it->path(), project_root);
      }
      if (collect) {
        entries.push_back(it->path());
      }
    }
  };
  look(dir, [](std::string_view name) { return made_by_mud.contains(without_temporary(name)); },
       true);
  if (!error && fs::exists(dir / "build", error)) {
    look(dir / "build",
         [](std::string_view name) { return name == "dev" || name == "release"; }, false);
  }
  if (error) {
    return fail("cannot read " + dir.string() + ": " + os_message(error));
  }
  if (entries.empty()) {
    return {};
  }
  std::sort(entries.begin(), entries.end());
  if (other.empty()) {
    status("Removing", "what is in " + shown_dir + ": it was not made here by this " +
                           std::string(names::tool) + ", which makes it again");
    for (const fs::path& entry : entries) {
      if (auto removed = remove_folder(entry); !removed) {
        return removed;
      }
    }
    return {};
  }
  fs::path aside;
  for (int number = 1; aside.empty() || fs::exists(fs::symlink_status(aside, error)); ++number) {
    aside = project_root / (std::string(names::project_dir) + ".old" +
                            (number == 1 ? "" : "-" + std::to_string(number)));
  }
  fs::create_directory(aside, error);
  if (error) {
    return fail("cannot create " + aside.string() + ": " + os_message(error));
  }
  for (const fs::path& entry : entries) {
    rename_path(entry, aside / entry.filename(), error);
    if (error) {
      return fail("cannot move " + entry.string() + " to " + aside.string() + ": " +
                  os_message(error));
    }
  }
  warning(shown_dir + " was not made here by this " + std::string(names::tool) + ", and `" + other +
          "` in it is not " + std::string(names::tool) + "'s: what was there is now in " +
          aside.filename().string() + "/; delete it when you do not need it");
  return {};
}

// A project without mud.toml has its lockfile in .mud. Somebody who committed it wants it shared,
// so it goes where a lockfile is read from a repository.
Result<void> move_tracked_lockfile(const fs::path& project_root,
                                   const std::vector<std::string>& tracked) {
  const fs::path from = project_root / project_dir / names::lockfile;
  const fs::path to = project_root / names::lockfile;
  std::error_code error;
  if (std::ranges::find(tracked, shown_dir + std::string(names::lockfile)) == tracked.end() ||
      !fs::exists(from, error) || fs::exists(fs::symlink_status(to, error)) ||
      fs::exists(project_root / names::manifest, error)) {
    return {};
  }
  rename_path(from, to, error);
  if (error) {
    return fail("cannot move " + from.string() + " to " + to.string() + ": " + os_message(error));
  }
  status("Moving", shown_dir + std::string(names::lockfile) + ", which git tracks, to " +
                       std::string(names::lockfile) + ": commit it there");
  return {};
}

} // namespace

Result<FileLock> lock_project(const fs::path& project_root) {
  const fs::path dir = project_root / project_dir;
  if (auto checked = check_no_links(project_root, project_dir, PathKind::folder); !checked) {
    return std::unexpected(checked.error());
  }
  std::error_code error;
  fs::create_directory(dir, error);
  if (error) {
    return fail("cannot create " + dir.string() + ": " + os_message(error));
  }
  if (auto checked = check_no_links(project_root, project_dir / names::project_lock,
                                    PathKind::file);
      !checked) {
    return std::unexpected(checked.error());
  }
  auto lock = lock_file(dir / names::project_lock, [] {
    status("Waiting", "for another mud process to finish with this project");
  });
  if (!lock) {
    return lock;
  }
  // The rest with the lock held: another mud may be making or cleaning the folder.
  if (auto checked = check_entries(project_root); !checked) {
    return std::unexpected(checked.error());
  }
  const std::vector<std::string> tracked = tracked_files(project_root);
  if (auto moved = move_tracked_lockfile(project_root, tracked); !moved) {
    return std::unexpected(moved.error());
  }
  if (auto untracked = check_untracked(tracked); !untracked) {
    return std::unexpected(untracked.error());
  }
  const auto marked = is_marked(project_root);
  if (!marked) {
    return std::unexpected(marked.error());
  }
  if (!*marked) {
    if (auto started = start_again(project_root); !started) {
      return std::unexpected(started.error());
    }
    if (auto written = mark(project_root); !written) {
      return std::unexpected(written.error());
    }
  }
  // Git leaves .mud alone in a repository that says nothing of mud, whose .gitignore is not
  // mud's to edit.
  const fs::path ignore = dir / ".gitignore";
  if (!fs::exists(ignore, error)) {
    if (auto written = write_file(ignore, "*\n"); !written) {
      return std::unexpected(written.error());
    }
  }
  return lock;
}

Result<bool> own_project_dir(const fs::path& project_root) {
  std::error_code error;
  if (!fs::exists(fs::symlink_status(project_root / project_dir, error))) {
    return false;
  }
  if (auto checked = check_no_links(project_root, project_dir, PathKind::folder); !checked) {
    return std::unexpected(checked.error());
  }
  if (auto checked = check_entries(project_root); !checked) {
    return std::unexpected(checked.error());
  }
  if (auto untracked = check_untracked(tracked_files(project_root)); !untracked) {
    return std::unexpected(untracked.error());
  }
  return is_marked(project_root);
}

} // namespace mud

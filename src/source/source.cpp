// Resolving git refs and fetching pinned git and archive sources into the store.
// Rules: docs/contracts/store.md ("Sources") and docs/contracts/cli.md ("Dependency errors").
#include "source/source.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "util/fetch.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/git.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t commit_length = 40;
constexpr std::size_t sha256_length = 64;
constexpr std::size_t max_listed_refs = 10;

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return getpid();
#endif
}

std::string ascii_lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

bool is_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) {
           return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
         });
}

std::string_view trim_line(std::string_view text) {
  while (!text.empty() &&
         (text.back() == '\n' || text.back() == '\r' || text.back() == ' ' || text.back() == '\t')) {
    text.remove_suffix(1);
  }
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  return text;
}

} // namespace

std::string git_install_help() {
#if defined(__APPLE__)
  return "xcode-select --install";
#elif defined(_WIN32)
  return "winget install Git.Git";
#else
  std::string os_release = read_file("/etc/os-release").value_or("");
  std::string_view rest = os_release;
  while (!rest.empty()) {
    std::string_view line = rest.substr(0, rest.find('\n'));
    rest.remove_prefix(std::min(line.size() + 1, rest.size()));
    if (!line.starts_with("ID=") && !line.starts_with("ID_LIKE=")) {
      continue;
    }
    line.remove_prefix(line.find('=') + 1);
    while (!line.empty()) {
      const std::size_t begin = line.find_first_not_of(" \"'\r");
      if (begin == std::string_view::npos) {
        break;
      }
      line.remove_prefix(begin);
      const std::string_view word = line.substr(0, line.find_first_of(" \"'\r"));
      line.remove_prefix(word.size());
      if (word == "debian" || word == "ubuntu") {
        return "sudo apt install git";
      }
      if (word == "fedora") {
        return "sudo dnf install git";
      }
      if (word == "arch") {
        return "sudo pacman -S git";
      }
    }
  }
  return "install git with your distribution's package manager";
#endif
}

namespace {

std::string clean_stderr_line(std::string_view line) {
  // Progress lines use carriage returns to overwrite themselves; keep only the final segment.
  const std::size_t cr = line.rfind('\r');
  if (cr != std::string_view::npos) {
    line.remove_prefix(cr + 1);
  }
  while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
    line.remove_prefix(1);
  }
  while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '.')) {
    line.remove_suffix(1);
  }
  return std::string(line);
}

// Extracts the most informative single-line reason from git's stderr: prefers the first
// `fatal:` or `error:` line over progress or remote banner lines.
std::string git_error_reason(std::string_view stderr_text, int exit_code) {
  std::string first_non_empty;
  while (!stderr_text.empty()) {
    const std::size_t nl = stderr_text.find('\n');
    const std::string_view raw = stderr_text.substr(0, nl);
    stderr_text.remove_prefix(nl == std::string_view::npos ? stderr_text.size() : nl + 1);
    const std::string cleaned = clean_stderr_line(raw);
    if (cleaned.empty()) {
      continue;
    }
    if (first_non_empty.empty()) {
      first_non_empty = cleaned;
    }
    for (const std::string_view prefix : {"fatal: ", "error: "}) {
      if (cleaned.starts_with(prefix)) {
        const std::string detail = clean_stderr_line(std::string_view(cleaned).substr(prefix.size()));
        if (!detail.empty()) {
          return detail;
        }
      }
    }
  }
  if (!first_non_empty.empty()) {
    return first_non_empty;
  }
  return "git exited with code " + std::to_string(exit_code);
}

// `git <args>`: in the repository mud made at `dir`, or in none.
Result<Captured> run_git(std::vector<std::string> args, const fs::path& dir = {}) {
  const auto command = dir.empty() ? git_command(std::move(args))
                                   : git_command(std::move(args), GitRepository{dir / ".git", dir});
  if (!command) {
    return fail("git is not installed", git_install_help());
  }
  return capture(*command);
}

// The same for a command that writes the files of `commit`, with the .gitattributes of that commit
// and of no other tree, which the user's attr.tree could name.
Result<Captured> write_files(std::vector<std::string> args, const fs::path& dir,
                             std::string_view commit) {
  auto command = git_command(std::move(args), GitRepository{dir / ".git", dir});
  if (!command) {
    return fail("git is not installed", git_install_help());
  }
  command->env["GIT_ATTR_SOURCE"] = std::string(commit);
  return capture(*command);
}

Result<void> need_git(std::string_view url, std::string_view verb) {
  if (git_command({})) {
    return {};
  }
  return fail("cannot " + std::string(verb) + " " + std::string(url) + ": git is not installed",
              git_install_help());
}

class CleanupDir {
public:
  explicit CleanupDir(fs::path path) : path_(std::move(path)) {}
  ~CleanupDir() {
    if (!path_.empty()) {
      remove_tree(path_);
    }
  }
  CleanupDir(const CleanupDir&) = delete;
  CleanupDir& operator=(const CleanupDir&) = delete;

  void dismiss() { path_.clear(); }

private:
  fs::path path_;
};

std::string format_available(std::string_view noun_plural, const std::vector<std::string>& names) {
  if (names.empty()) {
    return "the repository has no " + std::string(noun_plural);
  }
  std::string help = "available " + std::string(noun_plural) + ": ";
  const std::size_t shown = std::min(names.size(), max_listed_refs);
  for (std::size_t i = 0; i < shown; ++i) {
    if (i > 0) {
      help += ", ";
    }
    help += names[i];
  }
  if (names.size() > max_listed_refs) {
    help += " (and " + std::to_string(names.size() - max_listed_refs) + " more)";
  }
  return help;
}

struct LsRemoteEntry {
  std::string sha;
  std::string ref;
};

std::vector<LsRemoteEntry> parse_ls_remote(std::string_view output) {
  std::vector<LsRemoteEntry> entries;
  while (!output.empty()) {
    const std::size_t nl = output.find('\n');
    std::string_view line = output.substr(0, nl);
    output.remove_prefix(nl == std::string_view::npos ? output.size() : nl + 1);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos) {
      continue;
    }
    const std::string_view sha = line.substr(0, tab);
    const std::string_view ref = line.substr(tab + 1);
    if (!is_hex(sha, commit_length) || ref.empty()) {
      continue;
    }
    entries.push_back({ascii_lower(sha), std::string(ref)});
  }
  return entries;
}

// True when a git fetch error clearly indicates the remote cannot be reached or opened, so
// retrying with a broader refspec would only repeat the same failure.
bool is_unreachable_git_error(std::string_view stderr_text) {
  for (const std::string_view marker :
       {"does not appear to be a git repository", "Could not resolve host", "Failed to connect",
        "Repository not found", "Authentication failed", "Permission denied"}) {
    if (stderr_text.find(marker) != std::string_view::npos) {
      return true;
    }
  }
  return false;
}

// Makes the repository at `dir` check out the same bytes on every machine: the committed ones, but
// for the line ends that a .gitattributes of the source asks for (`text`, `eol`), which git writes
// by core.eol and core.autocrlf as util/git.cpp sets them. Git reads this file above every
// .gitattributes, so no filter runs, not Git LFS either, no `$Id$` is filled in and no text is
// re-encoded: what a filter and an encoding give depends on what is installed.
Result<void> fix_attributes(const fs::path& dir) {
  return write_file(dir / ".git" / "info" / "attributes",
                    "* -ident -filter -working-tree-encoding\n");
}

Result<void> init_git_repo(const fs::path& dir, std::string_view url) {
  if (const std::error_code rm_err = remove_tree(dir); rm_err) {
    return fail("cannot fetch " + std::string(url) + ": cannot reset staging folder " +
                dir.string() + ": " + os_message(rm_err));
  }
  std::error_code error;
  fs::create_directory(dir, error);
  if (error) {
    return fail("cannot fetch " + std::string(url) + ": cannot create " + dir.string() + ": " +
                os_message(error));
  }
  auto initialized = run_git({"init", "-q", dir.string()}, dir);
  if (!initialized) {
    return fail("cannot fetch " + std::string(url) + ": " + initialized.error().message);
  }
  if (initialized->exit_code != 0) {
    return fail("cannot fetch " + std::string(url) + ": " +
                git_error_reason(initialized->err, initialized->exit_code));
  }
  if (auto kept = fix_attributes(dir); !kept) {
    return fail("cannot fetch " + std::string(url) + ": " + kept.error().message);
  }
  return {};
}

bool git_has_commit(const fs::path& dir, std::string_view commit) {
  auto verified =
      run_git({"rev-parse", "--verify", "--quiet", std::string(commit) + "^{commit}"}, dir);
  return verified && verified->exit_code == 0 && ascii_lower(trim_line(verified->out)) == commit;
}

std::string git_object_type(const fs::path& dir, std::string_view sha) {
  auto type = run_git({"cat-file", "-t", std::string(sha)}, dir);
  if (!type || type->exit_code != 0) {
    return {};
  }
  return std::string(trim_line(type->out));
}

// Fetches `commit` from `url` into a fresh repository at `staging`, without history where the
// remote allows it, and checks it out. `ref_kind` and `ref`
// say what the commit was pinned from; they give a second refspec to try when the remote does
// not serve an unadvertised commit. An error when what was checked out is not `commit`.
Result<void> fetch_commit(const fs::path& staging, std::string_view url,
                          std::string_view ref_kind, std::string_view ref,
                          std::string_view commit) {
  const std::string url_text(url);
  if (auto init = init_git_repo(staging, url_text); !init) {
    return std::unexpected(init.error());
  }

  const auto run_fetch = [&](std::vector<std::string> fetch_args) -> Result<Captured> {
    fetch_args.insert(fetch_args.begin(), "fetch");
    return run_git(std::move(fetch_args), staging);
  };

  // Attempt 1: fetch exactly the pinned commit at depth 1, without history.
  bool have_commit = false;
  auto direct = run_fetch({"-q", "--depth=1", "--no-tags", "--", url_text, std::string(commit)});
  if (!direct) {
    return fail("cannot fetch " + url_text + ": " + direct.error().message);
  }
  if (direct->exit_code == 0) {
    have_commit = git_has_commit(staging, commit);
  } else if (is_unreachable_git_error(direct->err)) {
    return fail("cannot fetch " + url_text + ": " +
                git_error_reason(direct->err, direct->exit_code));
  }

  // Attempt 2: when the remote disallows fetching unadvertised SHAs directly, try a depth-1
  // fetch of the requested tag, branch, or HEAD.
  if (!have_commit && (ref_kind == "tag" || ref_kind == "branch" || ref_kind.empty())) {
    std::string refspec;
    if (ref_kind == "tag" && !ref.empty()) {
      refspec = "refs/tags/" + std::string(ref);
    } else if (ref_kind == "branch" && !ref.empty()) {
      refspec = "refs/heads/" + std::string(ref);
    } else if (ref_kind.empty()) {
      refspec = "HEAD";
    }
    if (!refspec.empty()) {
      auto by_ref = run_fetch({"-q", "--depth=1", "--no-tags", "--", url_text, refspec});
      if (!by_ref) {
        return fail("cannot fetch " + url_text + ": " + by_ref.error().message);
      }
      if (by_ref->exit_code == 0) {
        have_commit = git_has_commit(staging, commit);
      } else if (is_unreachable_git_error(by_ref->err)) {
        return fail("cannot fetch " + url_text + ": " +
                    git_error_reason(by_ref->err, by_ref->exit_code));
      }
    }
  }

  // Attempt 3: full fetch fallback for remotes that forbid unadvertised SHA wants when the
  // pinned commit is not a current branch/tag tip. Start from a clean repo to avoid shallow
  // graft artefacts from earlier attempts.
  if (!have_commit) {
    if (auto init = init_git_repo(staging, url_text); !init) {
      return std::unexpected(init.error());
    }
    auto full = run_fetch({"-q", "--no-tags", "--", url_text,
                           "+refs/heads/*:refs/remotes/origin/*", "+refs/tags/*:refs/tags/*"});
    if (!full) {
      return fail("cannot fetch " + url_text + ": " + full.error().message);
    }
    if (full->exit_code != 0) {
      return fail("cannot fetch " + url_text + ": " +
                  git_error_reason(full->err, full->exit_code));
    }
    have_commit = git_has_commit(staging, commit);
    if (!have_commit) {
      // Also cover a commit reachable only from a detached remote HEAD.
      auto head_fetch = run_fetch({"-q", "--no-tags", "--", url_text, "HEAD"});
      if (head_fetch && head_fetch->exit_code == 0) {
        have_commit = git_has_commit(staging, commit);
      }
    }
  }

  if (!have_commit) {
    const std::string obj_type = git_object_type(staging, commit);
    if (!obj_type.empty() && obj_type != "commit") {
      return fail("cannot fetch " + url_text + ": " + std::string(commit) + " is a " + obj_type +
                  ", not a commit");
    }
    return fail("cannot fetch " + url_text + ": commit " + std::string(commit) + " not found");
  }

  auto checked_out = write_files({"checkout", "-q", "--force", "--detach", std::string(commit)},
                                 staging, commit);
  if (!checked_out) {
    return fail("cannot fetch " + url_text + ": " + checked_out.error().message);
  }
  if (checked_out->exit_code != 0) {
    return fail("cannot fetch " + url_text + ": " +
                git_error_reason(checked_out->err, checked_out->exit_code));
  }

  // Verify the checked-out commit matches the pinned SHA exactly.
  auto head = run_git({"rev-parse", "--verify", "--quiet", "HEAD"}, staging);
  if (!head) {
    return fail("cannot fetch " + url_text + ": " + head.error().message);
  }
  const std::string actual_commit =
      head->exit_code == 0 ? ascii_lower(trim_line(head->out)) : std::string();
  if (actual_commit != commit) {
    return fail("cannot fetch " + url_text + ": expected commit " + std::string(commit) + ", got " +
                (actual_commit.empty() ? "none" : actual_commit));
  }

  return {};
}

// Removes the `.git` folder of the checkout at `dir`, so it holds only the working tree.
Result<void> remove_git_dir(const fs::path& dir, std::string_view url) {
  const fs::path git_dir = dir / ".git";
  if (const std::error_code rm_err = remove_tree(git_dir); rm_err) {
    return fail("cannot fetch " + std::string(url) + ": cannot remove .git: " + os_message(rm_err));
  }
  std::error_code stat_err;
  if (fs::exists(fs::symlink_status(git_dir, stat_err))) {
    return fail("cannot fetch " + std::string(url) + ": .git could not be removed");
  }
  return {};
}

// A local path or `file:` URL, as opposed to one that names a host.
bool is_local_url(std::string_view url) {
  const bool drive = url.size() >= 2 && url[1] == ':' &&
                     ((url[0] >= 'a' && url[0] <= 'z') || (url[0] >= 'A' && url[0] <= 'Z'));
  return url.starts_with("file:") || url.starts_with("/") || url.starts_with("\\") ||
         url.starts_with("./") || url.starts_with("../") || drive;
}

constexpr std::string_view gitlink = "160000 commit ";
constexpr std::string_view symbolic_link = "120000 blob ";

// What is of `kind` in the commit checked out at `dir`: path -> object.
Result<std::map<std::string, std::string>> list_tree_entries(const fs::path& dir,
                                                             std::string_view url,
                                                             std::string_view kind) {
  auto listed = run_git({"ls-tree", "-r", "-z", "--full-tree", "HEAD"}, dir);
  if (!listed) {
    return fail("cannot fetch " + std::string(url) + ": " + listed.error().message);
  }
  if (listed->exit_code != 0) {
    return fail("cannot fetch " + std::string(url) + ": " +
                git_error_reason(listed->err, listed->exit_code));
  }
  // Each entry is "<mode> <type> <object>\t<path>\0".
  std::map<std::string, std::string> links;
  std::string_view rest = listed->out;
  while (!rest.empty()) {
    const std::size_t end = std::min(rest.find('\0'), rest.size());
    const std::string_view entry = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    const std::size_t tab = entry.find('\t');
    if (tab == std::string_view::npos || !entry.starts_with(kind)) {
      continue;
    }
    const std::string_view object = entry.substr(kind.size(), tab - kind.size());
    if (is_hex(object, commit_length)) {
      links.emplace(std::string(entry.substr(tab + 1)), ascii_lower(object));
    }
  }
  return links;
}

// The URLs `.gitmodules` at `dir` gives the submodules: path -> URL as written.
std::map<std::string, std::string> read_gitmodules(const fs::path& dir) {
  std::map<std::string, std::string> path_of; // submodule name -> path
  std::map<std::string, std::string> url_of;  // submodule name -> URL
  if (!fs::is_regular_file(dir / ".gitmodules")) {
    return {};
  }
  auto listed = run_git(
      {"config", "-z", "-f", ".gitmodules", "--get-regexp", "^submodule\\..*\\.(path|url)$"}, dir);
  if (!listed || listed->exit_code != 0) {
    return {};
  }
  // Each entry is "submodule.<name>.<variable>\n<value>\0".
  std::string_view rest = listed->out;
  while (!rest.empty()) {
    const std::size_t end = std::min(rest.find('\0'), rest.size());
    const std::string_view entry = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    const std::size_t newline = entry.find('\n');
    if (newline == std::string_view::npos) {
      continue;
    }
    std::string_view key = entry.substr(0, newline);
    const std::string value(entry.substr(newline + 1));
    constexpr std::string_view prefix = "submodule.";
    if (!key.starts_with(prefix)) {
      continue;
    }
    key.remove_prefix(prefix.size());
    if (key.ends_with(".path")) {
      path_of[std::string(key.substr(0, key.size() - 5))] = value;
    } else if (key.ends_with(".url")) {
      url_of[std::string(key.substr(0, key.size() - 4))] = value;
    }
  }
  std::map<std::string, std::string> out;
  for (const auto& [name, path] : path_of) {
    if (const auto it = url_of.find(name); it != url_of.end()) {
      out[path] = it->second;
    }
  }
  return out;
}

// Fetches the submodules `wanted` of the commit checked out at `dir` (fetched from `url`), each
// at its gitlink, and removes their `.git` folders. With `wanted.all`, also their submodules.
Result<void> fetch_submodules(const fs::path& dir, std::string_view url,
                              std::string_view commit, const Submodules& wanted) {
  auto links = list_tree_entries(dir, url, gitlink);
  if (!links) {
    return std::unexpected(links.error());
  }
  std::vector<std::string> paths;
  if (wanted.all) {
    for (const auto& [path, link] : *links) {
      // Git refuses to check out such paths; never let one lead outside the source folder.
      const fs::path relative(path);
      if (relative.is_absolute() || relative.has_root_name() ||
          std::any_of(relative.begin(), relative.end(),
                      [](const fs::path& part) { return part == ".."; })) {
        return fail("cannot fetch " + std::string(url) + ": submodule path `" + path +
                    "` leads outside the source");
      }
      paths.push_back(path);
    }
  } else {
    for (const std::string& path : wanted.paths) {
      if (!links->contains(path) && wanted.only_present) {
        continue;
      }
      if (!links->contains(path)) {
        std::vector<std::string> known;
        for (const auto& [known_path, link] : *links) {
          known.push_back(known_path);
        }
        return fail("`" + path + "` is not a submodule of " + std::string(url) + " at " +
                        std::string(commit),
                    format_available("submodules", known));
      }
      paths.push_back(path);
    }
  }
  const std::map<std::string, std::string> urls = read_gitmodules(dir);
  for (const std::string& path : paths) {
    const std::string& link = links->at(path);
    const auto written = urls.find(path);
    if (written == urls.end()) {
      return fail("cannot fetch submodule `" + path + "` of " + std::string(url) +
                  ": .gitmodules gives it no URL");
    }
    auto sub_url = resolve_submodule_url(url, written->second);
    if (!sub_url) {
      return fail("cannot fetch submodule `" + path + "` of " + std::string(url) + ": " +
                  sub_url.error().message);
    }
    if (sub_url->find("::") != std::string::npos ||
        (is_local_url(*sub_url) && !is_local_url(url))) {
      return fail("cannot fetch submodule `" + path + "` of " + std::string(url) +
                  ": refusing its URL " + *sub_url);
    }
    const fs::path sub_dir = dir / fs::path(path);
    // A folder of the parent on the way that is a link would take the checkout outside it.
    if (auto checked = check_no_links(dir, fs::path(path), PathKind::folder); !checked) {
      return fail("cannot fetch submodule `" + path + "` of " + std::string(url) + ": " +
                  checked.error().message);
    }
    const auto about_submodule = [&](const Error& error) {
      return Error{error.message + " (submodule `" + path + "` of " + std::string(url) + ")",
                   error.help, error.exit_code};
    };
    if (auto fetched = fetch_commit(sub_dir, *sub_url, "rev", link, link); !fetched) {
      return std::unexpected(about_submodule(fetched.error()));
    }
    if (wanted.all) {
      if (auto nested = fetch_submodules(sub_dir, *sub_url, link, wanted); !nested) {
        return nested;
      }
    }
    if (auto removed = remove_git_dir(sub_dir, *sub_url); !removed) {
      return removed;
    }
  }
  return {};
}

Result<void> fetch_git_source(const fs::path& staging, const Pin& pin, std::string_view commit) {
  if (auto git = need_git(pin.url, "fetch"); !git) {
    return std::unexpected(git.error());
  }
  if (auto fetched = fetch_commit(staging, pin.url, pin.ref_kind, pin.ref, commit);
      !fetched) {
    return fetched;
  }
  if (!pin.submodules.empty()) {
    if (auto fetched = fetch_submodules(staging, pin.url, commit, pin.submodules);
        !fetched) {
      return fetched;
    }
  }
  return remove_git_dir(staging, pin.url);
}

// The local name of a downloaded archive. extract() reads what it is from its content: a URL
// often names no file (NuGet's .../package/<name>/<version>) or one of a kind it does not say
// (a .nupkg is a zip archive).
constexpr std::string_view archive_file = "archive";

std::string strip_unpack_prefix(std::string_view message, const fs::path& archive) {
  const std::string prefix = "cannot unpack " + archive.string() + ": ";
  if (message.starts_with(prefix)) {
    return std::string(message.substr(prefix.size()));
  }
  return std::string(message);
}

Result<fs::path> fetch_url_source(const fs::path& staging, const Pin& pin,
                                  std::string_view expected_sha) {
  const fs::path archive_path = staging / archive_file;
  if (auto downloaded = download(pin.url, archive_path); !downloaded) {
    return std::unexpected(downloaded.error());
  }

  auto actual_sha = sha256_file(archive_path);
  if (!actual_sha) {
    std::error_code ignored;
    fs::remove(archive_path, ignored);
    return fail("cannot hash " + pin.url + ": " + actual_sha.error().message);
  }
  if (*actual_sha != expected_sha) {
    std::error_code ignored;
    fs::remove(archive_path, ignored);
    return fail("checksum mismatch for " + pin.url + ": expected " + std::string(expected_sha) +
                    ", got " + *actual_sha,
                "try again, in case the download was damaged; if it stays so, the file at this URL "
                "is not the one that was pinned");
  }

  const fs::path unpacked = staging / "unpacked";
  auto extracted = extract(archive_path, unpacked);
  std::error_code ignored;
  fs::remove(archive_path, ignored);
  if (!extracted) {
    return fail("cannot unpack " + pin.url + ": " +
                    strip_unpack_prefix(extracted.error().message, archive_path),
                extracted.error().help);
  }

  // When the archive holds a single top-level folder and nothing else, that folder's contents
  // become the source root.
  std::error_code iter_err;
  fs::path single_dir;
  std::size_t entry_count = 0;
  for (auto it = fs::directory_iterator(unpacked, iter_err);
       !iter_err && it != fs::directory_iterator(); it.increment(iter_err)) {
    ++entry_count;
    if (entry_count == 1) {
      std::error_code stat_err;
      if (fs::symlink_status(it->path(), stat_err).type() == fs::file_type::directory &&
          !stat_err) {
        single_dir = it->path();
      }
    } else {
      single_dir.clear();
      break;
    }
  }
  if (iter_err) {
    return fail("cannot inspect unpacked " + pin.url + ": " + os_message(iter_err));
  }
  if (single_dir.empty()) {
    return unpacked;
  }
  // extract() judged the links against the folder it unpacked into: one in the top folder that
  // leads to that folder (`up -> ..`) would lead outside the source once the top folder is it.
  if (auto checked = check_unpacked(archive_path, single_dir); !checked) {
    return fail("cannot unpack " + pin.url + ": " +
                strip_unpack_prefix(checked.error().message, archive_path));
  }
  return single_dir;
}

Result<fs::path> make_temp_dir(std::string_view url) {
  std::error_code error;
  const fs::path base = fs::temp_directory_path(error);
  if (error) {
    return fail("cannot download " + std::string(url) + ": cannot find temporary folder: " +
                os_message(error));
  }
  std::random_device random;
  fs::path dir;
  do {
    dir = base / ("mud-pin-" + std::to_string(process_id()) + "-" + std::to_string(random()));
  } while (!fs::create_directory(dir, error) && !error);
  if (error) {
    return fail("cannot download " + std::string(url) + ": cannot create " + dir.string() + ": " +
                os_message(error));
  }
  return dir;
}

} // namespace

Result<std::string> resolve_submodule_url(std::string_view parent, std::string_view url) {
  if (!url.starts_with("./") && !url.starts_with("../")) {
    return std::string(url);
  }
  std::string base(parent);
  while (base.size() > 1 && base.back() == '/') {
    base.pop_back();
  }
  // Where the path starts: after the host of "scheme://host", after "host:" of "host:path"
  // (scp form), or at the start of a local path.
  std::size_t path_start = 0;
  if (const std::size_t scheme = base.find("://"); scheme != std::string::npos) {
    path_start = std::min(base.find('/', scheme + 3), base.size());
  } else if (const std::size_t colon = base.find(':');
             colon != std::string::npos && colon > 1 && colon < base.find('/')) {
    path_start = colon + 1;
  }
  std::string_view rest = url;
  for (;;) {
    if (rest.starts_with("./")) {
      rest.remove_prefix(2);
    } else if (rest.starts_with("../")) {
      rest.remove_prefix(3);
      const std::size_t slash = base.rfind('/');
      if (slash != std::string::npos && slash >= path_start && slash > 0) {
        base.resize(slash);
      } else if (base.size() > path_start) {
        base.resize(path_start);
      } else {
        return fail("relative URL " + std::string(url) + " goes above " + std::string(parent));
      }
    } else {
      break;
    }
  }
  if (!base.empty() && base.back() != '/' && base.back() != ':') {
    base += '/';
  }
  return base + std::string(rest);
}

Result<Pin> resolve_git(const GitRequest& request) {
  if (request.url.empty()) {
    return fail("cannot resolve git source: URL is empty");
  }
  if (request.ref_kind.empty()) {
    if (!request.ref.empty()) {
      return fail("cannot resolve " + request.url + ": ref must be empty for the default branch");
    }
  } else if (request.ref_kind == "rev") {
    if (!is_hex(request.ref, commit_length)) {
      return fail("cannot resolve " + request.url + ": rev `" + request.ref +
                  "` must be a 40-character hexadecimal commit SHA");
    }
    Pin pin;
    pin.kind = Pin::Kind::git;
    pin.url = request.url;
    pin.ref_kind = "rev";
    pin.ref = request.ref;
    pin.commit = ascii_lower(request.ref);
    return pin;
  } else if (request.ref_kind == "tag" || request.ref_kind == "branch") {
    if (request.ref.empty()) {
      return fail("cannot resolve " + request.url + ": " + request.ref_kind +
                  " must not be empty");
    }
  } else {
    return fail("cannot resolve " + request.url + ": unknown ref kind `" + request.ref_kind + "`");
  }

  if (auto git = need_git(request.url, "resolve"); !git) {
    return std::unexpected(git.error());
  }

  std::vector<std::string> args = {"ls-remote"};
  if (request.ref_kind == "tag") {
    args.insert(args.end(), {"--tags", "--", request.url});
  } else if (request.ref_kind == "branch") {
    args.insert(args.end(), {"--heads", "--", request.url});
  } else {
    args.insert(args.end(), {"--", request.url, "HEAD"});
  }

  auto listed = run_git(std::move(args));
  if (!listed) {
    return fail("cannot resolve " + request.url + ": " + listed.error().message);
  }
  if (listed->exit_code != 0) {
    return fail("cannot resolve " + request.url + ": " +
                git_error_reason(listed->err, listed->exit_code));
  }

  const std::vector<LsRemoteEntry> entries = parse_ls_remote(listed->out);
  Pin pin;
  pin.kind = Pin::Kind::git;
  pin.url = request.url;
  pin.ref_kind = request.ref_kind;
  pin.ref = request.ref;

  if (request.ref_kind.empty()) {
    for (const LsRemoteEntry& entry : entries) {
      if (entry.ref == "HEAD") {
        pin.commit = entry.sha;
        return pin;
      }
    }
    return fail("cannot resolve " + request.url + ": remote has no default branch");
  }

  if (request.ref_kind == "branch") {
    constexpr std::string_view prefix = "refs/heads/";
    std::map<std::string, std::string> branches;
    for (const LsRemoteEntry& entry : entries) {
      if (entry.ref.starts_with(prefix)) {
        branches[entry.ref.substr(prefix.size())] = entry.sha;
      }
    }
    if (const auto it = branches.find(request.ref); it != branches.end()) {
      pin.commit = it->second;
      return pin;
    }
    std::vector<std::string> names;
    names.reserve(branches.size());
    for (const auto& [branch_name, sha] : branches) {
      names.push_back(branch_name);
    }
    return fail("branch `" + request.ref + "` not found in " + request.url,
                format_available("branches", names));
  }

  // request.ref_kind == "tag": annotated tags carry a peeled `^{}` line pointing to the commit.
  constexpr std::string_view prefix = "refs/tags/";
  constexpr std::string_view peeled_suffix = "^{}";
  struct TagRef {
    std::string commit;
    bool peeled = false;
  };
  std::map<std::string, TagRef> tags;
  for (const LsRemoteEntry& entry : entries) {
    if (!entry.ref.starts_with(prefix)) {
      continue;
    }
    std::string_view rest = std::string_view(entry.ref).substr(prefix.size());
    if (rest.ends_with(peeled_suffix)) {
      rest.remove_suffix(peeled_suffix.size());
      if (!rest.empty()) {
        tags[std::string(rest)] = TagRef{entry.sha, true};
      }
    } else if (!rest.empty()) {
      TagRef& slot = tags[std::string(rest)];
      if (!slot.peeled) {
        slot.commit = entry.sha;
      }
    }
  }
  if (const auto it = tags.find(request.ref); it != tags.end()) {
    pin.commit = it->second.commit;
    return pin;
  }
  std::vector<std::string> names;
  names.reserve(tags.size());
  for (const auto& [tag_name, ref] : tags) {
    names.push_back(tag_name);
  }
  return fail("tag `" + request.ref + "` not found in " + request.url,
              format_available("tags", names));
}

Result<Pin> resolve_git_ref(const std::string& url, const std::string& ref) {
  if (ref.empty()) {
    return resolve_git(GitRequest{url, "", ""});
  }
  if (is_hex(ref, commit_length)) {
    return resolve_git(GitRequest{url, "rev", ref});
  }
  if (url.empty()) {
    return fail("cannot resolve git source: URL is empty");
  }
  if (auto git = need_git(url, "resolve"); !git) {
    return std::unexpected(git.error());
  }
  auto listed = run_git({"ls-remote", "--tags", "--heads", "--", url});
  if (!listed) {
    return fail("cannot resolve " + url + ": " + listed.error().message);
  }
  if (listed->exit_code != 0) {
    return fail("cannot resolve " + url + ": " + git_error_reason(listed->err, listed->exit_code));
  }
  const std::string tag = "refs/tags/" + ref;
  std::string tag_commit;
  bool peeled = false;
  std::string branch_commit;
  std::vector<std::string> tags;
  for (const LsRemoteEntry& entry : parse_ls_remote(listed->out)) {
    if (entry.ref == tag + "^{}") {
      tag_commit = entry.sha;
      peeled = true;
    } else if (entry.ref == tag && !peeled) {
      tag_commit = entry.sha;
    } else if (entry.ref == "refs/heads/" + ref) {
      branch_commit = entry.sha;
    }
    if (entry.ref.starts_with("refs/tags/") && !entry.ref.ends_with("^{}")) {
      tags.push_back(entry.ref.substr(std::string_view("refs/tags/").size()));
    }
  }
  Pin pin;
  pin.kind = Pin::Kind::git;
  pin.url = url;
  pin.ref = ref;
  if (!tag_commit.empty()) {
    pin.ref_kind = "tag";
    pin.commit = tag_commit;
    return pin;
  }
  if (!branch_commit.empty()) {
    pin.ref_kind = "branch";
    pin.commit = branch_commit;
    return pin;
  }
  std::sort(tags.begin(), tags.end());
  return fail("`" + ref + "` is neither a tag nor a branch of " + url,
              format_available("tags", tags));
}

Result<void> check_pinned_commit(const Pin& pin) {
  if (auto git = need_git(pin.url, "check"); !git) {
    return std::unexpected(git.error());
  }
  const auto cannot_ask = [&](const std::string& reason) {
    return fail("cannot ask " + pin.url + ": " + reason);
  };
  const std::string tag = "refs/tags/" + pin.ref;
  const std::string branch = "refs/heads/" + pin.ref;
  std::vector<std::string> args = {"ls-remote"};
  if (pin.ref_kind == "tag") {
    args.insert(args.end(), {"--", pin.url, tag, tag + "^{}"});
  } else if (pin.ref_kind == "branch") {
    args.insert(args.end(), {"--", pin.url, branch});
  } else if (pin.ref_kind == "rev") {
    args.insert(args.end(), {"--heads", "--tags", "--", pin.url});
  } else {
    args.insert(args.end(), {"--", pin.url, "HEAD"});
  }
  auto listed = run_git(std::move(args));
  if (!listed) {
    return cannot_ask(listed.error().message);
  }
  if (listed->exit_code != 0) {
    return cannot_ask(git_error_reason(listed->err, listed->exit_code));
  }
  const std::vector<LsRemoteEntry> refs = parse_ls_remote(listed->out);
  const auto at = [&](std::string_view ref) {
    const auto it = std::find_if(refs.begin(), refs.end(),
                                 [&](const LsRemoteEntry& entry) { return entry.ref == ref; });
    return it == refs.end() ? std::string() : it->sha;
  };

  if (pin.ref_kind == "tag") {
    // An annotated tag names the commit in its peeled line.
    std::string named = at(tag + "^{}");
    if (named.empty()) {
      named = at(tag);
    }
    if (named == pin.commit) {
      return {};
    }
    return fail("commit " + pin.commit + " is not what the tag `" + pin.ref + "` of " + pin.url +
                " names: " + (named.empty() ? "it has no such tag" : "that is " + named),
                {}, exit_usage);
  }

  std::string where = "of any branch or tag";
  std::vector<std::string> refspecs = {"+refs/heads/*:refs/checked/heads/*",
                                       "+refs/tags/*:refs/checked/tags/*"};
  if (pin.ref_kind == "branch") {
    where = "of the branch `" + pin.ref + "`";
    refspecs = {"+" + branch + ":refs/checked/branch"};
  } else if (pin.ref_kind.empty()) {
    where = "of the default branch";
    refspecs = {"+HEAD:refs/checked/default"};
  }
  const bool newest =
      pin.ref_kind == "rev"
          ? std::any_of(refs.begin(), refs.end(),
                        [&](const LsRemoteEntry& entry) { return entry.sha == pin.commit; })
          : at(pin.ref_kind == "branch" ? branch : "HEAD") == pin.commit;
  if (newest) {
    return {};
  }
  const auto not_there = [&] {
    return fail("commit " + pin.commit + " is not a commit " + where + " of " + pin.url, {},
                exit_usage);
  };
  if (refs.empty()) {
    return not_there();
  }

  // Not the newest commit: looked for in the history, which is fetched without its files where
  // the remote can leave them out.
  auto temp_dir = make_temp_dir(pin.url);
  if (!temp_dir) {
    return std::unexpected(temp_dir.error());
  }
  CleanupDir cleanup(*temp_dir);
  const fs::path history = *temp_dir / "history";
  if (auto init = init_git_repo(history, pin.url); !init) {
    return std::unexpected(init.error());
  }
  std::vector<std::string> fetch = {"fetch",     "-q", "--filter=tree:0",
                                    "--no-tags", "--", pin.url};
  fetch.insert(fetch.end(), refspecs.begin(), refspecs.end());
  auto fetched = run_git(std::move(fetch), history);
  if (!fetched) {
    return cannot_ask(fetched.error().message);
  }
  if (fetched->exit_code != 0) {
    return cannot_ask(git_error_reason(fetched->err, fetched->exit_code));
  }
  // A commit the history lacks is not asked for one by one: a host would serve a fork's.
  auto contains =
      git_command({"for-each-ref", "--count=1", "--contains", pin.commit, "refs/checked/"},
                  GitRepository{history / ".git", history});
  if (!contains) {
    return cannot_ask("git is not installed");
  }
  contains->env["GIT_NO_LAZY_FETCH"] = "1";
  auto found = capture(*contains);
  if (!found) {
    return cannot_ask(found.error().message);
  }
  if (found->exit_code != 0 || trim_line(found->out).empty()) {
    return not_there();
  }
  return {};
}

namespace {
// Part of the name of every note, and changed when what a note means does: 2 since a pin that only
// an index gave is noted with that index.
constexpr std::string_view pin_notes = "2\n";

fs::path pin_file(const Layout& layout, const std::string& claim) {
  return layout.pins() / sha256_hex(std::string(pin_notes) + claim).substr(0, 32);
}
} // namespace

bool pin_known(const Layout& layout, const std::string& claim) {
  std::error_code error;
  return fs::is_regular_file(pin_file(layout, claim), error);
}

void remember_pin(const Layout& layout, const std::string& claim) {
  if (!pin_known(layout, claim)) {
    (void)write_file(pin_file(layout, claim), claim + "\n");
  }
}

Result<std::string> fetch_git_folder(const std::string& url, const std::string& branch,
                                     const std::string& folder,
                                     const std::vector<std::string>& patterns,
                                     const std::function<bool(std::string_view)>& no_link,
                                     const fs::path& dest) {
  if (auto git = need_git(url, "fetch"); !git) {
    return std::unexpected(git.error());
  }
  std::random_device random;
  const fs::path clone = dest.parent_path() / (dest.filename().string() + ".clone-" +
                                               std::to_string(process_id()) + "-" +
                                               std::to_string(random()));
  const auto failed = [&](const std::string& reason) -> std::unexpected<Error> {
    remove_tree(clone);
    return fail("cannot fetch " + url + ": " + reason);
  };

  // Without blobs, then only the files asked for are checked out: the download is the commit's
  // trees and those files.
  std::vector<std::string> args = {
      "clone",     "--quiet",           "--depth",      "1",
      "--no-tags", "--filter=blob:none", "--no-checkout"};
  if (!branch.empty()) {
    args.insert(args.end(), {"--branch", branch});
  }
  args.insert(args.end(), {"--", url, clone.string()});
  auto cloned = run_git(std::move(args));
  if (!cloned) {
    return failed(cloned.error().message);
  }
  if (cloned->exit_code != 0) {
    return failed(git_error_reason(cloned->err, cloned->exit_code));
  }
  if (auto kept = fix_attributes(clone); !kept) {
    return failed(kept.error().message);
  }
  // Looked for in the commit: the patterns pass over a link in the place of a folder, and git
  // writes one as a plain file on Windows.
  auto links = list_tree_entries(clone, url, symbolic_link);
  if (!links) {
    remove_tree(clone);
    return std::unexpected(links.error());
  }
  const std::string start = folder.empty() ? std::string() : folder + "/";
  for (const auto& [path, object] : *links) {
    // A link on the way to `folder`, or one in it.
    if (start.starts_with(path + "/") ||
        (path.starts_with(start) && no_link(std::string_view(path).substr(start.size())))) {
      return failed("it holds a symbolic link: " + path);
    }
  }
  // The file that `git sparse-checkout set --no-cone` writes, whose options differ between
  // versions of git.
  std::string sparse;
  for (const std::string& pattern : patterns) {
    sparse += (folder.empty() ? "" : "/" + folder) + pattern + "\n";
  }
  if (auto written = write_file(clone / ".git" / "info" / "sparse-checkout", sparse); !written) {
    return failed(written.error().message);
  }
  for (const auto& [key, value] :
       {std::pair{"core.sparseCheckout", "true"}, std::pair{"core.sparseCheckoutCone", "false"}}) {
    auto set = run_git({"config", key, value}, clone);
    if (!set) {
      return failed(set.error().message);
    }
    if (set->exit_code != 0) {
      return failed(git_error_reason(set->err, set->exit_code));
    }
  }
  auto checked_out = write_files({"checkout", "--quiet", "--force"}, clone, "HEAD");
  if (!checked_out) {
    return failed(checked_out.error().message);
  }
  if (checked_out->exit_code != 0) {
    return failed(git_error_reason(checked_out->err, checked_out->exit_code));
  }
  auto head = run_git({"rev-parse", "--verify", "--quiet", "HEAD"}, clone);
  if (!head) {
    return failed(head.error().message);
  }
  std::string commit = head->out.substr(0, head->out.find_first_of("\r\n"));
  if (head->exit_code != 0 || !is_hex(commit, commit_length)) {
    return failed("the clone has no commit");
  }
  const fs::path from = folder.empty() ? clone : clone / fs::path(folder);
  std::error_code error;
  if (!fs::is_directory(from, error)) {
    return failed("commit " + commit.substr(0, 10) + " has no folder " + folder);
  }
  if (folder.empty()) {
    remove_tree(clone / ".git");
  }
  rename_path(from, dest, error);
  if (error) {
    return failed("cannot move the files to " + dest.string() + ": " + os_message(error));
  }
  remove_tree(clone);
  return ascii_lower(commit);
}

Result<Pin> pin_archive(const std::string& url,
                        const std::function<Result<void>(const std::filesystem::path&)>& check) {
  if (url.empty()) {
    return fail("cannot download archive: URL is empty");
  }
  auto temp_dir = make_temp_dir(url);
  if (!temp_dir) {
    return std::unexpected(temp_dir.error());
  }
  CleanupDir cleanup(*temp_dir);

  const fs::path archive_path = *temp_dir / archive_file;
  if (auto downloaded = download(url, archive_path); !downloaded) {
    return std::unexpected(downloaded.error());
  }
  if (check) {
    if (auto checked = check(archive_path); !checked) {
      return std::unexpected(checked.error());
    }
  }
  auto hash = sha256_file(archive_path);
  if (!hash) {
    return fail("cannot hash " + url + ": " + hash.error().message);
  }
  Pin pin;
  pin.kind = Pin::Kind::url;
  pin.url = url;
  pin.sha256 = std::move(*hash);
  return pin;
}

namespace {

// What a path source's fingerprint leaves out: hidden files and folders, and CMake build folders.
bool is_hidden(std::string_view name) { return name.starts_with("."); }

bool is_build_folder(const fs::path& folder) {
  std::error_code error;
  return fs::is_regular_file(folder / "CMakeCache.txt", error);
}

} // namespace

bool in_path_fingerprint(const fs::path& dir, const fs::path& relative) {
  fs::path folder = dir;
  for (auto part = relative.begin(); part != relative.end(); ++part) {
    if (is_hidden(part->string()) || (part != relative.begin() && is_build_folder(folder))) {
      return false;
    }
    folder /= *part;
  }
  return true;
}

Result<std::string> path_fingerprint(const fs::path& dir) {
  std::error_code error;
  if (!fs::is_directory(dir, error)) {
    return fail(dir.string() + " is not a folder");
  }
  // One line per entry: "<relative path>\t<f|l>\t<size or link target>\t<time>".
  std::vector<std::string> lines;
  std::vector<fs::path> pending = {fs::path()};
  while (!pending.empty()) {
    const fs::path relative = std::move(pending.back());
    pending.pop_back();
    const fs::path folder = dir / relative;
    if (!relative.empty() && is_build_folder(folder)) {
      continue;
    }
    for (fs::directory_iterator it(folder, error), end; it != end; it.increment(error)) {
      if (error) {
        break;
      }
      const std::string name = it->path().filename().string();
      if (is_hidden(name)) {
        continue;
      }
      const fs::path child = relative / it->path().filename();
      const fs::file_status status = it->symlink_status(error);
      if (error) {
        break;
      }
      if (fs::is_directory(status)) {
        pending.push_back(child);
        continue;
      }
      std::string line = child.generic_string() + '\t';
      if (fs::is_symlink(status)) {
        line += "l\t" + fs::read_symlink(it->path(), error).generic_string();
      } else {
        line += "f\t" + std::to_string(it->file_size(error)) + '\t' +
                std::to_string(static_cast<long long>(
                    it->last_write_time(error).time_since_epoch().count()));
      }
      if (error) {
        break;
      }
      lines.push_back(std::move(line));
    }
    if (error) {
      return fail("cannot read " + folder.string() + ": " + os_message(error));
    }
  }
  std::sort(lines.begin(), lines.end());
  std::string all;
  for (const std::string& line : lines) {
    all += line;
    all += '\n';
  }
  return sha256_hex(all);
}

std::string lfs_pointer(const fs::path& dir) {
  constexpr std::string_view pointer = "version https://git-lfs.github.com/spec/";
  constexpr std::uintmax_t largest = 1024; // a pointer is no longer, by its specification
  bool used = false;
  std::vector<fs::path> small;
  std::error_code error;
  for (fs::recursive_directory_iterator it(dir, error), end; !error && it != end;
       it.increment(error)) {
    std::error_code ignored;
    if (!fs::is_regular_file(it->symlink_status(ignored))) {
      continue;
    }
    if (it->path().filename() == ".gitattributes") {
      used = used ||
             read_file(it->path()).value_or("").find("filter=lfs") != std::string::npos;
    } else if (it->file_size(ignored) <= largest) {
      small.push_back(it->path());
    }
  }
  if (!used) {
    return {};
  }
  std::sort(small.begin(), small.end());
  for (const fs::path& file : small) {
    if (read_file(file).value_or("").starts_with(pointer)) {
      return generic_relative(file, dir);
    }
  }
  return {};
}

std::vector<std::string> unfetched_submodules(const fs::path& dir) {
  std::vector<std::string> folders;
  std::vector<fs::path> repositories = {dir};
  while (!repositories.empty()) {
    const fs::path repository = std::move(repositories.back());
    repositories.pop_back();
    const std::string modules = read_file(repository / ".gitmodules").value_or("");
    for (std::string_view rest = modules; !rest.empty();) {
      const std::size_t newline = rest.find('\n');
      const std::string_view line = trim_line(rest.substr(0, newline));
      rest.remove_prefix(newline == std::string_view::npos ? rest.size() : newline + 1);
      const std::size_t equals = line.find('=');
      if (equals == std::string_view::npos || trim_line(line.substr(0, equals)) != "path") {
        continue;
      }
      const std::string path(trim_line(line.substr(equals + 1)));
      const fs::path folder = repository / path;
      std::error_code error;
      if (!check_submodule_path(path).empty() || !fs::is_directory(folder, error)) {
        continue; // no path of a submodule, or one that this commit does not have
      }
      if (fs::is_empty(folder, error)) {
        folders.push_back(generic_relative(folder, dir));
      } else {
        repositories.push_back(folder);
      }
    }
  }
  std::sort(folders.begin(), folders.end());
  folders.erase(std::unique(folders.begin(), folders.end()), folders.end());
  return folders;
}

namespace {

// The first line of a patch that makes a symbolic link, or changes where one leads; empty when
// there is none. Git writes a file's kind in its mode, in octal: `new file mode 120000`.
std::string_view link_in_patch(std::string_view patch) {
  while (!patch.empty()) {
    const std::string_view line = patch.substr(0, patch.find('\n'));
    patch.remove_prefix(std::min(line.size() + 1, patch.size()));
    std::string_view mode;
    for (const std::string_view start : {"new file mode ", "new mode "}) {
      if (line.starts_with(start)) {
        mode = line.substr(start.size());
      }
    }
    if (line.starts_with("index ")) { // index <hash>..<hash> <mode>
      const std::size_t space = line.find(' ', std::string_view("index ").size());
      mode = space == std::string_view::npos ? std::string_view() : line.substr(space + 1);
    }
    mode.remove_prefix(std::min(mode.find_first_not_of(" \t0"), mode.size()));
    if (mode.starts_with("12") && trim_line(mode).size() == 6) {
      return trim_line(line);
    }
  }
  return {};
}

// What the index changes in the source at `root` (index.md, "Patches and files"): its patches, in
// their order, then its files. `beside` is a path next to which a patch may be written for git.
Result<void> apply_changes(const fs::path& root, const SourceChanges& changes,
                           const fs::path& beside) {
  for (const SourceChange& patch : changes.patches) {
    if (const std::string_view link = link_in_patch(patch.text); !link.empty()) {
      return fail("the index's patch " + patch.path + " makes a symbolic link: " +
                      std::string(link),
                  "a patch changes plain files only");
    }
    fs::path file = beside;
    file += ".patch";
    CleanupDir cleanup(file);
    if (auto written = write_file(file, patch.text); !written) {
      return std::unexpected(written.error());
    }
    // In no repository: inside one, git passes over the files that are not that repository's. It
    // applies a patch whole or not at all, and writes neither outside the folder it runs in nor
    // through a symbolic link. Without core.symlinks it can make no link either, whatever the
    // patch says: a git before 2.39.2 wrote through one that the same patch made.
    auto command = git_command({"-c", "apply.ignoreWhitespace=no", "-c", "core.symlinks=false",
                                "apply", "-p1", "--whitespace=nowarn", "--",
                                fs::absolute(file).string()});
    if (!command) {
      return fail("cannot apply the index's patch " + patch.path + ": git is not installed",
                  git_install_help());
    }
    command->cwd = root;
    auto applied = capture(*command);
    if (!applied) {
      return std::unexpected(applied.error());
    }
    if (applied->exit_code != 0) {
      return fail("the index's patch " + patch.path + " does not apply to the source: " +
                  git_error_reason(applied->err, applied->exit_code));
    }
  }
  for (const SourceChange& file : changes.files) {
    const fs::path relative(file.path);
    fs::path place = root;
    std::error_code error;
    for (const fs::path& part : relative) {
      place /= part;
      const fs::file_status status = fs::symlink_status(place, error);
      const bool last = place == root / relative;
      if (part == ".." || fs::is_symlink(status) || (last && fs::is_directory(status)) ||
          (!last && fs::exists(status) && !fs::is_directory(status))) {
        return fail("the index's file " + file.path + " has no place in the source: " +
                    place.lexically_relative(root).generic_string() + " is there, and is " +
                    (fs::is_symlink(status) ? "a symbolic link"
                     : last                 ? "a folder"
                                            : "no folder"));
      }
    }
    if (auto written = write_file(place, file.text); !written) {
      return std::unexpected(written.error());
    }
  }
  return {};
}

} // namespace

Result<Source> ensure_source(const Layout& layout, std::string_view name, const Pin& pin,
                             const std::function<void()>& on_wait) {
  if (pin.kind == Pin::Kind::path) {
    std::error_code error;
    if (!fs::is_directory(pin.dir, error)) {
      return fail("the folder " + pin.url + " (" + pin.dir + ") does not exist",
                  "a `path` is relative to the folder of the mud.toml that names it");
    }
    return Source{fs::path(pin.dir), false};
  }
  if (pin.url.empty()) {
    return fail("cannot fetch source: URL is empty");
  }
  if (name.empty()) {
    return fail("cannot fetch " + pin.url + ": package name is empty");
  }

  std::string expected_id_hex;
  if (pin.kind == Pin::Kind::git) {
    if (!is_hex(pin.commit, commit_length)) {
      return fail("cannot fetch " + pin.url + ": invalid commit `" + pin.commit + "`");
    }
    expected_id_hex = ascii_lower(pin.commit);
  } else {
    if (!is_hex(pin.sha256, sha256_length)) {
      return fail("cannot fetch " + pin.url + ": invalid sha256 `" + pin.sha256 + "`");
    }
    expected_id_hex = ascii_lower(pin.sha256);
  }

  // A source folder is read-only from the moment it is complete, and the list of its files is beside
  // it (store.md, "Sources"). One that is not was unpacked by an older mud, or changed since, as one
  // that lacks a file was: it is fetched again.
  const fs::path dest = layout.source_dir(name, pin);
  fs::path list_file = dest;
  list_file += ".files";
  const auto lacks = [&] { // an older mud wrote no list
    return damaged_file(dest, read_file(list_file).value_or(""));
  };
  std::error_code stat_err;
  if (fs::symlink_status(dest, stat_err).type() == fs::file_type::directory && !stat_err &&
      is_read_only(dest) && lacks().empty()) {
    return Source{dest, false};
  }

  const std::string folder_name = std::string(name) + "-" + source_id(pin);
  const fs::path lock_path = layout.locks() / ("src-" + folder_name + ".lock");
  auto lock = lock_file(lock_path, on_wait);
  if (!lock) {
    return fail("cannot fetch " + pin.url + ": " + lock.error().message, lock.error().help);
  }

  // Re-check under the lock: another process may have completed the fetch while we waited.
  stat_err.clear();
  const fs::file_status dest_status = fs::symlink_status(dest, stat_err);
  if (!stat_err && dest_status.type() == fs::file_type::directory) {
    if (is_read_only(dest)) {
      const std::string file = lacks();
      if (file.empty()) {
        return Source{dest, false};
      }
      warning("the source of `" + std::string(name) + "` is damaged and is fetched again: " + file +
              " is gone or was changed, in " + dest.string());
    }
    if (const std::error_code rm_err = remove_tree(dest); rm_err) {
      return fail("cannot fetch " + pin.url + ": cannot remove " + dest.string() +
                  ", which was changed: " + os_message(rm_err));
    }
  } else if (!stat_err && fs::exists(dest_status)) {
    return fail("cannot fetch " + pin.url + ": " + dest.string() + " exists and is not a folder");
  }

  std::error_code error;
  fs::create_directories(layout.src(), error);
  if (error) {
    return fail("cannot fetch " + pin.url + ": cannot create " + layout.src().string() + ": " +
                os_message(error));
  }

  // Constructed after `lock` so CleanupDir always runs before the lock is released.
  const fs::path staging = layout.src() / (folder_name + ".tmp-" + std::to_string(process_id()));
  if (const std::error_code rm_err = remove_tree(staging); rm_err) {
    return fail("cannot fetch " + pin.url + ": cannot clean staging folder " + staging.string() +
                ": " + os_message(rm_err));
  }
  fs::create_directory(staging, error);
  if (error) {
    return fail("cannot fetch " + pin.url + ": cannot create " + staging.string() + ": " +
                os_message(error));
  }
  CleanupDir cleanup(staging);

  fs::path ready_root;
  if (pin.kind == Pin::Kind::git) {
    if (auto fetched = fetch_git_source(staging, pin, expected_id_hex); !fetched) {
      return std::unexpected(fetched.error());
    }
    ready_root = staging;
  } else {
    auto fetched = fetch_url_source(staging, pin, expected_id_hex);
    if (!fetched) {
      return std::unexpected(fetched.error());
    }
    ready_root = std::move(*fetched);
  }

  if (auto changed = apply_changes(ready_root, pin.changes, staging); !changed) {
    return std::unexpected(changed.error());
  }

  const auto files = file_list(ready_root);
  if (!files) {
    return fail("cannot fetch " + pin.url + ": " + files.error().message);
  }
  if (auto written = write_file(list_file, *files); !written) {
    return fail("cannot fetch " + pin.url + ": " + written.error().message);
  }
  rename_path(ready_root, dest, error);
  if (error) {
    return fail("cannot fetch " + pin.url + ": cannot move source into " + dest.string() + ": " +
                os_message(error));
  }
  if (ready_root == staging) {
    cleanup.dismiss();
  }
  // Shared by every build of this source, so no build may change it.
  if (auto locked = make_read_only(dest); !locked) {
    return fail("cannot fetch " + pin.url + ": " + locked.error().message);
  }
  return Source{dest, true};
}

} // namespace mud

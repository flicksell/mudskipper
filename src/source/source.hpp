// Turning what a manifest asks for into a pinned source, and a pinned source into files.
// Rules: docs/contracts/store.md, "Sources".
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "spec/spec.hpp"
#include "store/store.hpp"
#include "util/result.hpp"

namespace mud {

// A git source as a manifest writes it.
struct GitRequest {
  std::string url;
  std::string ref_kind; // "tag" | "branch" | "rev" | "" for the default branch
  std::string ref;      // empty exactly when ref_kind is
};

// The command that installs git on this machine: `xcode-select --install`, `winget install
// Git.Git`, or the Linux distribution's package manager.
std::string git_install_help();

// Asks the remote which commit the request means, with `git ls-remote`. An annotated tag
// gives the commit it points at, not the tag object. A `rev` is returned as it is, without
// asking: it is already a commit. Uses the network unless the URL is local.
// Errors: git is not installed (the help names the install command); the remote cannot be
// reached; the tag or branch does not exist (the help lists up to ten that do).
Result<Pin> resolve_git(const GitRequest& request);

// What a FetchContent GIT_TAG means: a full 40-character commit is a `rev` and is returned
// without asking; empty is the default branch; anything else is a tag of that name, else a
// branch of that name, asked with one `git ls-remote`. The pin's `ref` is `ref` as written and
// its `ref_kind` says which it was. Errors as resolve_git; when it is neither a tag nor a
// branch, the help lists up to ten tags.
Result<Pin> resolve_git_ref(const std::string& url, const std::string& ref);

// Asks the remote of a git pin whether its commit is what it says it was pinned from
// (lockfile.md, "What the repository is asked"): the commit that its tag names now; a commit of its
// branch, or of the default branch, now or earlier; for a `rev`, a commit of any branch or tag. A
// host may serve commits of a fork under the URL of the repository it was forked from, so a
// commit that can be fetched is not yet one of the repository. Errors: it is not; the remote
// cannot be asked.
Result<void> check_pinned_commit(const Pin& pin);

// The pins that are known to be what they claim to be, by what a lockfile says of them, one file
// each under <home>/pins: those mud resolved itself and those that were checked, and those an
// index gave, whose claim names that index. Losing one costs a check.
bool pin_known(const Layout& layout, const std::string& claim);
void remember_pin(const Layout& layout, const std::string& claim);

// The URL of a submodule whose `.gitmodules` URL is `url`, in a repository fetched from
// `parent`. A relative URL (`./x`, `../x`) is resolved against `parent` as git does: each `../`
// drops one path part of it. Any other URL is returned as it is. Fails when `../` goes above
// the host or the root.
Result<std::string> resolve_submodule_url(std::string_view parent, std::string_view url);

// Downloads the archive once and returns a pin with its SHA-256. For `mud add --url` without
// `--sha256`, and for a FetchContent declaration without a SHA-256. `check`, when given, is
// called with the downloaded file before it is hashed, and its failure is the result. Leaves
// nothing in the store.
Result<Pin> pin_archive(const std::string& url,
                        const std::function<Result<void>(const std::filesystem::path&)>& check = {});

// What a path source's content is taken to be (store.md, "Path sources"): the SHA-256 of the
// path, size and modification time of every file under `dir`, and of the target of every
// symbolic link, in path order, read with one status call each and no file opened. Hidden
// files and folders (a name that starts with `.`: `.git`, `.mud`) and CMake build folders (one
// that holds a CMakeCache.txt) are left out. Errors: `dir` is not a folder or cannot be read.
Result<std::string> path_fingerprint(const std::filesystem::path& dir);

// Whether the fingerprint of `dir` covers its file `relative`, which passes through no link.
bool in_path_fingerprint(const std::filesystem::path& dir, const std::filesystem::path& relative);

// Puts `folder` of the newest commit of `branch` of the repository at `url` into `dest`, which
// must not exist yet, without a `.git` folder; the whole tree when `folder` is empty, the
// remote's default branch when `branch` is. Of the folder, only the files that match one of
// `patterns`, which start with `/` at the folder and are otherwise those of a .gitignore. A
// shallow clone that downloads those files only, where the remote allows it. Returns the commit.
// Errors: git is not installed (the help names the install command); the clone fails; the commit
// has no such folder; `folder` or a folder above it is a symbolic link in the commit, or something
// in it that `no_link` names, by its path there.
Result<std::string> fetch_git_folder(const std::string& url, const std::string& branch,
                                     const std::string& folder,
                                     const std::vector<std::string>& patterns,
                                     const std::function<bool(std::string_view)>& no_link,
                                     const std::filesystem::path& dest);

// A file of the source at `dir` that is only the pointer Git LFS commits in place of the file
// itself, which mud does not fetch (store.md, "Sources"), relative to `dir`; empty without one.
std::string lfs_pointer(const std::filesystem::path& dir);

// The submodules of the git source at `dir`, and of those fetched with it, that were not fetched:
// their folders relative to `dir`, sorted. A checkout holds an empty folder for each.
std::vector<std::string> unfetched_submodules(const std::filesystem::path& dir);

struct Source {
  std::filesystem::path dir; // layout.source_dir(name, pin)
  bool fetched = false;      // false when the folder was already there
};

// Makes sure the pinned source is unpacked at layout.source_dir(name, pin). The folder
// appears complete or not at all, and is made read-only: it is never changed afterwards. A
// folder there that is not read-only is deleted and fetched again (store.md, "Sources"). Two processes that want
// the same source fetch it once: the second waits (`on_wait` as in lock_file) and reuses it.
//
// git: the tree of exactly `pin.commit`, the same bytes whatever git's settings are (those that are
// committed, with the line ends the source's own .gitattributes asks for), without a `.git`
// folder, and with the submodules `pin.submodules` names, each checked out at the commit the
// parent's tree records for it (with `all`, recursively). An error when what was fetched is
// not that commit, or a listed path is not a submodule of it (the help lists those that are).
// url: the archive is downloaded, an error when its SHA-256 is not `pin.sha256`, then
// unpacked (util/fetch.hpp); when it holds a single
// top-level folder and nothing else, that folder's contents become the source root.
// Then `pin.changes` are applied to what was fetched; a patch that does not apply is an error.
// path: nothing is fetched or copied: the source is the folder `pin.dir` itself, which must
// exist.
Result<Source> ensure_source(const Layout& layout, std::string_view name, const Pin& pin,
                             const std::function<void()>& on_wait = {});

} // namespace mud

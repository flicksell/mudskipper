// Turning what a manifest asks for into a pinned source, and a pinned source into files.
// Rules: docs/contracts/store.md, "Sources".
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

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

// Asks the remote which commit the request means, with `git ls-remote`. An annotated tag
// gives the commit it points at, not the tag object. A `rev` is returned as it is, without
// asking: it is already a commit. Uses the network unless the URL is local.
// Errors: git is not installed (the help names the install command); the remote cannot be
// reached; the tag or branch does not exist (the help lists up to ten that do).
Result<Pin> resolve_git(const GitRequest& request);

// Downloads the archive once and returns a pin with its SHA-256. For `mud add --url` without
// `--sha256`. Leaves nothing in the store.
Result<Pin> pin_archive(const std::string& url);

struct Source {
  std::filesystem::path dir; // layout.source_dir(name, pin)
  bool fetched = false;      // false when the folder was already there
};

// Makes sure the pinned source is unpacked at layout.source_dir(name, pin). The folder
// appears complete or not at all, and is never changed afterwards. Two processes that want
// the same source fetch it once: the second waits (`on_wait` as in lock_file) and reuses it.
//
// git: the tree of exactly `pin.commit`, without a `.git` folder, without submodules, with
// end-of-line conversion off. An error when what was fetched is not that commit.
// url: the archive is downloaded, an error when its SHA-256 is not `pin.sha256`, then
// unpacked; when it holds a single top-level folder and nothing else, that folder's contents
// become the source root.
Result<Source> ensure_source(const Layout& layout, std::string_view name, const Pin& pin,
                             const std::function<void()>& on_wait = {});

} // namespace mud

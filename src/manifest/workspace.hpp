// Several packages built as one: the members of a [workspace] and their manifests taken together.
// Rules: docs/contracts/workspace.md.
#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "manifest/manifest.hpp"
#include "util/result.hpp"

namespace mud {

struct Member {
  std::string dir; // relative to the workspace's root, with '/'; "." for the root itself
  // Its mud.toml, without the entries of [dependencies] and [dev-dependencies] that are members,
  // and with the folders of the `path` entries left relative to the workspace's root. `left_out` has
  // its members too.
  Manifest manifest;
  // The members it names in [dependencies], and in [dev-dependencies]. Sorted.
  std::vector<std::string> uses;
  std::vector<std::string> dev_uses;
  // Dependency::only of those of them that not every build has.
  std::map<std::string, Limits> use_limits = {};
};

struct Workspace {
  std::filesystem::path root;
  std::vector<Member> members; // sorted by name
  // What the one dependency graph and the one configure are made from: every member's
  // dependencies as the root's [overrides] settle them, the overrides that settle none of them,
  // every [cmake] option but those of is_member_option, and the highest C and C++ standard. Named after the root's package, or
  // `workspace` without one. No targets and no [build] defines: those are each member's.
  Manifest manifest;
  // The members with a mud.lock of their own, which is not read.
  std::vector<std::string> ignored_lockfiles;
  // The compiler's flags among the options, which reach every member, by the first member that gives
  // them. Not those that the root's package or every member gives: they were meant so.
  std::map<std::string, std::string> spreading_flags;

  const Member* find(std::string_view name) const; // null when no member has that name
  const Member* at(std::string_view dir) const;    // by folder; null when it is no member's
  // As `find`, or the error for a name of `-p`, whose help lists the members.
  Result<const Member*> member(std::string_view name) const;
  // Positions in `members`: each member after those it names in [dependencies], ties by name.
  std::vector<std::size_t> dependencies_first() const;
};

// Whether a [cmake] option is for the targets of the member that gives it alone: CMake reads it when it
// makes a target, and it changes neither how others are compiled nor what links them.
bool is_member_option(std::string_view option);

// The folder of `member`, a Member::dir, on disk.
std::filesystem::path member_folder(const std::filesystem::path& root, std::string_view member);

// The root of the workspace that `project_root`, a folder with a mud.toml, belongs to: the
// nearest folder above it with a [workspace] whose members include it, else itself when its
// mud.toml has [workspace]; else nothing. Above `project_root` only what find_project_root would
// use counts.
Result<std::optional<std::filesystem::path>>
workspace_root(const std::filesystem::path& project_root);
// The first of the two alone: what is in `project_root` is not read.
Result<std::optional<std::filesystem::path>>
workspace_above(const std::filesystem::path& project_root);

// The nearest workspace above `folder` that neither has it among its members nor leaves it out.
std::optional<std::filesystem::path> workspace_without(const std::filesystem::path& folder);

// The folders below `folder`, relative to it, of the members of the workspace it is the root or a
// member of. Reads no manifest but the one with [workspace]; one that is wrong names none.
std::vector<std::string> members_below(const std::filesystem::path& folder);

// The text a member's mud.toml is about to have, to be checked before it is written.
struct EditedManifest {
  std::string dir;
  std::string text;
};

// The members alone, each as its own mud.toml says: nothing is checked of what they say together, and
// `uses` and the combined dependencies are empty. For what has to work while members disagree.
Result<Workspace> read_members(const std::filesystem::path& root,
                               const std::optional<EditedManifest>& edited = {},
                               std::string_view profile = {});

// Reads the manifests of the workspace at `root` and checks what they say together. Errors carry
// exit_usage. With `profile`, as choose_build leaves each for a build of it: a member used in
// another profile only is in no list then.
Result<Workspace> load_workspace(const std::filesystem::path& root,
                                 const std::optional<EditedManifest>& edited = {},
                                 std::string_view profile = {});

} // namespace mud

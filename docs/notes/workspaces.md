# Workspaces: design

Status: implemented; the specification is now [workspace.md](../contracts/workspace.md), which also has what this note left open. It builds on two things that exist: a `mud` project as a dependency ([manifest.md](../contracts/manifest.md), "A mud project as a dependency") and `path` dependencies ([store.md](../contracts/store.md), "Path sources").

## What it is for

A repository with several `mud` packages that are developed together: a library, the application that uses it, a tool, and their tests. With `path` dependencies alone each package is its own project: its own `.mud/`, its own `mud.lock`, and each library it uses is built as a store entry, installed and found again. That works, but:

- an edit in a library rebuilds the library's whole store entry (configure, build, install) before the application is relinked;
- each package's lockfile pins the shared packages separately, and they can drift apart;
- there is no single command that builds or tests everything.

A workspace makes the packages one build: one CMake configure, one Ninja graph, one lockfile.

## The manifest

```toml
# mud.toml at the repository root
[workspace]
members = ["greet", "apps/*"]     # folders, relative, globs allowed (a `*` per path part)
exclude = ["apps/old"]            # optional

[overrides]                       # only here: settles the whole workspace's graph
zlib = { git = "https://github.com/me/zlib", rev = "..." }
```

- A root with `[workspace]` may also have `[package]` (the root is then a member too) or not (a virtual workspace, as in Cargo).
- Each member is a folder with its own `mud.toml` holding `[package]`. A member may not have `[workspace]` (no nesting) or `[overrides]` (an error whose help says to move the entry to the root, since one graph can only be settled in one place).
- A member names another member as an ordinary `path` dependency: `greet = { path = "../greet" }`. The path is what makes the edge; there is no separate syntax. A `path` that lands on a member folder means that member.
- A member is found from any folder below the root: the nearest `mud.toml` upwards is the member, and the nearest above that with `[workspace]` whose `members` include it is the workspace. A `mud.toml` under the root that is not a member is a project of its own, as today (an `exclude` makes that explicit).
- Members are native-mode packages. A wrapped member (`[cmake] root`) is an error in the first version: its own `CMakeLists.txt` would have to share the generated root, and the hook's rules for a wrapped project are per project.

Shared versions (`fmt = { workspace = true }` against a `[workspace.dependencies]` table) are left out of the first version: one lockfile already makes every member get the same `fmt`.

## One build

- **One `.mud/` and one `mud.lock`**, at the root. A member's own `.mud/` and `mud.lock` are not used (a `mud.lock` in a member is a warning, once). The project lock is the root's.
- **One graph.** The members' `[dependencies]` (and, for the members being tested, `[dev-dependencies]`) are the roots of one dependency graph, with the rules that hold today for one project: one version of each package, entries of two members for one package must agree or be settled in `[overrides]` (the error that two `mud` libraries asking differently already gives).
- **Members are not store entries.** The generated `.mud/gen/CMakeLists.txt` has one `project()` and, per member, the targets `gen` writes for a package today (as implemented: in a file of its own for each member, so that what a `build.cmake` sets for its folder stays there), with `MUD_PROJECT_DIR` replaced by a variable per member (`MUD_MEMBER_DIR_<name>`); `gen` takes a list of packages instead of one. A member library's target is `<name>` with the alias `<name>::<name>`, so the code that links it is the same whether it is a member or a store entry. A member that depends on member `greet` links `greet::greet` as a target in the same build, so Ninja rebuilds only what an edit touches.
- **Names are one namespace.** Targets are named after packages and executables as today; two members with an executable or test of the same name is an error naming both. Prefixing names with the member (`greet/basic`) would avoid the error but lengthen every name; the error is simpler and can be relaxed later.
- **Each member keeps its settings.** Its `cpp`, `c`, `[build]`, `[lib]` and `build.cmake` apply to its targets only (`gen` already writes them per target; `build.cmake` is included with `MUD_PROJECT_DIR` set to the member). The store builds dependencies with the C++ standard each requires, as today.
- **Fingerprints are not needed** for members: they are sources of the one build, discovered by `mud` and hashed into `state.json` as a project's sources are today. A `path` dependency outside the workspace stays a store entry.

## Commands

| Command | At the root | In a member's folder |
|---|---|---|
| `mud build` | every member | that member and the members it depends on |
| `mud test` | every member's tests | that member's tests |
| `mud run` | the root package's executable; a virtual workspace needs `-p` | that member's executable |
| `mud add`, `remove` | the root package; a virtual workspace needs `-p` | that member's `mud.toml` |
| `mud update` | the one `mud.lock` | the one `mud.lock` |
| `mud clean` | the root's `.mud/` | the root's `.mud/` |

`-p <member>` (`--package`) selects members from anywhere in the workspace and may repeat. All of them run under the root's lock and build in the root's `.mud/build/<profile>/`: building one member configures the whole workspace once, then asks Ninja for that member's targets.

## What changes where

- `manifest`: the `[workspace]` table and its errors; member discovery (globs over folders, sorted).
- `driver`: find the workspace from the starting folder; one state hash over all members' manifests and sources; the target list to build.
- `deps`: roots from several manifests; a `path` dependency on a member is skipped (it is a target, not an entry), and its own `[dependencies]` join the graph as a member's, with the member's priority, not a library's.
- `gen`: a package list, a directory variable per member, member-to-member links as plain targets.
- `cli`: `-p`, and the table above.
- Contracts: a new `workspace.md`; manifest.md, cli.md, generated-cmake.md, lockfile.md (one file for the workspace).

## Tests it needs

- A workspace with a library and two applications: one configure builds all three; editing the library's source rebuilds only the library and relinks the applications (Ninja's own incremental build, no store entry for the library).
- `mud build` in a member's folder builds only it and what it uses; `-p` from the root does the same.
- Two members asking for different sources of one package: the error, then settling it in the root's `[overrides]`.
- An `[overrides]` table in a member: the error.
- A clash of executable names between members: the error.
- One `mud.lock` at the root after building from a member's folder.

## Open questions

- Whether `mud init` in a folder below a workspace root should add the new package to `members`. Cargo does; it means editing the root `mud.toml` from a member.
- Whether a member that is also published (used by `git` from another repository) needs anything more: as a dependency it is a `mud` project like any other and its `path` dependencies on sibling members would be an error there, so publishing a member means giving its dependencies on siblings a version or a `git` source. Cargo handles this with a `path` plus `version` pair; that would be a later addition.

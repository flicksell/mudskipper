# Workspaces

Status: Implemented (first version). The reasons behind it are in [the design note](../notes/workspaces.md).

A workspace is several `mud` packages of one repository built as one: one CMake configure, one Ninja graph, one `.mud/` and one `mud.lock`. An edit in a library compiles that library and links what uses it, with nothing configured or installed in between. With `path` dependencies alone each package is a project of its own, and a library it uses is an entry of the store ([store.md](store.md), "Path sources").

A project without `[workspace]`, and in none, is not touched by anything here.

## The manifest

```toml
# mud.toml at the root of the workspace
[workspace]
members = ["greet", "apps/*"]     # required. The folders of the members
exclude = ["apps/old"]            # optional. Folders that `members` matches and that are none

[overrides]                       # only here, for every member
zlib = { git = "https://github.com/me/zlib", rev = "..." }
```

- **Patterns** are paths below the root under the rules of every path of the manifest ([manifest.md](manifest.md), "Parsing rules"). `*` and `?` match within one part of a path, as in `sources`; `**` is an error, and so is the root's own folder (`.`). A pattern passes over folders without a `mud.toml`, hidden folders and symbolic links. A pattern, or a plain path, that names no folder with a `mud.toml` is an error: it is a spelling mistake or a missing folder.
- **`exclude`** takes out a folder and everything below it, whatever `members` says.
- **The root** may also have `[package]`, and is then a member too. Without it (a *virtual* workspace) the root is no package: any other table but `[overrides]` is an error. A workspace without a member is an error.
- **A member** is a folder with a `mud.toml` that has `[package]`, in native mode. These are errors, each naming the member's file:
  - `[workspace]` in a member. Workspaces do not nest;
  - `[overrides]` in a member. One graph is settled in one place: the help says to move the entry to the root;
  - `[cmake] root` in a member, the root included. A wrapped project cannot share the generated root `CMakeLists.txt`;
  - a member that is a symbolic link, or is reached through one.
- Two members with the same `[package] name` are an error.
- **A `mud.toml` under the root that no pattern names is a project of its own**, as without the workspace, with its own `.mud/` and `mud.lock`. It is no error.

All of these exit with code 2, and name a `mud.toml` as every error does: from the current folder when it is in it or below, else whole ([cli.md](cli.md), "Errors").

### Members that use members

A dependency on a member is an ordinary `path` dependency: `greet = { path = "../greet" }`. A `path` that lands on a member's folder, however it is written, means that member.

- The entry's name is the member's package name; another name is an error. An entry with a member's name that means something else (the index, a repository, another folder) is an error whose help is the line for the member.
- Such an entry has no settings: a member is built as its own `mud.toml` says. It may have `profiles` and `systems` ([manifest.md](manifest.md), "Dependencies of some profiles").
- The member that is used must have a library. `mud add` refuses one without, and the help names the target of its program, which a `build.cmake` may run.
- An entry for a folder below the root that does not exist is an error whose help lists the entries of the members, for one that was moved or renamed. Not one that the build leaves out.
- `[dependencies]` between members must not form a cycle. `[dev-dependencies]` may close one: the tests of a library can use a member that uses the library.

## One dependency graph

The `[dependencies]` and `[dev-dependencies]` of all members, less those that are members, are the roots of one graph, under the rules that hold for one project ([manifest.md](manifest.md), "Dependencies").

- **Every member is in it, whichever is built**, and with its `[dev-dependencies]`: the workspace is configured once, tests included, and changing which member is built configures nothing again.
- **One version and one build of each package.** The entries of two members for one package must have the same source and the same settings; if not, it is an error that names both members and the package. Entries that differ only in the lowest index version agree, and the higher one counts. So do entries that differ in `profiles`: the graph has the package in the profiles of any of them, and each member links it in its own. A package that one member has in `[dependencies]` and another in `[dev-dependencies]` is linked by each as that member says.
- **`[overrides]` of the root settles a package for the whole workspace.** It takes the place of every member's entry of that name, without a message, besides what it does in a project ([manifest.md](manifest.md), "Overrides"). A `path` in it that lands on a member means the member. The root's own `[dependencies]` and its `[overrides]` still may not share a name.
- A `path` in a member's `mud.toml` is relative to that member. In `mud.lock` it is relative to the root.
- A package of the store with the name of a member that has a library (something in the graph needs `greet`, and `greet` is a member) is an error, exit 1: both would be the CMake target `greet::greet`.
- A dependency is built with the C++ standard the store gives it today; where that is the project's `cpp`, it is the highest `cpp` among the members.

- A library that `mud` does not build ([manifest.md](manifest.md), "Libraries that `mud` does not build") may be in the table of any member, under the same rule: two members that name it write the same entry, and neither may have it built by `mud` while the other does not. Each member links it as its own table says. The lists of the machine in `[cmake]` of all members count together.

`mud.lock` is the root's, with the entries of the whole graph and none for a member. A `mud.lock` in a member's folder is not read: a warning says so, once, when the workspace is configured.

## The generated build

`gen::generate_workspace` writes the members as one CMake project into the root's `.mud/gen/`:

| File | Contents |
|---|---|
| `CMakeLists.txt` | The header, `cmake_minimum_required` and policy lines of [generated-cmake.md](generated-cmake.md); `MUD_WORKSPACE_DIR`; `project(workspace LANGUAGES ...)`, with the languages of all members; `set(MUD_MEMBER_DIR_<name> ...)` for each member, its folder; the `include` of `mud-deps.cmake` when a member has dependencies; `enable_testing()` when one has tests or a script; `add_subdirectory(member-<name>)` for each member |
| `mud-deps.cmake` | The `find_package` calls for what any member links, and nothing else |
| `member-<name>/CMakeLists.txt` | What a package's own `CMakeLists.txt` has after `project()`, with `MUD_PROJECT_DIR` set to `MUD_MEMBER_DIR_<name>` |

- **Members are in the order of their `[dependencies]`**, what is used first, then by name.
- **Each member keeps its settings.** Its part is a CMake directory of its own, so its `cpp`, `c`, `[build]` and `[lib]`, and what its `build.cmake` sets for a whole folder, apply to its targets only. `build.cmake` sees the variables of [generated-cmake.md](generated-cmake.md) with this member's values; `MUD_PROJECT_DIR` is the member's folder.
- `MUD_DEP_TARGETS` of a member holds `<name>::<name>` for each member it uses, then the targets of its packages of the store and their closure. `MUD_DEV_DEP_TARGETS` is the same for `[dev-dependencies]`.
- A member's library is the target `<name>` with the alias `<name>::<name>`, so what links it is written as for an installed one. Like an installed one it gives its users its language standard ([generated-cmake.md](generated-cmake.md), "A package built as a dependency", 5).
- A test runs in its member's folder.
- `[cmake] options` are cache variables of the one configure: those of all members together. Two members that give an option different values are an error. But `CMAKE_UNITY_BUILD`, `CMAKE_UNITY_BUILD_BATCH_SIZE` and the `CMAKE_` names with `VISIBILITY` are set in the part of the member that gives them, and are for its targets alone. `CMAKE_CXX_FLAGS`, `CMAKE_C_FLAGS` and theirs for one build type reach every member, as what links the objects has to agree with them: a warning says so when the workspace is configured, unless every member or the root's package gives the option.
- Two members with different `msvc-runtime` settings are an error, on every system: a program has one MSVC runtime library. `debug-dependencies` holds for all as soon as one member sets it.

**Names are one namespace.** Programs of all members go into one `bin/`, and CTest knows tests by name. Two targets of different members with the same CMake target name or the same program file name, compared without regard to case, are an error that names both members, and both targets with the files of their `main`. It is the rule of one package ([manifest.md](manifest.md), "Layout conventions") over all members. So are two things of one name that `files` puts beside the programs ([manifest.md](manifest.md), "Files beside a program").

The files of a member, for its default sources and its globs, are those in its folder less those in the folder of another member below it: the root's `src/**` never takes a member's sources. That holds for a package that a project elsewhere uses as a dependency as well: it is built from the same files there.

The input hash ([generated-cmake.md](generated-cmake.md), "Regeneration") covers every member, whichever is built: its folder, the bytes of its manifest, its discovered sources and public include folders, and whether its script exists. So a build with nothing to do takes the short way as in a project of one package, and an edit in any member is noticed from every other. Members have no fingerprints and no build keys: they are the project's sources.

## Commands

**Finding it.** The nearest `mud.toml` from the starting folder upwards is the project ([cli.md](cli.md), "The project's folder"). It belongs to the workspace of the nearest `mud.toml` above it that has `[workspace]` with this folder among its members, else to its own `[workspace]`, else to none. The walk upwards has the limits on owners of the search for the project. A file on the way that is not valid TOML, or has no `[workspace]`, is passed over; one whose `[workspace]` is wrong is an error.

| Command | At the root | In a member's folder |
|---|---|---|
| `build` | every member | that member, and what it needs of others |
| `test` | every member's tests | that member's tests |
| `install` | every member | that member, and the libraries of others that it needs ([install.md](install.md)) |
| `run`, `add`, `remove` | the root's package; a virtual workspace needs `-p` | that member |
| `status` | the dependencies of every member | that member's |
| `tree` | a tree for each member | that member's tree |
| `update` | the one `mud.lock` | the one `mud.lock` |
| `clean` | the root's `.mud/` and `compile_commands.json` | the same |

- **`-p <member>`, `--package <member>`** selects a member by its package name, from anywhere in the workspace, in place of the folder's. For `build`, `test` and `install` it may be repeated; `run`, `add` and `remove` take one. A name that is no member's is a usage error whose help lists them, after the one within two edits (``did you mean `app`? If not, its members: app, greet``), and `-p` outside a workspace is a usage error.
- **What is built.** The whole workspace is configured, then Ninja is asked for every target of the selected members (`member-<name>/all`). Of a member that is only used, that is its library, not its executables and tests.
- **Status lines** name the workspace when it is configured (`Configuring workspace (dev)`, or `workspace <name>` when the root is a package) and what is built (`Building app v0.1.0 (dev)`, `Building greet, tool (dev)`), when there is something to do. A step names its source from the root (`Building CXX object apps/app/src/main.cpp.o`). When a build fails for a header or library of the index that the member lacks, the help names that member too, whichever were asked for: `mud add fmt -p app`. So it does for a header in the public folders of a member that the other does not use, or a template for one: `mud add greet -p app`.
- **`test`** runs all the tests of a selected member, those its `build.cmake` adds included, as the same package does outside a workspace: CTest runs once in the build folder of each selected member, or, at the root with none selected, once for the whole build. **`test <name>...`** takes the tests of the selected members; the name of another member's test is a usage error.
- **`add`** writes the member's `mud.toml` and pins in the root's `mud.lock`. An entry that would not agree with another member's, or asks for a version that does not fit together with another's ([index.md](index.md), "Which versions fit together"), is an error, and nothing is written. `mud add <name>` without a source, for the name of a member, writes the `path` entry of that member and pins nothing. **`remove`** keeps the pin of a package that another member still has. It reads the members one by one, so it works while their entries do not agree, and then leaves `mud.lock` as it is.
- **`status`** says `this workspace: <folder>` for a member that is used. In a member's folder it leaves out the lookups of the other members' `build.cmake`.
- **`tree`** marks a member `(member)`, prints the trees with an empty line between them, and starts the paths of `--why` at each member.
- **`clean`** reads no manifest below the root, so it works whatever state they are in.
- `new` and `init` do not edit `members`. In a folder below a workspace that neither lists nor excludes the new package, they say what to add. `-p` with the name of a package beside a member, or in the root's folder, that `members` does not list says the same.

All commands run under the root's project lock.

## Not in this version

- Versions shared through the root (`fmt = { workspace = true }`): one lockfile already gives every member the same `fmt`.
- Wrapped members.
- A member used from another repository: it is a `mud` project like any other ([manifest.md](manifest.md), "A mud project as a dependency"), taken with `subdir`, and its `path` dependencies on other members are an error there. A dependency whose `mud.toml` is that of a virtual workspace is an error (exit 1) whose help names `subdir`.

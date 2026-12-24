# Workspaces

A workspace is several packages of one repository, such as a library, the application that uses it and a tool, built together: one `mud build`, one `.mud/` and one `mud.lock` at the root. An edit in the library recompiles the library and relinks the application, and nothing else.

## Set one up

Give each package its own folder with its own `mud.toml`, and list the folders in a `mud.toml` above them:

```text
repo/
  mud.toml              [workspace]
  mud.lock              one for all
  greet/
    mud.toml            [package] name = "greet"
    include/greet/greet.hpp
    src/greet.cpp
    tests/value.cpp
  apps/
    app/
      mud.toml          [package] name = "app"
      src/main.cpp
```

```toml
# repo/mud.toml
[workspace]
members = ["greet", "apps/*"]
exclude = ["apps/old"]    # optional
```

`apps/*` is every folder in `apps/` that has a `mud.toml`. The root can be a package as well: put `[package]` in the same file.

A member uses another one with an ordinary `path` dependency, which `mud add` writes for you when you give it a member's name:

```mud
$ cd apps/app
$ mud add greet
      Adding greet (../../greet) to dependencies
```

```toml
# repo/apps/app/mud.toml
[dependencies]
greet = { path = "../../greet" }
fmt = "12"
```

## Build, run and test

| Command | In the root folder | In a member's folder |
|---|---|---|
| `mud build` | Every member | That member, and the libraries it uses |
| `mud test` | Every member's tests | That member's tests |
| `mud run` | The root's package | That member |
| `mud add`, `mud remove` | The root's `mud.toml` | That member's `mud.toml` |
| `mud status`, `mud tree` | Every member's dependencies | That member's |
| `mud update`, `mud clean` | The whole workspace | The whole workspace |

From anywhere in the workspace, `-p <name>` picks a member by its package name:

```sh
mud build -p app -p tool
mud test -p greet
mud run -p app
mud add fmt -p app
```

When the root has no `[package]`, `mud run`, `mud add` and `mud remove` need `-p` there.

## Dependencies

All members share one dependency graph, so each library has one version and is built once. Two members that name the same library must ask for it in the same way; otherwise `mud` stops:

```text
error: `app` and `greet` ask for `zlib` in different ways
  help: write the same entry in both, or settle it for the workspace: an entry for `zlib` in [overrides] of the root's mud.toml takes the place of both
```

`"1.3"` and `"1.3.1"` do not count as different: the higher one is used. `[overrides]` belongs in the root's `mud.toml` only.

## Good to know

- Each member keeps its own C++ standard, `[build]` settings and `build.cmake`. In `build.cmake`, `MUD_PROJECT_DIR` is the member's folder, and `MUD_MEMBER_DIR_<name>` the folder of any member. `msvc-runtime` must be the same in all of them.
- Executables of different members need different names, and so do tests: `tests/basic.cpp` in two members is an error.
- Tests run in their member's folder.
- A package with its own `CMakeLists.txt` (`[cmake] root`) cannot be a member yet. Leave it out and use it as a `path` dependency.
- A folder with a `mud.toml` that no pattern in `members` matches is a project of its own.
- A `mud.lock` left in a member's folder is not used, and `mud` says so. Delete it.
- To use one member from another repository, name its folder: `greet = { git = "<url>", subdir = "greet" }`. This works for a member that does not itself depend on other members.

The exact rules are in [`docs/contracts/workspace.md`](contracts/workspace.md).

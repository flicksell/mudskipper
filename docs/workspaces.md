# Workspaces

A workspace builds several packages of one repository together, such as a library and the programs that use it. It has one `mud build`, one `.mud/` folder and one `mud.lock`. When you edit the library, `mud` recompiles it and relinks the programs, and nothing else.

## Set one up

Give each package a folder with its own `mud.toml`, and list the folders in a `mud.toml` above them:

```text
repo/
  mud.toml              lists the members
  greet/
    mud.toml            the library `greet`
    include/greet/greet.hpp
    src/greet.cpp
    tests/add.cpp
  apps/
    app/
      mud.toml          the program `app`
      src/main.cpp
```

```toml
# repo/mud.toml
[workspace]
members = ["greet", "apps/*"]
```

`apps/*` stands for every folder in `apps/` that has a `mud.toml`. `exclude = ["apps/old"]` leaves one out. The root can be a package as well: put `[package]` in the same file.

`mud new` creates the packages. It does not change `members`: `greet` is in the list above, and `apps/*` covers `app`.

```mud
$ mkdir repo
$ cd repo
$ mud new greet --lib
    Creating library `greet`
$ mkdir apps
$ cd apps
$ mud new app
    Creating application `app`
$ cd ..
```

Give the root a `.gitignore` with `.mud/` and `compile_commands.json`: a workspace has both there, and not in its members.

## Use one member in another

In the member that needs the library, `mud add` with the other member's name writes the `path` for you:

```mud
$ cd apps/app
$ mud add greet
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding greet (../../greet) to dependencies
```

```toml
[dependencies]
greet = { path = "../../greet" }
```

Then use it in the program, `apps/app/src/main.cpp`:

```cpp
#include <greet/greet.hpp>

#include <iostream>

int main() {
  std::cout << greet::add(2, 3) << "\n";
}
```

## Build, run and test

In the folder of the workspace:

```mud
$ cd ../..
$ mud build
 Configuring workspace (dev)
    Building workspace (dev)
[1/6] Building CXX object greet/src/greet.cpp.o
[2/6] Building CXX object greet/tests/add.cpp.o
[3/6] Linking CXX static library lib/libgreet.a
[4/6] Linking CXX executable bin/test_add
[5/6] Building CXX object apps/app/src/main.cpp.o
[6/6] Linking CXX executable bin/app
    Finished dev in 0.93s, isolated
$ mud run -p app
    Finished dev in 0.03s, isolated
     Running .mud/build/dev/bin/app
5
```

What a command works on depends on the folder you run it in:

| Command | In the root folder | In a member's folder |
|---|---|---|
| `mud build` | Every member | That member, and the libraries it uses |
| `mud test` | Every member's tests | That member's tests |
| `mud run` | The root's package | That member |
| `mud add`, `mud remove` | The root's `mud.toml` | That member's `mud.toml` |
| `mud status`, `mud tree` | Every member's dependencies | That member's |
| `mud update`, `mud clean` | The whole workspace | The whole workspace |

`-p <name>` picks a member from anywhere in the workspace, for `build`, `test`, `run`, `add` and `remove`. `mud build` and `mud test` take it several times. When the root is not a package, `mud run`, `mud add` and `mud remove` need it there.

## Libraries that members share

All members share one set of libraries, so each library has one version and is built once. Two members that name the same library must ask for it in the same way. Otherwise `mud` stops:

```text
error: `app` and `greet` ask for `zlib` in different ways
  help: write the same entry in both, or settle it for the workspace: an entry for `zlib` in [overrides] of the root's mud.toml takes the place of both
```

Different lowest versions are no conflict: the higher one counts. `[overrides]` belongs in the root's `mud.toml` only.

## Rules

- Each member keeps its own C++ standard, `[build]` settings and `build.cmake`. In `build.cmake`, `MUD_PROJECT_DIR` is the member's folder and `MUD_MEMBER_DIR_<name>` the folder of any member. `msvc-runtime` must be the same in all of them.
- Programs of different members need different names, and so do tests: a `tests/basic.cpp` in two members is an error.
- Tests run in their member's folder.
- A package with its own `CMakeLists.txt` (`[cmake] root`) cannot be a member. Use it as a `path` dependency.
- A folder with a `mud.toml` that `members` does not match is a project of its own.
- A `mud.lock` in a member's folder is not used, and `mud` warns about it.
- Another repository can use one member by its folder: `greet = { git = "<url>", subdir = "greet" }`. This works for a member that does not depend on other members.

# Several packages in one repository

If you have a library and some programs that use it, each with its own `mud.toml`, make them a workspace. One `mud build` then builds them all, and they share one `mud.lock`.

If you only have several programs, you don't need this: [put them into `src/bin/`](new-project.md#several-programs).

## Set one up

Give each package a folder, and list the folders in a `mud.toml` above them:

```text
repo/
  mud.toml              lists the members
  greet/
    mud.toml            the library `greet`
    include/greet/greet.hpp
    src/greet.cpp
    tests/greet.cpp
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

`apps/*` means every folder in `apps/`. To make the packages, use `mud new`:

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

Put a `.gitignore` with `.mud/` and `compile_commands.json` beside the first `mud.toml`.

For a folder that no pattern matches, `mud new` tells you the line to add to `members`. Until then it is a project of its own.

## Use one member in another

The packages of a workspace are its members. To use the library in the program, add it by its name:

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

Then use it in `apps/app/src/main.cpp`:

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
[2/6] Building CXX object greet/tests/greet.cpp.o
[3/6] Linking CXX static library lib/libgreet.a
[4/6] Linking CXX executable bin/test_greet
[5/6] Building CXX object apps/app/src/main.cpp.o
[6/6] Linking CXX executable bin/app
    Finished dev in 0.93s, isolated
$ mud run -p app
    Finished dev in 0.03s, isolated
     Running .mud/build/dev/bin/app
5
```

In the top folder, a command works on every member: `mud test` runs all their tests. In a member's folder, it works on that one.

`-p <name>` picks a member from anywhere, for `build`, `run`, `test`, `install`, `add` and `remove`. The last two and `run` work on one member, so in the top folder they need it. For `mud status` and `mud tree`, go into the member's folder. `mud update` and `mud clean` always work on the whole workspace.

## Libraries that members share

If two members use the same library, they get the same copy. They can ask for different versions, and the newer one is used. Their options have to be the same. `mud add` sees to that: it copies those that another member has. If you write different ones, `mud` stops:

```text
error: `app` and `greet` ask for `zlib` in different ways
  help: write the same entry in both, or settle it for the workspace: an entry for `zlib` in [overrides] of the root's mud.toml takes the place of both
```

## Run one member's program while you build another

Say `packer` is a member, and `game` needs a file that it writes. Its program is `bin_packer` in the `build.cmake` of `game`:

```cmake
set(level "${CMAKE_CURRENT_BINARY_DIR}/level.cpp")
add_custom_command(
  OUTPUT "${level}"
  COMMAND bin_packer "${MUD_PROJECT_DIR}/level.txt" "${level}"
  DEPENDS "${MUD_PROJECT_DIR}/level.txt"
  VERBATIM
)
target_sources(bin_game PRIVATE "${level}")
```

`game` needs no entry for it in `mud.toml`. `mud` builds `packer` first, also for `mud build -p game`.

## A member for one system

Name all its files for that system:

```toml
[lib.windows]
sources = ["src/**/*.cpp"]
```

Elsewhere the library is there without any code, so the members that use it still build. Put the code that calls it, in its tests too, inside `#ifdef _WIN32`.

## Move or rename a member

Change the folder in `members`, the `name` in its own `mud.toml`, and the entries of the members that use it. `mud build` names what is left to change.

## Good to know

- Each member has its own C++ version, `[build]` settings and `build.cmake`. Only `msvc-runtime` must be the same in all of them.
- [`[cmake] options`](manifest.md#cmake) are for the whole workspace, so two members can't give one different values. Only `CMAKE_UNITY_BUILD` and the `VISIBILITY` ones are each member's own. For flags of one member, use `flags` in `[build]`.
- Two programs can't have the same name, even in different members. Neither can two tests: call them `core_math` and `render_math`. What two programs have in `files` needs different names, too.
- Put a library's public headers into a folder with its name, as `mud new` does. If two members have an `include/config.h`, who uses both gets only one of them.
- In `build.cmake`, `MUD_MEMBER_DIR_<name>` is the folder of a member.
- To leave out a folder that `apps/*` matches, add `exclude = ["apps/old"]`.
- The top folder can be a package too: put `[package]` into its `mud.toml`.
- A project with its own `CMakeLists.txt` can't be a member. Add it to the member that uses it: `mud add noise --path third/noise -p render`. It needs install rules, or [the names of its files](adding-libraries.md#a-library-without-cmake).
- Another repository can use one member: `greet = { git = "<url>", subdir = "greet" }`. That member can't depend on others.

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

In the top folder, a command works on every member: `mud test` runs all their tests. In a member's folder, it works on that one. `-p <name>` picks a member from anywhere.

`mud run`, `mud add` and `mud remove` work on one member, so in the top folder they need `-p`. `mud update` and `mud clean` always work on the whole workspace.

## Libraries that members share

If two members use the same library, they get the same copy. They can ask for different versions, and the newer one is used. Their options have to be the same. `mud add` sees to that: it copies those that another member has. If you write different ones, `mud` stops:

```text
error: `app` and `greet` ask for `zlib` in different ways
  help: write the same entry in both, or settle it for the workspace: an entry for `zlib` in [overrides] of the root's mud.toml takes the place of both
```

## Good to know

- Each member has its own C++ version, `[build]` settings and `build.cmake`. Only `msvc-runtime` must be the same in all of them.
- Two programs can't have the same name, even in different members. Neither can two tests.
- In `build.cmake`, `MUD_MEMBER_DIR_<name>` is the folder of a member.
- To leave out a folder that `apps/*` matches, add `exclude = ["apps/old"]`.
- The top folder can be a package too: put `[package]` into its `mud.toml`.
- A project with its own `CMakeLists.txt` can't be a member. Add it as a library with `--path` instead.
- Another repository can use one member: `greet = { git = "<url>", subdir = "greet" }`. That member can't depend on others.

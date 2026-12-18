# Dependency interception

Status: draft, frozen at the start of M1. This is the part of the design most likely to change once it meets real libraries. M1 measures it on 50 libraries before anything is built on top of it.

## Purpose

Let a CMake library work from a git URL with no recipe, by learning what it depends on from its own configure step, and make sure every dependency lookup is answered either by a `mud`-built package or by an explicit decision, never by whatever is installed on the machine.

## The hook

A CMake file, shipped inside `mud`, passed to every configure `mud` runs through `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`. It registers a dependency provider for `find_package` and for `FetchContent_MakeAvailable`.

Before each configure `mud` writes two files next to the build folder for the hook to read:

- **`mud-known.cmake`**: for each package available to this build, its CMake package names and the directory of its config file in the store.
- **`mud-policy.cmake`**: the system allowlist, and the list of packages the root manifest names.

The hook writes one file for `mud` to read afterwards:

- **`mud-requests.json`**: every lookup it saw: the name, whether it was `REQUIRED`, the declared repository URL for `FetchContent`, and how it was answered.

## How a lookup is answered

For `find_package(<Name> ...)`:

| Case | Answer |
|---|---|
| `<Name>` is in `mud-known.cmake` | Found, from the store, with the built-in search restricted to that one directory. |
| `<Name>` is on the system allowlist | Passed through to CMake's built-in search. |
| Anything else | Not found. The hook sets `CMAKE_DISABLE_FIND_PACKAGE_<Name>` and lets the built-in search report it missing. Recorded in `mud-requests.json`. |

For `FetchContent_MakeAvailable(<name>)`: the hook maps the declared repository URL (or, failing that, the name) to a package. If that package is known, the hook satisfies the request from the store so the library does not build its own copy. Otherwise it is recorded as a required request and the configure is stopped.

## The discovery loop

Run by `mud`, outside CMake, for each dependency `D`:

1. Configure `D` with the hook.
2. Read `mud-requests.json`. For every lookup that was not answered:
   - **Required, and the name maps to a package:** add that package as a dependency of `D`. Resolve, fetch and build it (this loop, recursively).
   - **Optional, and the name maps to a package the root manifest names:** treat it as above, so that `D` is built against it.
   - **Optional, anything else:** leave it not found. Record it in the entry's metadata.
   - **Required, and the name maps to nothing:** stop with an error that names the package and shows how to declare it.
3. If step 2 added anything, go back to step 1.
4. Otherwise build and install `D`.

Each pass either adds at least one package or ends, so the loop terminates. Configure is cheap compared with a build, so repeated passes cost little.

**Why optional lookups only see what the root manifest names.** The root manifest is known before anything is built, so the result does not depend on the order in which dependencies happen to build. It also stops a library from quietly pulling in every optional extra it knows how to use.

**Cycles.** If two packages each optionally want the other, the one whose name sorts first is built without the other, and a warning says so.

## Name map

Maps CMake package names and repository URLs to `mud` package names: `PNG` → `libpng`, `ZLIB` → `zlib`, `https://github.com/google/googletest` → `googletest`. In M1 it is a small table inside `mud`, extended by the `[dependencies]` names in the root manifest (a dependency named `fmt` answers `find_package(fmt)`, matched without regard to case). From M3 it ships with the registry.

## What the hook cannot see

| Route | Answer |
|---|---|
| `pkg-config` | `PKG_CONFIG_LIBDIR` is set to the store prefixes plus one generated folder that links only the allowlisted system `.pc` files. |
| CPM.cmake | `CPM_USE_LOCAL_PACKAGES=ON`, which sends it through `find_package`. |
| Bare `find_library`, `find_path` | Not interceptable. Narrowed by the search restrictions; caught by the leak check. |
| `ExternalProject`, vendored `add_subdirectory` | Not interceptable. Handled by recipe options (M3). |

## Search restrictions

Set in the toolchain file for every dependency configure:

- `CMAKE_FIND_USE_PACKAGE_REGISTRY` and `CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY` off.
- `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH` off.
- `CMAKE_IGNORE_PREFIX_PATH` set to `/usr/local;/opt/homebrew;/opt/local`.
- `CMAKE_PREFIX_PATH` set to the store prefixes of this dependency's own dependencies, and nothing else.

`/usr` stays visible on Linux, because the base system libraries share its directories with every installed development package.

## Leak check

After the final configure of `D`, `mud` reads `D`'s `CMakeCache.txt` and looks at every entry of type `FILEPATH` or `PATH`. An entry is a leak when its value is an existing file or folder that is outside all of:

- the store,
- `D`'s own source and build folders,
- the compiler's own folders and the platform SDK,
- the paths the system allowlist accounts for.

A leak fails the build of `D`, naming the cache entry and the path. The message says how to declare the package as a dependency or switch the feature off with an option.

## System allowlist

Packages that are part of the platform and are never built by `mud`:

- All platforms: `Threads`, `OpenGL`, `OpenMP`.
- Linux: `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon`.
- macOS and Windows: the frameworks and libraries in the platform SDK, which need no lookup.

When an allowlisted package is missing on Linux, the error's help line is the `apt`, `dnf` or `pacman` command that installs it.

## Target discovery

After `D` is installed:

1. Find every `*Config.cmake`, `*-config.cmake` and `.cps` file under the prefix.
2. For each, run a small probe project that calls `find_package` for it and compares the `IMPORTED_TARGETS` directory property before and after.
3. If the prefix has only `.pc` files, generate one imported target per `.pc` file.
4. Record the result in `.mud-meta.json`.

### Default targets

Which of a dependency's targets get linked, in order:

1. `targets` in the manifest entry.
2. `targets` in the recipe (M3).
3. If it exports exactly one library target, that one.
4. A target named `<X>::<X>` or `<X>` where `<X>` equals the CMake package name or the `mud` package name, ignoring case.
5. Otherwise an error that lists the exported targets and shows the `targets = [...]` line to add.

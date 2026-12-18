# mudskipper: a cargo-style front end for C++ (plan)

The project is **mudskipper**. Its command is `mud`. This document is the plan.

## Goal

One CLI that gives C++ the day-to-day experience of cargo by **driving CMake, not replacing it**. CMake stays the real build system underneath; the user mostly never sees it.

### Promises

1. `mud build` on a fresh clone either works, or names the one thing to install.
2. The user never runs `cmake` and never opens a build folder. Generated files live in `.mud/`.
3. Most projects need only `mud.toml`. Anything it can't express is plain CMake in a small file.
4. A CMake library with install rules works from a git URL with no recipe. Other libraries need a short recipe.
5. An existing CMake project can adopt `mud` without being rewritten, and can stop at any stage of adoption.
6. Windows, macOS and Linux, with MSVC, Clang and GCC.

### Non-goals

- Our own build executor. Ninja does that.
- Replacing the CMake language. It is the escape hatch.
- Hermetic or sandboxed builds.
- A registry server. A git repository of recipes is enough.
- Being a skin over vcpkg or Conan. Neither is used at build time.

### Prior art

Checked on 2026-12-18 by reading each project's source, not only its README. Nothing found combines the three things this plan rests on: its own dependency engine, libraries working from a git URL through interception, and wrapping an existing CMake project with targets in both places.

| Tool | What it is | Dependencies | State |
|---|---|---|---|
| **cxpm** | Rust CLI with its own Ninja generator; CMake for dependencies and as an optional backend | Own engine, 135 TOML recipes, git URLs with no recipe | Created 2026-12-06, one author, no MSVC support |
| **c3pg** | Generates CMake from TOML | Conan only | One author, last commit February 2026 |
| **cpx** | Command wrapper and scaffolder; no manifest | vcpkg only | One author, dormant since January 2026 |
| **Leaf** | Scaffolder over CMake | Conan only | One author, last release May 2026 |
| **xmake** | Its own build system | Own engine, about 2,050 recipes; every library needs one | Mature |

**cxpm is the closest.** It covers the same user-facing ground. The differences, from its source:

- It does not discover a git library's own dependencies. A plain CMake library is treated as having none, so its lookups fail or find a system copy. Its history records one such leak.
- It has no toolchain file and no search restrictions. Its store key leaves out compiler flags and the CMake version.
- A project is either its own TOML or CMake, never both.
- It does not support MSVC, and has no OpenSSL, ffmpeg, ICU or Qt.

**Dependency providers are in real use**, which is evidence the mechanism works: cmake-conan, tipi, ROCm's TheRock and others set one. All of them serve dependencies that were declared by hand. None uses a provider to discover an unknown library's dependencies.

Ideas taken from these tools:

- From cxpm: per-platform `unsupported = "<reason>"` and `without` in recipes, so one lockfile serves every OS; and a recipe check that builds a consumer program per recipe per toolchain.
- From Leaf: a `doctor` command that reports what is missing on the machine.
- From c3pg: one-flag sanitizers.

## What the user sees

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 23

[dependencies]
sdl3 = "3.2"
fmt = "11"
mylib = { git = "https://github.com/someone/mylib", tag = "v1.2" }
```

```
mud new game     mud add sdl3     mud build     mud run     mud test
mud update       mud clean        mud remove fmt
```

Conventions, so that a simple project needs no target declarations:

- `src/main.cpp` makes an executable named after the package.
- `src/lib.cpp` or `include/` makes a library.
- `tests/*.cpp` are tests.

Explicit `[[bin]]`, `[lib]` and `[[test]]` tables override the conventions.

### Escape hatch

A `build.cmake` next to `mud.toml` is included after all targets are defined. It is ordinary CMake against targets that already exist:

```cmake
target_compile_options(game PRIVATE -ffast-math)
```

## Layout on disk

```
project/
  mud.toml                  manifest (committed)
  mud.lock                  exact versions and hashes (committed)
  build.cmake              optional CMake escape hatch (committed)
  compile_commands.json    the one generated file outside .mud/, because editors look for it here
  src/  include/  tests/
  .mud/                     generated CMake and all build output (ignored)

~/.mud/
  tools/                   pinned CMake and Ninja, downloaded by mud
  src/                     downloaded dependency sources
  store/                   built dependencies, one folder per name + build key
  registry/                local clone of the recipe registry (M3)
```

Until the registry exists (M3), a small index of the most-used libraries is built into the binary.

On Windows the store lives under `%LOCALAPPDATA%\mud` and folder names use a short key, because deep dependency builds hit the 260-character path limit.

## Architecture

Five parts. Each one is small; the difficulty is in how they behave against real libraries.

### 1. Toolchain and build profile

- Downloads pinned CMake and Ninja into `~/.mud/tools/`. The user installs neither.
- Finds the compiler: `vswhere` on Windows, `xcrun` on macOS, `PATH` on Linux.
- On Windows, runs `vcvarsall.bat` once, captures the environment it sets, and caches that per Visual Studio install. The user needs no Developer Command Prompt, and we do not reimplement what that script does.
- If no compiler exists, prints the one install command for that OS. MSVC and the macOS SDK cannot be bundled for licensing reasons.
- Produces a **build profile**: compiler and version, standard library, architecture, debug or release, static or shared, MSVC runtime, sanitizers, libstdc++ debug mode, macOS deployment target, Windows SDK version, the pinned CMake version, extra flags. The profile is hashed into a key.
- Writes one CMake toolchain file from the profile. **Every dependency and the project itself are configured with that same file.** This is how ABI mismatches are avoided, the same way cargo avoids them.

### 2. Dependency engine

For each dependency, in dependency order:

1. Fetch the source into `~/.mud/src/`. A git source is pinned in the lockfile by its full commit; a plain URL by the SHA-256 of its archive.
2. Configure it with our toolchain file, with `CMAKE_PREFIX_PATH` set to the prefixes of everything it is built against, transitively. The install prefix is the final store path.
3. Build, install into a staging folder with `DESTDIR` (so that install scripts still see the final prefix), then move the result into place at `~/.mud/store/<name>-<build key>/`.
4. Discover what it exports (see "Target discovery").
5. Write the store entry's metadata, which is what makes the entry exist, and record the pinned source in `mud.lock`. Exported targets and what a library was built against go into the metadata: they vary by platform and options, and the lockfile must be the same on every machine.

**Fetching.** In M1 a git source is fetched with `git`, at exactly the pinned commit, which also verifies it. `git` does not ship with Windows, so M2 adds either a MinGit download into `~/.mud/tools/` or the host's archive for a commit. Plain URLs are downloaded with `curl` and unpacked with `tar`, which ship with Windows 10+, macOS and Linux. Submodules are not fetched yet; a library that needs them is taken from a release archive.

**Concurrency.** Each store entry has a lock file, taken for the whole build of that entry. Two `mud` processes that want the same entry build it once; the second waits and reuses it. An entry without its metadata file is never used, so a half-built entry is never visible.

**Target discovery.** Scan the install prefix for every `*Config.cmake` and `.cps` file. Packages such as Qt and Boost install one per component, each in its own folder. Probe them with a small CMake project that calls `find_package` through the hook, which reports the imported targets each lookup created. Alias targets cannot be listed, so the probe asks for the likely names. Generating targets for a library that installs only `.pc` files comes with recipes (M3).

The **build key** is a hash of everything that can change the result: source hash, recipe, enabled features and options, the profile key, and the build keys of its own dependencies. Two projects that want the same library with different features get two store entries; two that want the same build share one. The same key later names the entry in a remote binary cache.

Defaults that keep the common path simple:

- Dependencies are built as static libraries with position-independent code. Shared builds are opt-in, later.
- With MSVC, dependencies match the project's debug or release setting, because the two are not link-compatible there. Everywhere else dependencies default to optimised with debug info for both, so a first debug build does not build everything twice.
- Dependency configures set `CMAKE_POLICY_VERSION_MINIMUM`, because our pinned CMake is new and many libraries still declare a minimum version it has dropped.

### 3. Dependency interception

CMake 3.24 added dependency providers: a hook that sees every `find_package` and `FetchContent` call during configure. We inject one into every configure we run, for dependencies and for the user's project.

- When library A asks for `find_package(PNG)`, the hook maps `PNG` to our `libpng`, makes sure it is built, and answers with our copy.
- When library A tries to `FetchContent` its own zlib, the hook substitutes ours, so the final binary has one zlib.
- A required lookup we cannot map fails with a message that names the missing package and how to add it.
- An optional lookup we cannot map is answered "not found". It must not fall through to whatever happens to be installed on the machine, or the same project builds differently on two computers. The hook writes a stub config file for that name into `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`, which CMake consults first in every mode; the stub reports "not found" and the lookup ends there. (The first design set `CMAKE_DISABLE_FIND_PACKAGE_<name>` from inside the hook. The spike showed that this has no effect on the lookup in progress, which then finds the machine's copy.)
- An optional lookup is satisfied only for a package the root manifest names, so the result does not depend on build order.
- A short allowlist passes through to the system: threads, OpenGL, the platform SDK, and the Linux windowing and audio packages that nobody builds from source. A second one passes build tools through: pkg-config, git, perl, and a pinned Python.

The hook is installed through `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, which is the only place CMake accepts one.

This is what lets a library work from a bare git URL without a recipe: its dependencies are discovered by running its configure step. It needs a name map (`PNG` → `libpng`), which comes from the built-in index in M1 and from the registry after that. `FetchContent` requests arrive with the repository URL the library declared, so those are mapped by URL, and never by name when a URL is given: a library may fetch a different project under a familiar name.

The spike (`spikes/interception/REPORT.md`) ran this against 35 libraries on macOS: 25 worked with no settings at all, 21 of them linked statically and to the right target, and all 35 worked once a few per-library settings were added (an option, the targets to link, a source subdirectory). Those settings are what the index holds.

#### What the hook does not see

The hook covers `find_package` and `FetchContent_MakeAvailable` only. Each other route needs its own answer:

| Route | Answer |
|---|---|
| `pkg-config` (`pkg_check_modules`) | Set `PKG_CONFIG_LIBDIR` to the store prefixes of the whole closure plus one generated folder that links only the allowlisted system `.pc` files, and keep `PKG_CONFIG_PATH` out of the environment. |
| CPM.cmake | Set `CPM_USE_LOCAL_PACKAGES=ON`, which makes it try `find_package` first and then `FetchContent_MakeAvailable`, both of which reach the hook. |
| Bare `find_library` / `find_path` | Cannot be intercepted. Narrow the search (below) and detect what gets through (leak checks). |
| `FetchContent_Populate`, `file(DOWNLOAD)`, `ExternalProject`, nested `cmake` processes | Cannot be intercepted. Dependency builds run disconnected and without network access, so these fail instead of fetching something we cannot pin. |
| Vendored `add_subdirectory` copies | Cannot be intercepted. Recipes turn on the library's "use system copy" options. |

**Narrowing the search.** Turn off the CMake package registries and the environment-path searches everywhere. Add `/usr/local` and `/opt/homebrew` to `CMAKE_IGNORE_PREFIX_PATH`, and the framework folders outside the SDK to `CMAKE_IGNORE_PATH`. Give the compiler its SDK root explicitly on macOS: without one it searches `/usr/local` by itself. Run CMake with an environment built from scratch, because Find modules and compilers read variables (`OPENSSL_ROOT_DIR`, `CPATH`, `LIBRARY_PATH`) that no CMake setting covers. On macOS that removes every stray library the spike could produce. On Linux it does not, because the base system libraries (`libm`, `libdl`) and any installed `-dev` package share the same directories under `/usr`, so `/usr` has to stay visible.

**Leak checks.** After a dependency configures, scan its `CMakeCache.txt` for library and include paths that point outside the store, the toolchain and the platform. After it builds, do the same for every header the compiler read; after it installs, for the paths its package files export. Any hit fails the build and names what was picked up. Programs the configure located (`git`, `perl`, `awk`) are recorded, not refused. What a library takes from the platform itself (the macOS SDK, `/usr` on Linux) is recorded too. On macOS the SDK version is part of the build profile, so that is reproducible; on Linux it is the open question below.

**Duplicate check.** Before the final link, compare the static archives going in and report any library that appears twice. Planned for M4.

### 4. Project generator

Two modes, chosen by whether the manifest points at an existing `CMakeLists.txt`.

**Native mode** (no user CMake). We generate the root `CMakeLists.txt` in `.mud/` from the manifest, then include `build.cmake` if present. `mud` finds the source files itself and regenerates when the list changes, so adding a file never needs a manual reconfigure.

**Wrapped mode** (existing CMake project). The user's `CMakeLists.txt` stays the true root, so everything in it behaves as before. We inject our generated file right after their `project()` call using `CMAKE_PROJECT_INCLUDE`. That file defines any targets declared in TOML, and the dependency hook answers their `find_package` calls. `build.cmake` is deferred to the end of their file with `cmake_language(DEFER)`, so it sees their targets as well as ours.

Two details of that seam:

- `CMAKE_PROJECT_INCLUDE` fires on every `project()` call, including ones in subdirectories, so our file guards on `PROJECT_IS_TOP_LEVEL` and runs once. It cannot move into the hook's file, because that one runs before any language is enabled and targets cannot be defined there.
- A project that sets its own toolchain file before `project()` (common with vcpkg users) would silently override ours. `mud` detects that and stops with an explanation.

```toml
[package]
name = "myapp"

[cmake]
root = "CMakeLists.txt"
options = { MYAPP_ENABLE_GPU = true }

[dependencies]
fmt = "11"
```

Adoption stages for an existing project:

1. No manifest: `mud build` just drives their CMake.
2. Manifest holds options and dependencies; their CMake is untouched.
3. Some targets move into TOML and link against targets still defined in CMake, and the reverse.
4. Mostly TOML, with leftover CMake in small snippets.

### 5. Recipes and registry

A recipe supplies what the engine cannot work out by itself. Most are a few lines:

```toml
[package]
name = "sdl3-image"
git = "https://github.com/libsdl-org/SDL_image"
build = "cmake"

[dependencies]
sdl3 = "3"
libpng = { optional = true, feature = "png" }

[features]
png = { cmake = ["-DSDLIMAGE_PNG=ON"] }
```

- Before recipes exist, M1 ships their smallest useful form: an index inside the binary with one file per library, holding its source, its CMake package names and the handful of settings the spike found necessary. The same settings can be written on a dependency in the user's manifest. The recipe format replaces it in M3.
- A recipe can live in the library's own repository, in the user's project, or in the registry.
- The registry is a git repository of recipes plus the name map. `mud.lock` pins the registry commit.
- For a library with no install rules, the recipe lists headers and sources and we generate the build.
- For a library that needs more, the recipe points at a CMake script.
- Every registry recipe is built in CI across the platform matrix before it is merged, and the registry shows which platforms each recipe is verified on.

**Version resolution.** One version of each package in the whole graph, because C++ cannot link two. Manifests state a minimum or a range. The resolver picks the highest version that satisfies everyone, and a conflict is an error that explains who wants what. The user's way out of a conflict is an `[overrides]` table in their own manifest that forces a version or a source for any package in the graph. Recipes map upstream tag styles (`release-2.30.0`, `VER-2-13-3`, date tags) onto plain version numbers.

**Where recipes come from.** vcpkg ports and Conan Center recipes are both MIT-licensed and already list the options, patches and platform quirks each library needs. Agents read those as input when writing our recipes. Nothing runs through vcpkg or Conan.

### Hard libraries

Two different kinds, which need different work:

- **Heavy but CMake.** Qt 6, gRPC and Boost build with CMake and go through the same engine. They are slow, have many components, and need careful recipes. Boost has a catch: its official release archive cannot be built with CMake, so the recipe uses the separate CMake archive or a git checkout with submodules.
- **Not CMake at all.** OpenSSL (a Perl configure script), ffmpeg (its own configure script and make) and ICU (autotools). These need recipes with custom build scripts, written after the common path is solid.

There is no vcpkg fallback. vcpkg resolves its own dependencies, so mixing its packages with ours risks two copies of a library in one binary.

### Editors and IDEs

- The default is `compile_commands.json` at the project root, which clangd, VS Code and CLion all open directly.
- `mud ide vs` and `mud ide xcode` run CMake's own generators into `.mud/ide/` for people who want a native solution or project.
- `mud` also writes VS Code launch configurations, so debugging works without setup.

## Implementation

- Written in C++23 (for `std::expected`; nothing else from C++23), bootstrapped with plain CMake, then self-hosted on `mud` at milestone 2. The tool's own dependencies become its first real test.
- CMake and not Bazel for the bootstrap. Everyone working on `mud` has to know CMake deeply anyway, and self-hosting is then just wrapped mode on our own `CMakeLists.txt`. Bazel would add a second system we throw away.
- Shells out to `curl`, `tar` and `git` at first (see "Fetching" for Windows).
- The `mud` binary itself links statically: musl on Linux, the static runtime on Windows, system libraries only on macOS.
- CI on Windows, macOS and Linux from milestone 2. Dependency builds take minutes each, so CI time is the main limit on speed, not code writing.

### Prerequisites

Development happens on a Mac, so two things have to exist before milestone 2 or the Windows work stalls:

- **A Windows machine and an x86-64 Linux machine that agents can reach over SSH.** Debugging MSVC failures through CI alone costs ten minutes or more per attempt. With a live machine it costs seconds.
- **A public repository, or paid CI minutes.** The recipe matrix needs many concurrent runners on all three OSes.

## Testing

Agents merge without a human reading every diff, so the tests are what decides whether a change is correct. There are four layers:

1. **Unit tests** for the manifest, lockfile, resolver and build key, plus golden files for generated CMake.
2. **Fixture projects**: small projects that each exercise one feature, built and run on the full matrix (GCC, Clang, AppleClang, MSVC, clang-cl).
3. **Library corpus**: every library in the index, and later every registry recipe, has a tiny consumer program that includes a header and calls a function. Built nightly on the matrix. The share of the corpus that is green per platform is the main progress number. In M1 a runner builds the 50 most-used libraries of `corpus/libraries.toml` this way.
4. **Project corpus**: real open-source CMake projects at pinned commits, built in wrapped mode with no changes. The pass rate is the progress number for wrapped mode.

A change merges only when layers 1 and 2 are green on all five compilers.

## How the work is split

Agents work in parallel on separate worktrees. That only works if the seams are fixed first.

**Step 1, serial, about half a day.** One agent freezes the contracts in `docs/contracts/`. Each contract is frozen just before the milestone that builds on it, so that one milestone's results can shape the next: manifest, generated CMake, toolchain, CLI and testing for M0; store, lockfile and interception for M1; recipes for M3. No workstream starts until its contracts are frozen.

**Step 2, parallel.** One workstream per part, each owning its own directory:

- manifest and lockfile
- toolchain detection and managed CMake and Ninja
- project generator
- build driver (`build`, `run`, `test`, reading targets back from CMake)
- dependency engine and store
- dependency interception
- CLI and error messages
- test harness, fixtures and CI

**Step 3, parallel and wide.** One agent per recipe and one per corpus project. Each must get its own test green on the matrix before it merges. Failures that point at the core go back to the owning workstream.

One integrator merges into a single integration branch behind the test gate. Contract changes go through the integrator, never through a workstream.

## Milestones

| # | What | Exit test |
|---|---|---|
| M0 | Native slice: `new`, `build`, `run`, `test`; TOML to generated CMake; `.mud/`; `compile_commands.json`; mud-managed CMake and Ninja. macOS and Linux. | A library + executable + test project builds from a clean clone on both. |
| M1 | Dependencies: git and tarball sources, store, toolchain file, target discovery, dependency interception, lockfile. A built-in index of the most-used libraries, so that `mud add <name>` works and a library's own lookups can be mapped. `mud add`, `remove`, `update`. macOS and Linux. | A project using fmt, spdlog, SDL3, glfw, nlohmann-json, Catch2 and libpng (which pulls zlib) builds, each added by name or by git URL. It builds the same on a machine that has its own copies of those libraries installed. Two `mud build` runs started together both succeed. Measured and recorded: how many of the 50 most-used libraries build, with and without the index's settings, on both systems. |
| M2 | Windows and MSVC, wrapped mode, self-hosting, CI matrix. | M1 project green on MSVC, clang-cl, AppleClang, GCC and Clang. Ten real open-source CMake projects build in wrapped mode unmodified. `mud` builds itself. |
| M3 | Recipe format replacing the built-in index, a registry outside the binary, a resolver with version ranges, features, recipes for libraries without a CMake build. About 100 recipes, each verified in CI. | **Usable MVP.** A newcomer builds an SDL or networking project by name on all three OSes. |
| M4 | Hard-library recipes, Meson and autotools drivers, 300 to 500 recipes, remote binary cache, cross-compilation (Emscripten, Android, iOS), generated install and export files so `mud` libraries work for plain CMake users, `fmt` / `lint` / `doc`. | The most-used 300 libraries are green on the matrix. |
| M5 | Wrapped mode tested against 100+ real projects, error messages, docs, IDE integration, `eject`. | **Mature.** Most projects work without help. |

## Timeline

Assumes agents write all the code, as many run in parallel as the work allows, they test and merge on their own, and the prerequisites above are in place.

| Stage | Milestones | Estimate from start |
|---|---|---|
| First version | M0 + M1 | 3 to 5 days |
| Usable MVP | through M3 | 2 to 3 weeks |
| M5 exit tests met | through M5 | 2 to 3 months |
| Mature for strangers | M5 plus real use | 4 to 6 months |

What sets the pace:

- **First version:** mostly code, so parallel agents make it fast. The one part that may need a second design pass is dependency interception.
- **MVP:** Windows, and proving 100 recipes on five compilers. Writing recipes parallelises fully. What does not is the core bugs they uncover, which land on one workstream at a time.
- **M5 exit tests:** the hard libraries. A Qt or Boost build takes an hour or more per platform per attempt, so each attempt is slow however many agents there are.
- **Mature for strangers:** bugs that only real users on real projects find. This is calendar time and more agents do not shorten it.

Without the SSH-reachable Windows and Linux machines, add one to two weeks to the MVP.

## Still open

The first review settled the earlier questions, and the answers are folded into the sections above. These remain, and all three are answered by measuring, not by arguing:

1. **How many popular libraries really work with no recipe?** The whole no-recipe promise rests on interception. The spike measured 25 of 35 on macOS (21 of them static and linking the right target), and 35 of 35 with a few settings per library. M1 measures the 50 most-used libraries through `mud` itself, on macOS and Linux. 14 of those 50 have no CMake build at all and cannot work before recipes. If fewer than about half of the rest work bare, recipes become the main path and the registry has to grow faster.
2. **Are the leak checks enough on Linux?** Nothing has run on Linux yet. The spike showed the cache scan cannot see what a library takes from the platform's own folders, and on Linux those folders are `/usr`, where every installed development package lives. M1 builds the corpus on a minimal machine and on one with the libraries installed and compares. If they differ, Linux dependency builds need a stricter setup: a list of permitted base libraries, or a sysroot.
3. **Does cxpm close the gap?** It is two weeks old and moving fast. Re-read its source at each milestone.

# cx: a cargo-style front end for C++ (plan)

`cx` is a placeholder name. This document is the plan to be reviewed before any code is written.

## Goal

One CLI that gives C++ the day-to-day experience of cargo by **driving CMake, not replacing it**. CMake stays the real build system underneath; the user mostly never sees it.

### Promises

1. `cx build` on a fresh clone either works, or names the one thing to install.
2. The user never runs `cmake` and never opens a build folder. Generated files live in `.cx/`.
3. Most projects need only `cx.toml`. Anything it can't express is plain CMake in a small file.
4. A CMake library with install rules works from a git URL with no recipe. Other libraries need a short recipe.
5. An existing CMake project can adopt `cx` without being rewritten, and can stop at any stage of adoption.
6. Windows, macOS and Linux, with MSVC, Clang and GCC.

### Non-goals

- Our own build executor. Ninja does that.
- Replacing the CMake language. It is the escape hatch.
- Hermetic or sandboxed builds.
- A registry server. A git repository of recipes is enough.
- Being a skin over vcpkg or Conan. They are at most an optional fallback (see "Hard libraries").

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
cx new game     cx add sdl3     cx build     cx run     cx test
cx update       cx clean        cx remove fmt
```

Conventions, so that a simple project needs no target declarations:

- `src/main.cpp` makes an executable named after the package.
- `src/lib.cpp` or `include/` makes a library.
- `tests/*.cpp` are tests.

Explicit `[[bin]]`, `[lib]` and `[[test]]` tables override the conventions.

### Escape hatch

A `build.cmake` next to `cx.toml` is included after all targets are defined. It is ordinary CMake against targets that already exist:

```cmake
target_compile_options(game PRIVATE -ffast-math)
```

## Layout on disk

```
project/
  cx.toml                  manifest (committed)
  cx.lock                  exact versions and hashes (committed)
  build.cmake              optional CMake escape hatch (committed)
  compile_commands.json    the one generated file outside .cx/, because editors look for it here
  src/  include/  tests/
  .cx/                     generated CMake and all build output (ignored)

~/.cx/
  tools/                   pinned CMake and Ninja, downloaded by cx
  src/                     downloaded dependency sources
  store/                   built dependencies, one folder per name + version + build profile
  registry/                local clone of the recipe registry
```

## Architecture

Five parts. Each one is small; the difficulty is in how they behave against real libraries.

### 1. Toolchain and build profile

- Downloads pinned CMake and Ninja into `~/.cx/tools/`. The user installs neither.
- Finds the compiler: `vswhere` plus its own MSVC environment setup on Windows (no Developer Command Prompt), `xcrun` on macOS, `PATH` on Linux.
- If no compiler exists, prints the one install command for that OS. MSVC and the macOS SDK cannot be bundled for licensing reasons.
- Produces a **build profile**: compiler and version, standard library, architecture, debug or release, static or shared, MSVC runtime, extra flags. The profile is hashed into a key.
- Writes one CMake toolchain file from the profile. **Every dependency and the project itself are configured with that same file.** This is how ABI mismatches are avoided, the same way cargo avoids them.

### 2. Dependency engine

For each dependency, in dependency order:

1. Fetch the source at a pinned commit or tarball hash into `~/.cx/src/`.
2. Configure it with our toolchain file, with `CMAKE_PREFIX_PATH` set to the prefixes of its own dependencies.
3. Build and install it into `~/.cx/store/<name>-<version>-<profile key>/`.
4. Discover what it exports by running a small probe CMake project that calls `find_package` and dumps the imported targets.
5. Record version, hash and targets in `cx.lock`.

The store is shared by every project on the machine, so a dependency is built once per profile.

### 3. Dependency interception

CMake 3.24 added dependency providers: a hook that sees every `find_package` and `FetchContent` call during configure. We inject one into every configure we run, for dependencies and for the user's project.

- When library A asks for `find_package(PNG)`, the hook maps `PNG` to our `libpng`, makes sure it is built, and answers with our copy.
- When library A tries to `FetchContent` its own zlib, the hook substitutes ours, so the final binary has one zlib.
- A lookup we cannot map fails with a message that names the missing package and the command to add it.

This is what lets a library work from a bare git URL without a recipe: its dependencies are discovered by running its configure step. It needs a name map (`PNG` → `libpng`), which ships with the registry.

### 4. Project generator

Two modes, chosen by whether the manifest points at an existing `CMakeLists.txt`.

**Native mode** (no user CMake). We generate the root `CMakeLists.txt` in `.cx/` from the manifest, then include `build.cmake` if present.

**Wrapped mode** (existing CMake project). The user's `CMakeLists.txt` stays the true root, so everything in it behaves as before. We inject our generated file right after their `project()` call using `CMAKE_PROJECT_INCLUDE`. That file defines any targets declared in TOML, and the dependency hook answers their `find_package` calls.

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

1. No manifest: `cx build` just drives their CMake.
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

- A recipe can live in the library's own repository, in the user's project, or in the registry.
- The registry is a git repository of recipes plus the name map. `cx.lock` pins the registry commit.
- For a library with no install rules, the recipe lists headers and sources and we generate the build.
- For a library that needs more, the recipe points at a CMake script.
- Every registry recipe is built in CI across the platform matrix before it is merged, and the registry shows which platforms each recipe is verified on.

**Version resolution.** One version of each package in the whole graph, because C++ cannot link two. Manifests state a minimum or a range. The resolver picks the highest version that satisfies everyone, and a conflict is an error that explains who wants what.

### Hard libraries

OpenSSL, Boost, Qt, ffmpeg, ICU and gRPC do not have well-behaved CMake builds. The plan is our own recipes with custom build scripts, written after the common path is solid.

A vcpkg fallback stays possible but is not planned by default. It has a real cost: vcpkg resolves its own dependencies, so mixing its packages with ours risks two copies of a library in one binary.

## Implementation

- Written in C++20, bootstrapped with plain CMake, then self-hosted on `cx` at milestone 2. The tool's own dependencies become its first real test.
- Shells out to `git`, `curl` and `tar` at first. All three ship with Windows 10+, macOS and most Linux installs.
- CI on Windows, macOS and Linux from milestone 2. Dependency builds take minutes each, so CI time is the main limit on speed, not code writing.

## Milestones

| # | What | Exit test |
|---|---|---|
| M0 | Native slice: `new`, `build`, `run`, `test`; TOML to generated CMake; `.cx/`; `compile_commands.json`; cx-managed CMake and Ninja. macOS and Linux. | A library + executable + test project builds from a clean clone on both. |
| M1 | Dependencies: git and tarball sources, store, toolchain file, target discovery, dependency interception, lockfile. | A project using fmt, spdlog, SDL3, glfw, nlohmann-json, Catch2 and libpng (which pulls zlib) builds with no recipes. |
| M2 | Windows and MSVC, wrapped mode, self-hosting, CI matrix. | M1 project green on MSVC, clang-cl, AppleClang, GCC and Clang. Ten real open-source CMake projects build in wrapped mode unmodified. `cx` builds itself. |
| M3 | Recipe format, registry, resolver, features, `cx add <name>`. About 100 recipes written by agents and verified in CI. | **Usable MVP.** A newcomer builds an SDL or networking project by name on all three OSes. |
| M4 | Hard-library recipes, Meson and autotools drivers, 300 to 500 recipes, remote binary cache, cross-compilation (Emscripten, Android, iOS), generated install and export files so `cx` libraries work for plain CMake users, `fmt` / `lint` / `doc`. | The most-used 300 libraries are green on the matrix. |
| M5 | Wrapped mode tested against 100+ real projects, error messages, docs, IDE integration, `eject`. | **Mature.** Most projects work without help. |

## Timeline

Assumes agents write the code, one person drives full time, and CI runs on all three OSes.

| Stage | Milestones | Estimate from start |
|---|---|---|
| First version | M0 + M1 | about 1 week |
| Usable MVP | through M3 | 4 to 6 weeks |
| Mature product | through M5 | 4 to 6 months |

What sets the pace:

- **First version:** mostly code, so it is fast.
- **MVP:** Windows and the 100 verified recipes. Each recipe is cheap to write and slow to prove on five compilers.
- **Mature:** the hard libraries, and bugs that only real users on real projects will find. That part is calendar time and does not compress with more agents.

## Open questions for the reviewer

These are the decisions most likely to be wrong. Please challenge them.

1. **Dependency interception as the core mechanism.** Does it hold up inside third-party libraries, especially ones that use old `Find*.cmake` modules, `pkg-config`, or vendored copies that bypass `find_package` entirely?
2. **Wrapped mode via `CMAKE_PROJECT_INCLUDE`.** Is injecting after the user's `project()` call the right seam, or does it break projects with several `project()` calls or unusual top-level logic?
3. **Target discovery by probe project.** Is it reliable for multi-component packages such as Boost and Qt, where the user must choose components?
4. **One version per package, highest that satisfies.** Is this the right resolution model given that C++ libraries rarely follow semver?
5. **IDE support in native mode.** With the root `CMakeLists.txt` hidden in `.cx/`, clangd works through `compile_commands.json`, but CLion and Visual Studio expect a CMake project at the root. What do we generate for them?
6. **Dependencies always match the project's debug or release profile.** MSVC requires this. Elsewhere it doubles build time for a first debug build. Should non-MSVC platforms default to release dependencies?
7. **C++ as the implementation language.** Self-hosting is good dogfooding, but Rust or Go would give an easier single static binary. Is the dogfooding worth it?
8. **No vcpkg fallback by default.** Does writing our own recipes for the hard libraries cost more than managing the two-resolver problem?

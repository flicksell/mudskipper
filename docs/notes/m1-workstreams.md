# Milestone 1: workstreams

How the dependency work is split so that it can be built in parallel, what has to exist first, and what each milestone 0 module has to change. The behaviour is in [`docs/contracts/`](../contracts/README.md); this note is about who writes what, in which order. It can be deleted when milestone 1 is merged.

## New modules

Each is one directory under `src/` with the public header that is already in the tree, and its tests under `tests/unit/<module>/`. A workstream touches nothing outside its own directories.

| Module | Header | What it is | Starts processes |
|---|---|---|---|
| `spec` | `spec/spec.hpp` | `Pin`, `Settings`, source strings, version comparison | no |
| `index` | `index/index.hpp` | Index files, `load_index`, the name map, `normalize_url` | no |
| `lockfile` | `lockfile/lockfile.hpp` | `mud.lock` | no |
| `store` | `store/store.hpp` | `Layout`, the build key, `.mud-meta.json`, staging and committing an entry | no |
| `source` | `source/source.hpp` | `git ls-remote`, fetching a commit or an archive into `src/` | `git`, `curl`, `tar` |
| `intercept` | `intercept/intercept.hpp` | `mud-hook.cmake`, its input files, its request log, the allowlists, the default options | no (its tests run CMake) |
| `inspect` | `inspect/inspect.hpp` | The probe, the default-target rule, the three leak checks, the shared-library check | CMake, for the probe |
| `deps` | `deps/deps.hpp` | The discovery loop, building entries, recorded resolutions, lockfile upkeep, `add` / `remove` / `update` | CMake and Ninja |

Plus two headers in `util`: `util/filelock.hpp` and `util/embedded.hpp`.

## What has to exist first

One short piece of work, done by one person and merged before anything else starts, because every other workstream leans on it and two of its parts are shared build files:

1. **`CMakeLists.txt`**: embed `registry/**` and `src/**/*.cmake` into a generated source file behind `util/embedded.hpp` (globbed, with `CONFIGURE_DEPENDS`); pass `MUD_TEST_CMAKE` and `MUD_TEST_NINJA` to `mud_unit`.
2. **`util/embedded`** and **`util/filelock`** (POSIX `flock`; the Windows half is M2), with tests. The lock test must show that a second process waits and that a killed holder releases.
3. **`util/names.hpp`** gains the names below; **`util/log.hpp`** gains `void warning(std::string_view message);` (`warning: <message>` on stderr, hidden when quiet).
4. **`spec`**: all of `spec/spec.hpp`. It is small and pure, and `manifest`, `index`, `lockfile`, `store` and `source` cannot be tested without it.
5. **Test harness**: the `MudTestCase` helpers of [testing.md](../contracts/testing.md) (`lib_repo`, `lib_commit`, `lib_archive`, `registry`, `entries`) and the first two fixture libraries (one plain, one that requires the other), so that every later workstream writes its end-to-end tests the same way.

```cpp
// util/names.hpp, additions
inline constexpr std::string_view env_registry = "MUD_REGISTRY";
inline constexpr std::string_view deps_file = "mud-deps.cmake";       // in .mud/gen
inline constexpr std::string_view project_lock = "lock";             // in .mud
inline constexpr std::string_view entry_meta = ".mud-meta.json";      // in a store entry
inline constexpr std::string_view hook_file_stem = "mud-hook";        // <home>/hook/mud-hook-<id>.cmake
inline constexpr std::string_view hook_dir_variable = "MUD_HOOK_DIR"; // -D on every configure
```

## Changes to milestone 0 modules

No milestone 0 header was edited when the contracts were frozen. Each owner makes these changes in its own workstream.

### `manifest`

```cpp
#include "spec/spec.hpp"

struct Dependency {
  std::string name;
  // Unset: the package comes from the index.
  std::optional<std::variant<GitSource, UrlSource>> source;
  // Index dependencies only: the lowest version accepted. Empty = any ("*").
  std::string version;
  Settings settings; // replaces `options`, `targets` and `cpp`
};

// The manifest text with one entry added to [dependencies] ([dev-dependencies] when `dev`),
// or with the entry `name` removed from whichever table holds it. Every other byte is
// unchanged. Rules and errors: cli.md, `mud add` and `mud remove`.
Result<std::string> with_dependency(std::string_view toml_text, bool dev,
                                    const Dependency& dependency);
Result<std::string> without_dependency(std::string_view toml_text, std::string_view name);
```

- `PathSource` goes; `path` is rejected as "not supported yet". `GitSource::rev` is validated as 40 hexadecimal characters, `UrlSource::sha256` as 64.
- Parses the string form, the table form without a source, `version`, and the new settings keys. `OptionValue` stays for `[cmake].options`; a dependency's options are stored as text in `Settings::options`.
- New checks: reserved option names, `module-only` within the dependency's names, two dependencies claiming one CMake package name, `$<` in `targets`.

### `toolchain`

```cpp
struct Compiler {
  // ... as before, plus, on macOS (empty elsewhere):
  std::filesystem::path sysroot; // the SDK, symbolic links resolved
  std::string sdk_version;       // "27.3"
};

struct Tools {
  // ... as before, plus:
  std::filesystem::path python; // the chosen python3, or empty
};

struct Profile {
  // ... as before, plus:
  std::optional<std::string> macos_sdk; // in profile_json as "macos_sdk"
};

// The whole environment of a CMake process mud starts (toolchain.md, "Build environment").
// Used as Command::base_env.
std::map<std::string, std::string> build_environment();

// toolchain.md, "Roots".
std::vector<std::filesystem::path> compiler_roots(const Compiler& compiler);
std::vector<std::filesystem::path> platform_roots(const Compiler& compiler);
```

- `detect_compiler` fills the SDK fields; `ensure_tools` chooses the Python; `toolchain_file` writes `CMAKE_OSX_SYSROOT` and the search restrictions. The profile key changes, which is harmless: nothing is stored under it yet.
- `toolchain_file` stays a pure function of the profile. The dependency toolchain file is the same function called with the dependency's profile; `deps` writes it to `<home>/toolchain/`.

### `gen`

```cpp
// What the project's dependencies export. Filled by driver from deps' LinkPlan, field for field.
struct DependencyLinks {
  struct Find {
    std::string name;
    bool module_mode = false;
  };
  std::vector<Find> finds;
  std::vector<std::string> targets;
  std::vector<std::string> dev_targets;
};

Generated generate(const Package& package, const DependencyLinks& links = {});
```

- Writes `mud-deps.cmake` and the link lines when the package has dependencies in either table; otherwise its output is byte for byte what it is today. Golden cases with dependencies carry a `links.json` beside `project/`.

### `driver`

No change to `driver.hpp`. In `build`:

- takes the project lock for the whole build; `run` releases it before starting the program;
- removes the "dependencies are not supported yet" error;
- checks the fast path (the hash, the build directory, the recorded store prefixes), else calls `ensure_dependencies`, then recomputes the hash;
- passes `link_plan(graph)` to `gen`; writes `hook_state(graph)` into `.mud/hook/<profile>/`; adds `hook_arguments(...)` to the configure command;
- runs every CMake process with `build_environment()` plus `hook_environment(...)` as `Command::base_env`. The user's environment is used only for the program of `mud run` and for the tests.

### `cli`

- The commands `add`, `remove` and `update`, their flags and usage errors, calling `add_dependency`, `remove_dependencies` and `update_dependencies`; the status verbs `Adding` and `Updating`.
- `MUD_REGISTRY` in the environment table of `help`.

### `model`, `util/process`, `util/fetch`

No change. `Command::base_env` already replaces the inherited environment; `download` and `extract` already do what `source` needs for archives.

## Workstreams and order

```
first      F   foundation (above)
           |
parallel   A manifest   B index   C lockfile   D source   E store   T toolchain   H intercept   G gen
           |                                               |             |             |
           |                                               +-----+-------+------+------+
           |                                                     |
           |                                               I inspect (probe)
           |                                                     |
then       +---------------------- P deps (engine) -------------+
                                        |
last                              R driver        K cli (add, remove, update)
wide       registry entries, consumer programs, fixture libraries, corpus runs
```

| | Workstream | Owns | Needs before it can start | Needs before it can finish |
|---|---|---|---|---|
| F | Foundation | `CMakeLists.txt`, `src/util/{filelock,embedded}.*`, `src/spec/`, harness helpers | nothing | |
| A | Manifest | `src/manifest/` | F | |
| B | Index | `src/index/`, `registry/` (the format and the first entries) | F | |
| C | Lockfile | `src/lockfile/` | F | |
| D | Source | `src/source/` | F. Uses only the inline `Layout` of `store/store.hpp` | |
| E | Store | `src/store/` | F | |
| T | Toolchain | `src/toolchain/` | nothing (it does not use `spec`) | |
| H | Intercept | `src/intercept/`, `tests/unit/intercept/` | F (embedded files, `MUD_TEST_CMAKE`) | |
| G | Gen | `src/gen/`, `tests/golden/` | nothing | |
| I | Inspect | `src/inspect/` | F. The default-target rule and the three checks are pure and start at once | H, for the probe: it reads the targets the hook reports |
| P | Deps | `src/deps/` | F. Lockfile upkeep, combining manifest and index, the validity rule for recorded resolutions and `add` / `remove` / `update` are written against the headers | A, B, C, D, E, T, H, I, to run the loop for real |
| R | Driver | `src/driver/` | G, T, H | P |
| K | Cli | `src/cli/` | A | P |
| W | Wide | `registry/*.toml`, `tests/corpus/`, `tests/fixtures/libs/`, `tests/e2e/` | B (the format), F (the harness) | R, to run anything end to end |

Notes on the order:

- **Eight workstreams start together after F** (A, B, C, D, E, T, H, G), and P starts beside them on its pure parts. None of the eight includes another's `.cpp`; they meet only through headers that are already frozen.
- **H is the one to staff first and best.** It is CMake code, it is where the spike found most of its surprises, and I, P and R all wait on it.
- **P is the long pole.** It is the only place where everything meets. Its unit tests cover the decisions (what one pass of the loop does with a request log; when a recorded resolution is valid; what a build does to the lockfile); its end-to-end tests are the coverage table of testing.md and need R.
- **R is small** once P exists: the driver calls four functions and adds three arguments.
- **W parallelises fully**: one person per index entry and consumer program, as the plan says for recipes. Its failures that point at the core go back to the owning workstream.
- Linux has to be in the loop from the first merge of H: nothing in the design has run there.

## What "done" means for milestone 1

1. The merge gate of testing.md on macOS and both Linux compilers, with every line of "What must be covered".
2. The plan's exit test: a project using fmt, spdlog, SDL3, glfw, nlohmann-json, Catch2 and libpng builds; it builds the same on a machine that has its own copies installed; two builds started together both succeed.
3. The corpus runner's tables for ranks 1 to 50, with and without `--bare`, on macOS and Linux, in `docs/notes/m1-corpus.md`, with the Linux two-machine comparison.
4. Every "to be proven in milestone 1" in the contracts either proven by a named test, or changed through the integrator.

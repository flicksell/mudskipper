# Contributing an entry to the index

The library index is a folder of TOML files under `registry/` in the repository — one file per library, named `registry/<name>.toml`. `mud` fetches this folder from GitHub, so an entry merged by pull request is available without a new `mud` release. When `mud` is built from source, CMake also embeds every file in `registry/` into the binary, as the copy used without the network.

An index entry does three things:

1. Maps CMake `find_package` names and repository URLs to a `mud` package name.
2. Lets users run `mud add <name>` without typing a URL.
3. Holds the minimum settings the library needs to build statically without leaks or unwanted optional features.

## File format

Create `registry/<name>.toml`:

```toml
name = "libpng"
version = "1.6.59"

git = "https://github.com/pnggroup/libpng"
tag = "v1.6.59"
rev = "cd952f49f95bb27154ae77dbb103032d95f6e580"

repositories = [
  "https://github.com/glennrp/libpng",
  "https://git.code.sf.net/p/libpng/code",
]

find = ["PNG"]
options = { PNG_SHARED = false, PNG_FRAMEWORK = false }
aliases = { png = "PNG::PNG" }
```

### Identity and source keys

| Key | Required | Rule |
|---|---|---|
| `name` | yes | Must match the filename without `.toml` and `^[a-z0-9][a-z0-9_.+-]*$`. |
| `version` | yes | Upstream version as 1 to 4 dot-separated numbers (`1.6.59`, `20260817.0`). |
| `git` | one of `git` or `url` | Git repository URL. |
| `rev` | with `git` | Full 40-character hexadecimal commit SHA. Required so `mud add <name>` needs no network. |
| `tag` | optional with `git` | Tag pointing at `rev` (shown to users and written to `mud.lock`). |
| `url` | one of `git` or `url` | Archive URL (`.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, `.zip`). Useful when an archive is much smaller than a git checkout or includes generated files. |
| `sha256` | with `url` | Exact 64-character hexadecimal SHA-256 of the archive. |
| `repositories` | optional | Extra repository or archive URLs (mirrors, renamed orgs, old homes) that refer to this library. |
| `systems` | optional | The systems the library is built on, of `"linux"`, `"macos"` and `"windows"` (`["windows"]` for pthreads4w). Left out, all three. Elsewhere a project that names it in `mud.toml` builds without it, an optional lookup does not find it, and a required one is an error that says where it is built. A `[linux]`, `[macos]` or `[windows]` table for a system it leaves out is an error. |

### Optional settings keys

Every setting key has the same meaning as in [`mud.toml`](manifest.md) (except `cpp`, which belongs only in a project's `mud.toml`, not in the index):

- `find`: CMake `find_package` names besides `name` (for example `["PNG"]` for `libpng`, `["absl"]` for `abseil`). When a `find` name differs from `name` only in case, the `find` spelling takes precedence (important on case-sensitive Linux filesystems).
- `module-only`: names answered by CMake's own Find module rather than a config file (each must match `name` or an entry in `find`).
- `components`: component names when a package defines no targets without `COMPONENTS` and its installed files do not list them.
- `options`: CMake cache variables (booleans, strings, or integers). Keep these minimal: turn off shared libraries and unindexed optional features that leak or fail. `mud` switches off a library's own tests, examples, benchmarks, docs, fuzzers, and tools automatically after the first configure, so only list those when trimming does not reach them (for example, an option marked advanced or with a non-standard name).
- `targets`: exported CMake targets to link when the default-target rule cannot pick one or picks the wrong one.
- `subdir`: relative subfolder containing `CMakeLists.txt` (such as `"expat"` or `"build/cmake"`).
- `aliases`: further target names, defined whenever the package is answered, by `find_package` or `FetchContent` (`"PThreads4W::PThreads4W" = "pthreads4w::pthreads4w"`).
- `find-variables`: CMake variables set before looking the package up.
- `vendor`: pinned sources for un-installable `FetchContent` helpers (`<request> = { git = "...", rev = "..." }` or `{ url = "...", sha256 = "..." }`).
- `submodules`: `true` or an array of submodule paths (git sources only).
- `deps`: packages the library's CMake build needs and finds by file name, or leaves a part out without (`deps = ["openblas"]` for armadillo).
- `build`, `sources`, `commands`: build recipe for a library without a CMake build (see [Adding a library not in the index](adding-libraries.md)). Both recipes take `deps`, the packages the library is built against (`deps = ["imgui"]` for implot).

An entry needs no line for what a rule already gives: the `<Name>_INCLUDE_DIRS`, `<Name>_LIBRARIES` and similar variables of CMake's old Find modules are set from the linked targets when `mud` answers `find_package(<Name>)`, so `targets` or `find-variables` are not needed for them.

## Validation rules

`mud` validates the entire index whenever it loads, and a unit test loads the embedded index:

- No unknown keys, wrong types, or reserved `mud` CMake options.
- `name` must equal the filename stem.
- `rev` must be 40 hex characters; `sha256` must be 64 hex characters.
- No two entries may claim the same CMake package name (`name` or `find`, compared case-insensitively).
- No two entries may claim the same normalized URL (across `git`, `url`, and `repositories`), unless they share a repository under distinct tag/branch prefixes.

### Shared repositories

One git repository can release two separate libraries under different tag prefixes — for example `msgpack-c` (`tag = "c-7.0.2"`) and `msgpack-cxx` (`tag = "cpp-9.0.0"`). Two entries may share a normalized URL only if every entry sharing it is pinned by `tag` or `branch` and their prefixes (the text before the first digit) all differ.

### URL normalization

When matching `FetchContent` URLs or checking for duplicate URLs, `mud` normalizes each URL by lower-casing it, stripping the scheme (`https://`, `git://`, `ssh://`, `git+https://`), user info, and port, converting `host:path` to `host/path`, keeping the first three path parts (`host/owner/repo`), and removing a trailing `.git`. As a result, `https://github.com/fmtlib/fmt.git`, `git@github.com:fmtlib/fmt.git`, and a GitHub release archive URL all normalize to `github.com/fmtlib/fmt`.

## Testing your entry

You do not need to rebuild `mud` while iterating on an entry. Point `MUD_REGISTRY` at the `registry/` folder in your checkout:

```sh
export MUD_REGISTRY="$PWD/registry"
```

1. **Add a small consumer program** so the corpus runner can build and link your library. Add either a short table in `tests/corpus/consumers.toml` or a `.cpp`/`.c` file in `tests/corpus/consumers/<name>.cpp` that includes a header from the library, calls one function, and exits `0`. For a package that is only useful to a CMake project (extra-cmake-modules), add a folder `tests/corpus/consumers/<name>/` with a small one: its `CMakeLists.txt`, its sources and a `mud.toml`.
2. **Run the corpus runner on your library:**

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib
```

3. **Check whether any settings can be removed.** Run with `--bare` (for CMake libraries) to see which settings are actually necessary:

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib --bare
```

4. **Record what it installs.** The corpus runner's `results.json` lists each entry's pkg-config modules and the names under its `include` folder; write them into `registry/installs.txt`, which `mud` uses to name the entry for a module or header a project asks for ([`docs/contracts/index.md`](contracts/index.md), "What entries install"). The unit tests refuse a row whose version is not the entry's, so a version change needs this step too:

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib --out corpus-out
python3 tests/corpus/installs.py corpus-out/results.json
```

5. **Rebuild `mud` and run the test suite** to verify that the embedded index parses cleanly with no name or URL collisions:

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

6. **Open a pull request.** The **Index entry check** workflow runs on every pull request that touches `registry/*.toml` or the consumers. For each entry it adds or changes, it refuses one without a consumer, checks the pin (the tag points at `rev`, or the archive has `sha256`), builds it with its consumer on Linux, macOS, and Windows, and writes a table of the results into the run's summary.

An entry is ready when it builds and links cleanly on macOS, Linux, and Windows (or macOS and Linux for a `commands` recipe that has no `windows` recipe yet), passes `ctest`, and keeps its settings as small as possible. See [`docs/contracts/index.md`](contracts/index.md) and [`docs/contracts/testing.md`](contracts/testing.md) for the exact specification.

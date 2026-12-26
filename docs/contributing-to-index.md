# Contributing an entry to the index

Entries are added and changed in the index's own repository, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index): its [CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) says how. Do not change them here: `registry/` in this repository is a copy of the index at the commit in `INDEX_REF`, which `python3 tools/refresh-index.py` brings up to date.

The index holds one TOML file per library (`registry/<name>.toml`). `mud` fetches it from GitHub, so a merged pull request becomes available via `mud index update` or `mud add` without a new `mud` release. CMake also compiles the copy into the binary as the offline fallback.

An index entry maps CMake `find_package` names and repository URLs to a `mud` package name, lets users run `mud add <name>` without a URL, and holds the minimum settings the library needs to build statically without leaks.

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
options = { PNG_FRAMEWORK = false }
aliases = { png = "PNG::PNG" }
```

### Identity and source keys

| Key | Required | Rule |
|---|---|---|
| `name` | yes | Must match filename without `.toml` and `^[a-z0-9][a-z0-9_.+-]*$`. |
| `version` | yes | Upstream version as 1 to 4 dot-separated numbers (`1.6.59`, `20260817.0`). |
| `git` | one of `git` or `url` | Git repository URL. |
| `rev` | with `git` | Full 40-character hexadecimal commit SHA. |
| `tag` | optional with `git` | Tag pointing at `rev` (shown to users and written to `mud.lock`). |
| `url` | one of `git` or `url` | Archive URL (`.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, `.zip`). |
| `sha256` | with `url` | Exact 64-character hexadecimal SHA-256 of the archive. |
| `repositories` | optional | Extra repository or archive URLs (mirrors, renamed orgs, old homes) that refer to this library. |
| `systems` | optional | Systems the library builds on: subset of `["linux", "macos", "windows"]`. Default: all three. Setting a `[linux]`, `[macos]`, or `[windows]` table for an omitted system is an error. |

### Optional settings keys

Settings match [`mud.toml`](manifest.md) (except `cpp`, which belongs only in a project's `mud.toml`):

- `find`: CMake `find_package` names besides `name`. Leave out a name that differs from `name` only in case, unless CMake's own Find module answers for the library (`ZLIB`, `OpenSSL`).
- `module-only`: names answered by CMake's Find module instead of a config file (must match `name` or an entry in `find`).
- `components`: component names when a package defines no targets without `COMPONENTS` and its files do not list them.
- `options`: minimal CMake cache variables to turn off unindexed features. Do not disable shared builds, `-Werror`, tests, examples, benchmarks, docs, fuzzers, or tools unless automatic trimming misses them (for example advanced or non-standard option names).
- `trim`: set `trim = false` only if automatic trimming breaks the library.
- `targets`: exported targets to link when the default-target rule cannot pick one. Leave it out first: a target named after the library (`zstd::libzstd_static`, `Qt6::Svg`) is found.
- `subdir`: relative subfolder holding `CMakeLists.txt` or recipe root.
- `aliases`: extra target names defined whenever the package is answered by `find_package` or `FetchContent`.
- `find-variables`: CMake variables set before looking up the package.
- `vendor`: pinned sources for un-installable `FetchContent` helpers (`{ git, rev }` or `{ url, sha256 }`).
- `submodules`: `true` or an array of submodule paths (git sources only).
- `deps`: packages a CMake entry needs that cannot be discovered from `find_package` (`deps = ["openblas"]`).
- `build`, `sources`, `commands`: build recipes (`build = "autotools"` or `"meson"` may be all of one) for libraries without CMake (see [Adding a library not in the index](adding-libraries.md)).
- `[linux]`, `[macos]`, `[windows]`: OS-specific overrides (`options` merge with `{ unset = true }` supported; setting `build` and a recipe replaces the top-level backend on that OS).

Do not add `targets` or `find-variables` solely for old Find-module variables (`<Name>_INCLUDE_DIRS`, `<Name>_LIBRARIES`): `mud` fills those from the library's targets automatically.

## Validation rules

`mud` validates the entire index on load, and the unit tests check the embedded index:

- No unknown keys, wrong types, or reserved `mud` CMake options.
- `name` must equal the filename stem; `rev` is 40 hex chars; `sha256` is 64 hex chars.
- No two entries may claim the same CMake package name (`name` or `find`, case-insensitive).
- No two entries may claim the same normalized URL (across `git`, `url`, and `repositories`), unless they share a repository under distinct tag/branch prefixes before the first digit (for example `msgpack-c` with `c-7.0.2` and `msgpack-cxx` with `cpp-9.0.0`).

URL normalization lower-cases the URL, strips scheme, user info, and port, converts `host:path` to `host/path`, keeps the first three path segments (`host/owner/repo`), and strips trailing `.git`.

## Testing your entry

Point `MUD_REGISTRY` at `registry/` in your checkout so you do not need to rebuild `mud` while iterating:

```sh
export MUD_REGISTRY="$PWD/registry"
```

1. **Add a consumer** in `tests/corpus/consumers.toml` or `tests/corpus/consumers/<name>.cpp` (or a small wrapped CMake project in `tests/corpus/consumers/<name>/` for CMake-module-only packages like `extra-cmake-modules`).
2. **Run the corpus runner on your library:**

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib
```

3. **Check whether settings can be trimmed** (for CMake entries):

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib --bare
```

4. **Record installed headers and `.pc` modules** in `registry/installs.txt` (used by `Missing` lines to match headers and pkg-config modules to index entries). Unit tests reject version mismatches between `registry/<name>.toml` and `registry/installs.txt`, so run this on version bumps too:

```sh
python3 tests/corpus/run.py --mud build/mud --only mylib --out corpus-out
python3 tests/corpus/installs.py corpus-out/results.json
```

5. **Write a note** if a user has to know something the entry cannot say (a feature that is off, a program to install): `docs/libraries/<name>.md`, shown on the library's page of the site ([how](for-contributors.md#building-and-checking-the-documentation-site)).
6. **Rebuild `mud` and run the test suite:**

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

7. **Open a pull request.** The **Index entry check** workflow verifies the consumer, checks pins (`tag` -> `rev` or `sha256`), and builds the entry on Linux, macOS, and Windows.

See [`docs/contracts/index.md`](contracts/index.md) and [`docs/contracts/testing.md`](contracts/testing.md) for the exact specification.

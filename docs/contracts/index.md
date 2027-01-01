# The library index

Status: Implemented; fetched from a git repository.

The libraries `mud` knows by name, kept as files in a git repository that `mud` fetches, with a copy inside the `mud` binary. It does three things:

1. **Maps a lookup to a package.** When some library calls `find_package(ZLIB)` or fetches `https://github.com/madler/zlib`, the index says that this is the package `zlib`, where its source is and which commit to build.
2. **Makes `mud add zlib` work by name.**
3. **Holds the few settings some libraries need**, so that a library reached only through another library's lookup is built correctly without the user writing anything.

Each library has a folder: one file with what is true of every version, and a folder for each version with where it comes from and what differs. There are no version ranges, no features, no server and no accounts: a library is added by a pull request to the index's repository. Nothing outside `mud` reads these files, but every `mud` in use fetches them, so what they say may only grow by rule ("How the format grows").

## Layout

```
FORMAT                    optional: the number of the format ("How the format grows"). Without it, 1
libraries/
  <folder>/
    library.toml          what is true of every version: names, description, licence, and how it is built
    notes.md              optional: what a user of the library should know
    example/              a small program that proves the library links
    versions/
      <folder>/
        source.toml       the version, where it comes from, and what differs from library.toml
        notes.md          optional: what is particular to this version
        example/          optional: a program for this version, in place of the library's
        patches/          optional: *.patch, applied to the source
        files/            optional: a tree of files, placed over the source
measured/
  results.json            what the builds found, for each library, version and system
  installs.txt            what each version installs ("What versions install")
```

- **A folder is an address and nothing more.** The index is the files `libraries/*/library.toml`, and below each of those folders `versions/*/source.toml`. The library's name is the `name` in its `library.toml` and a version's number the `version` in its `source.toml`; no folder's name is ever read for its meaning. The repository's own check asks that the folders be named after them, so that people find things.
- `mud` reads `library.toml`, `source.toml`, `patches/`, `files/`, `measured/installs.txt` and, of `measured/results.json`, what each version was built against ("What versions need"). The notes, the examples and the rest of `results.json` are for the site and for the index's builds. Files it does not know are ignored.
- What people write is TOML and Markdown. `measured/` is written by the index's builds and never by hand.

All there is to a library with a CMake build, `libraries/tinyxml2/library.toml` and `libraries/tinyxml2/versions/11.0.0/source.toml`:

```toml
name = "tinyxml2"
description = "XML parser and writer in two C++ files"
licence = "Zlib"
categories = ["Serialization"]
git = "https://github.com/leethomason/tinyxml2"
```

```toml
version = "11.0.0"
tag = "11.0.0"
rev = "9148bdf719e997d1f474be6bcc7943881046dba1"
```

Another version of it that builds the same way is one more file of three lines. "Examples", below, has three whole libraries.

## Where it comes from

`mud` uses, in this order:

1. **`MUD_REGISTRY`**, when set: a folder that holds `libraries/`, such as a clone of the index's repository, is the index **instead of** everything below, and instead of the entries a lockfile records ([lockfile.md](lockfile.md), "Index entries"). Nothing is fetched. It is for tests and for trying out an entry. If it does not name a folder, loading fails with exit 1 and a lower-case error naming `MUD_REGISTRY`. A folder without `libraries/` is an index without libraries.
2. **The fetched copy** in `<home>/index/` ([store.md](store.md)), fetched from the **index source**, when one has been fetched and it loads.
3. **The built-in copy**: the bootstrap build embeds the files of this repository's `index/` that `mud` reads into the binary. `index/` is a copy of `libraries/` and `measured/` of the index at the commit in `INDEX_REF` (`tools/refresh-index.py` takes a newer one, and CI checks that the two are equal) ([README.md](README.md), "Code rules"). So `mud` works on first use without the network, and in a build environment that has none.

Loading the index never uses the network; only a refresh (below) does.

**The index source** is one setting, so that a company can keep an index of its own. `MUD_INDEX` holds it, as `<git repository>[#[<branch>][:<folder>]]`: the repository, its branch (default: the remote's default branch) and the folder that holds `libraries/` (default: its root). Unset, it is `https://github.com/flicksell/mudskipper-index#main` (`names::default_index`). A relative path to a local repository (`./index`) is made absolute, from the current folder, before it is used, so the copy fetched from it, and what is noted with its name, belong to that one repository. `MUD_INDEX=builtin` means the built-in copy only: nothing is ever fetched. A value that does not parse is an error (exit 1) naming `MUD_INDEX`. There is no user configuration file; the variable is the only way to set it.

**Fetching.** A refresh is a shallow git clone of the newest commit of the branch that downloads only the files `mud` reads (`--depth 1 --filter=blob:none --sparse`), by the `git` on `PATH`, which honours the user's proxy settings and credentials. Git rather than an archive download: the GitHub API's archive endpoint is rate-limited for unauthenticated users, an archive of the repository holds far more than `mud` reads, and the same command serves any git host and a local repository. The fetched files must load as an index with this `mud` before they are used: every rule below, but that a key it does not know is ignored ("How the format grows"). Otherwise the refresh fails and the copy in use stays, so an index that needs a newer `mud` never breaks an older one. A copy is written as `<home>/index/<key16>/<commit>/` and then named in `<home>/index/<key16>/current`, so a process reading the index meanwhile reads one whole copy or the other. When the newest commit is the one the copy is of, the copy is compared with what was fetched and written again when it differs, so `mud index update` puts a damaged copy right. One refresh runs at a time per source (`<home>/locks/index-<key16>.lock`); a process that waited for another's refresh uses its result, and fetches itself when that refresh failed.

**A fetched copy that does not load** (an older `mud` after a newer one fetched it, or a file of it that cannot be read) is not used: a warning says so and the built-in copy answers.

### How the format grows

The index gains keys, and a `mud` that was released before them must keep working and keep getting new libraries.

**Who refuses a key it does not know, and who ignores it:**

| The index | An unknown key |
|---|---|
| The folder that `MUD_REGISTRY` names, which somebody is writing, and with which the index's repository checks every change | An error with the file and the line |
| The built-in copy | An error: it is as old as the `mud` it is in, and a unit test loads it |
| The fetched copy | Ignored, as if it were not there, in `library.toml` and `source.toml`, at the top and in every table. `mud.lock` does not record it either |

A key that is known is read by its rules in all three: a wrong type or value, or a place where it may not be, is an error.

**`FORMAT`**, at the root of the index beside `libraries/`, holds one whole number and nothing else. This `mud` reads up to **1** (`index_format`). An index with a higher number is not used, whatever else is in it: a refresh leaves the copy in use as it is.

**A change to the format is one of two:**

- **An addition**, when a `mud` that ignores it does what it did before the addition: it says something to the reader, or how versions are chosen (`breaks-at`: an older `mud` updates as it always did). It needs no new number, and every `mud` that ignores unknown keys reads on. It is not part of the entry that `mud.lock` records, since an older `mud` reads that file too.
- **Everything else raises the number by one**: a key that changes what is fetched or how it is built, so that a `mud` that ignored it would build something else or something wrong; a new value or type of a key there is (another `build`, another system in `systems`); a key that is gone or means something else; another layout. The number is raised in the change that first uses it in the index, after a release of `mud` that reads it. From then on older ones stay with the copy they have.

When in doubt, it raises the number: an old index is a smaller fault than a wrong build.

**What is said.** A refresh that finds a higher number says so in one line, ``warning: the newest index needs a newer mud, and this one goes on with the index it has; to update mud: brew upgrade mud``, once for each number and version of `mud` (`<home>/index/<key16>/newer` holds what was said), not at every refresh after that. The end is `scoop update mud`, or the page of the releases, by where the program is. `mud index update`, which asks for the newest index, is an error (exit 1) each time, and `mud doctor` says it as long as it is so. So does the help of an error that a library, or a version of one, is not in the index: ``the newest index may have it, and needs a newer mud: brew upgrade mud``, after what the help says anyway.

mud 0.1.0 is older than these rules. It refuses an index with any key it does not know and stays with the copy it has, with a warning at each refresh.

### When it is refreshed

| When | Refresh |
|---|---|
| `mud index update` ([cli.md](cli.md)) | Always. A failure is an error (exit 1) |
| `mud add <name>` from the index; `mud update` of a package from the index, one that only the graph needs included | Always, before pinning |
| `mud build`, `run`, `test`, when a dependency from the index names a package the local copy lacks or asks for a higher version than it has, or when `mud.lock` pins a version that the local copy lacks and the entry it records may not be used ([lockfile.md](lockfile.md), "Index entries") | Always |
| `mud build`, `run`, `test`, when a library of the graph asks for a package that the local copy lacks or for a higher version than it has, by the `[dependencies]` of its `mud.toml` or a `find_package` it requires, and nothing in the project settles which is used | Always, once in a build. The graph is then resolved again. When the newest index does not have it either, the error says what the library asks for and the newest version the index has |
| `mud build`, `run`, `test`, when a dependency from the index is not pinned in `mud.lock` yet | When the last refresh was tried 24 hours ago or more (`<home>/index/<key16>/attempted`) |
| Any other time, including every build whose `mud.lock` pins each dependency from the index | Never |

So a build of a locked project needs no network and is not changed by an index update: the lockfile records each entry it used ([lockfile.md](lockfile.md), "Index entries"). Except for `mud index update`, **a failed refresh is a warning**: the copy in use, or the built-in one, answers, and an error follows only when that cannot. A refresh prints `Updating index from <source>`.

A file that does not parse, or a set of files that breaks a rule below, is an error the moment the index is loaded: `mud` never skips an entry. A unit test loads the built-in index.

## library.toml

```toml
name = "libpng"                 # required: what people type
title = "libpng"                # optional: what people are shown, any text. Default: the name
description = "Reads and writes PNG images"
licence = "libpng-2.0"          # an SPDX expression
categories = ["Images"]
homepage = "http://www.libpng.org/pub/png/libpng.html"        # optional
documentation = "http://www.libpng.org/pub/png/libpng-manual.txt"  # optional
# install-first = { apt = "libfoo-dev" }   # optional: packages of the machine its build needs

git = "https://github.com/pnggroup/libpng"
repositories = [                # optional. Other URLs that mean this library
  "https://github.com/glennrp/libpng",
  "https://git.code.sf.net/p/libpng/code",
]
# breaks-at = 2                 # optional. Which number of its versions breaks code ("Which versions fit together")
# systems = ["windows"]         # optional. The systems it is built on; left out: all three

# Settings. All optional. The same keys, with the same meaning, as in a manifest entry.
find = ["PNG"]
module-only = []
components = []
options = { PNG_FRAMEWORK = false }
targets = []
subdir = ""
aliases = { png = "PNG::PNG" }
find-variables = {}
vendor = {}
submodules = []                 # or true; git sources only
trim = true                     # false keeps the library's tests, examples, docs and tools

[windows]                       # optional, also [linux] and [macos]: settings on that system only
options = { PNG_HARDWARE_OPTIMIZATIONS = false }
```

### What it is called

| Key | Rule |
|---|---|
| `name` | Required. The package name: what `mud add` takes, the key in `mud.toml`, the name in `mud.lock`. `^[a-z0-9][a-z0-9_.+-]*$`. No two libraries have the same |
| `title` | What people are shown in its place by `mud info`, `mud search` and the site: one line of any text (`Qt 6 Base`). Without it, the name |
| `description`, `licence`, `categories`, `homepage`, `documentation`, `install-first` | For the reader. `description`, `licence` and the two addresses are strings, `categories` an array of strings, `install-first` a table of strings (`apt`, `dnf`, `pacman`, `brew`, `winget`, `pip`). They change nothing about a build. `mud` needs none of them; the index's repository asks for the first three |

### Source

| Key | Where | Rule |
|---|---|---|
| `git` | `library.toml`, or `source.toml` for a version that came from elsewhere | A git repository |
| `rev` | `source.toml` | Required with `git`: the full 40-character commit, so the index never needs the network to pin anything |
| `tag` | `source.toml` | The tag `rev` belongs to, for the reader and for the lockfile's source string |
| `url`, `sha256` | `source.toml` | An archive in place of `git`. Used where a git checkout cannot be built, or where the archive is much smaller than the repository with its submodules (Boost's CMake archive) |
| `repositories` | `library.toml` | Further repository or archive URLs under which other projects fetch this library: mirrors, old homes, renamed organisations |
| `systems` | `library.toml` | The systems the library is built on, of `linux`, `macos` and `windows`; left out, all three. For a library that exists on some systems only (pthreads4w, which POSIX systems provide as `Threads`): "Systems", below |

Each version has exactly one of `git` and `url` once the two files are laid over each other. No URL may hold a user name or a password ([manifest.md](manifest.md), "Credentials").

### Settings

Each one exists because a library does not work without it. The right-hand column names one.

| Key | Type | Meaning | Needed by |
|---|---|---|---|
| `find` | array of strings | CMake package names that mean this library, besides its own name. Not needed for a difference in case only, but where CMake's own Find module answers for the library: its file name has that case, and file names are case-sensitive on Linux (`ZLIB`, `OpenSSL`) | `PNG` → libpng, `absl` → abseil, `glfw3` → glfw |
| `module-only` | array of strings | Those of its names that are answered by CMake's own Find module and never by the library's config file. Each must be the library's name or in `find` | `ZLIB`: zlib built static-only installs a config file that stops with an error |
| `components` | array of strings | The components its CMake packages are looked up with when one defines no target without components and its installed files do not name them ([interception.md](interception.md), "Target discovery") | none in the index yet: SFML's files name its components |
| `options` | table: string, boolean or integer values | CMake cache variables for the library's configure. Not for its shared build, tests, tools or `-Werror`, which `mud` switches off by itself ([interception.md](interception.md), "Trimming"). `BUILD_SHARED_LIBS = true` for a library that is only ever a shared one ([interception.md](interception.md), "Shared libraries") | `CURL_USE_LIBPSL = false`, `ENTT_INSTALL = true` |
| `targets` | array of strings | The exported targets to link, when the default-target rule cannot choose or chooses badly | abseil, boost, pcre2 |
| `subdir` | string | The folder that holds `CMakeLists.txt`, relative to the source root: the rule of [manifest.md](manifest.md) (no empty, `.` or `..` part, `/` only, no `$<`; empty means not set), and inside the fetched source with symbolic links followed | expat (`expat`), lz4 (`build/cmake`) |
| `aliases` | table: string values | Further target names, given whenever the library's package is answered, by `find_package` or `FetchContent`: alias → exported target. A `find_package` answer defines only those with `::`; a link of one without `::` reaches its target unless the project has a target of that name ([interception.md](interception.md), "From the store", step 8) | `zlibstatic = "ZLIB::ZLIB"`, `"PThreads4W::PThreads4W" = "pthreads4w::pthreads4w"` |
| `find-variables` | table: string, boolean or integer values | Variables set before the library's package is looked up | cpp-lazy's config reads `CPP_LAZY_USE_INSTALLED_FMT` |
| `vendor` | table of tables | `FetchContent` requests the library builds itself, from a source pinned here: lower-case request name → `{ git, rev }` or `{ url, sha256 }` | box2d's samples fetch imgui, which has no CMake build to install |
| `deps` | array of strings | Packages its CMake build needs and does not look up by a name `mud` knows, by `mud` name: [backends.md](backends.md), "`deps`" | armadillo (`openblas`), qtdeclarative (`qtshadertools`) |
| `build`, `sources`, `commands` | string, table, table | How the library is built when it has no CMake build: [backends.md](backends.md). `build = "autotools"` or `"meson"` alone is a whole recipe, and `args` in the `commands` table adds to its configure command | sqlite3, stb, imgui (`sources`); libsodium (`autotools`); pixman (`meson`); OpenSSL (`commands`) |
| `submodules` | `true` or array of strings | The git submodules fetched with the source: these paths, or `true` for all, recursively ([store.md](store.md), "Submodules"). Needs a `git` source | gRPC (`third_party/grpc-proto`) |
| `trim` | boolean | `false` stops `mud` from switching off the library's shared build and its own tests, examples, benchmarks, docs and tools ([interception.md](interception.md), "Trimming"). Default: `true`. An option in `options` wins over trimming without it | none yet |

`cpp` is not an index key. It belongs to a manifest entry.

`linux`, `macos` and `windows` are tables of settings that apply on that system only: "Settings by system", below.

What each setting does during a build is specified in [interception.md](interception.md).

## source.toml

```toml
version = "1.6.59"
tag = "v1.6.59"
rev = "cd952f49f95bb27154ae77dbb103032d95f6e580"
```

| Key | Rule |
|---|---|
| `version` | Required: the version, as "Versions" says it is written. No two versions of a library are equal |
| `tag`, `rev`, or `url`, `sha256` | Where it comes from ("Source", above) |
| `withdrawn` | A string: why nobody should start using this version ("Withdrawn versions") |
| Any key of `library.toml` but `name`, `title` and `breaks-at` | What is different for this version ("How a version is put together") |

`version`, `tag`, `rev`, `url`, `sha256` and `withdrawn` are errors in `library.toml`: they are true of one version.

## How a version is put together

The entry of a version is `library.toml` with its `source.toml` laid over it, key by key:

- **A table is merged**, key by key and at every depth: `options`, `aliases`, `[sources]`, `[windows]` and the tables in them.
- **Anything else replaces** what `library.toml` has: a string, a number, a boolean, and a list, which takes the place of the whole list.
- **`{ unset = true }` removes** what `library.toml` has, a table or a single key: `targets = { unset = true }`, `options = { FOO = { unset = true } }`, `windows = { unset = true }`. Removing what is not there is an error. One place is different: among the `options` of a system's table, `FOO = { unset = true }` stays, with the meaning it has there: the option is not passed on that system ("Settings by system").
- **A source is one thing.** A `source.toml` that gives `url` drops the `git` of `library.toml`. The same holds for the `git` with `rev`, and the `url` with `sha256`, of one request in `vendor`, a system's table's too.

```toml
# library.toml                                  # source.toml of 1.9.0
options = { FOO_TLS = false, FOO_IDN = false }  options = { FOO_IDN = { unset = true }, FOO_OLD_TLS = false }
targets = ["foo::foo", "foo::extra"]            targets = ["foo::foo"]

# The entry of 1.9.0: options = { FOO_TLS = false, FOO_OLD_TLS = false }, targets = ["foo::foo"]
```

The result is an entry like any other, and every rule of this document is checked on it, for each version and each system: an error names the file and the line that the value is from. Reading an entry in one piece, as `mud.lock` records it, is reading `library.toml` and `source.toml` in one ([lockfile.md](lockfile.md), "Index entries").

**The notes of a version** are the library's `notes.md` and then the version's. **Its example** is the version's `example/` when it has one, else the library's.

### Rules

- An unknown key (a system other than `linux`, `macos` and `windows` among them; not in a fetched index: "How the format grows"), a wrong type, a `rev` that is not 40 hexadecimal characters, or an option that `mud` reserves ([interception.md](interception.md), "Configure command for a dependency") is an error.
- Character rules:
  - `options` and `find-variables` keys match `^[A-Za-z_][A-Za-z0-9_.-]*$`.
  - `find`, `module-only` and `components` entries match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*$`. Each `module-only` entry must match `name` or an entry in `find`, ignoring case.
  - `targets` entries, and both the alias keys and target values in `aliases`, match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*(::[A-Za-z0-9_][A-Za-z0-9_.+-]*)*$` (and reject `$<`).
  - `vendor` request names are lower-case package names matching `^[a-z0-9][a-z0-9_.+-]*$`.
- `systems` is a non-empty array of `linux`, `macos` and `windows`, each once. A `[linux]`, `[macos]` or `[windows]` table for a system it leaves out is an error: the entry is never built there.
- A `library.toml` without a version is an error.
- No two libraries may claim the same CMake package name, in any of their versions. A library's own name and its `find` names are compared without regard to case.
- No two libraries may claim the same normalised URL (below), over `git`, `url` and `repositories`, unless their tags or branches tell them apart ("Shared repositories", below).

## Versions

### How a version is written, and which of two is newer

A version is one to four numbers with dots between them, then optionally one lower-case letter, then optionally `-` and a pre-release: `1.6.59`, `20190702`, `1.1.1w`, `12.0.0-rc1`.

It is upstream's version without what surrounds it: `37.0` for the tag `v37.0`, `8.24.0` for `curl-8_24_0`. A library that numbers its releases by date has the date, as it writes it (`20190702`, `2026.12.8`), and so has one that makes no releases, with the date of the commit.

Two versions are compared by these steps, and the first difference decides:

1. The numbers, one by one, as numbers: `1.10` is newer than `1.9`, and `20260817.0` than `20250814.1`. A missing number counts as 0, so `1.3` and `1.3.0` are equal.
2. The letter: none, then `a` to `z`. `1.1.1w` is newer than `1.1.1`.
3. The pre-release: any is older than none. Two are compared by their runs of digits (as numbers) and of letters (as text), in which digits come before letters: `rc2`, `rc10`.

A library that changes the way it numbers, from `20190702` to `1.0`, would have the old version stay the newest. Its old versions are then withdrawn, with a reason that says that nothing is wrong with them ("nothing is wrong with it: the library counts from 1.0 since, which mud cannot compare with this number"): a project that has one keeps it, and nobody new gets it.

### Which versions fit together

Some releases of a library break code that was written for the one before. Two versions **fit together** when no such release lies between them, which their numbers say:

1. **Without a word from the library**, the first number that is not 0 breaks code when it changes, as Cargo reads a version: 11.2.0 and 12.0.0 do not fit together, nor do 0.71.0 and 0.72.0, or 0.0.4 and 0.0.5; 12.0.0 and 12.2.1 do. A version whose first number is 1990 or higher is a date (`2026.12.8`, `20190702`), which says nothing of the kind: two dates always fit together, and a date never fits together with another number.
2. **`breaks-at` in `library.toml`** says it for a library that this is wrong for: which of the numbers breaks code, 1 to 4, when it or one before it changes; 0 when none does.

   | Library | Its versions | Line |
   |---|---|---|
   | One whose second number breaks too | `5.4.9`, `5.5.0` | `breaks-at = 2` |
   | One numbered by date, each date a release to move to by hand | `20250814.1`, `20260817.0` | `breaks-at = 1` |
   | One whose every release breaks | `26.12.11` | `breaks-at = 3`, as many as it has numbers |
   | One that counts its releases and breaks nothing | `49`, `50` | `breaks-at = 0` |

Only the numbers count, not the letter and not the pre-release. A number that one of the two versions leaves out is open: `"12"` in `mud.toml` fits together with every 12, and `"0"` with every 0.

It is what the numbers promise, not what was tried: a release may break code all the same. `breaks-at` is a number from 0 to 4 and is the same for every version, so it is an error in `source.toml`. It says how versions are chosen and changes nothing about a build, so no lockfile records it, and the index in use decides. The index's repository refuses one that names a number none of the library's versions has, and one that says what holds without it.

### Which version a build uses

**A build has one version of a library**, since two cannot be linked into one program. Each part of the build that names the library in a manifest says the lowest version it needs, and **the highest of those is what is used**:

1. The lowest versions are those that the project's `mud.toml` gives, and the `[dependencies]` of each library in the graph that is a `mud` project ([manifest.md](manifest.md)).
2. The version used is the highest of them. When the index does not have exactly that one, it is the next one it has that fits together with it. When there is none before a breaking release, that is an error (exit 2) that names the next one: `"1.4"` never means 2.0.
3. When nobody names a version (`"*"`, or a package that only the discovery loop finds), it is the newest.
4. A version that `mud.lock` pins is kept while it is not lower than what is asked for ([lockfile.md](lockfile.md)).

So `fmt = "11.2.0"` in `mud.toml` builds fmt 11.2.0, also when the index has 12.2.1, until something in the build needs a higher one. What a build uses does not depend on what the index gained since, nor on the order in which libraries are found.

- **All of them must fit together.** When two do not, no version is right for both, and that is an error (exit 2) which names who asks for what: ``mud.toml asks for `num` 1.0 and `greet` for 2.0, and code written for one may not work with the other``. Two members of a workspace are two such parts. Nothing is pinned then. (One that is higher than any the index has is that error instead, below, after the index was fetched again.) The help says how to build both with the higher one all the same, when the index has it: `mud update <name>@<version>` when the project itself depends on the library, else an `[overrides]` entry.
- **A pin settles it as well.** When `mud.lock` pins a version that is not lower than any that is asked for, the build uses it, whether or not it fits together with each of them: somebody chose it by name, or a `mud` that did not know of breaking releases (0.1.0) did, and a locked build goes on as it was. For a library of the graph that asks for one it does not fit together with, a warning says so: ``warning: `greet` asks for `num` 1.0, and 2.0, which mud.lock pins, may not work with it``. What `mud.toml` itself asks for gets none.
- An `[overrides]` entry with a version, or with a source, settles the package: what others ask for does not count, and a pin at another version is replaced when the index has the one it names. (A version that the index does not have, or has withdrawn, is a lowest version there as anywhere.)
- A version that a library's CMake asks for, `find_package(fmt 12)`, does not take part: such numbers are often years old, and would pull a build down to a version nobody uses it with. It counts only when it is needed: when the lookup is `REQUIRED`, the package refuses the version in use, and what is asked for is higher, it joins the lowest versions.
- When a lowest version is found after another version of the library was chosen, the build is resolved again with it, with the status line `Raising <name> <old> to <new>, which <library> asks for` (`Choosing <name> <new>, ...` when the new one is not higher, as when nothing had asked before). What was built stays in the store. Lowest versions are only ever added, so this ends.
- A lowest version above every version of the index is an error (exit 2) that names both.

**What the commands take.** `mud add <name>` takes the newest version and writes it into `mud.toml`; in a project that has the library already, pinned for another library or asked for by another member of the workspace, it takes the newest that fits together with that. `mud update` moves a library to the newest version that fits together with the one that is pinned, or with what `mud.toml` asks for when that is higher or nothing is pinned. Neither goes past a breaking release by itself: when a newer version lies beyond one, a line says so with the command that takes it (`mud update <name>@<version>`). `mud add <name>@<version>` and `mud update <name>@<version>` take that one, which the index must have ([cli.md](cli.md)).

**The newest** version is the highest one that is neither withdrawn nor a pre-release. A pre-release is used only when a lowest version names exactly it: a library with nothing else left is an error (exit 2) until one does.

### Withdrawn versions

```toml
version = "5.1.0"
tag = "v5.1.0"
rev = "..."
withdrawn = "its CMake package names OpenSSL as -lssl, which finds no library on Linux"
```

A version that turned out to be broken or unsafe stays in the index and says why. It is never deleted, since a lockfile may pin it.

- It is not chosen for a new use: it is not the newest, and a lowest version that means it takes the next version that is not withdrawn, with a warning that gives the reason. `mud add <name>@<version>` of it is an error (exit 2) with the reason.
- **A `mud.lock` that pins it still builds**, with one warning in that build that gives the reason and ends in the command that moves on: ``warning: `<name>` <version> is withdrawn: <reason> (`mud update <name>` takes another version)``. When every version that is left lies beyond a breaking release, the command names the newest: `mud update <name>@<version>`.
- A library whose every version is withdrawn stays in the name map; using it is an error with the reason.

## Patches and files

For a library that does not build as it was released. Both belong to one version, since they are written against one source.

- **`patches/`** holds files that end in `.patch`, each what `git diff` or `git format-patch` writes. They are applied in the order of their names (compared byte by byte), at the top of the source, by `git apply` with its usual `-p1`. One that does not apply whole, that would write outside the source or through a symbolic link, or that makes a symbolic link or changes where one leads, is an error that names it, and nothing is built. Its lines end as those of the file in the source folder do: for a file with `\r\n` there, also one that only the source's `.gitattributes` gives them (`eol=crlf`), the patch's lines of that file end in `\r\n`. A patch may apply at other lines than it names (`git apply` says nothing of it), never to lines that differ. A folder or a file with another ending in `patches/` is an error.
- **`files/`** is a tree of plain files, placed over the source after the patches: `files/CMakeLists.txt` becomes the `CMakeLists.txt` at its top. A file takes the place of one that is there. A symbolic link in `files/`, or a path that leads through one in the source, is an error. No file is executable: a recipe runs a script with its interpreter.

They are applied when the source is fetched, before it is made read-only, so everything after that, the library's own `mud-package.toml` included, sees the changed source. The bytes are those of the index's commit.

**They are part of what the source is.** Their names and SHA-256 are in the source identity ([store.md](store.md), "Sources"), and so in the build key: a changed patch is another source folder and another build, and the source without patches stays what it was.

**They belong to the version they are in.** A manifest entry with a source of its own, a `FetchContent` declaration, and a version of the lockfile that the index does not have are built from their source as it is.

**`mud.lock`** records the name and the SHA-256 of each, never the text ([lockfile.md](lockfile.md), "Index entries").

## What an index may make `mud` do

An index comes from a repository, which a stranger may write to or which a user was told to name in `MUD_INDEX`. Using an index is trusting it with what gets built: an entry chooses the source, and a `commands` recipe or the source's own build runs programs as the user. These rules do not make a hostile index safe to build from. They keep what is not a build from doing more than it says: reading an index, `mud info`, `mud search` and `mud index update` run nothing from it, and fetching a source writes that source and nothing else.

**It may** name sources to fetch, change them with patches and files, set how they are built, and give the commands of a recipe, which run when the library is built ([backends.md](backends.md), "`commands`").

**It may not** do any of these. Each is an error, and nothing is built:

| What | Rule |
|---|---|
| Write outside the source it changes | A patch or a file whose path leaves the source, or leads through a symbolic link, is refused, and so is a patch that makes a link ("Patches and files"). The work is done in the source's staging folder, which is removed when anything fails ([store.md](store.md), "Sources") |
| Bring in what is elsewhere on the machine | A symbolic link (on Windows also a junction) is refused wherever `mud` reads an index: `libraries/`, a library's or a version's folder, `versions/`, `patches/`, `files/`, `measured/`, a file in them, and the folder that `MUD_INDEX` names |
| Name a source on the machine | In an index fetched from a host, each `git` and `url`, those of `vendor` included, names a host: a `<scheme>://` URL other than `file://`, or `user@host:path`. An index that is itself on the machine (`MUD_REGISTRY`, or a `MUD_INDEX` that is a path or a `file://` URL) may name local sources |
| Run a program by a URL | `git` gets the protocols `file`, `git`, `http`, `https` and `ssh` only ([store.md](store.md), "Running git"), and a URL is never read as an option |
| Choose a path in the home folder by a name | A folder's name in the index is part of no path but those of the copy of the index, and of no command. A package's `name` and a `version` are, and hold no `/`, no leading `.` or `-` and no character that a shell reads |
| Fill the memory | The files `mud` reads of an index hold 64 MB together at most |
| Write to the terminal | Control characters in its texts are written out ([cli.md](cli.md), "What reaches the terminal") |

## Examples

### A library with a CMake build and two versions

`libraries/fmt/library.toml`:

```toml
name = "fmt"
title = "{fmt}"
description = "Text formatting for C++, the basis of std::format"
licence = "MIT"
categories = ["Text and formats"]
git = "https://github.com/fmtlib/fmt"
repositories = ["https://github.com/cppformat/cppformat"]
```

`libraries/fmt/versions/12.2.1/source.toml` and `libraries/fmt/versions/11.2.0/source.toml`:

```toml
version = "12.2.1"
tag = "12.2.1"
rev = "208219daff58f2a7438f6931cc2ddc358acf33ef"
```

```toml
version = "11.2.0"
tag = "11.2.0"
rev = "40626af88bd7df9a5fb80be7b25ac85b122d6c21"
```

`libraries/fmt/example/main.cpp` serves both.

### A library of source files, with a file placed over them

A decoder in one C file whose header expects a `config.h` that its own build writes. `libraries/tinydec/library.toml`:

```toml
name = "tinydec"
description = "Decoder for the TD1 image format in one C file"
licence = "MIT"
categories = ["Images"]
git = "https://example.com/tinydec.git"
build = "sources"

[sources]
files = ["tinydec.c"]
headers = ["tinydec.h", "config.h"]
```

`libraries/tinydec/versions/2.1/source.toml`:

```toml
version = "2.1"
tag = "v2.1"
rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90"
```

`libraries/tinydec/versions/2.1/files/config.h`:

```c
#define TINYDEC_THREADS 1
```

### A library with a patch in one version and a withdrawn version

`libraries/greet/library.toml`:

```toml
name = "greet"
description = "Greetings in many languages"
licence = "BSD-2-Clause"
categories = ["Utilities"]
git = "https://example.com/greet.git"
options = { GREET_ICU = false }
```

`libraries/greet/versions/1.4.0/source.toml`, with `libraries/greet/versions/1.4.0/patches/0001-include-cstdint.patch` beside it:

```toml
version = "1.4.0"
tag = "v1.4.0"
rev = "8c5e1d2b3a49687f0e1d2c3b4a5968778695a4b3"
```

```diff
GCC 15 no longer includes <cstdint> through <string>.
Upstream: https://example.com/greet/pull/71

--- a/src/greet.hpp
+++ b/src/greet.hpp
@@ -1,3 +1,4 @@
 #pragma once
+#include <cstdint>
 #include <string>
 
```

`libraries/greet/versions/1.3.0/source.toml`, a version that must not be used, and which had another option:

```toml
version = "1.3.0"
tag = "v1.3.0"
rev = "1b2c3d4e5f60718293a4b5c6d7e8f90112233445"
options = { GREET_ICU = { unset = true }, GREET_USE_ICU = false }
withdrawn = "it writes past the end of its buffer: https://example.com/greet/issues/68"
```

`mud add greet` takes 1.4.0. A project whose `mud.lock` pins 1.3.0 still builds, and is told why it should not.

## Settings by system

An index entry, and a manifest dependency entry ([manifest.md](manifest.md)), may have the tables `[linux]`, `[macos]` and `[windows]`. A manifest entry may also have `[unix]`, for every system but Windows, laid over the entry before the system's own; an index entry may not yet, since mud 0.1.1 refuses it. Each holds settings with the keys, types and rules they have at the top level; they are read by the same code.

```toml
[options]
BUILD_DOC = false
CMAKE_CXX_FLAGS = "-Wno-error=unused-result"   # for GCC, where trantor builds with -Werror

[windows]
options = { CMAKE_CXX_FLAGS = { unset = true } }   # given to cl, it replaces CMake's default flags
```

- **Laid over the top level.** On the system it names, the table is laid over the entry's top-level settings by the rules a manifest entry is laid over an index entry with (below): `options`, `aliases`, `find-variables` and `vendor` are merged key by key and the table wins; any other setting the table sets replaces the top level's whole (`targets`, `subdir`, `module-only`, `components`, `submodules`, `trim`, `build`, `sources`, `commands`, and `cpp` in a manifest entry). An empty array or string sets nothing. On another system the table does nothing.
- **Unsetting an option.** TOML has no null, so an option is removed with the inline table `{ unset = true }` as its value: `CMAKE_CXX_FLAGS = { unset = true }`. It removes the option from every layer under it: in a system table, the entry's top level and, for a manifest entry, the index entry's; in a manifest entry's top level, the index entry's. An option set again by a layer above is set. It is allowed in `options` only, not in `find-variables`, and not at the top level of an entry, where nothing lies under it (an error). In a `source.toml` it removes what `library.toml` has, wherever it stands but here ("How a version is put together"). It does not remove an option `mud` passes to every dependency by default ([interception.md](interception.md)); set that option's value instead. Any other table as an option's value (`{ unset = false }`, `{}`) is an error.
- **Refused in a system table** (an error whose help says why):
  - `name`, `version`, `git`, `tag`, `rev`, `branch`, `url`, `sha256`, `repositories`, `path`, `withdrawn`: the source and the version are the same on every system, so `mud.lock` is too. Patches and files are, for the same reason: code for one system goes between `#if`s.
  - `find`: what a CMake package name means is the same on every system. The name map and the rule that no two entries claim one name ("Name map") hold for the index as a whole, not per system.
  - `linux`, `macos`, `windows`: system tables do not nest.
  - In a `sources` recipe inside a system table, its own `linux`, `macos` and `windows` parts: the recipe already applies on that system only; its `files`, `defines` and `links` go in the recipe itself.
  - `cpp` stays a manifest key: refused in an index entry's system table as at its top level.
- **A recipe on one system.** `build` with its `sources` or `commands` table may be given in a system table, so a library whose CMake build works on two systems can be built from a recipe on the third (enet on Windows). The reverse works too: a `build` that a table sets drops the top level's recipe for another way of building, so `build = "cmake"` in `[windows]` builds with CMake there a library that the top level builds with `commands` (hwloc, whose CMake build is for Windows only, in `contrib/windows-cmake`, which `subdir` names). A table that sets the same `build` as the top level and no recipe keeps the top level's.
- **`[sources.windows]` and `[windows]`.** A `sources` recipe's own part for a system ([backends.md](backends.md)) is added to the recipe's lists on that system; a `sources` table inside `[windows]` replaces the recipe whole, as a manifest entry's does. Both are applied when the entry is read: the settings a build sees, and its build key, hold the recipe as it is on that system, with no part for another.
- **Checked on every system.** When an entry is read, its settings on each of the three systems are checked as a whole (the `build` rules of [backends.md](backends.md), `module-only`, `submodules` with a `git` source), whichever system `mud` runs on, so an entry that is wrong on Windows is an error on Linux too. The message names the system (``on windows: `build = "sources"` needs a `sources` table``). Only the settings of the system `mud` runs on are kept. A manifest entry laid over an index entry is checked once more after combining, for that system only.
- **The build key** holds the settings that apply on the system the build runs on, and nothing of another's ([store.md](store.md), "Build key"): changing `[windows]` builds nothing new on Linux.
- **No compiler tables.** There are no `[msvc]`, `[gcc]` or `[clang]` tables. The one compiler-specific setting the index has met (trantor's GCC flag, which Clang accepts) differs between systems because `mud` uses one compiler family per system: MSVC on Windows, GCC or Clang elsewhere. A table per compiler waits for an entry that needs one setting for GCC and another for Clang on the same system.

## Systems

An entry with `systems` is built on those systems only. It is not a setting: it says where a release exists, so it is not a key of a manifest entry, of a system table or of a library's own file, and a lockfile's recorded entry must give the index's ([lockfile.md](lockfile.md), "Index entries").

```toml
name = "pthreads4w"
systems = ["windows"]
find = ["PThreads4W"]
build = "sources"
```

On a system it leaves out:

- **Its names still mean it.** The name map holds its names and URLs as on any system, so what asks for it is told why it is missing rather than that the index lacks it.
- **A manifest entry that names it is left out**, with the status line ``Skipping `pthreads4w`, which the index builds on windows only``. It is pinned in `mud.lock` as on any system, so the lockfile is the same on every machine, but it is not built, linked or offered to any lookup. So it is too when the manifest is that of a library that is a `mud` project, which is then built without it, with ``Skipping `pthreads4w` (for greet), which the index builds on windows only``. A project that needs the library on one system need not say `systems` in its entry ([manifest.md](manifest.md), "Dependencies of some systems"); its own CMake looks it up only there (`if(WIN32)`).
- **An optional lookup is not found**, as for any package that is not a dependency of the build: the library or project goes on without it.
- **A required lookup is an error** (exit 1) that says where it is built: ``error: `<library>` requires `PThreads4W`, and the index builds `pthreads4w` on windows only``, whose help says to switch off what needs it on this system. The same holds for a `deps` entry of a recipe ([backends.md](backends.md)).

The check names the system `mud` runs on; nothing else about the entry changes there.

## How a manifest entry and an index entry combine

For a package name `N`, with the root manifest's entry `M` (if it names `N`) and the index's entry `I` (if it has `N`):

| | |
|---|---|
| **Source** | `M`'s own `git` or `url` when it gives one. Otherwise `I`'s. With neither it is an error (exit 2): `N` is not in the index, and the help shows the `git` form |
| **Version** | `I`'s, when the source is `I`'s. Otherwise none. Which of the library's versions `I` is, is settled first ("Versions"); for an `M` with a source of its own it is the newest |
| **Settings** | `I`'s, with `M`'s laid over them: a table (`options`, `aliases`, `find-variables`, `vendor`) is merged key by key and `M` wins, and an option `M` sets to `{ unset = true }` is removed; any other setting that `M` sets replaces `I`'s, `sources`, `commands` and `components` included. An empty array or string in `M` sets nothing. Each of `I` and `M` is first taken as it is on the system `mud` runs on: its table for that system laid over its top level ("Settings by system"). Once the source is fetched, both are laid over the library's own file in the same way ("The library's own file", below) |

So:

- `zlib = "1.3.2"` takes everything from the index.
- `curl = { options = { CURL_ENABLE_SSL = true } }` takes the index's source and changes one option, keeping the others.
- `zlib = { git = "https://github.com/me/zlib", branch = "fix" }` builds the user's fork with the index's settings and still answers `find_package(ZLIB)`.
- A package that only the discovery loop reaches, and the manifest does not name, is the index's entry unchanged.

## The library's own file

A library's author can keep its settings in the library's own repository, so that `mud add theirlib --git <url>` works with nothing written by the user and without an index entry. The file is **`mud-package.toml`**, at the root of the library's source: the folder `subdir` names, when the index entry or the manifest entry sets one (a library in a folder of a larger repository keeps its file in that folder). For a `url` source, the root is the one an archive unpacks to ([store.md](store.md), "Sources").

It is not `mud.toml`: that name means "this folder is a `mud` project" and has the manifest's format; a library's own file describes how other projects build and use it. The `mud-` prefix keeps it apart from other tools' files.

```toml
name = "theirlib"                   # optional, informative
version = "2.1.0"                   # optional, informative
find = ["TheirLib"]
options = { THEIRLIB_TESTS = false }
targets = ["TheirLib::theirlib"]
# or a whole recipe for a library with no CMake build
# build = "sources"
# [sources]
# files = ["src/*.c"]
# include = ["include"]
```

### What it may hold

The settings of an index entry ("Settings", above), read by the same code with the same rules and errors, less these keys, each an error that names it:

| Key | Why it cannot be set there |
|---|---|
| `git`, `url`, `rev`, `tag`, `sha256` | The file is part of the source it would name |
| `repositories` | URLs are mapped to packages before any source is fetched |
| `subdir` | The file is read from the folder `subdir` names |
| `submodules` | Submodules are fetched with the source, before the file is read |

The `[linux]`, `[macos]` and `[windows]` tables work as in an index entry ("Settings by system"): the file's settings are taken as they are on the system `mud` runs on, then combined. The keys above are refused in them too, and the rules below hold in each.

The index is reviewed with `mud` and the manifest is the user's own; a library's own file is neither, so two settings are narrower there, each an error that names it:

- **`find-variables`** may not change how packages are searched for or what a lookup finds: no name that starts with `CMAKE_` or `PKG_CONFIG`, or that has one of the parts `DIR`, `DIRS`, `ROOT`, `FOUND`, `LIBRARY`, `LIBRARIES`, `INCLUDE`, `EXECUTABLE`, `PATH`, `PATHS`, `PROGRAM`, `MODULE` between underscores, ignoring case (`ZLIB_ROOT`, `fmt_DIR`, `ZLIB_LIBRARY_RELEASE`, `PNG_FOUND`). A switch the library's own config file reads (`THEIRLIB_USE_INSTALLED_FMT = true`) is fine. The names `mud` reserves everywhere stay reserved.
- **`vendor`** sources must name a host: a `<scheme>://` URL other than `file://`, or git's `user@host:path`. A local path, a `file:` URL and a `<transport>::` address are refused.

The index or the user's `mud.toml` can still set either for the package.

- `name` and `version` are optional. When given they must be a valid package name and version; neither is compared with anything, since the project that uses the library names the package.
- `cpp` is not a key, as in an index entry.
- A `module-only` entry is checked against `name` when the file gives one, and always, once combined, against the name the project gives the package.

### When it is read

1. The package's source is pinned and fetched as without the file: with the `subdir` and `submodules` of the index entry and the manifest entry.
2. The file is read from it. A file that does not parse or breaks a rule above is an error (exit 1: it is found by fetching) that names the package and `mud-package.toml` with its line.
3. Its settings are the lowest layer. Lowest to highest: **the library's own file, the index entry of that name, the project's `[dependencies]` or `[dev-dependencies]` entry, or its `[overrides]` entry** (one name is never in two of the tables). Each layer is laid over the one below with the rules of "How a manifest entry and an index entry combine": tables key by key, anything else replaced when set. So when the index and the file both exist, the index wins key by key, which lets the index correct a wrong file; and a recipe (`sources`, `commands`) in a higher layer replaces the file's whole.
4. The combined settings are checked again as a manifest entry's are (the rules of [backends.md](backends.md), `module-only`); the error names the file.

Because the file cannot change what is fetched or where the file is, one fetch is enough.

### Pinning and build keys

The file is part of the source, which is pinned by commit or archive hash: `mud.lock` needs nothing new, and another version of the file is another pin. Its settings are part of the package's settings from step 3 on, so they are in the build key ([store.md](store.md), "Build key") exactly as if `mud.toml` had set them: the same settings give the same key wherever they were written.

### What its settings reach

Everything that follows the fetch: the configure options, the recipe, `vendor`, target discovery (`find`, `module-only`, `components`), the targets linked, and the names, aliases and variables the hook is given for the package once it is built, which is how the project that depends on it sees it. It does not reach the name map ("Name map", below), which is made before anything is fetched: a `find` name in the file serves the library's build and the project that uses it, while another library of the graph that looks the library up by that name finds it only through the index or a `find` in `mud.toml`.

### Trust

A `commands` recipe in the file runs commands on the user's machine during `mud build`. Building any library already runs that library's own build scripts, so this exposes nothing new; the rules are those of an index `commands` recipe ([backends.md](backends.md), "`commands`"): only the listed `tools` or the library's own scripts, no shell, the clean build environment. When the recipe that is built is the file's (neither the index nor `mud.toml` gives one), the status line before `Building` says so: ``Using the `commands` recipe of `<name>`'s own mud-package.toml``.

The user can refuse such recipes: with `MUD_NO_PACKAGE_COMMANDS` set to anything but an empty string, a package whose `commands` recipe would come from its own file is an error before any command runs (exit 1): ``error: `<name>` would be built with the `commands` recipe of its own mud-package.toml, which MUD_NO_PACKAGE_COMMANDS refuses``, whose help says to give the package a recipe in `mud.toml`, which then replaces the file's. The same holds for a recipe that the `mud.toml` of a library, itself a `mud` project, gives for one of its dependencies ([manifest.md](manifest.md), "A mud project as a dependency"): the error and the status line name it as `` `<library>`'s mud.toml ``. A recipe from the index or from the project's own `mud.toml` is not affected.

Its options may be any that `mud.toml`'s may. They reach the build of that library, whose own `CMakeLists.txt` could do the same, and no other package's. The bounds on options recorded in `mud.lock` ([lockfile.md](lockfile.md), "Index entries") therefore do not apply to it, nor to the index itself, whose entries are reviewed before they are published.

The file is read from the pinned source only: the source folder holds exactly the commit (or archive) that `mud.lock` pins, never a branch tip, so a branch that moves changes nothing until `mud update` pins it again.

### Checking a file

There is no command for it yet. An author checks the file from a scratch project: `mud add theirlib --git <the repository's URL> --branch <branch>`, then `mud build`. The errors that say how to choose targets or a recipe name the file as the place an author puts them.

## Name map

Two tables, built once per run from the index and the root manifest (both dependency tables).

**CMake package name → package.** For every package of the index, and then for every dependency of the root manifest: its own name and each name in its effective `find` list, lower-cased, map to it. Lookups ignore case: `find_package(fmt)`, `find_package(Fmt)` and `find_package(FMT)` all map to `fmt`.

**URL → package.** For every package of the index: the normalised `git` or `url`, and each of `repositories`. For every dependency of the root manifest that gives its own source: that URL, normalised. A URL that index packages share means each of them ("Shared repositories").

Where the manifest and the index disagree, **the manifest's dependency gets the name or the URL**. A user who writes `myz = { git = "...", find = ["ZLIB"] }` has said what `ZLIB` means in this project.

Errors (exit 2), found before anything is fetched:

- two dependencies of the root manifest claim the same CMake package name;
- a dependency of the root manifest gives a URL that belongs to an index package of a **different name** (to none of the packages that share it). The help names that package, or those packages. One library must not be in the graph under two names.

A lookup that maps to nothing is handled by the discovery loop ([interception.md](interception.md)).

### Shared repositories

One repository can hold two libraries released under different tags: msgpack-c's C library is tagged `c-7.0.2`, its C++ library `cpp-9.0.0`. A tag's or branch's **prefix** is its text before the first digit (`c-`, `cpp-`; all of it when it has no digit). A ref of 7 to 40 hexadecimal digits is a commit and has no prefix.

- Index entries may claim the same normalised URL only when each is pinned by `tag` or `branch` and their prefixes all differ. An entry pinned by `rev` alone, or two prefixes that are equal (`v1.0` and `v2.0`), tell nothing apart, and the index is an error.
- A `FetchContent` request with such a URL means the entry whose prefix is that of its `GIT_TAG`. When the `GIT_TAG` has no prefix (a commit, or none declared), it means the entry that its name means in the name map, if that is one of them. Otherwise it means none: the request is an error that names the packages and their prefixes.
- A prefix is compared only between packages that share a URL. A URL that one package claims is answered by that package whatever the tag.

The rule is implemented twice, in C++ (`ref_prefix`, `NameMap::package_for_url`) and in the hook.

### What versions install

A project often asks for a library by a name its index entry does not give: a pkg-config module (`ncursesw`, `libavcodec`) or a header (`openssl/ssl.h`). A library's `.pc` files and headers are known only once it is built, so they are measured, not written: `measured/installs.txt` has one line per version that the index's builds built, ``<name> <version>[ pc=<module>,...][ include=<name>,...]``: the `.pc` files of its pkg-config folders (`lib/pkgconfig`, `lib64/pkgconfig`, `share/pkgconfig` and its `pkgconfig_dirs`), without `.pc`, and the names directly under its `include` folder, as any system found them. A line starting with `#` is a comment.

- It is read like the index: from `MUD_REGISTRY`'s folder, else the fetched copy, else the built-in copy; none there is an empty table. It is not part of the index (not in its digest, never an entry), and only names packages in what `mud` says ([wrapped.md](wrapped.md), "Lookups answered not found"): a module by the rows that hold it, a header by the rows that hold its first folder or its file name (`gmock` for `gmock/gmock.h`), case ignored, when the rows of exactly one library do. A header whose first folder has the name of a package, or one of its `find` names, means that package first, whatever the table says: more than one library may put files into `boost/` or `openssl/`, and `boost/asio.hpp` is not `asio`'s.
- It may be behind the index: a library whose row is missing works, and only the hints that name it are missing. A row of a library that the index does not have is passed over.
- The index's builds write it on `main`, from what they measured, together with `measured/results.json`. A folder of `include` that holds nothing but the entry's own header is not recorded: it has the name of the library the header is for (`criterion/trompeloeil.hpp`), and a lookup of `criterion/criterion.h` does not want trompeloeil.

### What versions need

An entry does not list the libraries that its library needs, but for those the build cannot find out (`deps`). The index's builds measure them: in `measured/results.json`, `libraries.<name>.<version>.<system>` has `deps`, the packages it was built against there, and `tools`, the programs of its build. `mud` takes both, of every system whose `result` is `pass`, together. A key that is missing is an empty list; a version without a row, and whatever is not of this form, is not known.

- Only `mud update` asks, to tell a pin that is still needed from one that is not ([lockfile.md](lockfile.md), "What a pin is needed by"). A build never does: it finds out by itself what a library needs.
- It is read where `installs.txt` is, is as much behind the index, and is not part of the index either.

### URL normalisation

A URL is compared by this key, computed in order:

1. Lower-case everything. An absolute path, which a `FetchContent` declaration may give, is its `file:` URL.
2. A `file:` URL: remove `file://`, a trailing `/` and a trailing `.git`; the key is `file:` followed by the whole path. Stop.
3. Remove the scheme (`https://`, `git://`, `ssh://`, `git+https://`).
4. Remove user information: everything up to an `@` that comes before the first `/`.
5. Remove a port: `:` followed by digits, before the first `/`.
6. Turn `host:path` into `host/path`: a `:` before the first `/` becomes `/`.
7. An archive on a host that is not a code forge: the key is the whole path. Stop. The code forges are `github.com`, `gitlab.com`, `bitbucket.org`, `codeberg.org` and every host whose name starts with `gitlab.`; an archive is a last part ending in `.tar`, `.tar.gz`, `.tgz`, `.tar.bz2`, `.tar.xz`, `.tar.zst` or `.zip`. A file site keeps many projects' archives under one folder (`gnupg.org/ftp/gcrypt/` holds libgcrypt's and libgpg-error's), so its folders do not name a project.
8. Keep the first three parts separated by `/`: host, owner, repository. Drop the rest.
9. Remove a trailing `.git`.

| URL | Key |
|---|---|
| `https://github.com/fmtlib/fmt` | `github.com/fmtlib/fmt` |
| `https://github.com/fmtlib/fmt.git` | `github.com/fmtlib/fmt` |
| `HTTPS://GitHub.com/FmtLib/FMT` | `github.com/fmtlib/fmt` |
| `git@github.com:fmtlib/fmt.git` | `github.com/fmtlib/fmt` |
| `ssh://git@github.com/fmtlib/fmt` | `github.com/fmtlib/fmt` |
| `https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz` | `github.com/fmtlib/fmt` |
| `https://github.com/fmtlib/fmt/releases/download/12.2.1/fmt-12.2.1.zip` | `github.com/fmtlib/fmt` |
| `https://git.example.com:8443/team/lib.git` | `git.example.com/team/lib` |
| `https://gitlab.xiph.org/xiph/ogg.git` | `gitlab.xiph.org/xiph/ogg` |
| `https://zlib.net/zlib-1.3.2.tar.gz` | `zlib.net/zlib-1.3.2.tar.gz` |
| `https://gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2` | `gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2` |
| `https://gitlab.freedesktop.org/xorg/lib/libx11/-/archive/1.8/libx11-1.8.tar.gz` | `gitlab.freedesktop.org/xorg/lib` |
| `file:///tmp/Libs/Alpha.git/` | `file:/tmp/libs/alpha` |
| `/tmp/Libs/Alpha.tar.gz` | `file:/tmp/libs/alpha.tar.gz` |
| `C:/Libs/Alpha` | `file:/c:/libs/alpha` |

The rule is implemented twice, in C++ (`normalize_url`) and in the hook, and both are tested against this table.

In the spike this one rule mapped 30 of 31 `FetchContent` declarations across git URLs, archive URLs and release downloads; the miss was a different host, which `repositories` now covers.

**Known limits.** Two repositories that share host and their first two path parts get the same key: on a host with nested groups, `host/group/sub/a` and `host/group/sub/b` both become `host/group/sub`. And an archive on a host that is not a code forge keeps its whole path in the key, so it matches only the exact URL listed: another version of the same archive is not recognised.

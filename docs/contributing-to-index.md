# Index entries

The library index is a folder of small files, one for each library that `mud add` knows by name. This page shows how to write and test an entry, then lists every key.

An entry says where the library's source is, which commit to use, what CMake calls it, and the few settings it needs to build. The files are in [`registry/`](../registry/). `mud` fetches them from there, so a new entry works for everyone once it is merged.

## Write an entry

You need a clone of the repository and a [built `mud`](getting-started.md#install).

**1. Create the file.** Its name is what people type: `registry/libpng.toml` for `mud add libpng`.

```toml
name = "libpng"
version = "1.6.59"

git = "https://github.com/pnggroup/libpng"
tag = "v1.6.59"
rev = "cd952f49f95bb27154ae77dbb103032d95f6e580"

find = ["PNG"]
options = { PNG_SHARED = false }
```

`git ls-remote https://github.com/pnggroup/libpng refs/tags/v1.6.59` prints the commit for `rev`. For an archive, give `url` and `sha256` in place of `git`, `tag` and `rev`.

**2. Add a program that uses the library.** It is what proves that the library builds, links and runs. Add a table to `tests/corpus/consumers.toml`:

```toml
[consumers.cjson]
target = "cjson"
includes = ["<cjson/cJSON.h>"]
use = 'return cJSON_Version()[0] != 0 ? 0 : 1;'
```

or a file `tests/corpus/consumers/<name>.cpp` (or `.c`) that returns 0.

**3. Build and run it.**

```sh
export MUD_REGISTRY="$PWD/registry"
python3 tests/corpus/run.py --mud build/mud --only libpng --out corpus-out
```

`MUD_REGISTRY` makes `mud` use your folder as the whole index, so you do not have to rebuild `mud`. The last line of the output is `1 of 1 work`. To use the entry in a project of your own, set the variable there and run `mud add libpng`.

**4. Add settings only where the build needs them.** To see how far the library gets with none, add `--bare`:

```sh
python3 tests/corpus/run.py --mud build/mud --only libpng --bare
```

Tests, examples, benchmarks, documentation and tools are turned off by themselves. [Libraries outside the index](adding-libraries.md#when-the-build-fails) goes through the usual errors and their settings.

**5. Record what it installs.** This lets `mud` say which library a missing header belongs to. Repeat it when you change the version:

```sh
python3 tests/corpus/installs.py corpus-out/results.json
```

**6. Rebuild `mud` and run the unit tests**, which check the index as a whole:

```sh
cmake --build build
./build/mud_unit
```

**7. Open a pull request.** A workflow checks the pin, builds the entry and runs its program on Linux, macOS and Windows. When the library cannot build on one of them, say so with `systems`.

If users have to know something the entry cannot say, such as a program to install, write it in `docs/libraries/<name>.md`. It appears on the library's page.

## Keys

### Name and source

| Key | Required | Meaning |
|---|---|---|
| `name` | yes | The file's name without `.toml`: lower-case letters, digits and `_ . + -` |
| `version` | yes | One to four numbers, such as `1.6.59` |
| `git` | one of the two | The git repository |
| `rev` | with `git` | The full 40-character commit |
| `tag` | no | The tag that `rev` belongs to |
| `url` | one of the two | The archive |
| `sha256` | with `url` | Its SHA-256 |
| `repositories` | no | Other URLs of the same library: mirrors, old homes |
| `systems` | no | Where it builds: any of `"linux"`, `"macos"`, `"windows"`. Default: all three |

### Settings

The keys are those of a [dependency in `mud.toml`](manifest.md#settings), except `cpp`:

| Key | Use it when |
|---|---|
| `find` | CMake calls the library by another name than the index does |
| `options` | A shared build or a feature has to be turned off |
| `targets` | The library has several targets and none is named after it |
| `subdir` | Its `CMakeLists.txt` is not at the top |
| `submodules` | Its build needs git submodules |
| `deps` | It uses a package that `mud` does not notice |
| `build` with `sources` or `commands` | It has no CMake build |
| `linux`, `macos`, `windows` | One system needs something else |
| `aliases` | Projects link it by a target name it does not define itself |
| `module-only` | Its own CMake package does not work, and CMake's Find module does |
| `components` | Its package has no targets unless asked for components |
| `find-variables` | Its CMake package reads a variable |
| `vendor` | It fetches a helper with `FetchContent` that cannot be a package |
| `trim` | Set to `false` when turning off its tests and tools breaks it |

A recipe is written as in `mud.toml`, without the `dependencies.<name>` in front:

```toml
build = "sources"

[sources]
files = ["sqlite3.c"]
include = ["."]
headers = ["sqlite3.h", "sqlite3ext.h"]

[sources.linux]
links = ["m", "dl", "pthread"]
```

### Rules for the whole index

- An unknown key or a wrong type is an error, and one bad file stops the whole index from loading.
- Two entries cannot claim the same CMake package name (`name` and `find`, in any case) or the same URL. Two libraries of one repository need tags that tell them apart.
- A URL holds no user name or password.
- A table for a system that `systems` leaves out is an error.

## Use an index of your own

`MUD_INDEX` names a git repository with a folder of such files, as `<repository>#<branch>:<folder>`. It replaces the public index. For files on your disk, use `MUD_REGISTRY`.

The exact format is specified in the [index contract](contracts/index.md).

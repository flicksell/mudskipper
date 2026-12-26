# Index entries

The library index is a set of small files, one for each library that `mud add` knows by name. This page shows how to add one, then lists every key.

An entry says where the library's source is, which commit to use, what CMake calls it, and the few settings it needs to build. The index has a repository of its own, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index). `mud` fetches the entries from there, so a new one works for everyone once it is merged.

## Add a library

Work in a clone of the index's repository. A pull request adds three files; the example is `tinyxml2`.

**1. The entry**, `registry/tinyxml2.toml`. The file's name is what people type after `mud add`:

```toml
name = "tinyxml2"
version = "11.0.0"

git = "https://github.com/leethomason/tinyxml2"
tag = "11.0.0"
rev = "9148bdf719e997d1f474be6bcc7943881046dba1"
```

`git ls-remote https://github.com/leethomason/tinyxml2 'refs/tags/11.0.0*'` prints the commit for `rev`. When a second line ends in `^{}`, take the commit of that one. For an archive, give `url` and `sha256` in place of `git`, `tag` and `rev`.

**2. A program that uses the library.** It proves that the library builds, links and runs. Add a table to `consumers/consumers.toml`, or write a file `consumers/<name>.cpp` (or `.c`) that returns 0:

```toml
[consumers.tinyxml2]
target = "tinyxml2::tinyxml2"
includes = ["<tinyxml2.h>"]
use = """
tinyxml2::XMLDocument document;
return document.Parse("<a/>") == tinyxml2::XML_SUCCESS ? 0 : 1;
"""
```

**3. A note**, `notes/tinyxml2.md`, with what the library is and its licence:

```markdown
---
description: XML parser and writer in two C++ files
licence: Zlib
categories: Serialization
---
```

**4. Try it.** You need Python 3.11 or newer and a [built `mud`](getting-started.md#install):

```sh
python3 tools/check.py
python3 tools/corpus.py --mud mud --only tinyxml2 --out out
```

The first command checks the files. The second builds the library and runs the program. To use the entry in a project of your own, set `MUD_REGISTRY` to the `registry` folder of your clone, which makes it the whole index, and run `mud add tinyxml2`.

**5. Open a pull request.** It builds the library and runs its program on Linux, Windows and macOS.

The `CONTRIBUTING.md` of that repository has the rest: what else a note can hold, how to move a library to a new version, and what a reviewer looks at.

## Leave out what `mud` does by itself

Most libraries with a CMake build need a name, a version and a source, and nothing else. Add a line only when the build says that something is missing. An entry does not need:

- options that turn off a shared build, tests, examples, benchmarks, documentation, tools or `-Werror`, unless the option has an unusual name
- an option at the value it has by default
- `find` for a name that differs in upper and lower case only, unless CMake has a Find module of that name (`ZLIB`, `OpenSSL`)
- `targets` for a target named after the library, with or without `lib` and `static` (`zstd::libzstd_static`)
- `include` in a `sources` recipe, when the folder is `include` or the top of the source
- `m`, `pthread` and `dl` in `links`
- `--prefix`, `--disable-shared` and the like for a library with a configure script or a Meson build

What does deserve a line is what only the library can say: a feature that needs something the index lacks, another name, an install that is off by default. [Libraries outside the index](adding-libraries.md#when-the-build-fails) goes through the usual errors and their settings.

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
| `options` | A feature has to be turned on or off |
| `targets` | The library has several targets and none is named after it |
| `subdir` | Its `CMakeLists.txt` is not at the top |
| `submodules` | Its build needs git submodules |
| `deps` | It uses a package that `mud` does not notice |
| `build` | It has no CMake build. See below |
| `linux`, `macos`, `windows` | One system needs something else |
| `aliases` | Projects link it by a target name it does not define itself |
| `module-only` | Its own CMake package does not work, and CMake's Find module does |
| `components` | Its package has no targets unless asked for components |
| `find-variables` | Its CMake package reads a variable |
| `vendor` | It fetches a helper with `FetchContent` that cannot be a package |
| `trim` | Set to `false` when turning off its tests and tools breaks it |

### Recipes

A library without a CMake build says how it is built. The keys are those in the [manifest reference](manifest.md#sources-recipe), without `dependencies.<name>` in front:

| The library | Recipe |
|---|---|
| Is source files to compile | `build = "sources"` and a `[sources]` table |
| Has a configure script | `build = "autotools"` |
| Has a Meson build | `build = "meson"` |
| Has another build | `build = "commands"` and a `[commands]` table |

SQLite is one C file and two headers:

```toml
build = "sources"

[sources]
files = ["sqlite3.c"]
headers = ["sqlite3.h", "sqlite3ext.h"]
```

libmicrohttpd has a configure script, and says only which features to leave out:

```toml
build = "autotools"

[commands]
args = ["--disable-examples", "--disable-tools", "--disable-curl", "--enable-https=no"]
```

### Rules for the whole index

- An unknown key or a wrong type is an error, and one bad file stops the whole index from loading.
- Two entries cannot claim the same CMake package name (`name` and `find`, in any case) or the same URL. Two libraries of one repository need tags that tell them apart.
- A URL holds no user name or password.
- A table for a system that `systems` leaves out is an error.

## Use an index of your own

[`MUD_INDEX`](environment.md) names a git repository with a folder of such files, as `<repository>#<branch>:<folder>`. It replaces the public index. For files on your disk, use `MUD_REGISTRY`.

The exact format is specified in the [index contract](contracts/index.md).

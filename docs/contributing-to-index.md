# Adding libraries to the index

The library index holds a folder for each library that `mud add` knows by name. This page shows how to add one, then lists every key.

The folder says where the library's source is, which commit each version is, what CMake calls it, and the few settings it needs to build. The index has a repository of its own, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index). `mud` fetches it from there, so a new library works for everyone once it is merged.

## Add a library

Work in a clone of the index's repository. A pull request adds one folder; the example is `tinyxml2`.

```
libraries/tinyxml2/
  library.toml                 what is true of every version
  versions/11.0.0/source.toml  where version 11.0.0 comes from
  example/main.cpp             a program that uses it
```

**1. The library**, `library.toml`. `name` is what people type after `mud add`:

```toml
name = "tinyxml2"
description = "XML parser and writer in two C++ files"
licence = "Zlib"
categories = ["Serialization"]
git = "https://github.com/leethomason/tinyxml2"
```

**2. A version**, `versions/11.0.0/source.toml`:

```toml
version = "11.0.0"
tag = "11.0.0"
rev = "9148bdf719e997d1f474be6bcc7943881046dba1"
```

`git ls-remote https://github.com/leethomason/tinyxml2 'refs/tags/11.0.0*'` prints the commit for `rev`. When a second line ends in `^{}`, take the commit of that one. For an archive, give `url` and `sha256` here in place of `tag` and `rev`, and leave `git` out of `library.toml`.

**3. An example** that proves that the library builds, links and runs, `example/main.cpp` (or `main.c`). It returns 0:

```cpp
#include <tinyxml2.h>

int main() {
    tinyxml2::XMLDocument document;
    return document.Parse("<a/>") == tinyxml2::XML_SUCCESS ? 0 : 1;
}
```

**4. Try it.** You need Python 3.11 or newer and an [installed `mud`](getting-started.md#install):

```sh
python3 tools/check.py
python3 tools/corpus.py --mud mud --only tinyxml2 --out out
```

The first command checks the files. The second builds the library and runs the example. To use the library in a project of your own, set `MUD_REGISTRY` to your clone, which makes it the whole index, and run `mud add tinyxml2`.

**5. Open a pull request.** It builds the library and runs its example on Linux, Windows and macOS.

The `CONTRIBUTING.md` of that repository has the rest: notes, patches, and what a reviewer looks at.

## Add a version

A new version of a library that builds as before is one file, `versions/<version>/source.toml`, with `version`, `tag` and `rev`. The older versions stay: projects have pinned them.

What differs for the version goes into the same file. It is laid over `library.toml` key by key: a table is merged, anything else takes the place of what is there, and `{ unset = true }` removes it:

```toml
version = "1.9.0"
tag = "v1.9.0"
rev = "8c5e1d2b3a49687f0e1d2c3b4a5968778695a4b3"
targets = ["foo::foo"]
options = { FOO_IDN = { unset = true }, FOO_OLD_TLS = false }
```

`mud add` takes the newest version. One that turned out to be broken gets a line that says why, `withdrawn = "<reason>"`, and is not given to anyone new.

## Leave out what `mud` does by itself

Most libraries with a CMake build need no setting at all. Add a line only when the build says that something is missing. A library does not need:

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

| Key | File | Meaning |
|---|---|---|
| `name` | `library.toml` | Required. What people type: lower-case letters, digits and `_ . + -` |
| `title` | `library.toml` | What people are shown in its place, any text: `Qt 6 Base` |
| `description` | `library.toml` | Required. What the library is, in at most 95 characters |
| `licence` | `library.toml` | Required. The [SPDX expression](https://spdx.org/licenses/) |
| `categories` | `library.toml` | Required. One to three |
| `homepage`, `documentation` | `library.toml` | Addresses |
| `install-first` | `library.toml` | What the build needs from the machine: `{ apt = "uuid-dev" }`. Also `dnf`, `pacman`, `brew`, `winget`, `pip` |
| `git` | `library.toml` | The git repository |
| `repositories` | `library.toml` | Other URLs of the same library: mirrors, old homes |
| `systems` | `library.toml` | Where it builds: any of `"linux"`, `"macos"`, `"windows"`. Default: all three |
| `version` | `source.toml` | Required. One to four numbers, such as `1.6.59`, with a letter (`1.1.1w`) or a pre-release (`2.0.0-rc1`) after them when upstream has one |
| `rev` | `source.toml` | Required with `git`. The full 40-character commit |
| `tag` | `source.toml` | The tag that `rev` belongs to |
| `url`, `sha256` | `source.toml` | An archive and its SHA-256, in place of `git` and `rev` |
| `withdrawn` | `source.toml` | Why nobody should start using this version |

A `source.toml` may hold any key of `library.toml` but `name` and `title`, for what is different in that version.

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

- An unknown key or a wrong type is an error, and one bad file stops the whole index from loading. A `mud` that fetches an index written for a newer one passes over the keys it does not know; in a folder that `MUD_REGISTRY` names they are errors, so that you find a misspelt one.
- Two libraries cannot claim the same CMake package name (`name` and `find`, in any case) or the same URL. Two libraries of one repository need tags that tell them apart.
- A URL holds no user name or password, and names a host: a folder of your disk works only in an index on your disk.
- A symbolic link is an error, in `files/` and everywhere else, and so is a patch that makes one.
- A table for a system that `systems` leaves out is an error.

## Use an index of your own

[`MUD_INDEX`](environment.md) names a git repository that holds a folder `libraries/`, as `<repository>#<branch>`, or `<repository>#<branch>:<folder>` when that is not at its top. It replaces the public index. For files on your disk, use `MUD_REGISTRY`.

The exact format is specified in the [index contract](contracts/index.md).

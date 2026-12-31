# Add a library to the index

The index is the list of libraries that people can add by name, with `mud add`. This page shows how to put a library there. If you only want to use one yourself, [add it from its source](adding-libraries.md) instead.

The index is a repository of its own, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index). Each library is a folder in it, and you add one with a pull request. As soon as it is merged, everyone can use the library.

## Add a library

Clone the index. The example is `tinyxml2`:

```
libraries/tinyxml2/
  library.toml                 what the library is
  versions/11.0.0/source.toml  where version 11.0.0 comes from
  example/main.cpp             a small program that uses it
```

**1. Describe it**, in `library.toml`. `name` is what people type after `mud add`:

```toml
name = "tinyxml2"
description = "XML parser and writer in two C++ files"
licence = "Zlib"
categories = ["Serialization"]
git = "https://github.com/leethomason/tinyxml2"
```

**2. Add a version**, in `versions/11.0.0/source.toml`:

```toml
version = "11.0.0"
tag = "11.0.0"
rev = "9148bdf719e997d1f474be6bcc7943881046dba1"
```

`rev` is the commit of the tag. This prints it; if there is a line that ends in `^{}`, take that one:

```sh
git ls-remote https://github.com/leethomason/tinyxml2 'refs/tags/11.0.0*'
```

**3. Write a small program** that uses the library and returns 0, in `example/main.cpp`:

```cpp
#include <tinyxml2.h>

int main() {
    tinyxml2::XMLDocument document;
    return document.Parse("<a/>") == tinyxml2::XML_SUCCESS ? 0 : 1;
}
```

**4. Try it.** You need Python 3.11 and `mud`. The first command checks your files, and the second builds the library and runs the program:

```sh
python3 tools/check.py
python3 tools/corpus.py --mud mud --only tinyxml2 --out out
```

**5. Open a pull request.** The library is built on Linux, Windows and macOS, and you see the result there.

The repository's [CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) has more: notes for the library's page, patches, and what a reviewer looks at.

## If it doesn't build

Most libraries with a CMake build need no more than this. `mud` already turns off their tests, examples and shared builds. If the build says that something is missing, add a setting to `library.toml`. They are the same as in [`mud.toml`](manifest.md#settings), except `cpp`, and [When the build fails](adding-libraries.md#when-the-build-fails) goes through the usual ones.

A library without CMake needs a [recipe](recipes.md). SQLite is one C file and two headers:

```toml
build = "sources"

[sources]
files = ["sqlite3.c"]
headers = ["sqlite3.h", "sqlite3ext.h"]
```

If the library can't work on a system, say where it does: `systems = ["linux", "macos"]`.

## Add a version

Add one more folder with a `source.toml`, and leave the old ones: people use them. If something is different in this version, put that into the same file:

```toml
version = "1.9.0"
tag = "v1.9.0"
rev = "8c5e1d2b3a49687f0e1d2c3b4a5968778695a4b3"
targets = ["foo::foo"]
options = { FOO_IDN = { unset = true }, FOO_OLD_TLS = false }
```

To take back a broken version, give the reason: `withdrawn = "writes past the end of its buffer"`. Nobody new gets it.

## All keys

| Key | File | Meaning |
|---|---|---|
| `name` | `library.toml` | Required. Lower-case letters, digits and `_ . + -` |
| `title` | `library.toml` | A nicer name to show to people, such as `Qt 6 Base` |
| `description` | `library.toml` | Required. What the library is, in at most 95 characters |
| `licence` | `library.toml` | Required. An [SPDX expression](https://spdx.org/licenses/) |
| `categories` | `library.toml` | Required. One to three |
| `homepage`, `documentation` | `library.toml` | Addresses |
| `install-first` | `library.toml` | What people have to install first: `{ apt = "uuid-dev" }`. Also `dnf`, `pacman`, `brew`, `winget`, `pip` |
| `git` | `library.toml` | The git repository |
| `repositories` | `library.toml` | Other addresses of the same library |
| `systems` | `library.toml` | Where it works: `"linux"`, `"macos"`, `"windows"`. Default: all three |
| `version` | `source.toml` | Required. One to four numbers, such as `1.6.59`. `1.1.1w` and `2.0.0-rc1` work too |
| `tag`, `rev` | `source.toml` | The tag, and its full 40-character commit. `rev` is required with `git` |
| `url`, `sha256` | `source.toml` | An archive and its checksum, instead of `git` and `rev` |
| `withdrawn` | `source.toml` | Why nobody should start using this version |

## Use an index of your own

Your company can have its own list. Set `MUD_INDEX` to a git repository with a folder `libraries/`, as `<repository>#<branch>`, or set `MUD_REGISTRY` to a folder on your disk. It takes the place of the public one.

The [index contract](contracts/index.md) has the exact rules.

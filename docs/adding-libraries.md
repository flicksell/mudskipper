# Libraries outside the index

When `mud search` does not find a library, give `mud add` its source. This guide goes from the case that needs one command to a library with no CMake build at all, and ends with how a library's author can save users the work.

Many CMake libraries need no settings at all. For the others, the error names what is missing.

## From a git repository

```mud
$ mud add tinymath --git https://example.com/tinymath.git --tag v1.0.0
      Adding tinymath v1.0.0 to dependencies
$ mud run
    Fetching tinymath v1.0.0
   Resolving tinymath v1.0.0
    Building tinymath v1.0.0
...
```

This wrote:

```toml
[dependencies]
tinymath = { git = "https://example.com/tinymath.git", tag = "v1.0.0" }
```

Use `--branch <name>` or `--rev <40-character commit>` in place of `--tag`, or none of them for the default branch. `mud.lock` pins the commit in every case, and a branch moves only when you run `mud update`.

## From an archive

```mud
$ mud add tinyjson --url https://example.com/tinyjson-1.0.0.tar.gz
      Adding tinyjson to dependencies
```

`mud` downloads the archive once and writes its SHA-256 into `mud.toml`; pass `--sha256 <hash>` to give the hash yourself. Zip files and tar files work, plain or compressed with gzip, bzip2, xz or zstd. A single folder at the top of the archive is stripped.

## From a folder

To work on a library and a program side by side, use the library's folder:

```mud
$ mud add shapes --path ../shapes
```

```toml
[dependencies]
shapes = { path = "../shapes" }
```

An edit in the folder builds the library again at your next `mud build`. `mud.lock` records the path only, so this is not reproducible on another machine, and `mud` warns when the folder is outside your repository. For packages of one repository, a [workspace](workspaces.md) is the better choice.

`mud` notices changes by file names, sizes and times inside the folder. After changing a file outside it that the library reads through `../`, run `mud clean`.

## A library written with `mud`

A repository with a `mud.toml` is added in the same ways. The name you give must be its `package.name`. Its library is built, without its programs and tests, and its `[dependencies]` join yours and are pinned in your `mud.lock`. Its own `[overrides]` and `mud.lock` are not used.

## When the build fails

Work through the errors in turn. Each fix is a setting on the library's entry. After several, an entry looks like this:

```toml
[dependencies.greeter]
git = "https://example.com/greeter.git"
tag = "v1.0.0"
options = { GREETER_WITH_ICU = false, GREETER_INSTALL = true }
targets = ["greeter::core"]
```

**It needs something you do not want.** Turn the feature off with the library's own CMake option, in `options`. The option's name is in the library's `CMakeLists.txt`, under `~/.mud/src/<name>-*/` (on Windows, `%LOCALAPPDATA%\mud\src\<name>-*\`).

**It installs a shared library.**

```text
error: `shlib` installs a shared library: lib/libshlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; for the shared library itself, set `BUILD_SHARED_LIBS = true` there
```

`mud` sets `BUILD_SHARED_LIBS=OFF` and turns off options whose names end in `SHARED`. When you see this error all the same, the option has another name. Find it in the library's `CMakeLists.txt` and set it in `options`.

**It has several targets.**

```text
error: `multi` has no default target to link; it exports multi::alpha, multi::beta
  help: choose in mud.toml: multi = { ..., targets = ["multi::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multi::alpha"]
```

List those you use in `targets`. Changing `targets` does not rebuild the library.

**It installs nothing.**

```text
error: `noinst` installs nothing
  help: the library has no install rules, or they are behind an option
```

Look for an option such as `MYLIB_INSTALL`. When there is none, describe the library with a `sources` recipe, below.

**It has no `CMakeLists.txt`.** Set `subdir = "build/cmake"` if the file is in a subfolder. Otherwise write a recipe.

**A folder of it is empty.** The library uses git submodules. Name those it needs with `submodules = ["third_party/foo"]`, or use `submodules = true` for all.

**It uses another library that `mud` does not notice**, for example one that it asks `pkg-config` for. Name it with `deps = ["openblas"]`.

All settings are in the [manifest reference](manifest.md#settings).

## A library that is only source files

`build = "sources"` compiles the files you name into a static library:

```toml
[dependencies.cdict]
git = "https://example.com/cdict.git"
tag = "v1.0.0"
build = "sources"

[dependencies.cdict.sources]
files = ["cdict.c"]
```

- `files` are the C and C++ files to compile. `files = []` makes a header-only library.
- `include` are the folders your code includes its headers from. Without it, that is the folder `include`, or the top of the source when there is none.
- `headers` narrows down which headers are installed; without it, all headers under `include` are.
- `defines`, `links` and `deps` give definitions, system libraries and other packages to whoever uses the library.

What one system needs more goes in a table of its own. `m`, `pthread` and `dl` are always linked on Linux, so only other libraries are named:

```toml
[dependencies.netlib.sources]
files = ["src/*.c"]

[dependencies.netlib.sources.windows]
links = ["ws2_32"]
```

## A library with a configure script or a Meson build

One setting is the whole recipe:

```toml
[dependencies.oldlib]
url = "https://example.com/oldlib-1.0.tar.gz"
sha256 = "<64 hexadecimal characters>"
build = "autotools"
```

`build = "autotools"` runs `configure`, `make` and `make install`; `build = "meson"` does the same with Meson. Both build a static library with your compiler, so leave out `--prefix`, `--disable-shared` and the like. Add what is particular to the library:

```toml
[dependencies.oldlib.commands]
args = ["--without-readline"]
deps = ["zlib"]
```

`args` go to the configure command, and `deps` are built first. With Meson, optional features are off until an argument such as `-Dpng=enabled` turns them on. On Windows there is no shell for a configure script: give the library a recipe of its own there, in a [`windows` table](cross-platform.md#another-recipe-on-one-system).

## A library with its own build script

`build = "commands"` runs any other build, such as a plain `Makefile`:

```toml
[dependencies.mk]
git = "https://example.com/mk.git"
tag = "v1.0"
build = "commands"

[dependencies.mk.commands]
tools = ["make"]
build = [["make", "-j{jobs}", "-f", "{source}/Makefile", "SRC={source}"]]
install = [["make", "-f", "{source}/Makefile", "SRC={source}", "PREFIX={prefix}", "install"]]
```

- Each command is a list of arguments. No shell runs them, so `&&`, `*` and `$VAR` mean nothing.
- The first word is a program named in `tools`, or a script that starts with `{source}/` or `{build}/`.
- Commands run in an empty build folder. `{prefix}` is where the library is installed; the other placeholders are in the [manifest reference](manifest.md#commands-recipe).
- On macOS and Linux the install is staged with `DESTDIR`. A makefile that sets `DESTDIR` itself needs `DESTDIR={destdir}` as an argument.
- On Windows the commands run in Visual Studio's environment, and there is no `sh` or `make`. Such a library needs a recipe of its own there.

When the library installs no CMake package, `mud` makes one from its `.pc` files or, without those, from its headers and its single static library.

## For library authors: `mud-package.toml`

Put these settings in your own repository, and your users need nothing but `mud add yourlib --git <url>`. Commit a `mud-package.toml` beside your `CMakeLists.txt`:

```toml
options = { YOURLIB_INSTALL = true }
targets = ["yourlib::core"]
```

or, for a library without a CMake build:

```toml
build = "sources"

[sources]
files = ["cdict.c"]
```

It takes the settings of a `[dependencies]` entry, with these exceptions: no source (`git`, `url`, `path` and what belongs to them), no `subdir`, no `submodules` and no `cpp`. Its `find-variables` cannot change what a lookup finds, and a source in `vendor` has to be on a server. An index entry of the same name wins over it, and the user's `mud.toml` wins over both.

To test it, add your library to a scratch project with `--path`, or with `--git` and `--branch`, and run `mud build`.

A `commands` recipe in this file runs programs on your users' machines, so `mud` says when it uses one. A user can refuse such recipes with [`MUD_NO_PACKAGE_COMMANDS`](environment.md).

To make the library available by name to everyone, add it to the index: [Adding libraries to the index](contributing-to-index.md).

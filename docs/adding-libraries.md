# Use a library that `mud` doesn't know

When `mud search` doesn't find a library, tell `mud add` where its source is. For many libraries with a CMake build, that one command is enough.

If you have only compiled files, or the library is installed already, see [Use a library that is already on your machine](from-machine.md).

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

Instead of `--tag`, you can give `--branch <name>` or `--rev <commit>`, with all 40 characters of the commit. A branch doesn't move until you run `mud update`.

If the repository has a `mud.toml`, use the name that is in it.

## From an archive

```mud
$ mud add tinyjson --url https://example.com/tinyjson-1.0.0.tar.gz
      Adding tinyjson to dependencies
```

Zip and tar files work. `mud` also writes the archive's checksum into `mud.toml`, so you notice if the file ever changes.

## From a folder

To work on a library and a program at the same time, use the library's folder:

```mud
$ mud add shapes --path ../shapes
```

```toml
[dependencies]
shapes = { path = "../shapes" }
```

When you change a file in it, the next `mud build` compiles the library again. This works only where that folder exists. If both are in one repository, make them a [workspace](workspaces.md).

## When the build fails

The error tells you what is missing. You usually fix it with one setting in the library's entry:

```toml
[dependencies.greeter]
git = "https://example.com/greeter.git"
tag = "v1.0.0"
options = { GREETER_WITH_ICU = false, GREETER_INSTALL = true }
targets = ["greeter::core"]
```

You will find the names of a library's options in its `CMakeLists.txt`. The source is on your disk, in `~/.mud/src/` (on Windows, `%LOCALAPPDATA%\mud\src\`).

**It needs something you don't want.** Turn that feature off in `options`.

**It has several parts.** List the ones you use in `targets`:

```text
error: `multi` has no default target to link; it exports multi::alpha, multi::beta
  help: choose in mud.toml: multi = { ..., targets = ["multi::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multi::alpha"]
```

**It installs nothing.** Look for an option such as `MYLIB_INSTALL`. If there is none, name its source files, as in the next section:

```text
error: `noinst` installs nothing
  help: the library has no install rules, or they are behind an option
```

**It builds a shared library.** Look for the option that turns this off:

```text
error: `shlib` installs a shared library: lib/libshlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; for the shared library itself, set `BUILD_SHARED_LIBS = true` there
```

**Its `CMakeLists.txt` is in a subfolder.** Set `subdir = "build/cmake"`.

**One of its folders is empty.** It uses git submodules: set `submodules = true`.

**It needs another library and `mud` doesn't notice.** Name it: `deps = ["openblas"]`.

## A library without CMake

**Only source files.** Name the files to compile:

```toml
[dependencies.cdict]
git = "https://example.com/cdict.git"
tag = "v1.0.0"
build = "sources"

[dependencies.cdict.sources]
files = ["cdict.c"]
```

For a library that has only headers, write `files = []`.

**A `configure` script or a Meson build.** Use `build = "autotools"` or `build = "meson"`, and add the arguments you would type:

```toml
[dependencies.oldlib]
url = "https://example.com/oldlib-1.0.tar.gz"
sha256 = "<64 hexadecimal characters>"
build = "autotools"

[dependencies.oldlib.commands]
args = ["--without-readline"]
deps = ["zlib"]
```

`deps` are libraries that have to be built first. A `configure` script can't run on Windows, so give the library [another recipe there](cross-platform.md#build-a-library-in-another-way-on-one-system).

**A makefile, or anything else.** Write down its commands:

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

[Recipes](recipes.md) explains every key and placeholder.

## Share your work

You can [add the library to the index](contributing-to-index.md), so that `mud add` works for everyone. If it is your own library, you can also [put these settings into its repository](library-authors.md).

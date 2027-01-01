# Recipes: libraries without CMake

A recipe tells `mud` how to build a library that has no CMake build. [Use a library that `mud` doesn't know](adding-libraries.md#a-library-without-cmake) has an example of each kind; this page lists all the keys.

| `build = ` | For a library that |
|---|---|
| `"sources"` | Is only source files |
| `"autotools"` | Has a `configure` script |
| `"meson"` | Has a Meson build |
| `"commands"` | Has a makefile, or a build script of its own |

## `sources` recipe

`mud` compiles the files you name into a library, and you link it as `<name>::<name>`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `files` | array of [patterns](manifest.md#source-patterns) | required | C and C++ files to compile. `[]` for a library that has only headers |
| `include` | array of strings | `["include"]`, or `["."]` when there is no such folder | Folders with public headers |
| `headers` | array of patterns | every header in `include` | Headers to install |
| `defines` | array of strings | `[]` | Definitions, also for whoever uses the library |
| `links` | array of strings | `[]` | [Libraries of the system](cross-platform.md#libraries-of-the-system) to link, such as `ws2_32`. On Linux, `m`, `pthread` and `dl` are always linked |
| `deps` | array of strings | `[]` | Other libraries it needs |

A system can need more files, definitions or links. Put them into a table for that system, `windows`, `macos`, `linux` or `unix`:

```toml
[dependencies.netlib.sources]
files = ["src/*.c"]

[dependencies.netlib.sources.windows]
links = ["ws2_32"]
```

One source can also hold a second library. This makes `inih::inih` and `inih::INIReader`:

```toml
[dependencies.inih]
git = "https://github.com/benhoyt/inih"
tag = "r63"
build = "sources"
targets = ["inih::INIReader"]

[dependencies.inih.sources]
files = ["ini.c"]
headers = ["ini.h"]

[dependencies.inih.sources.libraries.INIReader]
files = ["cpp/INIReader.cpp"]
include = ["cpp"]
headers = ["cpp/INIReader.h"]
```

The second library takes `files`, `include`, `headers`, `defines` and `links`, and links the first one. Without `targets`, your program is linked with the first one only.

A header is a file that ends in `.h`, `.hh`, `.hpp`, `.hxx`, `.inl` or `.ipp`, or one without an ending that starts like a header.

## `autotools` and `meson` recipes

`build = "autotools"` or `build = "meson"` alone is enough for many libraries. `mud` then runs:

| | `autotools` | `meson` |
|---|---|---|
| Configure | `configure` with `--prefix`, `--libdir`, `--disable-shared`, `--enable-static`, `--with-pic`, `--disable-dependency-tracking`, `--disable-doc`, `--disable-docs`, `--disable-nls` | `meson setup` with `--prefix`, `--libdir=lib`, `--buildtype=plain`, `--default-library=static`, `--wrap-mode=nodownload`, `--auto-features=disabled` |
| Build | `make` | `meson compile` |
| Install | `make install` | `meson install` |

For anything else, add a `commands` table:

| Key | Meaning |
|---|---|
| `args` | More arguments for the configure command |
| `tools` | More programs that the build runs |
| `deps` | Libraries to build first |
| `configure`, `build`, `install` | Commands to run instead of that step. `configure` can't be combined with `args` |

```toml
[dependencies.oldlib]
url = "https://example.com/oldlib-1.0.tar.gz"
sha256 = "<64 hexadecimal characters>"
build = "autotools"

[dependencies.oldlib.commands]
args = ["--without-readline"]
```

With Meson, optional features are off until you turn them on, as in `-Dpng=enabled`. A `configure` script needs a Unix shell, so `autotools` doesn't work on Windows.

## `commands` recipe

| Key | Type | Default | Meaning |
|---|---|---|---|
| `tools` | array of strings | `[]` | Programs that the commands run |
| `deps` | array of strings | `[]` | Libraries to build first |
| `configure` | array of commands | `[]` | Commands that prepare the build |
| `build` | array of commands | required | Commands that build |
| `install` | array of commands | required | Commands that install into `{prefix}` |

A command is a list of arguments, such as `["make", "-j{jobs}"]`. No shell reads it, so `&&`, `*` and `$NAME` don't work. The first word is a program from `tools`, or a script that starts with `{source}/` or `{build}/`. Commands start in an empty build folder.

| Placeholder | Stands for |
|---|---|
| `{prefix}` | The folder to install into |
| `{destdir}` | A folder that `install` writes to first. Empty on Windows |
| `{source}`, `{build}` | The library's source, and the build folder |
| `{jobs}` | How many things to compile at once |
| `{cc}`, `{cxx}` | The compilers |
| `{cflags}`, `{cxxflags}`, `{ldflags}` | Their flags |
| `{deps.<name>}` | Where a library from `deps` is |
| `{{`, `}}` | A `{` or `}` |

`CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` and `PKG_CONFIG_LIBDIR` are set. On macOS and Linux, so are `CPPFLAGS`, with the headers of `deps`, and `DESTDIR` for `install`. If a makefile sets `DESTDIR` itself, pass it `DESTDIR={destdir}`.

On Windows, commands run in Visual Studio's environment, where there is no `sh` or `make`.

## What goes together

- `sources`, `autotools` and `meson` recipes can also build [a shared library](dependencies.md#use-a-shared-library), the last two on Linux and macOS only. `commands` recipes can't.
- `options` are for CMake builds. In a recipe you can only set `BUILD_SHARED_LIBS`.
- If the library brings no CMake files, `mud` writes them, so CMake projects can find it too.

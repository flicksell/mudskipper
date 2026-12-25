# Troubleshooting

Real error messages and warnings produced by `mud`, grouped by stage, with what to do for each.

Errors print on stderr as `error: <message>` followed by `help: <what to do>`. Exit code `2` means the command, manifest, lockfile, or project layout needs a change; exit code `1` means a tool, download, configure, compile, link, install, or test failed. Re-run with `-v` to see the commands `mud` executes and full compiler output.

---

## Project and command errors

### Outside any project

```text
error: no mud.toml found in `/path/to/dir` or any folder above it
  help: run `mud init` here, `mud new <name>` to start a project, or run mud in a folder with a CMakeLists.txt
```

Run `mud init` or `mud new <name>`, or run `mud` from the folder holding the top-level `CMakeLists.txt` (without `mud.toml`, `mud` does not walk upward).

A `mud.toml` above the current folder is used only when it and its folder belong to you, or to the owner of the current folder (on Windows, also to the administrators or the system). The error names one passed over: `mud -C <its folder> build` uses it all the same.

### `git tracks files in .mud/ of this project`

`mud` uses only a `.mud/` it made itself, on this machine. Files of it that were committed come from the repository, so `mud` stops. Take them out, and commit that:

```sh
git rm -r --cached .mud
echo .mud/ >> .gitignore
```

A committed `.mud/mud.lock` (a project without `mud.toml`) is no error: `mud` moves it to `mud.lock`, where you commit it.

### `Removing what is in .mud/` and `.mud.old/`

`.mud/` came with the project, was copied or moved with it, or was made by an older `mud` or with another `MUD_HOME`. `mud` makes it again, which costs one build. When something in it is not `mud`'s, all of it is moved to `.mud.old/` instead: take from there what you need and delete the rest.

### After unpacking an archive over a project

When you unpack a downloaded archive over a project you have built, run `mud clean` before you build. `mud` notices a `.mud/` that git brought or that was made elsewhere, but not files that an archive wrote into your own: it would use them.

### Multiple executables on `mud run`

```text
error: package `twobins` has several executables
  help: choose one with `--bin <name>`: a, b
```

Pass `--bin <name>`. In wrapped mode, `mud run` ignores CTest test executables unless every executable is a test; `--bin` still selects any executable by target or file name.

### Unknown test name on `mud test`

```text
error: package `calc` has no test named `nope`
  help: its tests: add
```

Test names match exactly; pass one of the names printed in `help`, or pass no name to run all tests.

### `package <name> has nothing to build`

Add `src/main.cpp` for an application, sources under `src/` or headers under `include/` for a library, or `tests/<name>.cpp` for a test.

### Invalid package name or C++ keyword with `--lib`

Package, `[[bin]]`, and `[[test]]` names must match `^[a-z][a-z0-9_-]{0,63}$`. With `mud init`, pass `--name <valid-name>` if the folder name contains capitals or dots. With `--lib`, the name (with `-` turned into `_`) becomes a C++ namespace, so C++ keywords (`class`, `new`, `and`) are rejected.

---

## Compiler, toolchain, and environment errors

### `no C++ compiler found` / `no C compiler found` / `macOS SDK not found`

Run `mud doctor` to inspect your machine and install the toolchain printed in `help` (`xcode-select --install`, `sudo apt install build-essential`, `sudo dnf install gcc-c++`, `sudo pacman -S base-devel`, or `winget install Microsoft.VisualStudio.2022.BuildTools` with the C++ workload), or set `CC` and `CXX`.

### `environment variable <VAR> is set to <path>, which is not an executable file`

Applies to `CC`, `CXX`, `MUD_CMAKE`, and `MUD_NINJA`. Unset the variable (or set it to empty) for the default, or point it at a real executable.

### `checksum mismatch for <cmake-or-ninja-url>`

The managed CMake or Ninja download failed SHA-256 verification and was deleted. Retry on a stable connection, or point `MUD_CMAKE` and `MUD_NINJA` at installed copies.

---

## Manifest (`mud.toml`) and lockfile (`mud.lock`) errors

### Unknown table or key

```text
error: /path/to/mud.toml:6: unknown table [dependecies]
  help: did you mean `dependencies`?
```

Follow the suggestion or check [`mud.toml` reference](manifest.md) (or `mud help manifest`). Wrong types also name the file, line, expected type, and found type (`cpp = 20`, not `"20"`).

### Reserved keys not supported yet

```text
error: /path/to/mud.toml:7: `dependencies.fmt.features` is not supported yet
```

`features`, `default-features`, and `[profile.*]` are reserved for future versions. Local folder dependencies (`path = "../lib"`) **are** supported.

### Package in both `[overrides]` and `[dependencies]`

```text
error: /path/to/mud.toml:8: `fmt` is in both [overrides] and [dependencies]
  help: put its settings on the dependency itself and remove it from [overrides]
```

A package can appear in only one of `[dependencies]`, `[dev-dependencies]`, and `[overrides]`.

### Reserved CMake options, `$<`, or bad paths

- `options` cannot set `CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR`, or `FETCHCONTENT_SOURCE_DIR_*`.
- Generator expressions (`$<`) are rejected in manifest paths, defines, `targets`, and `aliases`; put them in `build.cmake`.
- Manifest paths always use `/` (never `\`). Only `path` dependencies may use `..` outside the project, and `[cmake] toolchain` may start with `$env{NAME}`.

### `mud.lock` is invalid or too new

Upgrade `mud` if the lockfile version is newer than your binary. If corrupted or hand-edited, delete `mud.lock` and run `mud build` or `mud update`.

### `mud.lock` pins a package to a commit "which cannot be used"

`mud` asked the repository, and the commit is not the one the tag names, or is not on the branch. Either the tag or branch was changed after the project was locked, or `mud.lock` was edited to point somewhere else. Look at who changed the entry before you go on; then run `mud update <name>` to pin what the repository has now.

### A URL "holds a user name or a password"

Take it out of `mud.toml`: the URL ends up in `mud.lock` and in messages. For a private repository, set up a git credential helper or an SSH key, or, on CI, `git config --global url."https://<token>@host/".insteadOf "https://host/"`.

---

## Index, `add`/`remove`/`update`, and fetch errors

### Package name not in the index

```text
error: `png` is not in the index
  help: the package is called `libpng`: mud add libpng
```

```text
error: `zlb` is not in the index
  help: did you mean `zlib`?
```

Use `mud search <text>` to look up names. If the library is not in the index, add it with `--git <url>`, `--url <url>`, or `--path <folder>`.

### URL belongs to an index package

`the URL given for <name> belongs to the index package <other>`: use `<other>` as the dependency name (with your fork's `--git` URL if forking) so the same library is never built twice under two names.

### `tag` / `branch` not found, checksum mismatch, or missing submodule

- Missing git tag or branch lists up to ten existing refs on the remote; check prefixes like `v1.2.0` vs `1.2.0`.
- Archive checksum mismatch: verify the URL and update `sha256` in `mud.toml`, then run `mud update <name>`.
- Missing submodule path: check the list of paths from `.gitmodules` printed in `help`.

### `it unpacks to over 250 times its size`

An archive that would unpack to more than 250 times its size (beyond 64 MB), 20 GB or 2,000,000 entries is refused, because it may be made to fill your disk. If you trust it, build once with `MUD_UNPACK_LIMITS=off`.

---

## Dependency build, recipe, and check errors

### No `CMakeLists.txt` in dependency

```text
error: `nocmakelib` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build needs a `build` recipe, in mud.toml or in the library's own mud-package.toml
```

Set `subdir` if `CMakeLists.txt` is in a subfolder, or add a `sources` or `commands` recipe (see [Adding a library not in the index](adding-libraries.md)).

### Dependency installs a shared library

```text
error: `sharedlib` installs a shared library: lib/libsharedlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; dependencies are static
```

Find the library's own shared-build CMake option (such as `PNG_SHARED = false`) and set it in `options`.

### No default target to link

```text
error: `multitgt` has no default target to link; it exports multitgt::alpha, multitgt::beta
  help: choose in mud.toml: multitgt = { ..., targets = ["multitgt::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multitgt::alpha"]
```

Add `targets = [...]` in `mud.toml` (or `mud-package.toml` if you maintain the library). Changing `targets` does not rebuild the store entry.

### `MUD_NO_PACKAGE_COMMANDS` refuses a library's `mud-package.toml`

```text
error: `pkgcmd` would be built with the `commands` recipe of its own mud-package.toml, which MUD_NO_PACKAGE_COMMANDS refuses
  help: give it a recipe of your own in mud.toml (`build` with `commands` or `sources`), or unset MUD_NO_PACKAGE_COMMANDS
```

Either supply your own `sources` or `commands` recipe in `mud.toml` or unset `MUD_NO_PACKAGE_COMMANDS`. The message says ``of `<library>`'s mud.toml`` when the recipe is one that a library, itself a `mud` project, gives for a dependency of its own.

### Library restricted to other operating systems

```text
error: `syslim` requires `pthreads4w`, and the index builds `pthreads4w` on windows only
  help: switch off what needs it on macos, or look it up only on windows
```

Guard the lookup by OS in CMake (`if(WIN32)`) or turn off the feature on unsupported systems.

### `commands` recipe needs `sh` or `make` on Windows

On Windows, `commands` recipes run in Visual Studio's environment with no shell. Give the dependency a `[dependencies.<name>.windows]` table with a Windows `commands` recipe (as `openssl`, `luajit`, `libsodium`, and `icu` do), a `sources` recipe (as `lpeg` and `libusb` do), or `build = "cmake"` (as `hwloc` does). For `openssl` on Windows, install Strawberry Perl (`winget install StrawberryPerl.StrawberryPerl`).

### MSVC runtime mismatch (`__imp_...` or `LNK2038`) on Windows

Objects built for `/MD` and `/MT` (or debug vs release variants) cannot be linked together. Set `[build] msvc-runtime = "static"` in `mud.toml` if you want `/MT`; in wrapped projects, give every target that links a dependency the same runtime so `mud`'s detected runtime matches all of them.

### Missing host build tool (`<name> needs <tool>, which is not installed`)

Install the tool printed in `help` (`apt`/`dnf`/`pacman`, `brew`, `winget`, or `choco`). On macOS and Linux, isolated builds search only `/usr/bin` and `/bin`: for a Homebrew copy (such as Bison 3, where Apple's `/usr/bin/bison` 2.3 rejects `--file-prefix-map`), add the `[cmake]` `from-machine` or `variables-from-machine` line named in `help`. On Windows, MSYS2/Cygwin folders are skipped; install native Windows builds (WinFlexBison, NASM, Strawberry Perl).

### Leak check failure (`<name> picked up <path> from the machine`)

A dependency picked up a file outside the store, compiler, and platform roots (for example from Homebrew or `/usr/local`). Add that library to `[dependencies]` so `mud` provides it from the store, or turn off the feature in `options`.

When the message is `<name> is built from <path>, which a link leads out of its folder` (or `installs ..., a link that leads out of its folder`), a source or header of a library is a symbolic link to something outside the library's folder. That works in its own project, but a library used as a dependency is built from its own folder alone: move the file or folder into it.

### Configure, build, or install failure in a dependency

`mud` prints the failing output and names `~/.mud/build/<name>-<key16>.log` in `help`. Check for `.gitmodules` (needs `submodules`), unwanted features (turn off in `options`), or a Makefile overriding `DESTDIR` (pass `DESTDIR={destdir}` in `install`).

---

## Existing CMake project (wrapped mode) errors

### `CMakeLists.txt` beside `mud.toml` without `cmake.root`

```text
error: `CMakeLists.txt` is beside mud.toml, which has no `cmake.root`
  help: add `root = "CMakeLists.txt"` under [cmake] to build it in wrapped mode, or remove CMakeLists.txt to build from mud.toml alone
```

### `find_package()` or toolchain override before `project()` (isolated build)

```text
error: `CMakeLists.txt:2` calls find_package() before project(), before mud's toolchain and hook are loaded
  help: move the find_package() call after the first project() call: there mud answers it; before it, only an optional lookup is let through, as not found
```

Move required lookups and `CMAKE_PREFIX_PATH` changes after `project()`, or guard `set(CMAKE_TOOLCHAIN_FILE ...)` with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`.

### Missing package in an open or isolated build

Open build (`from-machine = ["*"]` or no `mud.toml`):

```text
error: `miss-open` requires the CMake package `spdlog`, which CMake does not find on this machine
  help: install it, or take it from the index: mud add spdlog
```

Isolated build (package in index):

```text
error: `cmakeapp` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]
```

Isolated build (package not in index):

```text
error: `unidx` requires the CMake package `SomeCustomLib`, which is neither a dependency nor in the index
  help: add it with: mud add somecustomlib --git <url>, or leave it to this machine with `from-machine = ["SomeCustomLib"]` under [cmake]
```

### `Missing` lines after an optional lookup fails configure or build

```text
     Missing `OpenSSL` (find_package, optional): mud add openssl
error: configuring `missopt` failed
  help: mud answered `OpenSSL` "not found": mud add openssl
```

Run the `mud add` command in `help`, list the package in `[cmake] from-machine` / `pkg-config-from-machine`, or disable the optional feature in `[cmake] options`.

### Stopped download in an isolated configure

```text
error: configuring `dl` failed, and mud stopped a download it made: https://example.com/file.txt, at CMakeLists.txt:3
  help: configures run offline, and mud fetches a download itself only when the project gives its hash (EXPECTED_HASH), which this one does not: look for an option of `dl` that uses an installed copy of what it downloads, or turns that off, and set it in [cmake] options in mud.toml, and add the library it uses with mud add
```

Set the project option that uses an installed library instead of downloading (under `[cmake] options`), and `mud add` that library. See [Existing CMake projects](adopting.md#errors-in-wrapped-mode) for the full wrapped-mode error table.

---

## Warnings

Warnings print to stderr (hidden by `-q`) and do not fail the build:

- **Unused override:** ``warning: `zlib` is in [overrides], but nothing in the dependency graph uses it``. Remove it or check the package name.
- **Git LFS:** ``warning: `mylib` keeps files in Git LFS, such as `data/model.bin`, which mud does not fetch: its build gets the short text files that stand for them``. Nothing to do when the build does not need those files; otherwise use an archive that contains them (`url`).
- **Optional lookup before `project()`:** answered "not found" with a warning; move after `project()` to resolve from the store.
- **Promoted optional lookup:** a dependency looked up an optional package, failed without it, and `mud` promoted it to required; add it explicitly or disable the feature in `options`.
- **Transitive-only package not offered to an optional lookup:** add the package to root `[dependencies]` if you want the other dependency to enable support for it.
- **Optional cycle cut:** two dependencies had an optional circular lookup; `mud` broke the cycle by building one without the other.
- **Libraries this machine does not have (Linux):** ``warning: `qt` looked for libraries this machine does not have, and is built without what needs them: `xcb-cursor`, ...``. A Qt built so opens no window under X11. Install the development packages it names (Debian and Ubuntu: `libxcb-cursor-dev` and the like; Fedora: `pkgconfig(xcb-cursor)`), and the next build makes the library again with them. Nothing to do for a program that needs none of it.
- **Unresolved `.pc` requirement:** informational notice when an installed `.pc` file lists a module not present in the closure (nothing from the machine was used).

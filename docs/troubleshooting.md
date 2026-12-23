# Troubleshooting

This page lists the error messages and warnings you are most likely to meet, grouped by stage, with what to do for each.

Errors print on stderr as:

```text
error: <message>
  help: <what to do>
```

Exit code `2` means the command, manifest, lockfile, or project layout needs a change. Exit code `1` means a tool, download, configure, compile, link, install, or test failed.

---

## Project and command errors

### `no mud.toml found in <dir> or any folder above it`

You ran `mud` outside a project. Run `mud init` in this folder, `mud new <name>` to create a new project, or run `mud` from the folder containing a project's top-level `CMakeLists.txt` (in wrapped mode without a manifest, `mud` checks only the starting folder).

### `package <name> has nothing to build`

Your `mud.toml` project has no library sources, no files under `include/`, no executables, and no tests. Add `src/main.cpp` for an application, source files under `src/` or headers under `include/` for a library, or `tests/<name>.cpp` for a test.

### `package <name> has several executables` / `has no executable named <bin>` / `has no executable to run`

`mud run` found zero or more than one runnable executable. Pass `--bin <name>` using one of the names printed in `help`. In wrapped mode, `mud run` ignores CTest test executables unless all executables are tests; `--bin` can still pick any executable by target name or file name.

### `package <name> has no test named <test>`

`mud test` matches test names exactly. Check the list of available tests printed in `help`.

### `` `-q` and `-v` cannot be used together ``

Pass either `-q` (quiet) or `-v` (verbose), not both.

### `` `<name>` is not a valid package name `` / C++ keyword with `--lib`

Package names (and explicit `[[bin]]` / `[[test]]` names) must match `^[a-z][a-z0-9_-]{0,63}$`. With `mud init`, pass `--name <valid-name>` if your folder name has uppercase letters or dots. With `--lib`, the package name (with `-` turned into `_`) becomes a C++ namespace, so C++ keywords like `class`, `new`, or `and` are rejected; pick another name.

### `` two <kind>s are named `<name>` `` / `` `main` of <kind> `<name>` does not exist ``

Two executables or two tests share the same name (or a `[[bin]]`/`[[test]]` `main` path does not exist or does not end in `.cpp`, `.cc`, `.cxx`, `.c++`, or `.c`). Rename one or fix the `main` path in `mud.toml`.

---

## Compiler, toolchain, and environment errors

### `no C++ compiler found` / `no C compiler found` / `macOS SDK not found`

`mud` could not find a working compiler (or Xcode Command Line Tools SDK on macOS, or Visual Studio with the C++ workload on Windows). Run the install command printed on the `help` line:

- macOS: `xcode-select --install`
- Debian / Ubuntu: `sudo apt install build-essential`
- Fedora: `sudo dnf install gcc-c++`
- Arch: `sudo pacman -S base-devel`
- Windows: `winget install Microsoft.VisualStudio.2022.BuildTools` (with the C++ workload)

Or point `CC` and `CXX` at your compilers.

### `environment variable <VAR> is set to <path>, which is not an executable file`

Applies to `CC`, `CXX`, `MUD_CMAKE`, and `MUD_NINJA`. Unset the variable (or set it to an empty string) to let `mud` use its default, or point it at a real executable file.

### `the index folder MUD_REGISTRY names is not a folder: <path>`

`MUD_REGISTRY` must point to an existing directory of `<name>.toml` files, or be unset to use the built-in index.

### `checksum mismatch for <cmake-or-ninja-url>`

Downloading managed CMake or Ninja failed integrity verification and the partial download was deleted. Retry on a stable connection, or set `MUD_CMAKE` and `MUD_NINJA` to copies already installed on your machine.

---

## Manifest (`mud.toml`) and lockfile (`mud.lock`) errors

### `` unknown key `<key>` in [<table>] `` / `` `<key>` must be <type>, found <type> ``

`mud.toml` rejects unknown keys and type mismatches with exit code `2`. Follow the `did you mean` suggestion on the `help` line or fix the type (for example `cpp = 20`, not `cpp = "20"`).

### `` `<key>` contains `$<`, which CMake would read as a generator expression ``

Remove `$<` from manifest paths, compile definitions, `targets`, `aliases`, and filenames. If you need CMake generator expressions, put them in `build.cmake`.

### Path errors (`\` in path, absolute path, `..` escaping the project)

Always write manifest paths relative to `mud.toml` using forward slashes `/` on every platform, including Windows.

### `` `<key>` is not supported yet ``

`path`, `features`, `default-features`, and `[profile.*]` are reserved for future versions and rejected today. Use `--git` or `--url` for dependencies outside the index.

### `` `<name>` is in both [dependencies] and [dev-dependencies] `` / `` is in both [overrides] and [dependencies] ``

A package may appear in only one of `[dependencies]`, `[dev-dependencies]`, and `[overrides]`. Move any settings onto the single entry in the table you want.

### `` `<var>` is reserved by mud ``

`options` cannot set `CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR`, or `FETCHCONTENT_SOURCE_DIR_*`. Remove that key from `options`.

### `` `submodules` needs a `git` source ``

`submodules` is only valid when the package comes from a git repository (in `mud.toml` or in the index), not from an archive `url`.

### `mud.lock` is invalid, or its format version is newer than this `mud`

If `mud.lock` says it is too new, upgrade `mud`. If `mud.lock` is corrupted or edited by hand, delete `mud.lock` and run `mud build` (or `mud update`) to regenerate it.

### `mud.lock` pins a package to a commit "which cannot be used"

`mud` asked the repository, and the commit is not the one the tag names, or is not on the branch. Either the tag or branch was changed after the project was locked, or `mud.lock` was edited to point somewhere else. Look at who changed the entry before you go on; then run `mud update <name>` to pin what the repository has now.

### A URL "holds a user name or a password"

Take it out of `mud.toml`: the URL ends up in `mud.lock` and in messages. For a private repository, set up a git credential helper or an SSH key, or, on CI, `git config --global url."https://<token>@host/".insteadOf "https://host/"`.

---

## Dependency lookup, `add`/`remove`/`update`, and fetch errors

### `` `<name>` is not in the index ``

```text
error: `png` is not in the index
  help: the package is called `libpng`: mud add libpng
```

Check the `help` line: `mud` maps CMake package names (like `png` -> `libpng`) and catches close typos (`zlb` -> `zlib`). If the library truly is not in the built-in index, add it with `mud add <name> --git <url>` or `--url <url>`. See [Adding a library not in the index](adding-libraries.md).

### `` `<name>` asks for version <wanted> or higher, but the index has <have> ``

The built-in index holds one version per library. Lower the version in `mud.toml` (or use `"*"`), or point the entry at a `git` tag/commit for the version you want.

### `` the URL given for `<name>` belongs to the index package `<other>` ``

You passed `--git` or `--url` pointing at a repository that the index already tracks under `<other>`. Use `<other>` as the dependency name (`mud add <other>`, or `<other> = { git = "...", branch = "..." }` for a fork) so the same library is never built under two names.

### `` dependencies `<a>` and `<b>` both claim the CMake package `<Pkg>` ``

Two entries in `[dependencies]`, `[dev-dependencies]`, or `[overrides]` share a package name or `find` name (case-insensitively). Remove one or adjust `find`.

### `` `<name>` is in [overrides] `` / `` `<name>` is not a dependency `` (on `add` / `remove`)

`mud add` and `mud remove` never modify `[overrides]`. Edit `[overrides]` in `mud.toml` by hand.

### `` cannot add to [...] in mud.toml `` / `` cannot remove `<name>` automatically ``

`mud add` and `mud remove` preserve formatting and refuse inline tables (`dependencies = { ... }`) or dotted keys they cannot edit safely. Edit `mud.toml` by hand using the line shown in `help`.

### `cannot fetch/resolve <url>: git is not installed`

Install `git` using the command in `help` (`winget install Git.Git` on Windows, Xcode Command Line Tools on macOS, or your Linux package manager).

### `` tag `<t>` not found in <url> `` / `` branch `<b>` not found in <url> ``

`mud` lists up to ten tags or branches that exist on the remote. Check the spelling (for example `v1.2.0` vs `1.2.0`).

### `checksum mismatch for <url>: expected <expected>, got <actual>`

The downloaded archive did not match `sha256` in `mud.toml` / `mud.lock`. Verify the URL, update `sha256` in `mud.toml`, and run `mud update <name>`.

### `` `<path>` is not a submodule of <url> ``

One of the paths listed in `submodules = [...]` does not exist in `.gitmodules` at the pinned commit. Check the available submodule paths listed in `help`.

---

## Dependency configure, build, install, and inspection errors

### `` `<name>` has no CMakeLists.txt ``

The source root has no `CMakeLists.txt`. (A library the project's own `FetchContent_Declare` names never gives this error: `FetchContent` only fetches a library without a `CMakeLists.txt`, and so does `mud`.)

- If `CMakeLists.txt` lives in a subfolder (such as `build/cmake`), set `subdir = "build/cmake"`.
- If the library has no CMake build at all, add `build = "sources"` or `build = "commands"` with a recipe, in `mud.toml` or, as its author, in the library's own `mud-package.toml`. See [Adding a library not in the index](adding-libraries.md).

### `` `<name>`: mud-package.toml:<line>: `<key>` cannot be set in a library's own mud-package.toml ``

The library's own file sets a key it may not: a source key, `repositories`, `subdir` or `submodules` (needed before the file is read), a `find-variables` name that steers a lookup, or a `vendor` source that is a local path. Set it in your `mud.toml` entry instead; the library's author should remove it from the file.

### `` `<name>` would be built with the `commands` recipe of its own mud-package.toml, which MUD_NO_PACKAGE_COMMANDS refuses ``

You set `MUD_NO_PACKAGE_COMMANDS`, and the library's own file would run commands to build it. Give the dependency a recipe of your own in `mud.toml` (`build` with `sources` or `commands`), which replaces the file's, or unset the variable.

### `` `<name>` needs `sh` (or `make`), which is not installed ``, on Windows

The library's `commands` recipe is written for Unix (`sh configure`, `make`) and has none for Windows. Give it one in its `windows` table, with Windows programs (`perl`, `nmake`, `cl`), as `openssl`'s entry does; `mud help recipes` shows the form. Of the index's `commands` entries only `openssl` has one so far. For `curl`, Windows' own TLS (`CURL_USE_SCHANNEL`) needs no OpenSSL at all, and is what its index entry uses there.

### `unresolved external symbol __imp_...`, or `LNK2038: mismatch detected for 'RuntimeLibrary'`, on Windows

Objects built for two MSVC runtime libraries (`/MD` and `/MT`, or their debug variants) were linked together. `mud` builds dependencies for the project's runtime: `[build] msvc-runtime` in `mud.toml`, or what a wrapped project's compile commands use, read after its configure. A project whose targets use different runtimes gets its dependencies built for the one most of its sources use, with a warning; a target of the other runtime cannot link them. Give every target that links a dependency the same runtime.

### `` `<name>` needs `<tool>`, which is not installed ``

A `commands` recipe (or a wrapped project's `find_package` of a tool: `FLEX`, `BISON`, `Doxygen`, `Gettext`, any CMake module that finds programs only, or the project's own Find module that only calls `find_program`) needs a host build tool such as `perl`, `nasm`, `flex`, `bison`, `msgfmt` or `pkg-config`. Install it using the command printed in `help`:

- **Linux:** the distribution's package (`sudo apt install gettext` for `msgfmt`). A copy outside `/usr/bin` and `/bin` is not seen unless the project leaves the lookup to the machine with the `[cmake]` line the help names.
- **macOS:** the Xcode command line tools for `bison`, `flex`, `gperf`, `git`, `perl`; Homebrew for the rest (`brew install nasm`, `brew install doxygen`), and for a configure's lookup the `[cmake]` line the help names, because builds see only `/usr/bin` and `/bin`.
- **Windows:** `winget` or `choco`: `winget install WinFlexBison.win_flex_bison` for `flex` and `bison` (CMake finds its `win_flex` and `win_bison`), `winget install NASM.NASM` (then put `C:\Program Files\NASM` on `PATH`), `choco install gperf`, `winget install mlocati.GetText`. Open a new terminal afterwards: the search reads the user's `PATH`.

When `<name>` is a dependency, the tool is one its build requires; if it only makes documentation or bindings, switch that off in the dependency's `options` instead. No `[cmake]` line of the project reaches a dependency's build.

### `` `<VARIABLE>` (find_program of <program>) found nothing ``

A project's own `find_program` found nothing, and the project stopped (TDLib's `gperf`). Install the program with the command in `help`. On Linux and macOS the search sees only `/usr/bin` and `/bin`: for a copy elsewhere (Homebrew's), add the `variables-from-machine` line the help names under `[cmake]`. On Windows the search reads Visual Studio's and your `PATH`, without the folders of MSYS2 and Cygwin: a program found only there (Git's `usr\bin`) is not used.

### A failed build that ran `/usr/bin/bison` on macOS

The Xcode command line tools' bison is 2.3, and takes none of bison 3's options (thrift's `--file-prefix-map`: ``bison: unrecognized option``). Install a newer one with `brew install bison`, put its folder first on `PATH` (`export PATH="$(brew --prefix bison)/bin:$PATH"`, as Homebrew does not link it), and add `from-machine = ["BISON"]` under `[cmake]`, so that the project's lookup searches your `PATH`. `mud` says this when the command that failed ran it.

### `cannot unpack <url>: unsupported archive type`

What `mud` downloaded is neither a zip archive nor a tar archive (plain, or compressed with gzip, bzip2, xz or zstd), whatever its name says: often an HTML page served in place of the file. `mud` reads the kind from the file's content, so a NuGet `.nupkg` (a zip archive) or a URL that names no file unpacks as what it is.

### `` `<name>` requires `<Pkg>`, which is neither a dependency nor in the index ``

A library called `find_package(<Pkg> REQUIRED)` or `FetchContent_MakeAvailable` for something `mud` does not know. Either:

- Declare that library in `[dependencies]` (or `[overrides]`) with `--git` or `--url`.
- Turn off the optional feature in `<name>`'s `options`.
- If it is a small un-installable `FetchContent` helper, pin it in `<name>`'s `vendor` table.

### `` `<name>` requires `<Pkg>`, which the store's copy of `<dep>` does not satisfy ``

A library asked for a version or CMake component that the store's copy of `<dep>` does not satisfy. Check whether `<dep>` needs a feature enabled in `options`, or a newer version/tag in `[dependencies]` or `[overrides]`.

### `` `<name>` requires `<Pkg>`, a system package that is not installed ``

An allowlisted platform package (such as `X11`, `Wayland`, or `ALSA` on Linux) is missing from the system. Install it with the command shown in `help`, or disable that backend in `options`.

### `` dependency cycle: <a> -> <b> -> <a> ``

Two packages require each other. Disable the optional feature causing the back-edge in one of their `options`.

### `` configuring `<name>` failed `` / `` building `<name>` failed `` / `` installing `<name>` failed ``

`mud` prints the failing step's output to stderr, keeps `~/.mud/build/<name>-<key16>/`, and names `~/.mud/build/<name>-<key16>.log` in `help`. Re-run with `-v` to stream live CMake and compiler output.

- If the `help` line mentions `.gitmodules`, the repo uses git submodules: add `submodules = ["..."]` or `submodules = true` in `mud.toml`.
- If the error came from tests, examples, or docs inside the library, disable the library's CMake option in `options`.
- If a `commands` install fails with `` `<name>` installed into its prefix instead of the staging folder ``, its Makefile overrides `DESTDIR` from the environment; pass `DESTDIR={destdir}` explicitly in the `install` command.

### `` Missing `<name>` (<kind>...): mud add <package> `` and `` help: mud answered `<name>` "not found" ``

In an isolated build of a project with its own CMake, `mud` answers a library lookup that is not a dependency "not found", and an optional one lets the project go on without it. (With no `mud.toml`, it is CMake that did not find it on this machine: installing it helps too.) When the configure or the build then fails, `mud` lists the lookups it answered that way and that the index or a `[cmake]` line could answer, the likely cause first, and the help repeats the first. Nothing is added by itself: an optional library turns a feature on.

- `mud add <package>` when the line says so, then build again. A lookup of the project's own Find module that wraps CMake's (RPCS3's `FindZLIB.cmake`) is listed as the lookup it wraps.
- After a failed **build**, only the lookups whose headers or libraries the failed commands could not find are listed (thrift: `openssl/ssl.h`, then ``Missing `OpenSSL` (find_package, optional): mud add openssl``). None listed means none of them explains the failure.
- A pkg-config module or a header is matched to the index entry that installs it (`ncursesw` and `ncurses`, `libavcodec` and `ffmpeg`, `openssl/ssl.h` and `openssl`), from what each entry installed when it was last measured. One the index does not have says how to leave it to this machine instead (`pkg-config-from-machine`, `from-machine` or `variables-from-machine` under `[cmake]`).

### `` configuring `<name>` failed, and mud stopped a download it made: <url>, at <file>:<line> ``

Configures run offline, so that a build is reproducible. The configure of `<name>` (the project, or a dependency) downloaded something itself, `mud` stopped it, and then the configure failed because of it: CMake's error names the download, its file or the line that made it, or the download was a `FetchContent_Populate`. A download the configure only tried and went on without (a check that the machine is online) is not blamed; the `Missing` lines above the error are shown in both cases, and may be what to fix first. `<file>:<line>` is where it asked.

- `mud` fetches a `file(DOWNLOAD)` itself, once, into `~/.mud/downloads/`, when it gives a hash (`EXPECTED_HASH` or `EXPECTED_MD5`) and goes into the build folder: that is how CPM's `get_cpm.cmake` fetches `CPM.cmake`, which therefore works. One without a hash cannot be checked and is downloaded again at every configure, so `mud` does not let it through.
- Look for the option of `<name>` that uses an installed copy of what it downloads, or turns that feature off. For the project, set it under `[cmake] options` and `mud add` the library it then looks up (Ogre: `OGRE_BUILD_DEPENDENCIES = false`). For a dependency, set it in its `options`.
- When the message says `with FetchContent_Populate`, the call names its source itself (`FetchContent_Populate(<name> URL ...)`) or no declaration names one: `mud` hands a populate the source of its declaration only (and what CPM.cmake populates, whichever way it makes the call). A dependency can be given the source with its `vendor` table: `vendor = { <name> = { git = "...", rev = "..." } }`.

### `` `<name>` downloads <url> at <file>:<line>, and what it gives does not have the <algorithm> the project expects ``

`mud` fetched a download that the configure asked for with a hash, and the file does not match the hash. Nothing was kept. Check the URL and the hash the project's CMake gives.

### `` `<name>` installs nothing `` / `` `<name>` installs <file>, outside its prefix ``

- `installs nothing`: the library has no CMake `install()` rules, or they are gated behind an option (for example `CPP_LAZY_INSTALL = true`). Enable the install option, or use `build = "sources"`.
- `outside its prefix`: an install rule wrote to an absolute destination. Disable that install component in `options` if the library offers one.

### `` `<name>` installs a shared library: <file> ``

All dependencies must be static. Some libraries ignore `BUILD_SHARED_LIBS=OFF`; find the library's own option (such as `PNG_SHARED = false` or `ZLIB_BUILD_SHARED = false`) and set it in `options`.

### `` `<name>` picked up <path> from the machine (...) ``

One of `mud`'s leak checks caught a path outside the store, compiler, and platform roots (for example from Homebrew or `/usr/local`) in `CMakeCache.txt`, Ninja's header log, or an installed `.cmake`/`.pc` file. Either add the package to `[dependencies]` so `mud` builds it in the store, or turn off the feature that looked it up in `options`.

### `` `<name>` installs no CMake package `` / `` defines no target `` / `` installs no usable CMake package ``

`mud` could not find a working CMake package (and could not generate one from `.pc` files, headers alone, or headers plus one static library).

- If the library installs a broken optional config or requires components, turn off the broken part in `options` or set `components = [...]`.
- If the library substituted a `FetchContent` dependency and stopped installing targets, set its "use installed/external copy" option in `options`.
- If the library installs multiple static libraries with no CMake config and no `.pc` file, use `build = "sources"` or add a CMake install option if one exists.

### `` `<name>` cannot link <target>: its CMake package <Pkg> is broken ``

The chosen or default target belongs to a package whose probe failed (missing include directory, undefined `A::B` dependency, or path outside the store). Choose another target with `targets`, add the missing dependency or system package, or turn off the broken feature in `options`.

### `` `<name>` has no default target to link `` / `` `<name>` does not export the target `<t>` ``

The library exports several targets and none matches `<name>::<name>`, or your `targets` list names a target that does not exist. Pick from the exported target list printed in the error and add `targets = ["..."]` in `mud.toml` (a library's author can set it once in the library's `mud-package.toml`). Changing `targets` does not rebuild the dependency.

### `sources` recipe errors (`glob ... matches no file`, `header ... is not under any include folder`)

Every glob in `[...sources].files` and `headers` must match at least one file, and every header must lie inside one of the folders listed in `include`. Check paths relative to the source root (or `subdir`).

---

## Wrapped mode errors

See [Existing CMake projects](existing-cmake.md#errors-you-may-meet-in-wrapped-mode) for the complete table of wrapped-mode errors, including missing `project()`, `CMakeLists.txt` beside `mud.toml` without `cmake.root`, modifying `CMAKE_TOOLCHAIN_FILE` or compiler/search variables before `project()`, calling `find_package()` before `project()`, and `cmake_minimum_required` newer than `mud`'s CMake.

---

## Warnings

Warnings print on stderr (hidden by `-q`) and never fail the build:

- **Unused override** (`` `<name>` is in [overrides], but nothing in the dependency graph uses it ``): remove the entry from `[overrides]`, or check the package name if you expected a dependency to pull it in.
- **Promoted optional lookup:** a dependency looked up an optional package, failed to configure without it, and `mud` guessed that it actually needed it. Consider adding that package explicitly to `[dependencies]` or disabling the feature in `options`.
- **Transitive-only package not offered to an optional lookup:** dependency A optionally looked for package C, which is in the graph only because dependency B requires it. Add C to your root `[dependencies]` if you want A to build with C enabled.
- **Optional cycle cut:** two dependencies had an optional circular lookup; `mud` built one without the other to break the cycle.
- **Lookup before `project()`** (`` `CMakeLists.txt:<line>` looks `<Pkg>` up before project(), where mud cannot answer it: there it is not found ``): the project's top-level `CMakeLists.txt` makes an optional `find_package` before its first `project()`, where nothing of `mud`'s is loaded yet. That lookup is not found; later lookups of the name are answered as usual. Move it after `project()` if the project needs the package there.
- **Unresolved `.pc` requirement** (`` `<name>`: <file>.pc requires `<mod>`, which nothing in this build provides ``): informational warning when an installed `.pc` file names a module that is not provided (for example `grpc++.pc` listing `openssl` when built with BoringSSL). Nothing from your machine was used.

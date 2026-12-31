# Troubleshooting

Find the message you see, then its cause and its fix. An error starts with `error:`, and the `help:` line below it usually says what to do. `mud build -v` shows the commands that ran and their whole output. `mud doctor` checks the machine.

| Where it fails | Section |
|---|---|
| Before anything is built | [Project and `mud.toml`](#project-and-mudtoml) |
| Compiler, CMake, tools | [Compiler and tools](#compiler-and-tools) |
| `mud add`, `mud update`, fetching | [Finding and fetching libraries](#finding-and-fetching-libraries) |
| `configuring`, `building` or `installing` a library | [Building a library](#building-a-library) |
| A project with a `CMakeLists.txt` | [Existing CMake projects](#existing-cmake-projects) |
| Your own code | [Compiling and linking](#compiling-and-linking) |
| `warning:` | [Warnings](#warnings) |

## Project and `mud.toml`

### No project found

```text
error: no mud.toml found in `/home/ada/work` or any folder above it
  help: to start a project, run `mud new <name>`, or `mud init` for this folder; to use one you have, go to the folder with its CMakeLists.txt
```

**Cause:** the folder is not in a project. A `CMakeLists.txt` counts only in the folder you are in, not above it. A `mud.toml` above it that belongs to another user is passed over, and the error names it.

**Fix:** go to the project's folder, or name it with `mud -C <folder> build`.

### Unknown table or key

```text
error: mud.toml:6: unknown table [dev-dependecies]
  help: did you mean `dev-dependencies`?
```

**Fix:** correct the spelling. The [manifest reference](manifest.md) lists every key. For `is not supported yet`, see [Reserved names](manifest.md#reserved-names).

### Cannot insert into existing inline table

```text
error: mud.toml:10: invalid TOML: error while parsing table header: cannot insert 'dependencies.mk.windows' into existing inline table
```

**Cause:** `mk` is written on one line, and a table for `mk` follows further down.

**Fix:** write the entry as a table, `[dependencies.mk]`, with one line for each key.

### A pattern that matches no file

```text
error: `sources` of library `p1` matches no source file: `lib/**/*.cpp`
```

**Cause:** the path is misspelt, or the pattern uses `!`, `{}` or `[]`, which are not supported.

**Fix:** see [Source patterns](manifest.md#source-patterns).

### Several programs, or none

```text
error: package `calc` has several executables
  help: choose one with `--bin <name>`: one, two
```

**Fix:** `mud run --bin one`. For `has no executable to run`, add `src/main.cpp` or a file in `src/bin/`.

### `CMakeLists.txt` beside `mud.toml`

```text
error: `CMakeLists.txt` is beside mud.toml, which has no `cmake.root`
```

**Cause:** `mud` does not guess which of the two describes the project.

**Fix:** to build with the CMake file, add `root = "CMakeLists.txt"` under `[cmake]`. To build from `mud.toml`, delete the CMake file.

### Git tracks files in `.mud/`

```text
error: git tracks files in .mud/ of this project, such as `.mud/lock`: mud uses only what it made there itself
```

**Fix:** `git rm -r --cached .mud`, add `.mud/` to `.gitignore`, and commit.

### A `.mud.old/` folder appears

**Cause:** `.mud/` came with the project, or was copied or moved with it, and held files that `mud` did not make. `mud` moved them there and made a new `.mud/`.

**Fix:** take what you need from `.mud.old/` and delete it.

### A merge conflict in `mud.lock`

```text
error: mud.lock:5: git left a merge conflict here, which is not resolved
  help: take one side whole with `git checkout --ours mud.lock` (or `--theirs`), then build: mud adds the pins it lacks
```

**Fix:** do that, and commit the `mud.lock` that the build writes. Do not delete the file: every library would move to the version of today.

### A file is in use on Windows

```text
error: building `app` failed
  help: `bin\app.exe` is in use: end it if it still runs, and build again
```

```text
error: cannot remove C:\work\app\.mud\build\dev\bin\app.exe: access is denied
  help: a program has it open: end it if it is one that you built and that still runs, close the editor or the terminal that uses the folder, and try again
```

```text
error: cannot write C:\work\app\.mud\build\dev\build.ninja: the process cannot access the file because it is being used by another process
  help: a program has it open: end it if it is one that you built and that still runs, close the editor or the terminal that uses the folder, and try again
```

**Cause:** Windows neither replaces nor deletes a program that runs, or a file that another program keeps open. A virus scanner, a backup or a program that syncs the folder can hold a file for a while; `mud` waits a second for it.

**Fix:** end the program, then run the command again. After a `mud clean` that stopped half-way, `mud build` works too.

### A path is too long on Windows

```text
error: configuring `app` failed
  help: the build folder's path has 195 characters, and the files that CMake makes in it have about 100 more, but Windows' programs stop at 260: use a folder with a shorter path, such as one below C:\src
```

**Cause:** the build folder is `.mud\build\dev` in the project's folder, and Windows' programs refuse a longer path.

**Fix:** move the project to a folder with a shorter path: under 145 characters, CMake's check of the compiler has the room it needs (with `--toolchain`, whose build folder is deeper, keep it shorter still). The compiler keeps to this limit also where Windows itself is set to allow longer paths. When the path is below `%LOCALAPPDATA%\mud`, set `MUD_HOME` to a short folder, such as `C:\mud`.

### The folder's name has a `;`

```text
error: the path of the project has a `;`, at which CMake cuts it in two: /home/ada/a;b/app
  help: give the folder another name
```

**Fix:** as `help` says. Any other character works, among them spaces, `&`, `#` and letters of every script.

### A project on a network share

**Message:** `the project is on a network share: <folder>`

**Cause:** the path begins with `\\server\share`. CMake and Ninja start Windows' `cmd.exe` for steps of a build, and that cannot work in such a folder.

**Fix:** give the share a drive letter, with `net use S: \\server\share` or, in `cmd.exe`, with `pushd`, and build there. `MUD_HOME` cannot be such a path either: keep it on a disk of this machine.

### The project builds from old files

**Cause:** an archive was unpacked over a project that had been built, or a library that the project looks for optionally was installed after the first build.

**Fix:** `mud clean`, then build.

## Compiler and tools

### No compiler found

```text
error: no C++ compiler found
```

**Fix:** install one with the command in `help`, or set `CC` and `CXX`. See [Supported systems](platforms.md#install-what-is-missing).

On macOS, the error can go on with what Apple's tools say, for example after Xcode was deleted or before its license was accepted. The tools are then installed, and `help` gives the command that makes them work, such as `sudo xcode-select --reset`.

### macOS blocks `mud`

**Message:** macOS says that it could not verify `mud`, or that Apple cannot check it for malicious software.

**Cause:** a browser downloaded the archive, and marked it. `mud` is not notarised by Apple. What `curl` downloads has no such mark.

**Fix:** [install](getting-started.md#install) with the script or Homebrew, or take the mark off your copy: `xattr -d com.apple.quarantine mud`.

### The compiler does not know the C++ standard

**Cause:** `cpp` in `mud.toml` asks for a standard that this compiler, or CMake for it, does not have.

**Fix:** lower `cpp`, or set `CXX` to a [newer compiler](compilers.md#versions).

### A tool is not installed

``error: `<name>` needs `<tool>`, which is not installed``

**Cause:** a library or your project runs this program while it builds. On macOS and Linux an isolated build looks in `/usr/bin` and `/bin` only, so a copy from Homebrew is not found.

**Fix:** install it with the command in `help`. To use Homebrew's copy in your project, add the `from-machine` line that `help` shows. On Windows, install a native program: those of MSYS2 and Cygwin are skipped.

## Finding and fetching libraries

### Not in the index

```text
error: `png` is not in the index
  help: the package is called `libpng`: mud add libpng
```

**Fix:** use the name in `help`, or look with `mud search`. A library that is not there can still be added [from its source](adding-libraries.md).

### The URL belongs to a library of the index

```text
error: the URL given for `myfmt` belongs to the index package `fmt`
  help: add it under that name: mud add fmt
```

**Cause:** the same library under two names would be built and linked twice.

**Fix:** use the index's name. For a fork, use that name with `--git <your url>`.

### The index has a lower version

```text
error: `fmt` asks for version 99 or higher, but the index has 12.2.1
```

```text
error: `spdlog` asks for `fmt` 99 or higher, but the index has 12.2.1
```

**Cause:** your `mud.toml`, or a library you use, asks for a version that the index does not have. `mud` has fetched the newest index before it says so. When that index needs a newer `mud`, it has kept an older copy: `mud doctor` tells you.

**Fix:** take the version from git: `fmt = { git = "...", tag = "..." }`.

### Tag not found

```text
error: `fmt`: tag `99.9` not found in https://github.com/fmtlib/fmt
  help: available tags: 0.10.0, 0.12.0, 0.8.0, ...
```

**Fix:** use a tag as the repository writes it. Often it is `v1.2.0`, not `1.2.0`.

### The pinned commit cannot be used

**Message:** `mud.lock` pins a library to a commit `which cannot be used`.

**Cause:** the tag was moved, the branch was rewritten, or somebody edited `mud.lock`.

**Fix:** find out which. Then `mud update <name>` pins what is there now.

### A URL with a password

```text
error: mud.toml:7: `dependencies.fmt.git` holds a user name or a password
```

**Fix:** take it out, and let git add it. See [Private repositories](dependencies.md#private-repositories).

### An archive unpacks to too much

**Message:** `it unpacks to over 250 times its size`

**Cause:** `mud` refuses an archive that could fill the disk: more than 20 GB, 2,000,000 files, or 250 times its own size.

**Fix:** if you trust the archive, build once with `MUD_UNPACK_LIMITS=off`.

### A download breaks off

```text
error: `zlib`: cannot download https://example.com/zlib.tar.gz: curl: (28) Operation too slow. Less than 1 bytes/sec transferred the last 60 seconds
  help: the connection broke off: check the network connection and try again
```

**Cause:** the connection was lost, or the server sent nothing for a minute. Nothing of the half download is kept.

**Fix:** run the command again. Behind a proxy, set `HTTPS_PROXY`.

### Behind a proxy

**Message:** `Could not resolve host: github.com`, though a browser finds it, or `The requested URL returned error: 407`

**Cause:** `mud` downloads with `git` and `curl`, which do not know the proxy that is set in Windows or macOS.

**Fix:** set `HTTPS_PROXY`, for example to `http://proxy.example.com:8080`. 407 means that the proxy asks for a name and a password: write `http://<name>:<password>@proxy.example.com:8080`, with `%40` for an `@` in them and `%25` for a `%`.

### A certificate is not trusted

```text
error: `zlib`: cannot fetch https://github.com/madler/zlib: unable to access 'https://github.com/madler/zlib/': SSL certificate problem: self signed certificate in certificate chain
  help: this machine does not trust the certificate it was shown: on a network that puts its own in place of the server's, set CURL_CA_BUNDLE to the file with that network's certificate, and run `git config --global http.sslCAInfo <file>` for git
```

**Cause:** the network of a company or a school reads encrypted traffic, and shows a certificate of its own for every server. `mud` downloads with `curl` and with `git`, and each has its own list of certificates.

**Fix:** ask for the file with that certificate (`.pem` or `.crt`) and give it to both, as `help` says. On Linux you can add it to the system instead, which both read: on Debian and Ubuntu, copy it to `/usr/local/share/ca-certificates/` and run `sudo update-ca-certificates`. On Windows, install it as a trusted root certification authority, and run `git config --global http.sslBackend schannel`, with which git reads the certificates of Windows as `curl` does. `mud doctor` then says `github.com answers`.

### The server refuses

**Message:** `The requested URL returned error: 403`, `401` or `429`

**Fix:** 429 means too many requests: wait some minutes. GitHub may answer 403 to those as well. Libraries that are built already need no network, so [keep the store in a cache](continuous-integration.md#what-to-cache) on a build server. Otherwise 401 and 403 mean that the server wants a [login](dependencies.md#private-repositories), or that a proxy does not let you through.

### `checksum mismatch`

**Cause:** the archive is not the one that was pinned: the download was damaged, or the publisher replaced the file.

**Fix:** run the command again. If it stays so, find out why the file changed before you change `sha256`.

### The disk is full, or mud's folder cannot be written

```text
error: cannot create folder /home/ada/.mud/projects: Permission denied
  help: mud keeps its files in /home/ada/.mud: make that folder and what is in it writable for you, or set MUD_HOME to another folder
```

**Fix:** as `help` says. After a full disk, free some space and run the command again; there is nothing to clean up.

## Building a library

When a library fails to build, `mud` prints the output of the failing step, and `help` names the log file with all of it, `~/.mud/build/<name>-<key>.log` (on Windows below `%LOCALAPPDATA%\mud`).

### Installs a shared library

```text
error: `shlib` installs a shared library: lib/libshlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; for the shared library itself, set `BUILD_SHARED_LIBS = true` there
```

**Fix:** find the option in the library's `CMakeLists.txt` and set it in `options`. `mud` turns off options whose names end in `SHARED` by itself, so this one is called something else, or the library has none. If the shared library is what you want, [ask for it](dependencies.md#use-a-shared-library).

### No default target to link

```text
error: `multi` has no default target to link; it exports multi::alpha, multi::beta
  help: choose in mud.toml: multi = { ..., targets = ["multi::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multi::alpha"]
```

**Fix:** list the targets you use in `targets`.

### No `CMakeLists.txt`

```text
error: `cdict` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build needs a `build` recipe, in mud.toml or in the library's own mud-package.toml
```

**Fix:** set `subdir`, or write a [recipe](adding-libraries.md#a-library-that-is-only-source-files).

### Installs nothing

```text
error: `noinst` installs nothing
  help: the library has no install rules, or they are behind an option
```

**Fix:** set the library's install option. Without one, write a [recipe](adding-libraries.md#a-library-that-is-only-source-files).

### Picked up a file from the machine

``error: `<name>` picked up <path> from the machine``

**Cause:** the library's build found a copy of something outside the store and used it.

**Fix:** add that library with `mud add`, so that it comes from the store, or turn the feature off in `options`.

### A header of the library itself is missing

**Cause:** often a git submodule that was not fetched.

**Fix:** set `submodules`, as `help` says when `mud` recognises this case.

### Builds on other systems only

``error: `<name>` requires `pthreads4w`, and the index builds `pthreads4w` on windows only``

**Fix:** turn off the feature that needs it, or guard the lookup with `if(WIN32)`.

### A recipe is refused

```text
error: `mk` would be built with the `commands` recipe of its own mud-package.toml, which MUD_NO_PACKAGE_COMMANDS refuses
```

**Fix:** write the recipe in your own `mud.toml`, or unset the variable.

### Two libraries ask for a third in different ways

**Message:** `ask for <name> in different ways`

**Fix:** say which one counts, with an entry for it in [`[overrides]`](manifest.md#overrides).

### A library in the store is damaged

**Message:** `a library in the store is damaged: delete <folder> and build again`

**Cause:** the linker cannot read a library that kept its size, which `mud` does not notice. A failing disk does that, or an interrupted copy. A file that is gone or cut short is made again without a question.

**Fix:** delete the folder that `help` names. On a build server, [delete the cache](continuous-integration.md#when-the-cache-is-damaged).

## Existing CMake projects

### A required package is missing

In an isolated build:

```text
error: `viewer` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]
```

In one that is not isolated:

```text
error: `miss` requires the CMake package `spdlog`, which CMake does not find on this machine
  help: install it, or take it from the index: mud add spdlog
```

**Fix:** run the `mud add` in `help`. When the index does not have the package, add it with `mud add <name> --git <url>`, list it in `from-machine`, or turn the feature off in `[cmake] options`.

### `Missing` lines

```text
     Missing `OpenSSL` (find_package, optional): mud add openssl
error: configuring `opt` failed
  help: mud answered `OpenSSL` "not found": mud add openssl
```

**Cause:** the project looked the package up as optional, got "not found", and then failed without it.

**Fix:** as above.

### A download was stopped

```text
error: configuring `dl` failed, and mud stopped a download it made: https://example.com/file.txt, at CMakeLists.txt:3
```

**Cause:** an isolated configure has no network, and the download gives no hash.

**Fix:** find an option of the project that turns the download off, set it in `[cmake] options`, and `mud add` the library it was for. If the project cannot do without, set `from-machine = ["*"]`.

### Something before `project()`

```text
error: `CMakeLists.txt:2` calls find_package() before project(), before mud's toolchain and hook are loaded
```

**Cause:** `mud` answers lookups from the first `project()` call on. The same error appears for lines that set the compiler, the toolchain file or search paths before it.

**Fix:** move the line below `project()`. A project that sets its own toolchain file can guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`. A build with `from-machine = ["*"]` does not have this rule.

### CMake is too old for the project

``error: `CMakeLists.txt` requires CMake <version> or newer, and mud's CMake is <version>``

**Fix:** install that version and set `MUD_CMAKE` to it.

### It fails after `mud add`

**Cause:** the store's copy differs from the machine's: it is static, and may be newer.

**Fix:** `mud remove <name>` goes back to the build that worked, and `help` names the library. If CMake says that a `_SHARED` property does not agree, a library left on the machine was built against the machine's copy: move that one as well.

## Compiling and linking

### A header of a known library is not found

```text
/home/ada/p1/src/main.cpp:1:10: fatal error: 'fmt/format.h' file not found
...
error: building `p1` failed
  help: `fmt/format.h` belongs to `fmt`: mud add fmt
```

**Fix:** run the command in `help`.

### A test has no `main`

```text
/usr/bin/ld: (.text+0x1b): undefined reference to `main'
...
error: building `p1` failed
  help: `test_parse` has no main(): doctest writes one where DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN is defined before its header is included
```

**Fix:** see [Tests](new-project.md#tests) for each test library. With `googletest` in a project from before the end of 2026, `mud update googletest` brings one. A file that several tests share, and that is no test itself, belongs in a folder of its own under `src/`.

### `LNK2038` or `__imp_` symbols on Windows

**Cause:** code for the DLL runtime (`/MD`) and for the static one (`/MT`) is linked together, or debug with release.

**Fix:** set [`msvc-runtime`](manifest.md#build) for the whole project. In a CMake project, give all targets that link libraries the same runtime.

### `LNK1104` for a library that is there

``LINK : fatal error LNK1104: cannot open file``, and then the path of a library in `mud`'s folder. A letter such as the `é` of `C:\Users\José` can look wrong in it.

**Cause:** on Windows, a long link command goes into a file, in which the linker does not read such letters as they were written. It happens in larger projects, when the name of the user, and so the path of `mud`'s folder, has one.

**Fix:** set `MUD_HOME` to a folder whose path has plain English letters only, such as `C:\mud`. The project's own folder can have any letters.

### `was ended by`

```text
error: `.mud/build/dev/bin/app` was ended by SIGSEGV (segmentation fault)
```

On Windows:

```text
error: `.mud/build/dev/bin/app` was ended by an access violation (0xC0000005)
```

**Cause:** the program did not end by itself: it used memory that is not its own, called itself without end, or stopped at a failed `assert` or an exception that nothing catches.

**Fix:** start it in a debugger, which stops at the line. In a project with its own CMake files on Windows, a debug build that fails an `assert` opens a window and waits for your answer, as it does without `mud`.

### Tests that register themselves do not run

**Cause:** the linker drops object files that nothing refers to. `mud` prevents this for your own library in your own tests, but not for a library you depend on.

**Fix:** refer to something in that file, or link the library whole in `build.cmake`.

## Warnings

A warning does not stop the build.

| Message contains | Meaning |
|---|---|
| `is damaged and is built again`, `is damaged and is fetched again` | Files were missing from `mud`'s folder, and `mud` has replaced them. If it comes back, look for a cleaning program that deletes there, or a failing disk |
| `the clock was set back since the last build` | `mud` built the project from the start, since the times of the files could not be trusted |
| `is in [overrides], but nothing in the dependency graph uses it` | The override has no effect. Check the name, or delete it |
| `outside this project's repository` | A `path` dependency that another machine will not have |
| `the project still takes it from this machine` | The project names the machine's copy in a way `mud` cannot redirect |
| `nothing in the project's build uses it` | The library is in `mud.toml`, and the project's CMake never uses it |
| `keeps files in Git LFS` | The library's large files are missing. If the build needs them, use an archive |
| `looked for libraries this machine does not have` | On Linux, a library was built without what needs those system packages. Install them and build again |
| `before project(), where mud cannot answer it` | An optional lookup before `project()` was answered "not found" |

`Waiting for another mud process` is not an error: commands in one project take turns. After a `mud` that was killed, it lasts until what that one was running has ended.

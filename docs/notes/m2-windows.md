# Windows: what milestone 2 has to change

Collected from the milestone 0 work and its code review. Each item is a place where the current design, not just a missing `#ifdef`, does not work on Windows. Items marked **[done]** are fixed on the `windows` branch; what was learned doing them is under each one and in [What the port learned](#what-the-port-learned).

## Interfaces that must grow

- **[done] `Compiler` has nowhere to carry the MSVC environment.** `cl.exe` only works under Ninja with the variables `vcvarsall.bat` sets (`INCLUDE`, `LIB`, `PATH` and others). `Compiler` needs that captured environment and the Windows SDK version, and `make_profile` must fill `msvc_runtime` and `windows_sdk`.
  - `Compiler::environment` holds the captured environment; `sdk_version` holds the Windows SDK version. `build_environment(const Compiler&)` returns it, and the driver passes it to every CMake run. On Windows the driver detects the compiler before every build, not only before a configure, because `cmake --build` needs the same environment.
- **[done] Environment maps are case-sensitive.** `Command::env` and `base_env` are `std::map<std::string, std::string>`. Windows treats `Path` and `PATH` as one variable, so the map needs a case-insensitive comparison there.
  - The header types stay as they are. `process.cpp` merges `base_env` and `env` into a case-insensitive map before it builds the environment block, so `Path` in one and `PATH` in the other are one variable, and the later one wins.

## Behaviour that differs

- **[done] `util/process` has no Windows implementation.** It stops the build with `#error`.
  - `CreateProcessW` with no shell. Arguments are quoted for `CommandLineToArgvW`, except for `cmd.exe`, which parses its own command line and gets them as they are. Only the three standard handles are inherited (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`), so a pipe left open in another child cannot hold a capture open. stderr is read on a second thread. A program name without an extension is looked up with `.exe` first.
- **[done] Paths outside ASCII.** `fetch.cpp` passes narrow `.string()` paths to miniz, which reads them as UTF-8; `fs.cpp` reads the environment with narrow `getenv`. A user folder with non-ASCII characters breaks both. Use UTF-8 or wide calls at every OS boundary.
  - `mud.exe` and `mud_unit.exe` carry an application manifest (`src/utf8.manifest`) that sets the active code page to UTF-8 and allows long paths, so every narrow API, `path::string()` and the C runtime use UTF-8. Process creation, the environment and error messages use the wide calls (`util/win32.hpp`). The console code page is not changed: text written to a console that is not set to UTF-8 still shows wrongly.
- **[done] Renames fail while a virus scanner or indexer holds the file.** `fs.cpp` and `tools.cpp` rename once. They need a short retry loop on Windows.
  - `rename_path` in `util/fs.hpp` retries for about a second on access, sharing and lock violations. Every rename in `src/` uses it.
- **[done] `tar` and drive letters.** GNU `tar` (from Git or MSYS) reads `C:\...` as a remote host unless given `--force-local`.
  - mud runs `%SystemRoot%\System32\tar.exe` (bsdtar, in Windows since 10 1803), which takes drive letters, instead of whichever `tar` is first on `PATH`. Its listing ends lines with `\r\n`. (Replaced by `cmake -E tar`; see the next item.)
- **[done] Names outside ASCII in tar archives.** bsdtar reads the names in ustar and GNU headers in the system's code page, not as UTF-8, so a folder such as `café` was created under another spelling (Boost's `utf8-test-ßµ™∃` is one).
  - Tried first: `--options hdrcharset=UTF-8`. bsdtar then reads the name correctly, but still needs it in the system's code page for itself, and skips an entry whose name that code page cannot hold (`Archive entry has empty or unreadable filename ... skipping`; `∃` is not in code page 1252), so Boost failed to unpack.
  - mud unpacks tar archives on Windows with `cmake -E tar` instead. `System32\tar.exe` is left only for unpacking without a CMake, which is installing CMake itself (a zip on Windows) and the unit tests that do that with a tar fixture. `cmake.exe` runs with UTF-8 as its code page and reads names as UTF-8 (CMake's default since March 2026, and the code page's before), and it reads gzip, xz and bzip2. It does not refuse an entry written through a symbolic link the archive made, as tar does, so mud also reads the verbose listing (`tvf`, where a link's line starts with `l`) and refuses such an entry itself, comparing names without regard to case. A name that is not valid UTF-8 makes the unpacking fail with CMake's error, not crash mud.
  - Not chosen: unpacking tar archives in-process, as zip archives are with miniz. It needs xz and bzip2 readers, which mud does not bundle.
- **[done] Error text from file streams.** `fs.cpp` and `hash.cpp` report `errno` after a stream failure, which the MSVC runtime does not reliably set.
  - When `errno` is 0 they report `GetLastError()`.
- **[done] Executables from zip archives.** The check that a managed tool is executable uses Unix permission bits.
  - It uses `find_program`, which on Windows checks that the file exists (with `.exe` added when the name has no extension).

## Build output

- **Shared libraries export nothing.** `add_library(<pkg> SHARED ...)` with no export annotations produces a DLL with no import library, so nothing can link it. Decide the policy (`WINDOWS_EXPORT_ALL_SYMBOLS`, or generated export macros) and write it into the generated-CMake contract.
- **Object paths are about twice the usual length**, because sources live outside `.mud/gen/`. This will hit the 260-character limit. Candidate: CMake's short intermediate-directory strategy.
- **[done] The MSVC runtime setting is ignored by old libraries.** `CMAKE_MSVC_RUNTIME_LIBRARY` needs policy CMP0091, which a dependency with a pre-3.15 minimum does not enable. The toolchain file needs a policy default.
  - The toolchain file sets `CMAKE_POLICY_DEFAULT_CMP0091 NEW`. Not yet tested against such a dependency.

## Tests

- **[partly done]** The unit tests for `util` and `toolchain` use `/bin/sh`, `fork`, pseudo-terminals and Unix permissions throughout. They need Windows equivalents, not just skips.
  - `mud_unit.exe` stands in for `fork`: `mud_unit --child <name> <args>` runs a body registered with `TEST_CHILD` (`tests/unit/util/test_support.hpp`). The process and file lock tests have Windows counterparts built on it (`process_windows_test.cpp`, `filelock_test.cpp`).
  - It also stands in for shell-script compilers and tools: `test::stand_in` hard-links (or copies) `mud_unit.exe` to the path wanted and writes the body and its arguments beside it in a `.child` file. The compiler detection tests (`compiler_test.cpp`), the downloaded tools (`tools_test.cpp`) and the driver's fake cmake, ctest, ninja and programs (`driver_test.cpp`) have Windows counterparts built on it; the POSIX build environment tests have theirs in `msvc_test.cpp`.
  - The multi-process store tests and `source_test.cpp` have Windows counterparts built on `TEST_CHILD`.
  - A test of something with no Windows meaning is marked `test::unix_only`, with the reason in a comment beside it: Linux platform roots and `.so` names (`platform_test.cpp`, two cases of `hook_test.cpp`), POSIX header and program paths (two cases of `checks_test.cpp`), pkg-config's `:`-separated search path (`intercept_test.cpp`), a shell-script interpreter (`interpreter_dirs`), and a file name holding a newline (`generate_test.cpp`). `log_test.cpp` has no pseudo-terminal on Windows, so the terminal colour tests only run elsewhere. Unix permission bits and shell scripts have no Windows meaning: those checks in `fetch_test.cpp` and `tools_test.cpp`, and `find_python` (mud passes no Python to CMake on Windows), are left out there. Windows reads `..` before it follows a link (`link\..` is the link's own folder), so `home_dir` and the archive tests expect that there.
  - The end-to-end tests of dependencies run on Windows. Skipped there: `commands` recipes (refused by design), a `.pc` file name holding a newline, and a fake old `cmake` that is a shell script. `test_network.py` (`mud add fmt` and `spdlog` from the built-in index, then `mud build` and `mud run`) runs in a step of the Windows CI job with `MUD_TEST_NETWORK=1`.

## Dependencies

- **[done] Dependencies build on Windows** with MSVC, `cmake` and `sources` recipes alike; `commands` is refused ([backends.md](../contracts/backends.md)).
  - What made it work: the probe and the leak checks get the MSVC environment (`build_environment(compiler)`); the platform roots are the Windows SDK, `SystemRoot` and the folders `INCLUDE`, `LIB` and `LIBPATH` name outside the toolset, and the compiler roots are the toolset (`VCToolsInstallDir`); the installed-files and cache checks read drive-letter paths (`C:/`, `C:\`), joined to flags as `-I`, `-isystem` or MSVC's `/I`; a cache entry names a program when it ends in `.exe`, `.com`, `.bat` or `.cmd`; the install prefix and vendored source folders given to a dependency's configure use forward slashes.
  - Debug and Release: with the MSVC runtime the two cannot be linked together, so a dependency of a `dev` project is built `Debug` (`/MDd`), not `RelWithDebInfo`, and the build key's profile records `build_type` and `msvc_runtime`.
  - Installing: a dependency is installed straight into its entry's final path, with no `DESTDIR` (store.md, "Building an entry"). With `DESTDIR`, CMake's own install rules worked (it drops the prefix's drive: `<stage>/Users/...`), but an install script that writes `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}` itself got two drives in one path (`C:/stageC:/prefix`): Catch2 failed, and Qt only built with its SBOM turned off. The metadata file already marks a complete entry, so the staging folder was not needed for that; files outside the prefix are found in `install_manifest.txt`, after they are written. Linux and macOS keep `DESTDIR`.
  - Not handled by mud, because neither is a pattern: tidy-html5 names `${PROJECT_BINARY_DIR}/<name>.dir/Debug/<name>.pdb` in a plain `install(FILES)`, a path only the Visual Studio generators write (the usual form, `install(FILES $<TARGET_PDB_FILE:...> OPTIONAL)`, names whatever file the generator in use writes); bullet3 installs no CMake targets and no `.pc` file with MSVC, so there is nothing to build a package from. Both need the library or an index entry changed.
  - `git` is the one on `PATH` (Git for Windows); tar archives are unpacked with `cmake -E tar`.
  - MSVC leaves `__cplusplus` at `199711L` without `/Zc:__cplusplus`; `mud` does not add the flag, so code that checks the standard must read `_MSVC_LANG` (the `basic-cpp` fixture does).
  - CMake's `file(WRITE)` ends lines with `\r\n` on Windows: the hook's stubs and `requests.json` have them, and mud's readers accept both.
- **Known: a `find_package` argument holding a backslash fails inside the hook** when the calling project's `CMP0219` (CMake 4.4) is not `NEW`. The dependency provider is a macro, so CMake substitutes its arguments as text and reads `\U` in `C:\Users` as an escape (`Invalid character escape '\U'`). The policy is read where the provider is called, in the project, so the hook cannot set it. Paths CMake makes use forward slashes, so this needs a path from the environment or the command line, such as `PATHS $ENV{SOME_SDK}`. Fixing it means a function provider that copies the variables `find_package` changed back to the caller's scope.

## What the port learned

- **Finding MSVC.** `vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json -utf8` finds the install; `vcvarsall.bat x64` (or `arm64`) is run once through `cmd /d /s /u /c`, so `set` prints UTF-16, from a small fixed environment (`windows_base_environment`), so that the user's shell does not leak into the result. The captured environment is cached in `<home>/toolchain/msvc-<key>.json`, keyed by install path, version and architecture, and captured again when its `VCToolsInstallDir` no longer exists.
- **Telling `cl` from `clang-cl`.** Both are asked to preprocess a probe file (`<home>/toolchain/msvc-probe.c`) with `/nologo /EP`; the probe prints `_MSC_FULL_VER` and `_MSC_BUILD`, or `__clang_major__` and friends. `CC`/`CXX` choose the compiler; otherwise `cl.exe` under `VCToolsInstallDir` is used.
- **The toolchain file on Windows** also names `CMAKE_RC_COMPILER` and `CMAKE_MT` from `WindowsSdkVerBinPath`, so that CMake does not search a `PATH` that may hold another SDK.
- **`msvc_runtime`** is `MDd` for Debug and `MD` otherwise; `windows_sdk` is the SDK version from `WindowsSDKVersion`.
- **File locks** use `LockFileEx` on the byte at offset `0x7fffffff`, with a handle that is not inherited. Windows locks are mandatory, so a lock on the first byte would make the file unreadable to everyone else; that byte lies past the end of any lock file. Windows releases the lock when the holding process dies, as `flock` does.
- **`mud` home** is `%LOCALAPPDATA%\mud`, as toolchain.md says.
- **What counts as a program.** On Windows `find_program` accepts a file named `.exe` or `.com`, and adds `.exe` to a name without it; any other file is "not an executable file", as one without the executable bit is elsewhere.
- **System error text.** Windows' messages start with a capital and end with a full stop. `os_message` (`util/fs.hpp`) gives every `std::error_code` mud reports the form `cli.md` asks for.
- **Line endings.** `.gitattributes` checks every text file out with LF, so that golden files and fixtures compare byte for byte on Windows.
- **Paths from CMake.** CMake may write a path in `CMakeCache.txt` in another case than mud does; on Windows the check for a moved project compares them without regard to case.
- **The test harness** needs `<ostream>` wherever doctest prints a `std::string_view`; libstdc++ and libc++ include it from `<string_view>`, the MSVC library does not.
- **Executable names.** CMake names an executable `<name>.exe` on Windows, so in wrapped mode `--bin` also matches the file name without its `.exe`.

# Compilers and platforms

Two compilers matter to `mud`, and this page is about the second:

- **The compiler that builds `mud` itself.** `mud` is C++23. CI builds it on every change with Apple Clang, GCC 13, Clang 19 (an older Clang cannot use `std::expected` from libstdc++) and MSVC from Visual Studio 2026. Most users get a prebuilt binary and never meet this one.
- **The compiler a project is built with.** `mud` finds it ([toolchain.md](contracts/toolchain.md), "Compiler detection"), names it in the toolchain file of the project and of every dependency, and puts its identity into the store's build keys. That compiler is whatever the user has, so `mud` has to work with the popular compilers in the versions people really use. The rest of this page covers it.

## How this is measured

The weekly **Compilers** workflow ([`.github/workflows/compilers.yml`](../.github/workflows/compilers.yml), Mondays and on demand) builds `mud` once per system and then runs the compiler subset, [`tests/e2e/test_compilers.py`](../tests/e2e/test_compilers.py), once for each compiler listed in [`tests/e2e/compilers.json`](../tests/e2e/compilers.json). [`tests/e2e/compiler_setup.sh`](../tests/e2e/compiler_setup.sh) installs or finds each compiler.

The subset covers the paths that depend on the compiler:

| Test | What it checks |
|---|---|
| `detects_the_compiler` | What `mud -v` says it detected (id, version, standard library, `cl`-style or GCC-style) agrees with what CMake found, and with what the entry expects |
| `application`, `library` | `mud new` (with and without `--lib`), `build`, `run`, `test` |
| `c_project` | A C project, `c = 17` |
| `profiles_and_warning_flags` | `dev` and `release` give the compiler their build types' flags; every warning flag `mud` passes (`warnings = "all"`, as errors) is one the compiler knows |
| `sources_recipe` | A dependency built from a `sources` recipe |
| `fmt_from_the_index`, `spdlog_with_its_own_dependency` | `mud add fmt` and `mud add spdlog` from the built-in index, built from source |
| `switching_compiler_builds_a_second_store_entry` | Another compiler in the same project builds a second store entry and never reuses the first |
| `newest_language_standard` | `cpp = 23` and `cpp = 26`: a compiler without them must fail with CMake's message about the standard |

To run the subset on your own machine, with the compiler `CC` and `CXX` name (see the file's docstring for the other variables):

```
python3 tests/e2e/run.py --mud build/mud --file test_compilers.py
```

The table below is generated from the workflow's results: download the `result-*` artifacts of a run (`gh run download <run> --pattern 'result-*' --dir results`) and run `python3 tests/e2e/compilers.py table results docs/compilers.md`.

## Results

"Works" means every test of the subset passed. A compiler marked "not on the runner" was not there to test that week.

<!-- results:begin -->

From the Compilers workflow, run 50665170406 (2026-12-20). Regenerate with `tests/e2e/compilers.py table`.

| System | Compiler | Detected by mud | Newest standard | Result | Notes |
|---|---|---|---|---|---|
| Alpine x86_64, musl (container) | Clang | Clang 23.1.6, libstdc++ | C++26 | works |  |
| Alpine x86_64, musl (container) | GCC | GNU 15.2.0, libstdc++ | C++26 | works |  |
| Arch Linux x86_64 (container) | Clang, newest | Clang 23.1.7, libstdc++ | C++26 | works |  |
| Arch Linux x86_64 (container) | Clang, newest, libc++ | Clang 23.1.7, libc++ | C++26 | fails: fmt_from_the_index, spdlog_with_its_own_dependency | CXX is a wrapper that adds -stdlib=libc++. fmt 12 builds a C++20 module of itself, which this compiler does not compile (libc++ 23, `std::atomic_flag`): see "Known limits" |
| Arch Linux x86_64 (container) | GCC, newest | GNU 16.2.1, libstdc++ | C++26 | works |  |
| Ubuntu 22.04 x86_64 | Clang 14 | Clang 14.0.0, libstdc++ | C++23 | works |  |
| Ubuntu 22.04 x86_64 | Clang 15 | Clang 15.0.7, libstdc++ | C++23 | works |  |
| Ubuntu 22.04 x86_64 | GCC 10 | GNU 10.5.0, libstdc++ | C++20 | works |  |
| Ubuntu 22.04 x86_64 | GCC 11 | GNU 11.4.0, libstdc++ | C++23 | works |  |
| Ubuntu 22.04 x86_64 | GCC 12 | GNU 12.3.0, libstdc++ | C++23 | works |  |
| Ubuntu 22.04 x86_64 | GCC 9 | GNU 9.5.0, libstdc++ | C++20 | works |  |
| Ubuntu 24.04 x86_64 | Clang 16 | Clang 16.0.6, libstdc++ | C++23 | works |  |
| Ubuntu 24.04 x86_64 | Clang 17 | Clang 17.0.6, libstdc++ | C++26 | works |  |
| Ubuntu 24.04 x86_64 | Clang 18 | Clang 18.1.3, libstdc++ | C++26 | works |  |
| Ubuntu 24.04 x86_64 | Clang 19 | Clang 19.1.1, libstdc++ | C++26 | works |  |
| Ubuntu 24.04 x86_64 | Clang 20 (apt.llvm.org) | Clang 20.1.8, libstdc++ | C++26 | works |  |
| Ubuntu 24.04 x86_64 | Clang, newest (apt.llvm.org) | Clang 22.1.8, libstdc++ | C++26 | works |  |
| Ubuntu 24.04 x86_64 | Clang, newest, libc++ (apt.llvm.org) | Clang 22.1.8, libc++ | C++26 | works | CXX is a wrapper that adds -stdlib=libc++ |
| Ubuntu 24.04 x86_64 | GCC 13 | GNU 13.3.0, libstdc++ | C++23 | works |  |
| Ubuntu 24.04 x86_64 | GCC 14 | GNU 14.2.0, libstdc++ | C++26 | works |  |
| macOS 15 arm64 | Apple Clang (default Xcode) | AppleClang 17.0.0, libc++ | C++26 | works |  |
| macOS 15 arm64 | Apple Clang (oldest Xcode on the runner) | AppleClang 16.0.0, libc++ | C++26 | works | DEVELOPER_DIR |
| macOS 15 arm64 | Homebrew GCC | GNU 16.2.0, libstdc++ | C++26 | works |  |
| macOS 15 arm64 | Homebrew LLVM Clang | Clang 23.1.7, libc++ | C++26 | fails: fmt_from_the_index, spdlog_with_its_own_dependency | fmt 12 builds a C++20 module of itself, which this compiler does not compile (libc++ 23, `std::atomic_flag`): see "Known limits" |
| macOS 15 x86_64 | Apple Clang (default Xcode) | AppleClang 17.0.0, libc++ | C++26 | works |  |
| macOS 26 arm64 | Apple Clang (default Xcode) | AppleClang 21.0.0, libc++ | C++26 | works |  |
| Windows Server 2022 x64 | MSVC (default Visual Studio) | MSVC 19.44.35230.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2022 x64 | MSVC, older toolset | MSVC 19.29.30159.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2022 x64 | MinGW-w64 GCC (C:\mingw64) | GNU 14.2.0, libstdc++ | C++26 | works |  |
| Windows Server 2025 x64 | MSVC (default Visual Studio) | MSVC 19.52.37032.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2025 x64 | MSVC, older toolset | MSVC 19.29.30159.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2025 x64 | MSYS2 UCRT64 GCC | GNU 16.2.0, libstdc++ | C++26 | works |  |
| Windows Server 2025 x64 | MinGW-w64 GCC (C:\mingw64) | GNU 15.2.0, libstdc++ | C++26 | fails: fmt_from_the_index, spdlog_with_its_own_dependency | fmt 12 builds a C++20 module of itself, which this compiler does not compile (MinGW's `gthr-default.h`): see "Known limits" |
| Windows Server 2025 x64 | clang++, GNU-style driver, MSVC target | Clang 23.1.3, msvc | C++26 | works |  |
| Windows Server 2025 x64 | clang-cl (LLVM) | Clang 23.1.3, msvc, cl-style | C++26 | works |  |
| Windows Server 2025 x64 | clang-cl (Visual Studio) | Clang 22.1.3, msvc, cl-style | C++26 | works |  |
| Debian x86_64 (`gcc` image) | GCC, newest release, in /usr/local | GNU 16.2.0, libstdc++ | C++26 | works |  |

<!-- results:end -->

## Minimum versions

What the results support. Versions older than the oldest tested were not tried and are not claimed. Which standards a compiler gets also depends on the CMake that runs it: CMake 4.1 knows no C++26 for Apple Clang 21, the runners' newer CMake does, and CMake knows none for MSVC yet.

| Compiler | Oldest tested and working | Newest tested and working | `cpp = 23` from | `cpp = 26` from |
|---|---|---|---|---|
| GCC (Linux, glibc) | 9 | 16.2 (Arch, the `gcc` image) | GCC 11 | GCC 14 |
| GCC (Alpine, musl) | 15.2 (Alpine 3.22's) | 15.2 | yes | yes |
| Clang with libstdc++ (Linux) | 14 | 23.1 (Arch) | Clang 14 | Clang 17 |
| Clang with libc++ (Linux) | 22.1 (apt.llvm.org) | 22.1; 23.1 builds the subset but not fmt | yes | yes |
| Clang (Alpine, musl) | 23.1 | 23.1 | yes | yes |
| Apple Clang | 16.0 (Xcode 16 on macOS 15) | 21.0 (Xcode 26 on macOS 26) | yes | yes, with CMake newer than 4.1 |
| Homebrew GCC (macOS arm64) | 16.2 | 16.2 | yes | yes |
| Homebrew LLVM Clang (macOS arm64) | 23.1, except fmt | | yes | yes |
| MSVC | 19.29 (the Visual Studio 2019 toolset, v142, inside Visual Studio 2022 and 2026) | 19.52 (Visual Studio 2026) | 19.29 | not known to CMake |
| clang-cl | 22.1 (Visual Studio 2026's own) | 23.1 (LLVM) | yes | yes |
| Clang's own driver targeting MSVC | 23.1 | 23.1 | yes | yes |
| MinGW-w64 GCC | 14.2 (`C:\mingw64` on Windows Server 2022) | 16.2 (MSYS2 UCRT64); 15.2 (`C:\mingw64`) builds the subset but not fmt | yes | yes |

Not tested: Homebrew's LLVM and GCC on Intel Macs. Homebrew no longer ships prebuilt packages for them there and compiles both from source, which takes longer than the job's hour.

## Build keys: which compilers count as one platform

A store entry's build key holds the profile ([toolchain.md](contracts/toolchain.md), "Build profile"): the system and architecture, the C++ and C compilers' id, version and front end (`gnu` or `msvc`) with a hash of each one's predefined macros and of its file, the standard library, the build type and, with MSVC's library, the MSVC runtime and the Windows SDK. Two compilers that differ in any of these never share an entry; the switching test checks this for every compiler above.

On Windows that gives three kinds of build:

- **MSVC's ABI with `cl`'s command line**: `cl.exe` (id `MSVC`) and `clang-cl` (id `Clang`). Both use MSVC's standard library and runtime, so their libraries could be linked together, but `mud` does not share entries between them: the compiler id and version are in the key.
- **MSVC's ABI with the GCC-style driver**: Clang's own `clang++.exe` targeting MSVC (id `Clang`, front end `gnu`, standard library `msvc`). It runs in Visual Studio's environment like the two above and gets the MSVC runtime setting; the front end keeps its entries apart from `clang-cl`'s.
- **MinGW-w64**: GCC (or Clang) targeting MinGW (standard library `libstdc++` or `libc++`, no MSVC runtime, no Windows SDK). It needs no Visual Studio. Its entries are apart from every MSVC build because the compiler and the standard library differ. They are not apart from each other by C runtime: see the next section.

## MinGW as a full target (design, not done)

The subset works with MinGW-w64 GCC, but four things stand between that and a supported target. (1) The profile does not record the C runtime, so MSYS2's UCRT64 GCC and an MSVCRT-based MinGW GCC of the same version would share store entries that cannot be linked together; the profile needs a `libc` field, read from the probe's macros (`_UCRT` for MinGW, and the same field would close the glibc/musl gap on Linux). (2) Programs built with MinGW GCC load `libstdc++-6.dll`, `libgcc_s_seh-1.dll` and `libwinpthread-1.dll` at run time; `mud run` and `mud test` find them only when MinGW's `bin` is on the user's `PATH`. Either `mud` links those statically by default for MinGW (`-static-libgcc -static-libstdc++`, and static winpthread), or it adds the compiler's folder to the environment of the programs it starts. (3) The leak checks take the compiler's root (`C:\msys64\ucrt64`) as an allowed root, and in MSYS2 that folder also holds every library installed with `pacman`, so a dependency that picks one up is not caught; MSYS2's prefix needs to be a platform root with the ignored-prefix treatment, as `/usr/local` is. (4) The toolchain file names no resource compiler (`windres`), and nothing in the index or the library corpus has been built with MinGW. Library naming is not a problem: the checks already accept `lib<name>.a`, `.dll.a` and `.dll`.

## Known limits

- **libc++ on Linux.** `mud` passes none of the user's flags to the compiler, so `-stdlib=libc++` cannot come from `CXXFLAGS`. Point `CXX` at a wrapper (`exec clang++ -stdlib=libc++ "$@"`) or put `-stdlib=libc++` in a `clang++.cfg` beside the compiler (Clang 16 and later read it).
- **C++20 modules in dependencies.** fmt 12 builds a C++20 module of itself whenever CMake is 3.28 or newer and the compiler is GCC 15, Clang 16, or MSVC 19.34 or newer. CMake then needs `clang-scan-deps`, which Ubuntu's `clang-N` package and Alpine's `clang` do not include (install `clang-tools-N`, or `clang-extra-tools`). In run 50665170406 above, that module failed with libc++ 23 (Arch, Homebrew: `std::atomic_flag`) and with MinGW-w64 GCC 15.2 on Windows Server 2025 (`gthr-default.h`). The library itself builds; `registry/fmt.toml` now sets `FMT_MODULE = false` (added after run 50665170406) so those failures no longer occur with the current index.
- **Clang on Windows must be new enough for Visual Studio's library.** The MSVC standard library refuses a Clang it was not made for (`error STL1000: Unexpected compiler version, expected Clang 22 or newer` with Visual Studio 2026). That is between the two installs; `mud` passes it on.
- **An older MSVC toolset** is chosen by pointing `CC` and `CXX` at its `cl.exe` (`...\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64\cl.exe`); `mud` then sets up that toolset's environment. A `cl.exe` from another Visual Studio install works the same way.
- **Alpine and other musl systems.** `mud`'s own CMake and Ninja downloads are glibc programs: set `MUD_CMAKE` and `MUD_NINJA` to the system's. Alpine's default `ninja` is samurai, which lacks `ninja -t deps`; install `ninja-is-really-ninja`. The profile does not record the C library ([toolchain.md](contracts/toolchain.md), "Known gap on Linux").
- **The compiler must build for the machine it runs on.** The profile's system and architecture are the host's; a compiler that targets something else (an i686 MinGW, an x86-64 Homebrew under Rosetta on Apple Silicon) is not detected as such.
- **A standard the compiler does not have** stops the configure, and `mud` says so instead of printing CMake's output: ``error: `cpp = 26` in mud.toml asks for C++26, which GNU 9.5.0 cannot build (or CMake 4.5.1 does not know how)``, with the help to lower `cpp` or set `CXX` to a newer compiler. In a wrapped project CMake's own message is shown.

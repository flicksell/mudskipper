# Supported compilers

The compilers that build projects with `mud`, how to choose one, and what to know about some of them. The compiler that builds `mud` itself is another matter: see [Getting started](getting-started.md#build-mud-from-source).

## Versions

CI builds projects with these compilers every week. The table has the oldest and the newest version of each. Older versions may work.

| Compiler | Oldest | Newest | `cpp = 23` from | `cpp = 26` from |
|---|---|---|---|---|
| GCC on Linux | 9 | 16.2 | 11 | 14 |
| Clang on Linux, with libstdc++ | 14 | 23.1 | 14 | 17 |
| Clang on Linux, with libc++ | 22.1 | 23.1 | yes | yes |
| Apple Clang | 16 (Xcode 16) | 21 (Xcode 26) | yes | yes |
| Homebrew GCC, macOS arm64 | 16.2 | 16.2 | yes | yes |
| Homebrew LLVM, macOS arm64 | 23.1 | 23.1 | yes | yes |
| MSVC | 19.29 (the Visual Studio 2019 toolset) | 19.52 (Visual Studio 2026) | 19.29 | no |
| `clang-cl` | 22.1 | 23.1 | yes | yes |
| Clang on Windows, `clang++` for MSVC | 23.1 | 23.1 | yes | yes |
| MinGW-w64 GCC | 14.2 | 16.2 | yes | yes |

"Yes" means that every version in the table has it. When a compiler lacks the standard you ask for, the build stops and says so. Lower `cpp`, or choose a newer compiler.

## Choose a compiler

Set `CC` and `CXX`:

```sh
CC=gcc-14 CXX=g++-14 mud build
```

In PowerShell, for as long as the window is open:

```powershell
$env:CC = "C:\Program Files\LLVM\bin\clang-cl.exe"
$env:CXX = $env:CC
mud build
```

Without them, `mud` uses Apple's compiler on macOS, `cc` and `c++` on Linux, and the newest Visual Studio on Windows. `mud doctor` shows which one that is.

Your project and all its libraries are built with the same compiler. Changing it builds the libraries again for the new one. Both builds stay in the store, so changing back costs nothing.

An older MSVC toolset is chosen by the path of its `cl.exe`, for example `...\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64\cl.exe`, for both variables. `mud` then uses that toolset's headers and libraries. `cl` alone works in a Visual Studio prompt only: elsewhere it is not on `PATH`, and with neither variable set `mud` finds it by itself.

## Known limits

- **A compiler in `CC` and `CXX` has to build for the machine it runs on.** One for another system is named in a [toolchain file](cross-platform.md#build-for-another-system).
- **libc++ on Linux:** an isolated build does not see `CXXFLAGS`, so `-stdlib=libc++` has to be part of the compiler. Set `CXX` to a script with `exec clang++ -stdlib=libc++ "$@"`.
- **Clang on Windows** must be new enough for the installed Visual Studio, whose standard library refuses an old one with `error STL1000: Unexpected compiler version`.
- **The C++20 module of `fmt`** does not compile with libc++ 23 or with some MinGW-w64 compilers. The index leaves it out (`FMT_MODULE = false`), and `fmt` works with them. Setting the option to `true` brings the failure back, and also needs `clang-scan-deps` with Clang.
- **MinGW-w64:** programs find `libstdc++-6.dll` and the like only when MinGW's `bin` folder is on your `PATH`. Do not share one `MUD_HOME` between a UCRT and an MSVCRT build of the same GCC version, because `mud` does not tell them apart. Libraries installed with MSYS2's `pacman` are not kept out of a build. CI does not build the index with MinGW.
- **musl:** `mud` does not record which C library a store was built with. Do not share a `MUD_HOME` between a musl and a glibc system.

## What CI builds

With each compiler, CI builds and runs an application, a library with a test and a C project, in both profiles, with `fmt` and `spdlog` from the index. "Works" means that all of it did.

Apple Clang 21 on macOS 26 is not in this run, whose job for it was cancelled. It worked in [the run before](https://github.com/flicksell/mudskipper/actions/runs/50665170406), of 2026-12-20.

<!-- results:begin -->

From the Compilers workflow, run 50809094151 (2026-12-21). Regenerate with `tests/e2e/compilers.py table`.

| System | Compiler | Detected by mud | Newest standard | Result | Notes |
|---|---|---|---|---|---|
| Alpine x86_64, musl (container) | Clang | Clang 23.1.6, libstdc++ | C++26 | works |  |
| Alpine x86_64, musl (container) | GCC | GNU 15.2.0, libstdc++ | C++26 | works |  |
| Arch Linux x86_64 (container) | Clang, newest | Clang 23.1.7, libstdc++ | C++26 | works |  |
| Arch Linux x86_64 (container) | Clang, newest, libc++ | Clang 23.1.7, libc++ | C++26 | works | CXX is a wrapper that adds -stdlib=libc++. fmt 12 builds a C++20 module of itself, which this compiler does not compile (libc++ 23, `std::atomic_flag`): see "Known limits" |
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
| macOS 15 arm64 | Homebrew LLVM Clang | Clang 23.1.7, libc++ | C++26 | works | fmt 12 builds a C++20 module of itself, which this compiler does not compile (libc++ 23, `std::atomic_flag`): see "Known limits" |
| macOS 15 x86_64 | Apple Clang (default Xcode) | AppleClang 17.0.0, libc++ | C++26 | works |  |
| Windows Server 2022 x64 | MSVC (default Visual Studio) | MSVC 19.44.35230.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2022 x64 | MSVC, older toolset | MSVC 19.29.30159.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2022 x64 | MinGW-w64 GCC (C:\mingw64) | GNU 14.2.0, libstdc++ | C++26 | works |  |
| Windows Server 2025 x64 | MSVC (default Visual Studio) | MSVC 19.52.37032.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2025 x64 | MSVC, older toolset | MSVC 19.29.30159.0, msvc, cl-style | C++23 | works |  |
| Windows Server 2025 x64 | MSYS2 UCRT64 GCC | GNU 16.2.0, libstdc++ | C++26 | works |  |
| Windows Server 2025 x64 | MinGW-w64 GCC (C:\mingw64) | GNU 15.2.0, libstdc++ | C++26 | works | fmt 12 builds a C++20 module of itself, which this compiler does not compile (MinGW's `gthr-default.h`): see "Known limits" |
| Windows Server 2025 x64 | clang++, GNU-style driver, MSVC target | Clang 23.1.3, msvc | C++26 | works |  |
| Windows Server 2025 x64 | clang-cl (LLVM) | Clang 23.1.3, msvc, cl-style | C++26 | works |  |
| Windows Server 2025 x64 | clang-cl (Visual Studio) | Clang 22.1.3, msvc, cl-style | C++26 | works |  |
| Debian x86_64 (`gcc` image) | GCC, newest release, in /usr/local | GNU 16.2.0, libstdc++ | C++26 | works |  |

<!-- results:end -->

# Supported compilers

`mud` uses the compiler you have: Apple's on macOS, `cc` and `c++` on Linux, and the newest Visual Studio on Windows. `mud doctor` shows which one that is. This page shows how to choose another, and which versions work.

## Choose a compiler

Set `CC` for C and `CXX` for C++:

```sh
CC=gcc-14 CXX=g++-14 mud build
```

In PowerShell, this lasts until you close the window:

```powershell
$env:CC = "C:\Program Files\LLVM\bin\clang-cl.exe"
$env:CXX = $env:CC
mud build
```

Your libraries are compiled with the same compiler as your code. The first build with another one compiles them again. After that, you can go back and forth without waiting.

## Versions

`mud` is tested with these versions and those between them. Older ones may work.

| Compiler | Oldest | Newest | C++23 from | C++26 from |
|---|---|---|---|---|
| GCC on Linux | 9 | 16.2 | 11 | 14 |
| Clang on Linux | 14 | 23.1 | 14 | 17 |
| Apple Clang | 16 (Xcode 16) | 21 (Xcode 26) | 16 | 16 |
| GCC from Homebrew | 16.2 | 16.2 | 16.2 | 16.2 |
| Clang from Homebrew | 23.1 | 23.1 | 23.1 | 23.1 |
| MSVC | 19.29 (Visual Studio 2019) | 19.52 (Visual Studio 2026) | 19.29 | no |
| Clang on Windows, `clang-cl` or `clang++` | 22.1 | 23.1 | 22.1 | 22.1 |
| MinGW-w64 GCC | 14.2 | 16.2 | 14.2 | 14.2 |

If your compiler doesn't have the C++ version that your `mud.toml` asks for, the build stops and tells you.

## Special cases

- **Clang with libc++ on Linux.** `mud` ignores `CXXFLAGS`, so make `-stdlib=libc++` part of the compiler: set `CXX` to a script with the line `exec clang++ -stdlib=libc++ "$@"`.
- **Clang on Windows** has to be new enough for your Visual Studio. If it isn't, you see `error STL1000: Unexpected compiler version`.
- **MinGW-w64.** Put its `bin` folder on your `PATH`, or your programs won't start. Many libraries haven't been tried with it.

# What plain CMake builds, `mud build` builds

A CMake project with no `mud.toml` is built as CMake builds it on that machine ([wrapped.md](../contracts/wrapped.md), "Open and isolated builds"). The claim to measure: if plain CMake builds the project on a machine, `mud build` builds it there.

**The measure.** For each of the 40 projects of [held-out.toml](../../tests/sweep/held-out.toml) the sweep ([run.py](../../tests/sweep/run.py)) installs what the project's own instructions name (`setup`), builds a copy with plain CMake and Ninja, Debug (the control), then runs `mud build` in a clean checkout. Only a project whose control builds says anything about `mud`. These 40 were the list the work was done against, so this is not a measure on unseen projects.

## Result

| | Linux | Windows |
|---|---:|---:|
| Projects tried | 40 | 38 |
| Plain CMake builds | 35 | 23 |
| `mud build` builds, with nothing added | 35 | 23 |
| Plain CMake builds and `mud build` does not | 0 | 0 |

Each project counts with its last run whose control built. macOS was not measured: no runner was free.

| Run | What | `mud` at |
|---|---|---|
| [51110521854](https://github.com/flicksell/mudskipper/actions/runs/51110521854) | Linux, all: 29 controls, 26 with `mud`. Before the fixes below; not counted | a0911ea |
| [51133978392](https://github.com/flicksell/mudskipper/actions/runs/51133978392) | Windows, all, `windows-latest` (Visual Studio 2026): 17 and 17 | 71937d6 |
| [51141640799](https://github.com/flicksell/mudskipper/actions/runs/51141640799) | Linux, all: 33 and 32 | b67f0b6 |
| [51155414687](https://github.com/flicksell/mudskipper/actions/runs/51155414687) | 6 on Linux: 5 and 5 (2 new controls). 17 on Windows, `windows-2022` (Visual Studio 2022): 6 and 6, all new | fe55a8a |

So most results are from before the last change to the hook (4465591). The projects it touches most (FreeRDP, pcsx2, mumble) were run again after it on Linux.

## Plain CMake built it and `mud` did not: four, all fixed

| Project | System | Cause |
|---|---|---|
| pcsx2, mumble | Linux | A second `find_package` of the same package with other components was never searched: CMake takes a true `<Name>_FOUND`, left by the first, for the provider's answer. The hook now rewrites it so that CMake searches |
| flameshot | Linux | A library it declares with `FetchContent` requires Qt, and `mud` built the index's Qt for it although the machine has one. A declared library that requires a package of the machine is now built in the project's own build |
| FreeRDP | Linux | Broken by the first form of the first fix, which hid a `<Name>_FOUND` a module keeps in the cache (`FindOSS.cmake`). `mud` also blamed `libusb-1.0`, whose module never says that it found it |

The reproductions are tests: `tests/unit/intercept/cases/open` and `tests/e2e/test_open_build.py`.

## Plain CMake does not build it: nothing measured

| Project | System | Why |
|---|---|---|
| Clipboard | Linux | Needs OpenSSL, which its instructions do not name. `mud` builds it after `mud add openssl` |
| rhubarb | both | Linux: uses a policy (CMP0167) the distribution's CMake 3.28 does not know. Windows: its Gradle part needs a newer Java than the runner's default |
| RPCS3 | both | Linux: SDL3 is not packaged for Ubuntu 24.04. Windows: no ZLIB found |
| thrift | both | Linux: its Debug test program does not link. Windows: the setup lacked Boost's `random` (corrected, not run) |
| Serial Studio | Linux | The setup lacked NSS, which Qt WebEngine links (corrected, not run) |
| cataclysm-dda | Windows | Its default build uses an include folder of ncurses that is not there |
| libgit2 | Windows | `git2.exe` and `git2.dll` both write `git2.pdb` with Ninja |
| matplotplusplus | Windows | A warning, treated as an error |
| pistache | Windows | The RapidJSON it downloads is refused by CMake 4 |
| WAMR | Windows | `alignof` in C code that MSVC does not take |
| wesnoth | Windows | vcpkg's `boost-locale` does not configure |
| FreeRDP, shadPS4, VCMI | Windows | The setup did not finish: a download refused (HTTP 429); over 90 minutes; Conan looked for Visual Studio 2019 (corrected, not run) |
| mumble, notcurses | Windows | No setup written: mumble needs its own vcpkg environment, notcurses libunistring |
| webview | Windows | The setup lacked Doxygen on the 2022 image and Graphviz on the newest (corrected, not run) |

`mud build` with nothing added builds none of these either.

## What the comparison does not show

- **The generator.** The control uses Ninja, as `mud` does. A project that builds only with Make or with Visual Studio's own generator fails in both (libgit2 on Windows).
- **The CMake version.** `mud` configures with its own CMake 4.5.1; the control uses the machine's: 3.28 on Linux, 3.31 on `windows-2022`, 4.5 on `windows-latest`. No failure was traced to the difference.
- **Tests.** The numbers are builds. The projects' own tests are not compared.

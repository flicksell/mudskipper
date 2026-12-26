# Compiler tests and MinGW

How the results of [Supported compilers](../compilers.md) are made, which compilers share store entries, and a design for MinGW as a full target.

## How the results are made

The weekly **Compilers** workflow ([`.github/workflows/compilers.yml`](../../.github/workflows/compilers.yml), Mondays and on demand) builds `mud` once per system and then runs the compiler subset, [`tests/e2e/test_compilers.py`](../../tests/e2e/test_compilers.py), once for each compiler listed in [`tests/e2e/compilers.json`](../../tests/e2e/compilers.json). [`tests/e2e/compiler_setup.sh`](../../tests/e2e/compiler_setup.sh) installs or finds each compiler.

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

```sh
python3 tests/e2e/run.py --mud build/mud --file test_compilers.py
```

The table is generated from the workflow's results: download the `result-*` artifacts of a run (`gh run download <run> --pattern 'result-*' --dir results`) and run `python3 tests/e2e/compilers.py table results docs/compilers.md`.

## Build keys: which compilers count as one platform

A store entry's build key holds the profile ([toolchain.md](../contracts/toolchain.md), "Build profile"): the system and architecture, the C++ and C compilers' id, version and front end (`gnu` or `msvc`) with a hash of each one's predefined macros and of its file, the standard library, the build type and, with MSVC's library, the MSVC runtime and the Windows SDK. Two compilers that differ in any of these never share an entry; the switching test checks this for every compiler above.

On Windows that gives three kinds of build:

- **MSVC's ABI with `cl`'s command line**: `cl.exe` (id `MSVC`) and `clang-cl` (id `Clang`). Both use MSVC's standard library and runtime, so their libraries could be linked together, but `mud` does not share entries between them: the compiler id and version are in the key.
- **MSVC's ABI with the GCC-style driver**: Clang's own `clang++.exe` targeting MSVC (id `Clang`, front end `gnu`, standard library `msvc`). It runs in Visual Studio's environment like the two above and gets the MSVC runtime setting; the front end keeps its entries apart from `clang-cl`'s.
- **MinGW-w64**: GCC (or Clang) targeting MinGW (standard library `libstdc++` or `libc++`, no MSVC runtime, no Windows SDK). It needs no Visual Studio. Its entries are apart from every MSVC build because the compiler and the standard library differ. They are not apart from each other by C runtime: see the next section.

## MinGW as a full target (design, not done)

The subset works with MinGW-w64 GCC, but four things stand between that and a supported target. (1) The profile does not record the C runtime, so MSYS2's UCRT64 GCC and an MSVCRT-based MinGW GCC of the same version would share store entries that cannot be linked together; the profile needs a `libc` field, read from the probe's macros (`_UCRT` for MinGW, and the same field would close the glibc/musl gap on Linux). (2) Programs built with MinGW GCC load `libstdc++-6.dll`, `libgcc_s_seh-1.dll` and `libwinpthread-1.dll` at run time; `mud run` and `mud test` find them only when MinGW's `bin` is on the user's `PATH`. Either `mud` links those statically by default for MinGW (`-static-libgcc -static-libstdc++`, and static winpthread), or it adds the compiler's folder to the environment of the programs it starts. (3) The leak checks take the compiler's root (`C:\msys64\ucrt64`) as an allowed root, and in MSYS2 that folder also holds every library installed with `pacman`, so a dependency that picks one up is not caught; MSYS2's prefix needs to be a platform root with the ignored-prefix treatment, as `/usr/local` is. (4) The toolchain file names no resource compiler (`windres`), and nothing in the index or the library corpus has been built with MinGW. Library naming is not a problem: the checks already accept `lib<name>.a`, `.dll.a` and `.dll`.

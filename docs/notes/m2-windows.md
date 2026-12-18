# Windows: what milestone 2 has to change

Collected from the milestone 0 work and its code review. None of this is fixed yet. Each item is a place where the current design, not just a missing `#ifdef`, does not work on Windows.

## Interfaces that must grow

- **`Compiler` has nowhere to carry the MSVC environment.** `cl.exe` only works under Ninja with the variables `vcvarsall.bat` sets (`INCLUDE`, `LIB`, `PATH` and others). `Compiler` needs that captured environment and the Windows SDK version, and `make_profile` must fill `msvc_runtime` and `windows_sdk`.
- **Environment maps are case-sensitive.** `Command::env` and `base_env` are `std::map<std::string, std::string>`. Windows treats `Path` and `PATH` as one variable, so the map needs a case-insensitive comparison there.

## Behaviour that differs

- **`util/process` has no Windows implementation.** It stops the build with `#error`.
- **Paths outside ASCII.** `fetch.cpp` passes narrow `.string()` paths to miniz, which reads them as UTF-8; `fs.cpp` reads the environment with narrow `getenv`. A user folder with non-ASCII characters breaks both. Use UTF-8 or wide calls at every OS boundary.
- **Renames fail while a virus scanner or indexer holds the file.** `fs.cpp` and `tools.cpp` rename once. They need a short retry loop on Windows.
- **`tar` and drive letters.** GNU `tar` (from Git or MSYS) reads `C:\...` as a remote host unless given `--force-local`.
- **Error text from file streams.** `fs.cpp` and `hash.cpp` report `errno` after a stream failure, which the MSVC runtime does not reliably set.
- **Executables from zip archives.** The check that a managed tool is executable uses Unix permission bits.

## Build output

- **Shared libraries export nothing.** `add_library(<pkg> SHARED ...)` with no export annotations produces a DLL with no import library, so nothing can link it. Decide the policy (`WINDOWS_EXPORT_ALL_SYMBOLS`, or generated export macros) and write it into the generated-CMake contract.
- **Object paths are about twice the usual length**, because sources live outside `.mud/gen/`. This will hit the 260-character limit. Candidate: CMake's short intermediate-directory strategy.
- **The MSVC runtime setting is ignored by old libraries.** `CMAKE_MSVC_RUNTIME_LIBRARY` needs policy CMP0091, which a dependency with a pre-3.15 minimum does not enable. The toolchain file needs a policy default.

## Tests

- The unit tests for `util` and `toolchain` use `/bin/sh`, `fork`, pseudo-terminals and Unix permissions throughout. They need Windows equivalents, not just skips.

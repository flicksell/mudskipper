# Toolchain and build profile

Status: frozen for M0 (macOS and Linux). The Windows parts are specified here and implemented in M2.

## Managed tools

`mud` provides CMake and Ninja itself. The user installs neither.

- Pinned versions and the SHA-256 of each platform's archive are compiled into `mud`.
- On first use they are downloaded from the projects' official GitHub releases into `<home>/tools/<tool>-<version>/`, verified, and unpacked. A failed verification deletes the download and is an error.
- Downloads use `curl`. `.tar.*` archives are unpacked with the system `tar`; `.zip` archives are unpacked in-process, because GNU `tar` on Linux cannot read them.
- Platforms: macOS (universal), Linux x86-64, Linux arm64, Windows x86-64, Windows arm64.

Overrides, for tests, offline use and unusual machines:

| Variable | Effect |
|---|---|
| `MUD_CMAKE` | Path to a `cmake` executable to use. Nothing is downloaded for CMake. |
| `MUD_NINJA` | Path to a `ninja` executable to use. Nothing is downloaded for Ninja. |
| `MUD_HOME` | Replaces `~/.mud` (`%LOCALAPPDATA%\mud` on Windows). |

## Compiler detection

In order:

1. `CXX` and `CC` from the environment, when set.
2. macOS: `xcrun --find clang++` and `clang`.
3. Linux: `c++` and `cc` on `PATH`.
4. Windows (M2): MSVC through `vswhere`, with the environment captured from `vcvarsall.bat` and cached per Visual Studio install.

The compiler's identity and version are read by running it, not guessed from its file name.

When no compiler is found the error's `help` is the one install command for the platform:

| Platform | Help text |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential` |
| Fedora | `sudo dnf install gcc-c++` |
| Arch | `sudo pacman -S base-devel` |
| Windows | `winget install Microsoft.VisualStudio.2022.BuildTools` with the C++ workload |

## Build profile

The profile is the set of facts that decide whether two compiled libraries can be linked together.

```json
{
  "os": "macos | linux | windows",
  "arch": "arm64 | x86_64",
  "compiler": { "id": "AppleClang | Clang | GNU | MSVC", "version": "21.0.0", "frontend": "gnu | msvc" },
  "stdlib": "libc++ | libstdc++ | msvc",
  "cpp": 23,
  "build_type": "Debug | Release | RelWithDebInfo",
  "link": "static",
  "sanitizers": [],
  "libstdcxx_debug": false,
  "msvc_runtime": "MD | MDd | MT | MTd",
  "macos_deployment_target": "15.0",
  "windows_sdk": "10.0.26100.0",
  "cmake": "4.5.1"
}
```

- Fields that do not apply to the platform are omitted.
- The **profile key** is the SHA-256 of this object serialised as JSON with sorted keys and no whitespace.
- `cpp` is the root project's `package.cpp`. Dependencies are built with the same standard by default, because some libraries change their ABI with the standard. A dependency can override it.

### User-facing profiles

| `mud` profile | Flag | Project build type | Dependency build type with MSVC | Dependency build type elsewhere |
|---|---|---|---|---|
| `dev` | default | `Debug` | `Debug` | `RelWithDebInfo` |
| `release` | `--release` | `Release` | `Release` | `Release` |

Debug and release are not link-compatible with MSVC, so dependencies must match there. Elsewhere, optimised dependencies make a first debug build faster and debug sessions usable.

## Toolchain file

Written to `.mud/toolchain/<profile>.cmake`. The project and every dependency are configured with a toolchain file generated from the same profile, which is how ABI mismatches are avoided.

It sets only:

- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER`, as absolute paths.
- `CMAKE_CXX_STANDARD` as a default (a library that sets its own keeps it).
- `CMAKE_POSITION_INDEPENDENT_CODE ON`.
- `CMAKE_MSVC_RUNTIME_LIBRARY` on Windows.
- `CMAKE_OSX_DEPLOYMENT_TARGET` on macOS.
- Sanitizer flags, when requested.
- The search restrictions in [interception.md](interception.md) (M1).

It must be safe to read more than once, because CMake re-reads it for every compiler check.

Not in the toolchain file: the build type, the generator, and the Ninja path. Those are passed on the configure command line.

## Configure command

```
<cmake> -S .mud/gen -B .mud/build/<profile> -G Ninja
        -DCMAKE_MAKE_PROGRAM=<ninja>
        -DCMAKE_TOOLCHAIN_FILE=.mud/toolchain/<profile>.cmake
        -DCMAKE_BUILD_TYPE=<build type>
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
        -DMUD_PROFILE=<profile>
        --no-warn-unused-cli
        -D<each [cmake].options entry>
```

Paths on the real command line are absolute. `--no-warn-unused-cli` is there because a project that never reads `MUD_PROFILE` or one of its own `[cmake].options` would otherwise get a CMake warning the user cannot act on.

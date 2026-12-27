`mud` is a build and package tool for C and C++ on Linux, macOS and Windows. You name a library, and `mud` fetches its source, builds it with your compiler and has it ready to include. It runs CMake, so it also builds the CMake project you already have, with no file changed.

This is the first version, a preview. It is out to learn whether it is useful and where it fails.

## Install

Linux and macOS:

```sh
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

Either puts one program into `~/.local/bin`, after checking its SHA-256, and prints how to uninstall it. You need a C++ compiler and git; `mud doctor` says what is missing. Then: [Getting started](https://github.com/flicksell/mudskipper/blob/main/docs/getting-started.md), or `mud build` in the folder of your `CMakeLists.txt`.

The programs are not signed. An archive downloaded with a browser is held back by macOS until you run `xattr -d com.apple.quarantine mud`, and Windows may show "Windows protected your PC". The install scripts do not run into either.

## What works

- `mud new`, `add`, `run` and `test` for a new project, with 381 libraries by name. Most build on all three systems; `mud info <name>` and the library's page say where one does not.
- `mud build` in an existing CMake project. In the last measurement, of 120 open-source projects on Linux and Windows, it built each one that plain CMake built on the same machine: 160 builds of 160.
- `mud add` of one library at a time in such a project, and `mud remove` to go back.
- The archives below, each tested on clean machines: Ubuntu 20.04 and 26.04 on x86-64 and arm64, macOS 15 on Intel and Apple Silicon, Windows Server 2022 and 2025.

## What does not

- Libraries are built from source, so the first build takes as long as compiling them: seconds for fmt, half an hour for Qt. They are static, and there is one version of each in a build.
- No cross-compilation, no Windows on ARM, no command to install or package your program.
- On Alpine `mud` needs the system's own CMake and Ninja ([how](https://github.com/flicksell/mudskipper/blob/main/docs/platforms.md#linux)). On NixOS isolated builds do not work.
- `mud update` takes the newest version of a library, also across a major release. It says so and how to go back.
- `mud` never deletes old builds of libraries: `mud doctor` shows how much they take.
- Libraries have no debug information unless you ask for it with `debug-dependencies = true` under `[build]`.

[Limits](https://github.com/flicksell/mudskipper/blob/main/docs/limits.md) has the whole list.

## What may change

Until 1.0, a new second number (0.2.0) may change these. The [changelog](https://github.com/flicksell/mudskipper/blob/main/CHANGELOG.md) will say what to do.

- **`mud.toml`**: a key may get another name or meaning.
- **`mud.lock`**: a newer `mud` reads an older file. An older `mud` refuses a newer one, so upgrade everyone on a project together.
- **The index's format**: when it changes, an older `mud` keeps the copy it has and says that a newer one is needed.
- **What a built library is recognised by**: after an upgrade `mud` may build every library once more. The old builds stay in the store until you delete them.

## Report a problem

Open an [issue](https://github.com/flicksell/mudskipper/issues/new/choose). The most useful one is a CMake project that builds with CMake and not with `mud build`. Report a vulnerability in private, as [SECURITY.md](https://github.com/flicksell/mudskipper/blob/main/SECURITY.md) says.

`mud` is under the MIT licence. Each archive has it, with the licences of the code compiled in.

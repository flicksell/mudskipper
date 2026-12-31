# Supported systems

`mud` runs on Linux, macOS and Windows. You need a C++ compiler and git. This page has the command that installs them, and what is special about each system.

| | Processors | Compiler |
|---|---|---|
| Linux | x86-64, arm64 | GCC or Clang |
| macOS | Apple silicon, Intel | Apple's, from Xcode or the Command Line Tools |
| Windows | x86-64 | Visual Studio's |

To use another one, see [Compilers](compilers.md). You can also [build programs for other systems](cross-compile.md), such as Android.

## Install what is missing

| System | Command |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential git curl` |
| Fedora, RHEL, Rocky Linux, AlmaLinux | `sudo dnf install gcc-c++ git` |
| openSUSE | `sudo zypper install gcc-c++ make git curl tar gzip` |
| Arch | `sudo pacman -S base-devel git curl` |
| Alpine | `apk add build-base git curl cmake ninja-build` |
| NixOS, or Nix | `nix-shell -p gcc gnumake cmake ninja pkg-config zlib expat git curl` |
| Windows | `winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"` and `winget install Git.Git` |

Then run `mud doctor`, which checks the machine.

## What a library needs from your system

Most libraries need nothing. Some use a part of the system that you have to install first, such as the window system on Linux, or a program that builds them. If something is missing, the error gives you the command to install it.

To know before you start, look at the library's page in the [library index](../index/libraries/), or run `mud info <name>`.

## Linux

- **Alpine:** install `ninja-build`, as in the table. Alpine's other package, `ninja`, doesn't work with `mud`.
- **RHEL, Rocky Linux and AlmaLinux:** if `dnf` doesn't find a package, turn on more of them with `sudo dnf install dnf-plugins-core` and `sudo dnf config-manager --set-enabled crb`.
- **NixOS:** run `mud` inside the `nix-shell` from the table. Libraries without a CMake build don't work there.

## macOS

- `mud` ignores what you installed with Homebrew, so that your project also builds on a Mac without it. In a [CMake project](adopting.md) you can choose.
- After an update of Xcode or macOS, the next build compiles your libraries again.
- A program runs on the macOS version you build it on and newer. You can [support older Macs](cross-compile.md#older-macs-and-both-kinds-of-mac).

## Windows

- Any terminal works. `mud` finds Visual Studio by itself and uses the newest one.
- You will see `mud-no-window.cpp` in the output of a build. It is a small file that `mud` adds to your programs, so that one that crashes prints a message instead of opening a window.
- Keep the path of your project short: under 145 characters. [Windows' tools can't work with longer ones](troubleshooting.md#a-path-is-too-long-on-windows).

# Releases

How `mud` is built for people who do not build it from source, how to cut a release, what each build was tested on, and what is not done yet.

Status: the release path is built and tested with `workflow_dispatch`; **no release has been made**. No tag exists.

## What a release holds

[`.github/workflows/release.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/release.yml) builds four archives. Each holds the stripped `mud` binary (and `LICENSE`, once the repository has one; it has none today), and has a `<archive>.sha256` next to it in the format of `sha256sum -c`.

| Archive | Built on | Runs on |
|---|---|---|
| `mud-x86_64-unknown-linux-musl.tar.gz` | `alpine:3.22` (GCC 14, musl) in `ubuntu-24.04` | any x86-64 Linux |
| `mud-aarch64-unknown-linux-musl.tar.gz` | `alpine:3.22` in `ubuntu-24.04-arm` | any arm64 Linux |
| `mud-universal-apple-darwin.tar.gz` | `macos-15`, Apple Clang, `arm64;x86_64` | macOS 11 or later, Apple Silicon and Intel |
| `mud-x86_64-pc-windows-msvc.zip` | `windows-latest`, MSVC, `/MT` | 64-bit Windows 10 and 11 (x86-64) |

The names carry no version, so that `https://github.com/flicksell/mudskipper/releases/latest/download/<archive>` always names the newest one; `mud --version` says which it is.

Sizes, from run [50540981552](https://github.com/flicksell/mudskipper/actions/runs/50540981552) (version 0.0.1):

| Archive | Archive | Stripped binary |
|---|---|---|
| `mud-x86_64-unknown-linux-musl.tar.gz` | 2.3 MB (2,310,414 bytes) | 5.2 MB (5,196,144) |
| `mud-aarch64-unknown-linux-musl.tar.gz` | 2.0 MB (2,035,528) | 4.4 MB (4,393,288) |
| `mud-universal-apple-darwin.tar.gz` | 2.6 MB (2,568,288) | 5.6 MB (5,605,552), both slices |
| `mud-x86_64-pc-windows-msvc.zip` | 1.2 MB (1,200,196) | 2.8 MB (2,787,328) |

## Choices

**Linux: one fully static binary linked against musl**, not a glibc binary built on an old base image.

- A static musl binary has no glibc floor at all: it runs on Ubuntu 20.04 as on 26.04, on Alpine, and on anything else with a Linux kernel. An old base image only lowers the floor (manylinux_2_28 is glibc 2.28: RHEL 8, Ubuntu 18.10) and still needs a current GCC there for C++23 (gcc-toolset), and it excludes musl distributions.
- What usually makes a static binary unsafe does not apply to `mud`. It resolves no host names itself: every download is a `curl` child process ([`src/util/fetch.cpp`](https://github.com/flicksell/mudskipper/blob/main/src/util/fetch.cpp)), so musl's resolver and glibc's NSS never come into it. It looks up no users (`HOME` comes from the environment), uses no locales, and calls no `dlopen`. It runs `git`, `tar`, `curl`, CMake and the compilers with `fork` and `exec`, which a static binary does like any other. A static glibc binary, by contrast, would load NSS modules at run time for any user or host lookup and warns at link time for each.
- musl gives a new thread 128 KiB of stack, glibc 8 MiB; the binary is linked with `-z stack-size=8388608`, which musl reads from the `PT_GNU_STACK` header, so threads get glibc's size.
- The build checks that the binary has no program interpreter and no `NEEDED` entry, and runs it on the build runner's own glibc system.
- **Limit (of `mud`, not of this binary):** the CMake and Ninja that `mud` downloads are the projects' official Linux builds, linked against glibc. On a musl distribution (Alpine) `mud` itself runs, but they do not; there `MUD_CMAKE` and `MUD_NINJA` must name the distribution's own (`apk add cmake ninja-is-really-ninja`; samurai, Alpine's default `ninja`, lacks `ninja -t deps`, which `mud` uses). Even then, dependencies do not build there yet: `mud`'s leak check takes musl's own headers in `/usr/include` (such as `stdbool.h`, which glibc systems get from the compiler's folder) for a library picked up from the machine, and stops the build of `fmt`. The smoke test on Alpine therefore stops after `mud run` of a project without dependencies. Making musl distributions work is `mud` work (the leak check and glibc-free managed tools), not release work.

**macOS: one universal binary** (`arm64` and `x86_64` in one file, twice the size), not two. One archive means `install.sh` needs no architecture choice on macOS, and the binary runs under Rosetta and natively alike. The deployment target is set to **11.0** (Big Sur, the first macOS on Apple Silicon); the code compiles for it with no availability error, so nothing newer is used from the system's libc++. The build checks both slices (`lipo`), the `minos` and that only `/usr/lib` libraries are linked.

**Windows: the C and C++ runtime linked in** (`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`, `/MT`, which also links the Universal CRT statically), so no Visual C++ Redistributable is needed. The build checks with `dumpbin /dependents` that no `vcruntime`, `msvcp`, `ucrtbase` or `api-ms-win-crt` DLL is imported, and with `mt.exe` that the manifest with the UTF-8 code page and `longPathAware` is still embedded. A release build without `/DEBUG` carries no symbols and writes no PDB.

**`mud --version`** prints `mud <version> (<commit> <target>)`, such as `mud 0.0.1 (bc2ee330ffe9 x86_64-unknown-linux-musl)`. The release build passes the commit with `-DMUD_COMMIT`; a build from a git checkout reads it from git when CMake configures. The target is what the binary was compiled for: each slice of the universal binary names its own.

## Tested on

Every archive is tested from the archive alone, on a machine that has none of the build: `smoke.sh` ([Linux and macOS](https://github.com/flicksell/mudskipper/blob/main/.github/release/smoke.sh)) and `smoke.ps1` ([Windows](https://github.com/flicksell/mudskipper/blob/main/.github/release/smoke.ps1)) install it with the install script, then, with only the system's folders on `PATH` (no CMake, no Ninja: `mud` downloads its own) and an empty `mud` home, run `mud new hello`, `mud build`, `mud run`, `mud add fmt`, and `mud run` again with a `main.cpp` that prints through fmt.

| Archive | Tested on |
|---|---|
| Linux x86-64 | containers `ubuntu:20.04` (glibc 2.31, GCC 9) and `ubuntu:26.04` (current), all steps; `alpine:3.22` (musl; its own CMake and Ninja), every step up to `mud run` without dependencies; all on `ubuntu-24.04`; `--version` on the build runner itself |
| Linux arm64 | the same three containers on `ubuntu-24.04-arm` |
| macOS universal | `macos-15` (arm64 slice) and `macos-15-intel` (x86_64 slice), macOS 15 |
| Windows x86-64 | `windows-2022` and `windows-2025` |

Not tested: macOS 11 to 14 (no standard runners), Windows 10, Linux distributions older than Ubuntu 20.04.

## Install scripts

- [`install.sh`](https://github.com/flicksell/mudskipper/blob/main/install.sh) (Linux, macOS): `curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh`
- [`install.ps1`](https://github.com/flicksell/mudskipper/blob/main/install.ps1) (Windows): `irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex`

Both choose the archive for the system, download it and its `.sha256` from the latest release, refuse it when the checksum differs, install into `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows), and print the line that puts that folder on `PATH` when it is not there; they change no profile and need no root or administrator. `MUD_INSTALL_DIR` names another folder; `MUD_DOWNLOAD_URL` another place for the archives (one release: `https://github.com/flicksell/mudskipper/releases/download/v0.1.0`; the tests: a `file://` folder or a local web server). Settings are environment variables because `irm | iex` cannot pass arguments.

Everything is in one function called on the last line, so a download that stops early runs nothing. The smoke tests check that, at seven cut points, and check that a wrong checksum installs nothing. `install.ps1` is tested in Windows PowerShell 5.1 and PowerShell 7.

Until the scripts are on `main`, the raw URLs above do not exist.

## Cutting a release

1. On `main`, set the new version in `project(mudskipper VERSION x.y.z)` in `CMakeLists.txt`, and wait for CI to pass. (Optional dry run: Actions, Release, Run workflow on `main`, or `gh workflow run release.yml --ref main`; it uploads the archives as artifacts of the run and releases nothing.)
2. Tag that commit and push the tag: `git tag -a vx.y.z -m "mud x.y.z" && git push origin vx.y.z`. The workflow builds, tests every archive, checks that the tag matches the version in `CMakeLists.txt`, and creates a **draft** release with the archives and checksums and generated notes. It never publishes.
3. On GitHub, open the draft under Releases, read the notes and the attached files, and press Publish. From then on the install scripts install it.

A failed run leaves no release: fix, delete the tag (`git push origin :refs/tags/vx.y.z`, then `git tag -d vx.y.z`), and tag again. A draft that is not wanted is deleted on its page.

## Not done

- **License.** The repository has no `LICENSE`, so the archives carry none, and no package manager below accepts a package without one. Choosing a license is the owner's decision.
- **macOS signing and notarisation.** The binary is ad-hoc signed by the linker (which Apple Silicon requires) but not with a Developer ID, and not notarised. A file downloaded with a browser gets the `com.apple.quarantine` attribute, and Gatekeeper then refuses to run it ("cannot be opened because Apple cannot check it for malicious software"). A file downloaded with `curl` gets no such attribute and runs, which is why `install.sh` works and has nothing to tell a macOS user. Release notes should say: install with `install.sh`; if you downloaded the archive with a browser, run `xattr -d com.apple.quarantine ./mud` once (or allow it in System Settings, Privacy & Security). To do it properly: an Apple Developer Program membership, a Developer ID Application certificate and an app-specific password or API key as Actions secrets, `codesign --options runtime --timestamp`, then `xcrun notarytool submit --wait` on a zip of the binary (a bare binary cannot be stapled; Gatekeeper checks the ticket online).
- **Windows code signing.** `mud.exe` is not Authenticode-signed. A browser download is marked as coming from the internet; started from Explorer, SmartScreen shows "Windows protected your PC" until the file has a reputation, and Smart App Control (Windows 11) may block an unsigned program outright. `install.ps1` downloads with `Invoke-WebRequest`, which adds no such mark. To do: a code-signing certificate (an OV or EV certificate on a hardware token, or Azure Trusted Signing, which works from Actions) and `signtool sign /fd sha256 /tr <timestamp server> /td sha256` before packaging.
- **Homebrew.** A tap (`flicksell/homebrew-tap`, formula `mud.rb`) naming the macOS and Linux archives with their SHA-256, updated by a job after each release with a token that can push to the tap. homebrew-core needs a license, a build from source with its CMake, and enough users to pass its notability rule.
- **winget.** A manifest pull request to `microsoft/winget-pkgs` per release: installer type `zip` with a nested `portable` `mud.exe`, the archive URL and SHA-256 (`wingetcreate` or `komac` can make it from Actions). A license is required; signing avoids SmartScreen trouble in its validation.
- **apt (and rpm).** `.deb` and `.rpm` packages of the static binary (with `nfpm` or `cargo-deb`-like tooling) attached to the release are easy; an apt repository additionally needs a GPG signing key kept as a secret and hosting for the `Release` and `Packages` files.
- **Other targets.** No Windows arm64 build (`install.ps1` refuses ARM64 Windows), no Linux riscv64 or 32-bit builds.
- **Provenance.** No SBOM and no build attestation (`actions/attest-build-provenance` would add one per archive).
